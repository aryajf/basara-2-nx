// Settings menu for basara2-nx (Sengoku Basara 2 Heroes, RBSJ08), opened and
// closed by holding Minus + Plus together.
//
//   GAME        frame counter or a statistics panel, screenshot, save data
//               backup and restore (three slots), a 30 s performance profile
//               (by hand, or once at the first battle), a GX trace, exit
//
// The console's Capture button works (appletSetScreenShotPermission(Enable) at
// start; testing run 9). The menu can still save the game's frame as a BMP in
// games/basara2-nx/screenshots; the ZL + ZR + Minus shortcut for it was
// removed at the player's request once Capture worked.
//   GRAPHIC     the EFB's size (the resolution the game is drawn at),
//               handheld and docked apart; anti-aliasing (FXAA), sharpening,
//               texture filter, anisotropy, texture LOD, fast texture checks,
//               frameskip (auto / always) - kGraphicChoices, patch 0005
//   CONTROLLER  which Switch button each Classic Controller button is
//   LANGUAGE    the menu's language: English (the default), Indonesian,
//               Japanese, Russian - its text in basara2_menu_text.inc, drawn
//               with the font tools/make-menu-font.ps1 makes from it
//
// The game keeps running beneath it but sees no buttons while it is open, nor
// until its buttons are let go after. While L and R are both held, Plus and
// Minus are kept from the game, so reaching for the menu does not also pause
// the game. The menu is drawn on the CPU into a picture the renderer lays over
// each frame (as it is handheld, at 150% docked), with the menu font (or
// libnx's console font, ASCII, without it); settings live in
// sdmc:/switch/basara2-nx/port_settings.ini.
//
// No save states: a guest thread is a host fiber whose stack holds host
// pointers, and the renderer, audio and DVD keep host-side state of their own,
// so copying guest memory back cannot restore a moment of play. Backing up the
// game's own save data is what the GAME tab offers instead.
//
// Reached only through libdol-nx patch 0003's weak hooks: input
// (native_input_switch.cpp), overlay and statistics (gx_native_switch.cpp) and
// the profiler (app/main.cpp).
//
// Threads: the hooks from input run on the game thread, which owns the menu;
// the renderer's hooks run on the render thread, which only reads a published
// copy (View, Stats) under a lock; WiinxProfilerActive runs on the watchdog.

#include "switch_layout.h"

#include <switch.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <memory>
#include <thread>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

void SwitchBootLogExternal(const char* text) noexcept;  // (app/main.cpp) boot.log
extern "C" void RuntimeLeave(bool restart);              // (platform/os/os_reset.cpp)
uint32_t CurrentTitleIdHi();                             // (libwii-nx src/nand/nand_internal.h)
const std::filesystem::path& GetNandBasePath();
extern std::atomic<uint64_t> g_schedIdleUs;         // (platform/system/vi.cpp) game thread idle
// (basara2_splash.cpp)
extern "C" bool Basara2SplashOverlay(const uint32_t** pixels, uint32_t* width, uint32_t* height, uint32_t* version,
                                     uint32_t* alpha);
extern "C" bool Basara2SplashBar(const uint32_t** pixels, uint32_t* width, uint32_t* height, uint32_t* version,
                                 uint32_t* alpha);
extern "C" bool Basara2SplashShown();
extern "C" const unsigned char default_font_bin[];  // libnx's console font: 16x16, 32 bytes a glyph

// (as libdol-nx patch 0003 declares them in gx_native_switch.cpp)
struct WiinxOverlayImage {
    const uint32_t* pixels;
    uint32_t width, height;
    uint32_t version;
    uint32_t scale;
    int32_t x, y;
    uint32_t alpha;  // (patch 0005) 0 opaque, else of 255
};
struct WiinxRenderStats {
    uint32_t periodUs;
    uint32_t frames;
    uint32_t renderBusyUs;
    uint32_t gpuDrawsUs;
    uint32_t drawDoneWaitUs;
    uint32_t frameWaitUs;
    uint32_t draws, batches;
    uint32_t efbWidth, efbHeight;
    uint32_t presents;
    uint32_t acquireWaitUs;
    uint32_t gpuWaitUs;
    uint32_t skipped;  // (patch 0005) frames the renderer left undrawn
};

namespace basara2_menu {
namespace {

uint64_t now_ms() { return armTicksToNs(armGetSystemTick()) / 1000000ull; }

void log_line(const char* format, ...) __attribute__((format(printf, 1, 2)));
void log_line(const char* format, ...) {
    char text[200] = "[menu] ";
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text + 7, sizeof(text) - 7, format, arguments);
    va_end(arguments);
    SwitchBootLogExternal(text);
}

// ---------- the menu's languages (LANGUAGE tab): English, Indonesian,
// Japanese, Russian, all its text in basara2_menu_text.inc

#include "basara2_menu_text.inc"

std::atomic<int> g_language{kLangEnglish};  // (read on both threads)

// the text `id` in the menu's language
const char* T(TextId id) {
    const int language = std::clamp(g_language.load(std::memory_order_relaxed), 0, kLanguageCount - 1);
    return kTextRows[id].text[language];
}

// T(id) as a printf format, into `out`
void Tf(char* out, size_t size, TextId id, ...) {
    va_list arguments;
    va_start(arguments, id);
    std::vsnprintf(out, size, T(id), arguments);
    va_end(arguments);
}
std::string Ts(TextId id, ...) {
    char text[256];
    va_list arguments;
    va_start(arguments, id);
    std::vsnprintf(text, sizeof(text), T(id), arguments);
    va_end(arguments);
    return text;
}

// ---------- what can be chosen

struct Resolution {
    const char* name;
    uint16_t width, height;  // 0: the screen's own (1280x720 handheld, 1920x1080 docked)
};
constexpr Resolution kResolutions[] = {
    {"Auto", 0, 0},          {"640x480", 640, 480},   {"854x480", 854, 480},     {"960x540", 960, 540},
    {"1280x720", 1280, 720}, {"1600x900", 1600, 900}, {"1920x1080", 1920, 1080},
};
constexpr int kResolutionCount = sizeof(kResolutions) / sizeof(kResolutions[0]);

// A Switch button, as the player presses it (the binding's source); its name
// the same in every language, or `text` when there is a word in it.
struct Source {
    const char* key;  // in port_settings.ini
    const char* name;
    uint64_t bit;
    int text = -1;  // a TextId, or -1: `name` as it is
};
constexpr Source kSources[] = {
    {"a", "A", HidNpadButton_A},
    {"b", "B", HidNpadButton_B},
    {"x", "X", HidNpadButton_X},
    {"y", "Y", HidNpadButton_Y},
    {"l", "L", HidNpadButton_L},
    {"r", "R", HidNpadButton_R},
    {"zl", "ZL", HidNpadButton_ZL},
    {"zr", "ZR", HidNpadButton_ZR},
    {"plus", "+", HidNpadButton_Plus},
    {"minus", "-", HidNpadButton_Minus},
    {"up", "D-pad up", HidNpadButton_Up, T_SrcUp},
    {"down", "D-pad down", HidNpadButton_Down, T_SrcDown},
    {"left", "D-pad left", HidNpadButton_Left, T_SrcLeft},
    {"right", "D-pad right", HidNpadButton_Right, T_SrcRight},
    {"lstick", "Left stick click", HidNpadButton_StickL, T_SrcStickL},
    {"rstick", "Right stick click", HidNpadButton_StickR, T_SrcStickR},
    {"none", "(none)", 0, T_SrcNone},
};
constexpr int kSourceCount = sizeof(kSources) / sizeof(kSources[0]);
constexpr int kSourceNone = kSourceCount - 1;

const char* source_name(int s) { return kSources[s].text >= 0 ? T(static_cast<TextId>(kSources[s].text)) : kSources[s].name; }

// A Classic Controller button as the game reads it (the binding's target).
// libdol-nx hands a Switch button to the game as the Classic button of the same
// name (wii_remote_input.cpp), so a target is written back as that Switch bit.
struct Target {
    const char* key;
    const char* name;
    uint64_t bit;
    int source;     // the default: the Switch button of the same name
    int text = -1;  // a TextId, or -1: `name` as it is
};
constexpr Target kTargets[] = {
    {"a", "Classic a", HidNpadButton_A, 0},
    {"b", "Classic b", HidNpadButton_B, 1},
    {"x", "Classic x", HidNpadButton_X, 2},
    {"y", "Classic y", HidNpadButton_Y, 3},
    {"l", "Classic L", HidNpadButton_L, 4},
    {"r", "Classic R", HidNpadButton_R, 5},
    {"zl", "Classic ZL", HidNpadButton_ZL, 6},
    {"zr", "Classic ZR", HidNpadButton_ZR, 7},
    {"plus", "Classic + (Start)", HidNpadButton_Plus, 8},
    {"minus", "Classic - (Select)", HidNpadButton_Minus, 9},
    {"up", "Classic up", HidNpadButton_Up, 10, T_TgtUp},
    {"down", "Classic down", HidNpadButton_Down, 11, T_TgtDown},
    {"left", "Classic left", HidNpadButton_Left, 12, T_TgtLeft},
    {"right", "Classic right", HidNpadButton_Right, 13, T_TgtRight},
};
constexpr int kTargetCount = sizeof(kTargets) / sizeof(kTargets[0]);

const char* target_name(int t) { return kTargets[t].text >= 0 ? T(static_cast<TextId>(kTargets[t].text)) : kTargets[t].name; }

constexpr uint64_t target_bits() {
    uint64_t bits = 0;
    for (const Target& target : kTargets) {
        bits |= target.bit;
    }
    return bits;
}
constexpr uint64_t kTargetBits = target_bits();

// The buttons that must be let go before the game reads the pads again.
constexpr uint64_t kReleaseBits = kTargetBits | HidNpadButton_StickL | HidNpadButton_StickR |
                                  HidNpadButton_LeftSL | HidNpadButton_LeftSR | HidNpadButton_RightSL |
                                  HidNpadButton_RightSR;
constexpr uint64_t kCombo = HidNpadButton_Minus | HidNpadButton_Plus;  // (L + R + both until build 30)

constexpr TextId kFpsModes[] = {T_Off, T_FpsCounter, T_FpsStats};

// The GRAPHIC tab's options past the resolution, one table: each is a key in
// port_settings.ini, a row, its values and their two lines of description.
// A value is a TextId, or (kLiteral) the name in `literal` as it is. The
// renderer reads them through WiinxPortMenuGraphicsOptions (patch 0005,
// packed below) and WiinxPortMenuFrameskip.
constexpr int kLiteral = -1;
extern "C" bool WiinxWriteMemoryDump(unsigned index) __attribute__((weak));  // (main.cpp, patch 0005)
struct GraphicChoice {
    const char* key;
    TextId label;
    int values[5];
    const char* literal[5];
    int count;
    int defaultValue;
    TextId description[2];
    bool controller = false;  // on the CONTROLLER tab, not GRAPHIC
    bool startOnly = false;   // in the start menu only (read as the game starts)
};
constexpr GraphicChoice kGraphicChoices[] = {
    {"anti_alias", T_AntiAlias, {T_Off, kLiteral}, {nullptr, "FXAA"}, 2, 0, {T_AntiAliasDesc0, T_AntiAliasDesc1}},
    {"sharpen", T_Sharpen, {T_Off, T_Low, T_High}, {}, 3, 0, {T_SharpenDesc0, T_SharpenDesc1}},
    {"texture_filter", T_TexFilter, {T_GameDefault, kLiteral, kLiteral}, {nullptr, "Bilinear", "Nearest"}, 3, 0,
     {T_TexFilterDesc0, T_TexFilterDesc1}},
    {"anisotropy", T_Aniso, {T_Off, kLiteral, kLiteral, kLiteral, kLiteral}, {nullptr, "2x", "4x", "8x", "16x"}, 5, 0,
     {T_AnisoDesc0, T_AnisoDesc1}},
    {"texture_lod", T_TexLod, {T_LodNormal, T_LodSharp, T_LodSharper, T_LodSoft, T_LodSofter}, {}, 5, 0,
     {T_TexLodDesc0, T_TexLodDesc1}},
    {"fast_textures", T_TexCheck, {T_Accurate, T_Fast}, {}, 2, 0, {T_TexCheckDesc0, T_TexCheckDesc1}},
    {"frameskip", T_Frameskip, {T_Off, T_Auto}, {}, 2, 1, {T_FrameskipDesc0, T_FrameskipDesc1}},
    {"frame_pacing", T_FramePacing, {T_PacingVsync, T_PacingFast}, {}, 2, 1, {T_FramePacingDesc0, T_FramePacingDesc1}},
    // (after frame_pacing: no preset touches these)
    {"fps_cap", T_FpsCap, {kLiteral, kLiteral}, {"60", "30"}, 2, 0, {T_FpsCapDesc0, T_FpsCapDesc1}},
    {"camera_x", T_CameraX, {T_CamGame, T_CamInverted}, {}, 2, 1, {T_CameraDesc0, T_CameraDesc1}, true},
    {"camera_y", T_CameraY, {T_CamGame, T_CamInverted}, {}, 2, 1, {T_CameraDesc0, T_CameraDesc1}, true},
    {"dynamic_res", T_DynamicRes, {T_On, T_Off}, {}, 2, 0, {T_DynamicResDesc0, T_DynamicResDesc1}},
    {"upscale", T_Upscale, {T_Off, kLiteral, kLiteral, kLiteral, kLiteral},
     {nullptr, "Bilinear", "Bilinear + Sharpen", "FSR 1 Performance", "FSR 1 Quality"}, 5, 0,
     {T_UpscaleDesc0, T_UpscaleDesc1}},
    // (read as the game starts: in the start menu only, so a game being
    // played does not change under itself)
    {"widescreen", T_Widescreen, {T_On, T_Off}, {}, 2, 0, {T_WidescreenDesc0, T_WidescreenDesc1}, false, true},
    {"custom_textures", T_CustomTex, {T_Off, T_On}, {}, 2, 0, {T_CustomTexDesc0, T_CustomTexDesc1}, false, true},
    {"prefetch_textures", T_Prefetch, {T_Off, T_On}, {}, 2, 0, {T_PrefetchDesc0, T_PrefetchDesc1}, false, true},
    // (a diagnosis as much as a choice, build 50: a bright map - Kenshin's - and
    // which of the two layers makes it bright)
    {"glow", T_Glow, {T_On, T_Off}, {}, 2, 1, {T_GlowDesc0, T_GlowDesc1}},
    {"fog", T_Fog, {T_On, T_Off}, {}, 2, 0, {T_FogDesc0, T_FogDesc1}},
};

const char* choice_value(const GraphicChoice& choice, int value) {
    value = std::clamp(value, 0, choice.count - 1);
    return choice.values[value] >= 0 ? T(static_cast<TextId>(choice.values[value])) : choice.literal[value];
}
constexpr int kGraphicCount = sizeof(kGraphicChoices) / sizeof(kGraphicChoices[0]);
enum GraphicIndex : int {
    kGfxAntiAlias,
    kGfxSharpen,
    kGfxTexFilter,
    kGfxAniso,
    kGfxTexLod,
    kGfxFastTextures,
    kGfxFrameskip,
    kGfxFramePacing,
    kGfxFpsCap,
    kGfxCameraX,
    kGfxCameraY,
    kGfxDynamicRes,
    kGfxUpscale,
    kGfxWidescreen,
    kGfxCustomTextures,
    kGfxPrefetch,
    kGfxGlow,
    kGfxFog
};

// The GRAPHIC tab's presets: the two resolutions and every option above up to
// frameskip, at once (frame pacing is a matter of speed, not of looks, and
// stays as the player set it). A setting that matches none shows as Custom.
struct GraphicPreset {
    TextId name;
    int resolution[2];               // [handheld, docked]: kResolutions
    int graphic[kGfxFrameskip + 1];  // anti-alias, sharpen, filter, anisotropy, LOD, fast checks, frameskip
};
constexpr GraphicPreset kPresets[] = {
    {T_PresetVeryLow, {2, 3}, {0, 1, 0, 0, 4, 1, 1}},  // 854x480 / 960x540 (frameskip auto: "always" halved what was
                                                       // shown while the game thread, not rendering, was slow - run 15)
    {T_PresetLow, {3, 4}, {0, 1, 0, 0, 3, 1, 1}},      // 960x540 / 1280x720
    {T_PresetMedium, {4, 5}, {0, 0, 0, 0, 0, 1, 1}},   // 1280x720 / 1600x900
    {T_PresetHigh, {4, 6}, {1, 0, 0, 2, 0, 0, 1}},     // FXAA, 4x anisotropy
    {T_PresetUltra, {6, 6}, {1, 1, 0, 4, 1, 0, 0}},    // 1920x1080 handheld too (SSAA), 16x, no frameskip
};
constexpr int kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

// ---------- the settings, kept in port_settings.ini

struct Settings {
    int fps = 1;                 // 0 off, 1 the renderer's counter, 2 the statistics panel
    int resolution[2] = {0, 0};  // [handheld, docked]: kResolutions
    int saveSlot = 0;            // 0..2
    int autoProfile = 1;         // a 30 s profile and a GX trace, once, when a battle is first drawn
    int language = kLangEnglish;  // the menu's (LANGUAGE tab)
    int gameVersion = 0;          // last chosen in the start menu: 0 original, 1 Indonesia
    int graphic[kGraphicCount];  // kGraphicChoices: the value chosen for each
    int bind[kTargetCount];
    Settings() {
        for (int i = 0; i < kGraphicCount; ++i) {
            graphic[i] = kGraphicChoices[i].defaultValue;
        }
        for (int t = 0; t < kTargetCount; ++t) {
            bind[t] = kTargets[t].source;
        }
    }
};

// read on the render thread without the game thread's lock
std::atomic<int> g_fpsMode{1};
std::atomic<int> g_resolution[2] = {{0}, {0}};
std::atomic<uint64_t> g_profileUntil{0};  // ms: the profile runs until then
std::atomic<bool> g_autoProfile{true};
// (the defaults, as kGraphicChoices has them, until the settings are read)
std::atomic<int> g_graphic[kGraphicCount] = {{0}, {0}, {0}, {0}, {0}, {0}, {1}, {1}, {0}, {1}, {1}, {0}, {0}, {0}, {0}, {0}, {1}, {0}};
std::atomic<bool> g_traceRequested{false};  // a GX trace of the next frame
std::atomic<uint64_t> g_controllersAt{0};  // ms: the controller screen from then on (0: not asked)
std::atomic<uint64_t> g_shotAt{0};          // ms: a screenshot of the first frame after it (0: none)

// (The CPU and GPU clock options were taken out in build 40: a clock manager
// - sys-clk, Horizon OC - sets its own targets back within seconds of anything
// set behind its back, runs 27 and 30, and asking its IPC service from here
// hung the boot, builds 34-36. The game leaves the clocks alone; set them in
// the manager's own profile.)

constexpr const char* kSettingsPath = WIINX_GAME_PATH("port_settings.ini");

std::string trim(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

int graphic_by_key(const std::string& key) {
    for (int g = 0; g < kGraphicCount; ++g) {
        if (key == kGraphicChoices[g].key) {
            return g;
        }
    }
    return -1;
}

int source_by_key(const std::string& key) {
    for (int s = 0; s < kSourceCount; ++s) {
        if (key == kSources[s].key) {
            return s;
        }
    }
    return -1;
}

void load_settings(Settings& settings) {
    FILE* file = std::fopen(kSettingsPath, "r");
    if (!file) {
        log_line("no %s: defaults", kSettingsPath);
        return;
    }
    char line[160];
    while (std::fgets(line, sizeof(line), file)) {
        const std::string text = trim(line);
        if (text.empty() || text[0] == '#') {
            continue;
        }
        const size_t equals = text.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string key = trim(text.substr(0, equals)), value = trim(text.substr(equals + 1));
        const int number = std::atoi(value.c_str());
        if (key == "fps") {
            settings.fps = std::clamp(number, 0, 2);
        } else if (key == "resolution_handheld") {
            settings.resolution[0] = std::clamp(number, 0, kResolutionCount - 1);
        } else if (key == "resolution_docked") {
            settings.resolution[1] = std::clamp(number, 0, kResolutionCount - 1);
        } else if (key == "save_slot") {
            settings.saveSlot = std::clamp(number, 0, 2);
        } else if (key == "language") {
            for (int l = 0; l < kLanguageCount; ++l) {
                if (value == kLanguageKeys[l]) {
                    settings.language = l;
                }
            }
        } else if (key == "game_version") {
            settings.gameVersion = number == 1 ? 1 : 0;
        } else if (key == "auto_profile") {
            settings.autoProfile = number ? 1 : 0;
        } else if (const int g = graphic_by_key(key); g >= 0) {
            settings.graphic[g] = std::clamp(number, 0, kGraphicChoices[g].count - 1);
        } else if (key.rfind("bind_", 0) == 0) {
            for (int t = 0; t < kTargetCount; ++t) {
                if (key.compare(5, std::string::npos, kTargets[t].key) == 0) {
                    const int source = source_by_key(value);
                    if (source >= 0) {
                        settings.bind[t] = source;
                    }
                }
            }
        }
    }
    std::fclose(file);
    log_line("settings read: fps %d, resolution %d/%d, graphics %d %d %d %d %d %d, frameskip %d", settings.fps,
             settings.resolution[0], settings.resolution[1], settings.graphic[kGfxAntiAlias],
             settings.graphic[kGfxSharpen], settings.graphic[kGfxTexFilter], settings.graphic[kGfxAniso],
             settings.graphic[kGfxTexLod], settings.graphic[kGfxFastTextures], settings.graphic[kGfxFrameskip]);
}

bool save_settings(const Settings& settings) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(kSettingsPath).parent_path(), ec);
    FILE* file = std::fopen(kSettingsPath, "w");
    if (!file) {
        log_line("cannot write %s", kSettingsPath);
        return false;
    }
    std::fprintf(file,
                 "# Pengaturan menu basara2-nx (tahan Minus + Plus di dalam game).\n"
                 "# Hapus file ini untuk kembali ke pengaturan bawaan.\n"
                 "# fps: 0 mati, 1 angka FPS, 2 statistik lengkap\n"
                 "fps = %d\n"
                 "# resolusi render: 0 auto (ukuran layar), 1 640x480, 2 854x480, 3 960x540,\n"
                 "# 4 1280x720, 5 1600x900, 6 1920x1080\n"
                 "resolution_handheld = %d\n"
                 "resolution_docked = %d\n"
                 "save_slot = %d\n"
                 "# 1: profiler 30 detik + trace grafis sekali saat pertarungan pertama\n"
                 "auto_profile = %d\n"
                 "# bahasa menu: en, id, ja, ru\n"
                 "language = %s\n"
                 "# grafis (tab GRAPHIC): anti_alias 0 mati 1 FXAA; sharpen 0-2; texture_filter\n"
                 "# 0 bawaan 1 bilinear 2 nearest; anisotropy 0 mati 1 2x 2 4x 3 8x 4 16x;\n"
                 "# texture_lod 0 normal 1 tajam 2 sangat tajam 3 halus 4 sangat halus;\n"
                 "# fast_textures 0 akurat 1 cepat; frameskip 0 mati 1 auto; frame_pacing 0 wii 1 cepat\n",
                 settings.fps, settings.resolution[0], settings.resolution[1], settings.saveSlot,
                 settings.autoProfile, kLanguageKeys[std::clamp(settings.language, 0, kLanguageCount - 1)]);
    std::fprintf(file, "game_version = %d\n", settings.gameVersion);
    for (int g = 0; g < kGraphicCount; ++g) {
        std::fprintf(file, "%s = %d\n", kGraphicChoices[g].key, settings.graphic[g]);
    }
    std::fprintf(file, "# tombol Classic Controller <- tombol Switch\n");
    for (int t = 0; t < kTargetCount; ++t) {
        std::fprintf(file, "bind_%s = %s\n", kTargets[t].key, kSources[settings.bind[t]].key);
    }
    const bool ok = std::fflush(file) == 0;
    std::fclose(file);
    return ok;
}

// ---------- save data backup

// (the game's id spelled out, "RBSJ": CurrentTitleIdLo reads it from the disc
// header in memory, not there yet in the start menu - it answered the runtime's
// fallback, another game's folder)
constexpr uint32_t kSaveTitleLo = 0x5242534Au;

std::filesystem::path save_data_dir() {
    char hi[16], lo[16];
    std::snprintf(hi, sizeof(hi), "%08x", static_cast<unsigned>(CurrentTitleIdHi()));
    std::snprintf(lo, sizeof(lo), "%08x", static_cast<unsigned>(kSaveTitleLo));
    return GetNandBasePath() / "title" / hi / lo / "data";
}

std::filesystem::path slot_dir(int slot) {
    return std::filesystem::path(WIINX_GAME_PATH("save_backup")) / ("slot" + std::to_string(slot + 1));
}

std::filesystem::path slot_info_path(int slot) {
    return std::filesystem::path(WIINX_GAME_PATH("save_backup")) / ("slot" + std::to_string(slot + 1) + ".txt");
}

std::string clock_text() {
    u64 now = 0;
    TimeCalendarTime calendar{};
    TimeCalendarAdditionalInfo info{};
    if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &now)) ||
        R_FAILED(timeToCalendarTimeWithMyRule(now, &calendar, &info))) {
        return T(T_UnknownTime);
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%04u-%02u-%02u %02u:%02u", calendar.year, calendar.month, calendar.day,
                  calendar.hour, calendar.minute);
    return text;
}

// Every file under `from` copied to `to`, which is emptied first. Only ever
// called with the two folders built above: the NAND's save folder and a slot.
bool copy_file_bytes(const std::filesystem::path& from, const std::filesystem::path& to) {
    FILE* in = std::fopen(from.c_str(), "rb");
    if (!in) {
        return false;
    }
    FILE* out = std::fopen(to.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return false;
    }
    std::vector<char> block(64 * 1024);
    bool ok = true;
    size_t got = 0;
    while (ok && (got = std::fread(block.data(), 1, block.size(), in)) != 0) {
        ok = std::fwrite(block.data(), 1, got, out) == got;
    }
    ok = ok && !std::ferror(in);
    std::fclose(in);
    return std::fclose(out) == 0 && ok;
}

bool copy_tree(const std::filesystem::path& from, const std::filesystem::path& to, int* files, std::string* error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    *files = 0;
    const std::string target = to.generic_string();
    if (target.find("/save_backup/") == std::string::npos && target.find("/data") == std::string::npos) {
        *error = T(T_ErrUnknownTarget);
        return false;
    }
    fs::remove_all(to, ec);
    fs::create_directories(to, ec);
    if (ec) {
        *error = T(T_ErrNoFolder);
        return false;
    }
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path relative = it->path().lexically_relative(from);
        if (it->is_directory(ec)) {
            fs::create_directories(to / relative, ec);
        } else if (it->is_regular_file(ec)) {
            // (by hand: fs::copy_file fails on the Switch's SD - every backup did,
            // testing run 35)
            if (!copy_file_bytes(it->path(), to / relative)) {
                *error = Ts(T_ErrCopy, relative.generic_string().c_str());
                return false;
            }
            ++*files;
        }
    }
    if (ec) {
        *error = T(T_ErrRead);
        return false;
    }
    return true;
}

// ---------- the menu, owned by the game thread

enum ItemId : int {
    kPreset,
    kFps,
    kSaveSlot,
    kBackup,
    kRestore,
    kScreenshot,
    kProfile,
    kAutoProfile,
    kGxTrace,
    kMemDump,
    kExit,
    kResHandheld,
    kResDocked,
    kModeNow,
    kEfbNow,
    kResetBinds,
    kLanguageItem,
    kSetupControllers,
    kGraphic0 = 50,  // + kGraphicChoices index
    kBind0 = 100,    // + target
};

enum Tab : int { kTabGame, kTabGraphic, kTabController, kTabLanguage, kTabCount };
constexpr TextId kTabNames[kTabCount] = {T_TabGame, T_TabGraphic, T_TabController, T_TabLanguage};

constexpr int kMaxRows = 32;  // (the GRAPHIC tab had 19 rows with Glow and Fog: 20 overflowed, build 50)
constexpr int kRowText = 128;  // (UTF-8: a Japanese character is three bytes)
constexpr int kLineText = 192;

struct Row {
    char label[kRowText];
    char value[kRowText];
    bool selectable;
};

// What the render thread draws: published by the game thread at each change.
struct View {
    bool open = false;
    int tab = 0;
    int selected = 0;
    int rowCount = 0;
    Row rows[kMaxRows];
    char description[2][kLineText];
    char status[kLineText];
    uint32_t statusColor = 0;
};

constexpr uint32_t rgb(uint32_t r, uint32_t g, uint32_t b) { return 0xFF000000u | b << 16 | g << 8 | r; }
constexpr uint32_t kWhite = rgb(236, 236, 236);
constexpr uint32_t kDim = rgb(150, 152, 164);
constexpr uint32_t kGold = rgb(214, 170, 64);
constexpr uint32_t kGood = rgb(120, 220, 120);
constexpr uint32_t kWarn = rgb(255, 205, 80);
constexpr uint32_t kBad = rgb(244, 110, 110);

std::mutex g_viewLock;
View g_view;  // (g_viewLock)
std::atomic<uint32_t> g_viewVersion{1};

// Stats: written by the renderer's hooks (render thread), drawn there too.
struct Stats {
    uint32_t fps = 0, slowestUs = 0, gameIdlePct = 0;
    uint32_t gameFps = 0;  // the game's own frames a second (drawn or skipped)
    uint32_t renderPct = 0, waitUsPerFrame = 0, drawsPerFrame = 0;
    uint32_t efbWidth = 0, efbHeight = 0;
    uint32_t gpuWaitUsPerFrame = 0, screenWaitUsPerFrame = 0;
    uint32_t skipped = 0;  // frames left undrawn, a second's worth
};
std::mutex g_statsLock;
Stats g_stats;  // (g_statsLock)
std::atomic<uint32_t> g_statsVersion{1};

struct Repeat {  // a held direction: once, then again and again after a pause
    uint64_t since = 0, next = 0;
    bool fire(bool down, uint64_t now) {
        if (!down) {
            since = 0;
            return false;
        }
        if (since == 0) {
            since = now;
            next = now + 380;
            return true;
        }
        if (now >= next) {
            next = now + 85;
            return true;
        }
        return false;
    }
};

struct Menu {
    bool started = false;
    Settings settings;
    bool dirty = false;
    bool open = false;
    bool waitRelease = false;  // closed, but the buttons not let go yet
    bool comboHeld = false;
    uint64_t held = 0;
    bool boot = false;  // the start menu, before the game
    int tab = kTabGame;
    int selected = 0;
    int capture = -1;  // the target waiting for a button, or -1
    uint64_t captureUntil = 0;
    int confirm = -1;  // the item waiting for a second A, or -1
    uint64_t confirmUntil = 0;
    Repeat up, down, left, right;
    std::string status;
    uint32_t statusColor = kDim;
    std::string slotInfo[3];
    uint64_t lastSecond = 0;
} g;

void set_status(const std::string& text, uint32_t color) {
    g.status = text;
    g.statusColor = color;
}

void read_slot_infos() {
    for (int slot = 0; slot < 3; ++slot) {
        g.slotInfo[slot] = T(T_SlotEmpty);
        if (FILE* file = std::fopen(slot_info_path(slot).c_str(), "r")) {
            char line[80] = {};
            if (std::fgets(line, sizeof(line), file)) {
                g.slotInfo[slot] = trim(line);
            }
            std::fclose(file);
        }
    }
}

// the preset the settings are, or -1 (Custom)
int preset_of(const Settings& s) {
    for (int p = 0; p < kPresetCount; ++p) {
        bool same = s.resolution[0] == kPresets[p].resolution[0] && s.resolution[1] == kPresets[p].resolution[1];
        for (int gi = 0; gi <= kGfxFrameskip && same; ++gi) {
            same = s.graphic[gi] == kPresets[p].graphic[gi];
        }
        if (same) {
            return p;
        }
    }
    return -1;
}

void apply_preset(Settings& s, int p) {
    const GraphicPreset& preset = kPresets[p];
    for (int mode = 0; mode < 2; ++mode) {
        s.resolution[mode] = preset.resolution[mode];
        g_resolution[mode].store(s.resolution[mode], std::memory_order_relaxed);
    }
    for (int gi = 0; gi <= kGfxFrameskip; ++gi) {
        s.graphic[gi] = preset.graphic[gi];
        g_graphic[gi].store(s.graphic[gi], std::memory_order_relaxed);
    }
}

bool boot_menu_open();

int items_of(int tab, int* out) {
    int count = 0;
    switch (tab) {
    case kTabGame:
        for (int id : {kFps, kScreenshot, kSaveSlot, kBackup, kRestore, kProfile, kAutoProfile, kGxTrace, kMemDump, kExit}) {
            out[count++] = id;
        }
        break;
    case kTabGraphic:
        out[count++] = kPreset;
        out[count++] = kResHandheld;
        out[count++] = kResDocked;
        for (int g = 0; g < kGraphicCount; ++g) {
            if (!kGraphicChoices[g].controller && (!kGraphicChoices[g].startOnly || boot_menu_open())) {
                out[count++] = kGraphic0 + g;
            }
        }
        out[count++] = kModeNow;
        out[count++] = kEfbNow;
        break;
    case kTabLanguage:
        out[count++] = kLanguageItem;
        break;
    default:
        for (int t = 0; t < kTargetCount; ++t) {
            out[count++] = kBind0 + t;
        }
        out[count++] = kResetBinds;
        out[count++] = kSetupControllers;
        for (int g = 0; g < kGraphicCount; ++g) {
            if (kGraphicChoices[g].controller) {
                out[count++] = kGraphic0 + g;
            }
        }
        break;
    }
    return count;
}

bool boot_menu_open() { return g.boot; }

bool selectable(int id) { return id != kModeNow && id != kEfbNow; }

bool docked_now() { return appletGetOperationMode() == AppletOperationMode_Console; }

void describe(int id, char* label, char* value, char (*description)[kLineText]) {
    const Settings& s = g.settings;
    const int slot = s.saveSlot + 1;
    description[0][0] = description[1][0] = '\0';
    value[0] = '\0';
    const auto both = [&](TextId first, TextId second) {
        std::snprintf(description[0], kLineText, "%s", T(first));
        std::snprintf(description[1], kLineText, "%s", T(second));
    };
    const auto text = [&](char* out, TextId what) { std::snprintf(out, kRowText, "%s", T(what)); };
    if (id >= kBind0) {
        const int t = id - kBind0;
        std::snprintf(label, kRowText, "%s", target_name(t));
        if (g.capture == t) {
            const uint64_t now = now_ms();
            Tf(value, kRowText, T_PressButtonCountdown,
               static_cast<int>((g.captureUntil > now ? g.captureUntil - now : 0) / 1000 + 1));
        } else {
            int uses = 0;
            for (int other = 0; other < kTargetCount; ++other) {
                uses += s.bind[other] == s.bind[t] && s.bind[t] != kSourceNone;
            }
            std::snprintf(value, kRowText, "%s%s", source_name(s.bind[t]), uses > 1 ? T(T_Duplicate) : "");
        }
        both(T_BindDesc0, T_BindDesc1);
        return;
    }
    if (id >= kGraphic0 && id < kGraphic0 + kGraphicCount) {
        const GraphicChoice& choice = kGraphicChoices[id - kGraphic0];
        text(label, choice.label);
        std::snprintf(value, kRowText, "%s", choice_value(choice, s.graphic[id - kGraphic0]));
        both(choice.description[0], choice.description[1]);
        return;
    }
    switch (id) {
    case kFps:
        text(label, T_FpsLabel);
        text(value, kFpsModes[std::clamp(s.fps, 0, 2)]);
        both(T_FpsDesc0, T_FpsDesc1);
        break;
    case kSaveSlot:
        text(label, T_SlotLabel);
        std::snprintf(value, kRowText, "< %d >", slot);
        Tf(description[0], kLineText, T_SlotInfo, slot, g.slotInfo[s.saveSlot].c_str());
        std::snprintf(description[1], kLineText, "%s", T(T_SlotHelp));
        break;
    case kBackup:
        Tf(label, kRowText, T_BackupLabel, slot);
        std::snprintf(value, kRowText, "A");
        both(T_BackupDesc0, T_BackupDesc1);
        break;
    case kRestore:
        Tf(label, kRowText, T_RestoreLabel, slot);
        std::snprintf(value, kRowText, "%s", g.confirm == kRestore ? T(T_AgainYes) : "A");
        both(T_RestoreDesc0, T_RestoreDesc1);
        break;
    case kScreenshot:
        text(label, T_ShotLabel);
        std::snprintf(value, kRowText, "A");
        both(T_ShotDesc0, T_ShotDesc1);
        break;
    case kAutoProfile:
        text(label, T_AutoProfileLabel);
        text(value, s.autoProfile ? T_On : T_Off);
        both(T_AutoProfileDesc0, T_AutoProfileDesc1);
        break;
    case kGxTrace:
        text(label, T_TraceLabel);
        std::snprintf(value, kRowText, "A");
        both(T_TraceDesc0, T_TraceDesc1);
        break;
    case kMemDump:
        text(label, T_DumpLabel);
        std::snprintf(value, kRowText, "A");
        both(T_DumpDesc0, T_DumpDesc1);
        break;
    case kProfile: {
        text(label, T_ProfileLabel);
        const uint64_t until = g_profileUntil.load(std::memory_order_relaxed), now = now_ms();
        if (until > now) {
            Tf(value, kRowText, T_ProfileRunning, static_cast<int>((until - now) / 1000 + 1));
        } else if (until != 0) {
            text(value, T_ProfileDone);
        } else {
            std::snprintf(value, kRowText, "A");
        }
        both(T_ProfileDesc0, T_ProfileDesc1);
        break;
    }
    case kExit:
        text(label, T_ExitLabel);
        std::snprintf(value, kRowText, "%s", g.confirm == kExit ? T(T_AgainYes) : "A");
        both(T_ExitDesc0, T_ExitDesc1);
        break;
    case kResHandheld:
    case kResDocked: {
        const int mode = id == kResDocked ? 1 : 0;
        text(label, mode ? T_ResDocked : T_ResHandheld);
        const Resolution& r = kResolutions[s.resolution[mode]];
        if (r.width == 0) {
            Tf(value, kRowText, T_ResAuto, mode ? "1920x1080" : "1280x720");
        } else {
            std::snprintf(value, kRowText, "%s", r.name);
        }
        if (mode) {
            both(T_ResDockedDesc0, T_ResDockedDesc1);
        } else {
            both(T_ResHandheldDesc0, T_ResHandheldDesc1);
        }
        break;
    }
    case kModeNow:
        text(label, T_ModeNow);
        text(value, docked_now() ? T_ModeDocked : T_ModeHandheld);
        break;
    case kEfbNow: {
        text(label, T_EfbNow);
        std::lock_guard<std::mutex> lock(g_statsLock);
        if (g_stats.efbWidth) {
            std::snprintf(value, kRowText, "%ux%u", g_stats.efbWidth, g_stats.efbHeight);
        } else {
            std::snprintf(value, kRowText, "-");
        }
        break;
    }
    case kResetBinds:
        text(label, T_ResetBinds);
        std::snprintf(value, kRowText, "A");
        std::snprintf(description[0], kLineText, "%s", T(T_ResetBindsDesc));
        break;
    case kPreset: {
        text(label, T_Preset);
        const int p = preset_of(s);
        std::snprintf(value, kRowText, "< %s >", T(p >= 0 ? kPresets[p].name : T_PresetCustom));
        both(T_PresetDesc0, T_PresetDesc1);
        break;
    }
    case kSetupControllers:
        text(label, T_SetupControllers);
        std::snprintf(value, kRowText, "A");
        both(T_SetupControllersDesc0, T_SetupControllersDesc1);
        break;
    case kLanguageItem:
        text(label, T_LanguageLabel);
        std::snprintf(value, kRowText, "< %s >", kLanguageNames[std::clamp(s.language, 0, kLanguageCount - 1)]);
        both(T_LanguageDesc0, T_LanguageDesc1);
        break;
    default:
        break;
    }
}

void publish() {
    View view;
    view.open = g.open;
    view.tab = g.tab;
    int ids[kMaxRows];
    view.rowCount = items_of(g.tab, ids);
    view.selected = std::clamp(g.selected, 0, view.rowCount - 1);
    char description[2][kLineText] = {};
    for (int i = 0; i < view.rowCount; ++i) {
        char scratch[2][kLineText];
        describe(ids[i], view.rows[i].label, view.rows[i].value, i == view.selected ? description : scratch);
        view.rows[i].selectable = selectable(ids[i]);
    }
    std::memcpy(view.description, description, sizeof(description));
    std::snprintf(view.status, sizeof(view.status), "%s", g.status.c_str());
    view.statusColor = g.statusColor;
    {
        std::lock_guard<std::mutex> lock(g_viewLock);
        g_view = view;
    }
    g_viewVersion.fetch_add(1, std::memory_order_release);
}

void move_selection(int delta) {
    int ids[kMaxRows];
    const int count = items_of(g.tab, ids);
    for (int step = 0; step < count; ++step) {
        g.selected = (g.selected + delta + count) % count;
        if (selectable(ids[g.selected])) {
            break;
        }
    }
    g.confirm = -1;
}

int current_item() {
    int ids[kMaxRows];
    const int count = items_of(g.tab, ids);
    return ids[std::clamp(g.selected, 0, count - 1)];
}

void assign(int target, int source, bool swap) {
    Settings& s = g.settings;
    const int previous = s.bind[target];
    if (swap && source != kSourceNone) {
        for (int other = 0; other < kTargetCount; ++other) {
            if (other != target && s.bind[other] == source) {
                s.bind[other] = previous;
            }
        }
    }
    s.bind[target] = source;
    g.dirty = true;
}

void change(int delta) {
    Settings& s = g.settings;
    const int id = current_item();
    g.confirm = -1;
    if (id >= kBind0) {
        const int t = id - kBind0;
        assign(t, (s.bind[t] + delta + kSourceCount) % kSourceCount, /*swap=*/false);
        return;
    }
    if (id >= kGraphic0 && id < kGraphic0 + kGraphicCount) {
        const int gi = id - kGraphic0;
        const int count = kGraphicChoices[gi].count;
        s.graphic[gi] = (s.graphic[gi] + delta + count) % count;
        g_graphic[gi].store(s.graphic[gi], std::memory_order_relaxed);
        g.dirty = true;
        return;
    }
    switch (id) {
    case kFps:
        s.fps = (s.fps + delta + 3) % 3;
        g_fpsMode.store(s.fps, std::memory_order_relaxed);
        g.dirty = true;
        break;
    case kSaveSlot:
        s.saveSlot = (s.saveSlot + delta + 3) % 3;
        g.dirty = true;
        break;
    case kAutoProfile:
        s.autoProfile = !s.autoProfile;
        g_autoProfile.store(s.autoProfile != 0, std::memory_order_relaxed);
        g.dirty = true;
        break;
    case kResHandheld:
    case kResDocked: {
        const int mode = id == kResDocked ? 1 : 0;
        s.resolution[mode] = (s.resolution[mode] + delta + kResolutionCount) % kResolutionCount;
        g_resolution[mode].store(s.resolution[mode], std::memory_order_relaxed);
        g.dirty = true;
        break;
    }
    case kPreset: {
        // (from Custom: Medium going right, Low going left)
        const int p = preset_of(s);
        const int next = p >= 0 ? (p + delta + kPresetCount) % kPresetCount : delta > 0 ? 2 : 1;
        apply_preset(s, next);
        g.dirty = true;
        break;
    }
    case kLanguageItem:
        s.language = (s.language + delta + kLanguageCount) % kLanguageCount;
        g_language.store(s.language, std::memory_order_relaxed);
        g.dirty = true;
        // (what was written in the language before: again in the new one)
        read_slot_infos();
        set_status("", kDim);
        g_statsVersion.fetch_add(1, std::memory_order_release);
        break;
    default:
        break;
    }
}

void do_backup() {
    const int slot = g.settings.saveSlot;
    std::error_code ec;
    const std::filesystem::path from = save_data_dir();
    if (!std::filesystem::exists(from, ec) || std::filesystem::is_empty(from, ec)) {
        set_status(T(T_NoSaveYet), kWarn);
        return;
    }
    int files = 0;
    std::string error;
    if (!copy_tree(from, slot_dir(slot), &files, &error)) {
        set_status(Ts(T_BackupFailed, error.c_str()), kBad);
        log_line("backup to slot %d failed: %s", slot + 1, error.c_str());
        return;
    }
    const std::string info = Ts(T_SlotFiles, clock_text().c_str(), files);
    if (FILE* file = std::fopen(slot_info_path(slot).c_str(), "w")) {
        std::fprintf(file, "%s\n", info.c_str());
        std::fclose(file);
    }
    g.slotInfo[slot] = info;
    set_status(Ts(T_BackupDone, files, slot + 1), kGood);
    log_line("backup: %d files from %s to slot %d", files, from.c_str(), slot + 1);
}

void do_restore() {
    const int slot = g.settings.saveSlot;
    std::error_code ec;
    std::filesystem::path from = slot_dir(slot);
    // (files from Dolphin may be copied in as they are, or as its data folder)
    if (std::filesystem::is_directory(from / "data", ec)) {
        from /= "data";
    }
    if (!std::filesystem::exists(from, ec) || std::filesystem::is_empty(from, ec)) {
        set_status(Ts(T_SlotIsEmpty, slot + 1), kWarn);
        return;
    }
    int files = 0;
    std::string error;
    // (the save replaced is kept in save_backup/before_restore)
    const std::filesystem::path save = save_data_dir();
    if (std::filesystem::exists(save, ec) && !std::filesystem::is_empty(save, ec) &&
        !copy_tree(save, std::filesystem::path(WIINX_GAME_PATH("save_backup")) / "before_restore", &files, &error)) {
        set_status(Ts(T_BackupFailed, error.c_str()), kBad);
        log_line("restore: the save could not be kept aside: %s", error.c_str());
        return;
    }
    if (!copy_tree(from, save, &files, &error)) {
        set_status(Ts(T_RestoreFailed, error.c_str()), kBad);
        log_line("restore from slot %d failed: %s", slot + 1, error.c_str());
        return;
    }
    set_status(Ts(T_Restored, files), kGood);
    log_line("restore: %d files from slot %d", files, slot + 1);
}

void close_menu() {
    g.open = false;
    g.waitRelease = true;
    g.capture = -1;
    g.confirm = -1;
    if (g.dirty) {
        g.dirty = !save_settings(g.settings);
    }
    publish();
    log_line("closed");
}

void open_menu() {
    g.open = true;
    g.capture = -1;
    g.confirm = -1;
    for (int slot = 0; slot < 3; ++slot) {
        std::error_code ec;  // (there to copy a save from outside into)
        std::filesystem::create_directories(slot_dir(slot), ec);
    }
    read_slot_infos();
    set_status("", kDim);
    publish();
    log_line("opened");
}

void activate(uint64_t now) {
    const int id = current_item();
    if (id >= kGraphic0 && id < kGraphic0 + kGraphicCount) {
        change(+1);
        return;
    }
    if (id >= kBind0) {
        g.capture = id - kBind0;
        g.captureUntil = now + 5000;
        set_status(Ts(T_PressButtonFor, target_name(g.capture)), kWarn);
        return;
    }
    const bool confirmed = g.confirm == id && now < g.confirmUntil;
    switch (id) {
    case kPreset:
    case kFps:
    case kSaveSlot:
    case kAutoProfile:
    case kLanguageItem:
    case kResHandheld:
    case kResDocked:
        change(+1);
        break;
    case kSetupControllers:
        // (after the menu has closed and A is let go: the system's screen
        // takes the buttons itself)
        close_menu();
        g_controllersAt.store(now + 600, std::memory_order_relaxed);
        log_line("controller screen asked for in the menu");
        break;
    case kScreenshot:
        // (after the menu has left the screen: the shot is the game's frame
        // anyway, but the button press should not land in the game either)
        close_menu();
        g_shotAt.store(now + 600, std::memory_order_relaxed);
        log_line("screenshot asked for in the menu");
        break;
    case kGxTrace:
        g_traceRequested.store(true, std::memory_order_relaxed);
        set_status(T(T_TraceQueued), kGood);
        log_line("GX trace asked for in the menu");
        break;
    case kMemDump: {
        // (up to three a run: 150 MB each, the same few files overwritten otherwise)
        static int dumps = 0;
        if (dumps >= 3) {
            break;
        }
        ++dumps;
        if (WiinxWriteMemoryDump && WiinxWriteMemoryDump(static_cast<unsigned>(dumps))) {
            set_status(Ts(T_DumpDone, dumps), kGood);
            log_line("memory dump %d written", dumps);
        } else {
            set_status("dump failed", kBad);
        }
        break;
    }
    case kBackup:
        do_backup();
        break;
    case kRestore:
        if (!confirmed) {
            g.confirm = id;
            g.confirmUntil = now + 4000;
            set_status(T(T_ConfirmRestore), kWarn);
        } else {
            g.confirm = -1;
            do_restore();
        }
        break;
    case kProfile:
        g_profileUntil.store(now + 30000, std::memory_order_relaxed);
        set_status(T(T_ProfilerStarted), kGood);
        log_line("profiler started for 30 s (logs/pcsamples.bin)");
        break;
    case kExit:
        if (!confirmed) {
            g.confirm = id;
            g.confirmUntil = now + 4000;
            set_status(T(T_ConfirmExit), kWarn);
        } else {
            if (g.dirty) {
                save_settings(g.settings);
            }
            log_line("exit chosen in the menu");
            RuntimeLeave(false);
        }
        break;
    case kResetBinds:
        for (int t = 0; t < kTargetCount; ++t) {
            g.settings.bind[t] = kTargets[t].source;
        }
        g.dirty = true;
        set_status(T(T_BindsReset), kGood);
        break;
    default:
        break;
    }
}

void handle(uint64_t pressed, uint64_t held, uint64_t now) {
    bool changed = false;
    if (g.capture >= 0) {
        for (int s = 0; s < kSourceNone; ++s) {
            if (pressed & kSources[s].bit) {
                assign(g.capture, s, /*swap=*/true);
                set_status(Ts(T_BoundTo, target_name(g.capture), source_name(s)), kGood);
                g.capture = -1;
                publish();
                return;
            }
        }
        if (now >= g.captureUntil) {
            g.capture = -1;
            set_status(T(T_Cancelled), kDim);
            publish();
        }
        return;
    }
    if (pressed & (HidNpadButton_L | HidNpadButton_ZL)) {
        g.tab = (g.tab + kTabCount - 1) % kTabCount;
        g.selected = 0;
        g.confirm = -1;
        set_status("", kDim);
        changed = true;
    } else if (pressed & (HidNpadButton_R | HidNpadButton_ZR)) {
        g.tab = (g.tab + 1) % kTabCount;
        g.selected = 0;
        g.confirm = -1;
        set_status("", kDim);
        changed = true;
    }
    if (g.up.fire(held & HidNpadButton_AnyUp, now)) {
        move_selection(-1);
        changed = true;
    }
    if (g.down.fire(held & HidNpadButton_AnyDown, now)) {
        move_selection(+1);
        changed = true;
    }
    if (g.left.fire(held & HidNpadButton_AnyLeft, now)) {
        change(-1);
        changed = true;
    }
    if (g.right.fire(held & HidNpadButton_AnyRight, now)) {
        change(+1);
        changed = true;
    }
    if (pressed & HidNpadButton_A) {
        activate(now);
        changed = true;
    }
    if (pressed & HidNpadButton_B) {
        if (g.confirm >= 0) {
            g.confirm = -1;
            set_status(T(T_Cancelled), kDim);
            changed = true;
        } else {
            close_menu();
            return;
        }
    }
    if (g.confirm >= 0 && now >= g.confirmUntil) {
        g.confirm = -1;
        set_status("", kDim);
        changed = true;
    }
    if (changed) {
        publish();
    }
}

Result g_shotPermissionRc = 0;  // (game thread) the capture permission's last answer

void start() {
    if (g.started) {
        return;
    }
    g.started = true;
    load_settings(g.settings);
    g_fpsMode.store(g.settings.fps, std::memory_order_relaxed);
    g_resolution[0].store(g.settings.resolution[0], std::memory_order_relaxed);
    g_resolution[1].store(g.settings.resolution[1], std::memory_order_relaxed);
    g_autoProfile.store(g.settings.autoProfile != 0, std::memory_order_relaxed);
    g_language.store(g.settings.language, std::memory_order_relaxed);
    for (int gi = 0; gi < kGraphicCount; ++gi) {
        g_graphic[gi].store(g.settings.graphic[gi], std::memory_order_relaxed);
    }
    // The Capture button: allowed for this title whatever the NRO's host
    // application says ("Unable to take a capture now" otherwise).
    const Result rc = appletSetScreenShotPermission(AppletScreenShotPermission_Enable);
    g_shotPermissionRc = rc;
    log_line("ready (Minus+Plus); screenshots allowed: rc 0x%X, applet type %d", static_cast<unsigned>(rc),
             static_cast<int>(appletGetAppletType()));
}

// While the system refuses it, the capture permission is asked again every
// five seconds: refused once at start (rc 0x3F680, testing run 10) after it
// had been granted (rc 0, run 9). Each change of answer goes to boot.log.
void retry_screenshot_permission(uint64_t now) {
    static uint64_t next = 0;
    if (R_SUCCEEDED(g_shotPermissionRc) || now < next) {
        return;
    }
    next = now + 5000;
    const Result rc = appletSetScreenShotPermission(AppletScreenShotPermission_Enable);
    if (rc != g_shotPermissionRc) {
        log_line("screenshots allowed again: rc 0x%X", static_cast<unsigned>(rc));
    }
    g_shotPermissionRc = rc;
}

// ---------- drawing, on the render thread
//
// Every picture is drawn at twice the size of the 8x8-cell layout it was
// first made for (kU), with the menu font (basara2_menu_font.inc, made by
// tools/make-menu-font.ps1 from basara2_menu_text.inc: Latin, Cyrillic and the
// Japanese the menu uses, anti-aliased). Without that file, libnx's console
// font draws what is ASCII, doubled, and "?" for the rest. The renderer then
// puts the pictures on the screen as they are handheld and at 150% docked.

constexpr int kU = 2;  // picture pixels per layout unit
constexpr uint32_t kMenuWidth = 480 * kU, kMenuHeight = 260 * kU;
constexpr uint32_t kStatsWidth = 240 * kU, kStatsHeight = 61 * kU;
uint32_t g_menuPixels[kMenuWidth * kMenuHeight];
uint32_t g_statsPixels[kStatsWidth * kStatsHeight];

struct MenuGlyph {
    uint32_t codepoint;
    uint32_t offset;  // into kMenuGlyphAlpha
    uint8_t width;    // its columns
    uint8_t advance;  // to the next glyph
};

#if __has_include("basara2_menu_font.inc")
#include "basara2_menu_font.inc"
constexpr bool kHaveMenuFont = true;
#else
constexpr int kMenuFontHeight = 16;
constexpr MenuGlyph kMenuGlyphs[] = {{0, 0, 0, 0}};
constexpr uint8_t kMenuGlyphAlpha[] = {0};
constexpr bool kHaveMenuFont = false;
#endif
constexpr int kMenuGlyphCount = sizeof(kMenuGlyphs) / sizeof(kMenuGlyphs[0]);

const MenuGlyph* glyph_of(uint32_t codepoint) {
    if (!kHaveMenuFont) {
        return nullptr;
    }
    int lo = 0, hi = kMenuGlyphCount - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        if (kMenuGlyphs[mid].codepoint == codepoint) {
            return &kMenuGlyphs[mid];
        }
        if (kMenuGlyphs[mid].codepoint < codepoint) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return nullptr;
}

// the next codepoint of UTF-8 text, and past it
uint32_t next_codepoint(const char*& s) {
    const auto byte = [&](int i) { return static_cast<uint8_t>(s[i]); };
    const uint8_t b0 = byte(0);
    if (b0 < 0x80) {
        ++s;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && (byte(1) & 0xC0) == 0x80) {
        const uint32_t c = (b0 & 0x1Fu) << 6 | (byte(1) & 0x3Fu);
        s += 2;
        return c;
    }
    if ((b0 & 0xF0) == 0xE0 && (byte(1) & 0xC0) == 0x80 && (byte(2) & 0xC0) == 0x80) {
        const uint32_t c = (b0 & 0x0Fu) << 12 | (byte(1) & 0x3Fu) << 6 | (byte(2) & 0x3Fu);
        s += 3;
        return c;
    }
    if ((b0 & 0xF8) == 0xF0 && (byte(1) & 0xC0) == 0x80 && (byte(2) & 0xC0) == 0x80 && (byte(3) & 0xC0) == 0x80) {
        const uint32_t c = (b0 & 0x07u) << 18 | (byte(1) & 0x3Fu) << 12 | (byte(2) & 0x3Fu) << 6 | (byte(3) & 0x3Fu);
        s += 4;
        return c;
    }
    ++s;  // (not UTF-8: one byte, shown as "?")
    return '?';
}

// how far a character moves the pen: the menu font's advance, or the console
// font's 8 cells, doubled
int advance_of(uint32_t codepoint) {
    if (const MenuGlyph* g = glyph_of(codepoint)) {
        return g->advance;
    }
    if (const MenuGlyph* q = glyph_of('?')) {
        return q->advance;
    }
    return 8 * kU;
}

int text_width(const char* s) {
    int width = 0;
    while (*s) {
        width += advance_of(next_codepoint(s));
    }
    return width;
}

uint32_t blend(uint32_t under, uint32_t over, uint32_t alpha) {
    const uint32_t keep = 255 - alpha;
    const uint32_t r = ((over & 0xFF) * alpha + (under & 0xFF) * keep) / 255;
    const uint32_t g = ((over >> 8 & 0xFF) * alpha + (under >> 8 & 0xFF) * keep) / 255;
    const uint32_t b = ((over >> 16 & 0xFF) * alpha + (under >> 16 & 0xFF) * keep) / 255;
    return 0xFF000000u | b << 16 | g << 8 | r;
}

struct Canvas {
    uint32_t* pixels;
    int width, height;

    void fill(int x, int y, int w, int h, uint32_t color) {
        const int x0 = std::max(x, 0), y0 = std::max(y, 0);
        const int x1 = std::min(x + w, width), y1 = std::min(y + h, height);
        for (int row = y0; row < y1; ++row) {
            std::fill(pixels + row * width + x0, pixels + row * width + std::max(x0, x1), color);
        }
    }
    void frame(int x, int y, int w, int h, uint32_t color, int thickness = kU) {
        fill(x, y, w, thickness, color);
        fill(x, y + h - thickness, w, thickness, color);
        fill(x, y, thickness, h, color);
        fill(x + w - thickness, y, thickness, h, color);
    }
    // one console-font cell (8x8 of libnx's 16x16 font), each pixel kU wide
    void console_glyph(int x, int y, uint32_t codepoint, uint32_t color) {
        const unsigned char* glyph = default_font_bin + (codepoint < 0x80 ? codepoint : '?') * 32;
        for (int gy = 0; gy < 8; ++gy) {
            const uint16_t bits = static_cast<uint16_t>(glyph[gy * 4] | glyph[gy * 4 + 1] << 8);
            for (int gx = 0; gx < 8; ++gx) {
                if (bits & (0x8000u >> (gx * 2))) {
                    fill(x + gx * kU, y + gy * kU, kU, kU, color);
                }
            }
        }
    }
    // UTF-8 text from (x, y), the top of its line
    void text(int x, int y, const char* s, uint32_t color) {
        while (*s) {
            const uint32_t codepoint = next_codepoint(s);
            const MenuGlyph* g = glyph_of(codepoint);
            if (!g && kHaveMenuFont) {
                g = glyph_of('?');
            }
            if (!g) {
                console_glyph(x, y, codepoint, color);
                x += 8 * kU;
                continue;
            }
            for (int gy = 0; gy < kMenuFontHeight; ++gy) {
                const int py = y + gy;
                if (py < 0 || py >= height) {
                    continue;
                }
                const uint8_t* row = kMenuGlyphAlpha + g->offset + gy * g->width;
                for (int gx = 0; gx < g->width; ++gx) {
                    const int px = x + gx;
                    if (row[gx] != 0 && px >= 0 && px < width) {
                        uint32_t& pixel = pixels[py * width + px];
                        pixel = blend(pixel, color, row[gx]);
                    }
                }
            }
            x += g->advance;
        }
    }
};

void draw_menu(const View& v) {
    Canvas c{g_menuPixels, static_cast<int>(kMenuWidth), static_cast<int>(kMenuHeight)};
    const int w = c.width;
    c.fill(0, 0, w, c.height, rgb(16, 19, 27));
    c.frame(0, 0, w, c.height, kGold);
    c.fill(kU, kU, w - 2 * kU, 17 * kU, rgb(122, 22, 24));
    c.text(8 * kU, 4 * kU, T(T_Title), kWhite);
    // the tabs, as wide as the menu allows
    const int tabWidth = (w - 16 * kU - (kTabCount - 1) * 4 * kU) / kTabCount;
    for (int t = 0; t < kTabCount; ++t) {
        const int x = 8 * kU + t * (tabWidth + 4 * kU);
        const bool active = v.tab == t;
        c.fill(x, 22 * kU, tabWidth, 15 * kU, active ? kGold : rgb(40, 44, 58));
        const char* name = T(kTabNames[t]);
        c.text(x + (tabWidth - text_width(name)) / 2, 22 * kU + (15 * kU - kMenuFontHeight) / 2, name,
               active ? rgb(20, 20, 24) : kDim);
    }
    // the rows: 15 shown, scrolled to keep the selected one in view
    constexpr int kShown = 15, kTop = 42 * kU, kStep = 11 * kU;
    const int first = std::clamp(v.selected - kShown + 1, 0, std::max(v.rowCount - kShown, 0));
    const int textDrop = (kStep - kMenuFontHeight) / 2;
    for (int i = first; i < v.rowCount && i < first + kShown; ++i) {
        const int y = kTop + (i - first) * kStep;
        const Row& row = v.rows[i];
        if (i == v.selected && row.selectable) {
            c.fill(4 * kU, y, w - 8 * kU, kStep, rgb(58, 70, 104));
        }
        c.text(12 * kU, y + textDrop, row.label, row.selectable ? kWhite : kDim);
        c.text(w - 12 * kU - text_width(row.value), y + textDrop, row.value, row.selectable ? kGold : kWhite);
    }
    if (first > 0) {
        c.text(w / 2 - 4 * kU, kTop - 9 * kU, "^", kDim);
    }
    if (first + kShown < v.rowCount) {
        c.text(w / 2 - 4 * kU, kTop + kShown * kStep - 2 * kU, "v", kDim);
    }
    c.fill(4 * kU, 211 * kU, w - 8 * kU, kU, rgb(70, 74, 90));
    c.text(8 * kU, 214 * kU, v.description[0], kDim);
    c.text(8 * kU, 224 * kU, v.description[1], kDim);
    c.text(8 * kU, 235 * kU, v.status, v.statusColor);
    c.fill(4 * kU, 247 * kU, w - 8 * kU, kU, rgb(70, 74, 90));
    const char* help = T(T_Help);
    c.text((w - text_width(help)) / 2, 249 * kU, help, kDim);
}

void draw_stats(const Stats& s) {
    Canvas c{g_statsPixels, static_cast<int>(kStatsWidth), static_cast<int>(kStatsHeight)};
    c.fill(0, 0, c.width, c.height, rgb(8, 9, 12));
    c.frame(0, 0, c.width, c.height, rgb(70, 74, 90), kU / 2);
    char line[160];
    const uint32_t fpsColor = s.fps >= 29 ? kGood : s.fps >= 20 ? kWarn : kBad;
    Tf(line, sizeof(line), T_StatFps, s.fps, s.gameFps, s.slowestUs / 1000, (s.slowestUs / 100) % 10);
    c.text(4 * kU, 2 * kU, line, fpsColor);
    Tf(line, sizeof(line), T_StatCpu, 100 - std::min<uint32_t>(s.gameIdlePct, 100), s.renderPct);
    c.text(4 * kU, 13 * kU, line, kWhite);
    if (s.skipped != 0) {
        Tf(line, sizeof(line), T_StatWaitSkip, s.waitUsPerFrame / 1000, (s.waitUsPerFrame / 100) % 10, s.skipped);
    } else {
        Tf(line, sizeof(line), T_StatWait, s.waitUsPerFrame / 1000, (s.waitUsPerFrame / 100) % 10);
    }
    c.text(4 * kU, 24 * kU, line, kWhite);
    Tf(line, sizeof(line), T_StatGpu, s.gpuWaitUsPerFrame / 1000, (s.gpuWaitUsPerFrame / 100) % 10,
       s.screenWaitUsPerFrame / 1000, (s.screenWaitUsPerFrame / 100) % 10);
    c.text(4 * kU, 35 * kU, line, kWhite);
    Tf(line, sizeof(line), T_StatRender, s.efbWidth, s.efbHeight, s.drawsPerFrame);
    c.text(4 * kU, 46 * kU, line, kDim);
}

// ---------- a short message at the bottom of the screen ("screenshot saved")

constexpr uint32_t kToastWidth = 400 * kU, kToastHeight = 14 * kU;
uint32_t g_toastPixels[kToastWidth * kToastHeight];
std::mutex g_toastLock;
std::string g_toast;     // (g_toastLock)
uint64_t g_toastUntil = 0;  // (g_toastLock) ms
std::atomic<uint32_t> g_toastVersion{1};

void show_toast(const std::string& text) {
    {
        std::lock_guard<std::mutex> lock(g_toastLock);
        g_toast = text;
        g_toastUntil = now_ms() + 3000;
    }
    g_toastVersion.fetch_add(1, std::memory_order_release);
}

void draw_toast(const std::string& text) {
    Canvas c{g_toastPixels, static_cast<int>(kToastWidth), static_cast<int>(kToastHeight)};
    c.fill(0, 0, c.width, c.height, rgb(8, 9, 12));
    c.frame(0, 0, c.width, c.height, kGold);
    c.text((c.width - text_width(text.c_str())) / 2, (c.height - kMenuFontHeight) / 2, text.c_str(), kWhite);
}

// ---------- the game's own screenshots: 24-bit BMP, which every PC opens

bool write_bmp(const char* path, const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride) {
    FILE* file = std::fopen(path, "wb");
    if (!file) {
        return false;
    }
    std::setvbuf(file, nullptr, _IOFBF, 256 * 1024);
    const uint32_t rowBytes = (width * 3 + 3) & ~3u;
    const uint32_t dataSize = rowBytes * height;
    uint8_t header[54] = {};
    const auto put32 = [&](int at, uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            header[at + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    };
    header[0] = 'B';
    header[1] = 'M';
    put32(2, 54 + dataSize);
    put32(10, 54);
    put32(14, 40);
    put32(18, width);
    put32(22, height);  // (positive: rows bottom-up)
    header[26] = 1;     // planes
    header[28] = 24;    // bits a pixel
    put32(34, dataSize);
    put32(38, 2835);  // 72 dpi
    put32(42, 2835);
    bool ok = std::fwrite(header, sizeof(header), 1, file) == 1;
    std::string row(rowBytes, '\0');
    for (uint32_t y = height; ok && y-- > 0;) {
        const uint8_t* source = rgba + static_cast<size_t>(y) * stride;
        for (uint32_t x = 0; x < width; ++x) {
            row[x * 3] = static_cast<char>(source[x * 4 + 2]);
            row[x * 3 + 1] = static_cast<char>(source[x * 4 + 1]);
            row[x * 3 + 2] = static_cast<char>(source[x * 4]);
        }
        ok = std::fwrite(row.data(), rowBytes, 1, file) == 1;
    }
    ok = std::fclose(file) == 0 && ok;
    return ok;
}

std::string screenshot_name() {
    u64 now = 0;
    TimeCalendarTime calendar{};
    TimeCalendarAdditionalInfo info{};
    char name[64];
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock, &now)) &&
        R_SUCCEEDED(timeToCalendarTimeWithMyRule(now, &calendar, &info))) {
        std::snprintf(name, sizeof(name), "basara2_%04u%02u%02u_%02u%02u%02u.bmp", calendar.year, calendar.month,
                      calendar.day, calendar.hour, calendar.minute, calendar.second);
    } else {
        std::snprintf(name, sizeof(name), "basara2_%llu.bmp", static_cast<unsigned long long>(now_ms()));
    }
    return name;
}

// Battles, told apart from menus and cutscenes by how much they draw: the
// first one long enough starts the automatic profile and trace (once a run).
uint32_t g_heavyIntervals = 0;
bool g_autoProfileDone = false;
// A loading screen (few draws, the game thread busy for two reports in a
// row, about four seconds): its own profile, until the battle's draws start
// or 20 s pass, so the battle's comes after it in a file of its own.
uint32_t g_loadingIntervals = 0;
bool g_loadingProfileDone = false;
bool g_loadingProfileRunning = false;

}  // namespace

// ---------- the hooks (libdol-nx patch 0003)
//
// C linkage, so their names are the toolkit's weak declarations whatever the
// namespace; kept inside it because game natives are compiled in unity batches
// with the runtime's own files, where a file-level using-directive would leak.

// Game thread, each pad: the player's own layout, and Plus/Minus kept from the
// game while L and R are both held (the way into the menu).
// Plus and Minus, the menu's buttons, kept from the game for a moment: held
// together they open the menu, and the game must not see the first one
// pressed (Plus is its pause). One held alone reaches the game after
// kHoldBackMs; a tap shorter than that, once it is let go.
constexpr uint64_t kHoldBackMs = 120;
struct HoldBack {
    uint64_t since = 0, pulseUntil = 0;
    bool passing = false, combo = false;
};
HoldBack g_holdBack[8][2];

uint64_t hold_back(int player, uint64_t raw, uint64_t out) {
    if (player < 0 || player >= 8) {
        return out;
    }
    const uint64_t now = now_ms();
    const uint64_t pair = HidNpadButton_Plus | HidNpadButton_Minus;
    const bool both = (raw & pair) == pair;
    const uint64_t bits[2] = {HidNpadButton_Plus, HidNpadButton_Minus};
    for (int i = 0; i < 2; ++i) {
        HoldBack& h = g_holdBack[player][i];
        if (both) {
            h.combo = true;
        }
        if (raw & bits[i]) {
            if (h.since == 0) {
                h.since = now;
                h.passing = false;
            }
            if (!h.combo && !h.passing && now - h.since >= kHoldBackMs) {
                h.passing = true;
            }
            if (!h.passing) {
                out &= ~bits[i];
            }
            continue;
        }
        if (h.since != 0) {
            if (!h.combo && !h.passing) {
                h.pulseUntil = now + 60;  // (a quick tap: the game gets it now)
            }
            h.since = 0;
            h.passing = false;
        }
        if ((raw & pair) == 0) {
            h.combo = false;
        }
        if (now < h.pulseUntil) {
            out |= bits[i];
        } else {
            out &= ~bits[i];
        }
    }
    return out;
}

extern "C" uint64_t WiinxPortMenuRemap(int player, uint64_t held) {
    (void)player;
    start();
    uint64_t out = held & ~kTargetBits;
    for (int t = 0; t < kTargetCount; ++t) {
        const uint64_t source = kSources[g.settings.bind[t]].bit;
        if (source && (held & source)) {
            out |= kTargets[t].bit;
        }
    }
    return hold_back(player, held, out);
}

// Game thread, once a read, every pad's buttons as pressed: true while the game
// must see none.
extern "C" bool WiinxPortMenuInput(uint64_t held) {
    start();
    const uint64_t now = now_ms();
    retry_screenshot_permission(now);
    const bool combo = (held & kCombo) == kCombo;
    const bool comboPressed = combo && !g.comboHeld;
    g.comboHeld = combo;
    const uint64_t pressed = held & ~g.held;
    g.held = held;
    if (comboPressed) {
        if (g.open) {
            close_menu();
        } else {
            open_menu();
        }
        return true;
    }
    if (g.open) {
        if (!combo) {
            handle(pressed, held, now);
        }
        // a countdown on screen (the profile, a button being waited for)
        const uint64_t second = now / 1000;
        if (g.open && second != g.lastSecond) {
            g.lastSecond = second;
            if (g.capture >= 0 || g_profileUntil.load(std::memory_order_relaxed) + 1000 > now ||
                current_item() == kEfbNow || g.tab == kTabGraphic) {
                publish();
            }
        }
        return true;
    }
    if (g.waitRelease && (held & kReleaseBits) == 0) {
        g.waitRelease = false;
    }
    return g.waitRelease;
}

// Render thread.
extern "C" bool WiinxPortMenuFpsCounter() { return g_fpsMode.load(std::memory_order_relaxed) == 1; }

// Dynamic resolution. A step down as soon as a second's frames waited for the
// GPU more than 5 ms each, to the smallest at once above 10 ms; a step up
// after three calm seconds, twenty seconds after the last change at the
// earliest. A step up that falls back within ten seconds doubles that hold (to
// 80 s at most): run 23 bounced 75-100% every few seconds. 80% is the floor (the
// player's choice, v0.2.3, after trying 70%: not sharper than that; 65% was too blurry, build 50):
// 55% was blurry, and a screen with little to draw stayed there for over a
// minute (testing run 37), and 65% (build 50) was blurry on a 460 MHz GPU: speed comes from the code.
constexpr int kDynamicSteps[] = {100, 90, 80};
std::atomic<int> g_dynamicStep{0};
int g_dynamicCalm = 0;
constexpr uint64_t kDynamicHoldMs = 20000, kDynamicHoldMostMs = 80000;
uint64_t g_dynamicHoldMs = kDynamicHoldMs;
uint64_t g_dynamicChangedAt = 0;
uint64_t g_dynamicRaisedAt = 0;

void UpdateDynamicResolution(uint32_t gpuWaitUsPerPresent) {
    const uint64_t now = now_ms();
    const int before = g_dynamicStep.load(std::memory_order_relaxed);
    const int last = static_cast<int>(sizeof(kDynamicSteps) / sizeof(kDynamicSteps[0])) - 1;
    int step = before;
    if (g_graphic[kGfxDynamicRes].load(std::memory_order_relaxed) == 1) {  // (off in the GRAPHIC tab)
        step = 0;
        g_dynamicCalm = 0;
        g_dynamicHoldMs = kDynamicHoldMs;
    } else if (gpuWaitUsPerPresent > 5000) {
        // (testing run 38: two steps two seconds apart left a cutscene slow for
        // four seconds - a heavy wait goes to the smallest size at once)
        g_dynamicCalm = 0;
        if (step < last) {
            if (g_dynamicRaisedAt != 0 && now - g_dynamicRaisedAt < 10000) {
                g_dynamicHoldMs = std::min(g_dynamicHoldMs * 2, kDynamicHoldMostMs);
            }
            // (a heavy wait: to the floor, 80%, at once)
            step = gpuWaitUsPerPresent > 10000 ? std::max(step + 1, std::min(2, last)) : step + 1;
        }
    } else if (gpuWaitUsPerPresent < 2000 && step > 0) {
        if (++g_dynamicCalm >= 3 && now - g_dynamicChangedAt >= g_dynamicHoldMs) {
            --step;
            g_dynamicCalm = 0;
            g_dynamicRaisedAt = now;
        }
    } else {
        g_dynamicCalm = 0;
    }
    if (step == 0 && now - g_dynamicChangedAt > 60000) {
        g_dynamicHoldMs = kDynamicHoldMs;
    }
    if (step != before) {
        g_dynamicStep.store(step, std::memory_order_relaxed);
        g_dynamicChangedAt = now;
        log_line("dynamic resolution %d%% (GPU %u us a frame; next step up after %llu s)", kDynamicSteps[step],
                 gpuWaitUsPerPresent, static_cast<unsigned long long>(g_dynamicHoldMs / 1000));
    }
}

extern "C" bool WiinxPortMenuEfbSize(uint32_t screenWidth, uint32_t screenHeight, uint32_t* width,
                                     uint32_t* height) {
    const int mode = screenHeight >= 1080 ? 1 : 0;
    const Resolution& r = kResolutions[std::clamp(g_resolution[mode].load(std::memory_order_relaxed), 0,
                                                  kResolutionCount - 1)];
    // Upscale (GRAPHIC tab): the frame drawn smaller and enlarged at present
    // - two thirds for Bilinear, Bilinear + Sharpen and FSR 1 Quality, a half
    // for FSR 1 Performance - times the dynamic resolution's share.
    constexpr int kUpscalePercent[] = {100, 67, 67, 50, 67};
    const int upscale = kUpscalePercent[std::clamp(g_graphic[kGfxUpscale].load(std::memory_order_relaxed), 0, 4)];
    const int percent = kDynamicSteps[g_dynamicStep.load(std::memory_order_relaxed)] * upscale / 100;
    if (r.width == 0 && percent == 100) {
        return false;
    }
    const uint32_t baseWidth = r.width != 0 ? r.width : screenWidth;
    const uint32_t baseHeight = r.height != 0 ? r.height : screenHeight;
    // (even sizes, never under 640x360)
    *width = std::max<uint32_t>(640, (baseWidth * static_cast<uint32_t>(percent) / 100) & ~1u);
    *height = std::max<uint32_t>(360, (baseHeight * static_cast<uint32_t>(percent) / 100) & ~1u);
    return true;
}

extern "C" void WiinxPortMenuPresented(uint32_t fps, uint32_t slowestUs) {
    static uint64_t lastIdle = 0, lastTick = 0;
    const uint64_t idle = g_schedIdleUs.load(std::memory_order_relaxed);
    const uint64_t tick = armGetSystemTick();
    uint32_t idlePct = 0;
    if (lastTick != 0) {
        const uint64_t wallUs = armTicksToNs(tick - lastTick) / 1000ull;
        idlePct = wallUs ? static_cast<uint32_t>(std::min<uint64_t>((idle - lastIdle) * 100ull / wallUs, 100)) : 0;
    }
    lastIdle = idle;
    lastTick = tick;
    {
        std::lock_guard<std::mutex> lock(g_statsLock);
        g_stats.fps = fps;
        g_stats.slowestUs = slowestUs;
        g_stats.gameIdlePct = idlePct;
    }
    g_statsVersion.fetch_add(1, std::memory_order_release);
}

extern "C" void WiinxPortMenuRenderStats(const WiinxRenderStats* stats) {
    if (!stats || stats->periodUs == 0) {
        return;
    }
    const uint32_t frames = std::max<uint32_t>(stats->frames, 1);
    {
        std::lock_guard<std::mutex> lock(g_statsLock);
        g_stats.gameFps = static_cast<uint32_t>((static_cast<uint64_t>(stats->frames) * 1000000ull + stats->periodUs / 2) /
                                                stats->periodUs);
        g_stats.renderPct = std::min<uint32_t>(
            static_cast<uint32_t>(static_cast<uint64_t>(stats->renderBusyUs) * 100ull / stats->periodUs), 100);
        g_stats.waitUsPerFrame = (stats->drawDoneWaitUs + stats->frameWaitUs) / frames;
        g_stats.drawsPerFrame = stats->draws / frames;
        g_stats.efbWidth = stats->efbWidth;
        g_stats.efbHeight = stats->efbHeight;
        const uint32_t presents = std::max<uint32_t>(stats->presents, 1);
        g_stats.gpuWaitUsPerFrame = stats->gpuWaitUs / presents;
        if (stats->presents >= 20) {
            UpdateDynamicResolution(stats->gpuWaitUs / presents);
        }
        g_stats.screenWaitUsPerFrame = stats->acquireWaitUs / presents;
        g_stats.skipped = stats->skipped;
    }
    g_statsVersion.fetch_add(1, std::memory_order_release);
    const uint32_t drawsPerFrame = stats->draws / frames;
    if (g_autoProfile.load(std::memory_order_relaxed) && !g_loadingProfileDone && !Basara2SplashShown()) {
        uint32_t idlePct;
        {
            std::lock_guard<std::mutex> lock(g_statsLock);
            idlePct = g_stats.gameIdlePct;
        }
        g_loadingIntervals = drawsPerFrame < 800 && idlePct < 15 ? g_loadingIntervals + 1 : 0;
        const uint64_t now = now_ms();
        if (g_loadingIntervals >= 2 && now >= g_profileUntil.load(std::memory_order_relaxed)) {
            g_loadingProfileDone = true;
            g_loadingProfileRunning = true;
            g_profileUntil.store(now + 20000, std::memory_order_relaxed);
            log_line("loading screen (%u draws a frame, game thread %u%% idle): automatic profile", drawsPerFrame, idlePct);
        }
    }
    if (g_loadingProfileRunning) {
        const uint64_t now = now_ms();
        if (drawsPerFrame >= 2500 && now < g_profileUntil.load(std::memory_order_relaxed)) {
            g_profileUntil.store(now, std::memory_order_relaxed);
            log_line("loading profile ended: the battle's draws started");
        }
        g_loadingProfileRunning = now < g_profileUntil.load(std::memory_order_relaxed);
    }
    // The first battle (thousands of draws a frame, for five reports in a row,
    // about ten seconds): the automatic profile and one GX trace.
    if (g_autoProfile.load(std::memory_order_relaxed) && !g_autoProfileDone) {
        g_heavyIntervals = stats->draws / frames >= 2500 ? g_heavyIntervals + 1 : 0;
        if (g_heavyIntervals >= 5) {
            g_autoProfileDone = true;
            g_profileUntil.store(now_ms() + 30000, std::memory_order_relaxed);
            g_traceRequested.store(true, std::memory_order_relaxed);
            log_line("battle detected (%u draws a frame): automatic profile for 30 s and a GX trace",
                     stats->draws / frames);
        }
    }
}

extern "C" bool WiinxPortMenuGxTraceRequested() { return g_traceRequested.exchange(false); }

// Other natives (basara2_synth.cpp: the first movie's audio), once each: a 30 s
// profile of what they see, unless one runs already or automatic profiles are
// off (GAME tab).
extern "C" void Basara2RequestProfile(const char* why) {
    if (!g_autoProfile.load(std::memory_order_relaxed)) {
        return;
    }
    const uint64_t now = now_ms();
    uint64_t until = g_profileUntil.load(std::memory_order_relaxed);
    if (now < until || !g_profileUntil.compare_exchange_strong(until, now + 30000)) {
        return;
    }
    log_line("%s: automatic profile for 30 s", why);
}

// gx_native_switch.cpp (patch 0005), render thread, at each frame's end: 1 to
// leave the next frame undrawn when the renderer is behind, 2 every other
// frame, 0 never.
// basara2_gxbreakpt.cpp (WiinxViHoldRetrace, game thread): the GRAPHIC tab's
// frame pacing is "fast"
extern "C" bool Basara2FramePacingFast() { return g_graphic[kGfxFramePacing].load(std::memory_order_relaxed) == 1; }

extern "C" uint32_t WiinxPortMenuFrameskip() {
    // (a 30 fps cap: every other frame left undrawn, the game's own 60 kept -
    // no slow motion, half the render thread's and the GPU's work)
    if (g_graphic[kGfxFpsCap].load(std::memory_order_relaxed) == 1) {
        return 2;
    }
    return static_cast<uint32_t>(g_graphic[kGfxFrameskip].load(std::memory_order_relaxed));
}

// native_input_switch.cpp (patch 0005), game thread: the right stick's axes
// to turn round (bit 0 X, bit 1 Y) - the camera, the other way from the game's
// own by default (the player's: the camera follows the stick).
extern "C" uint32_t WiinxPortMenuStickInvert() {
    return (g_graphic[kGfxCameraX].load(std::memory_order_relaxed) == 1 ? 1u : 0u) |
           (g_graphic[kGfxCameraY].load(std::memory_order_relaxed) == 1 ? 2u : 0u);
}

// dk_gx_renderer_switch.cpp (patch 0005), render thread, for each sampler and
// present: the texture and screen options packed as it reads them (bits 0-1
// filter, 2-4 anisotropy, 5-7 LOD bias, 8 fast texture checks, 9 FXAA, 10-11
// sharpening).
extern "C" uint32_t WiinxPortMenuGraphicsOptions() {
    const auto get = [](int gi) { return static_cast<uint32_t>(g_graphic[gi].load(std::memory_order_relaxed)); };
    // (Upscale's "Bilinear + Sharpen": the sharpening pass at least at its low
    // setting; FSR 1: bit 12, its EASU upscaler at present instead)
    const uint32_t upscale = get(kGfxUpscale);
    const uint32_t sharpen = upscale == 2 ? std::max<uint32_t>(get(kGfxSharpen), 1u) : get(kGfxSharpen);
    const uint32_t fsr = upscale == 3 || upscale == 4 ? 1u : 0u;
    return (get(kGfxTexFilter) & 3u) | (get(kGfxAniso) & 7u) << 2 | (get(kGfxTexLod) & 7u) << 5 |
           (get(kGfxFastTextures) & 1u) << 8 | (get(kGfxAntiAlias) & 1u) << 9 | (sharpen & 3u) << 10 | fsr << 12 |
           1u << 13 |  // (bit 13: the draw pipe, always on since build 40)
           (get(kGfxCustomTextures) & 1u) << 14 | (get(kGfxPrefetch) & 1u) << 15 |
           (get(kGfxWidescreen) == 0 ? 1u : 0u) << 17 |  // (17: widescreen hack, a wider 3D view)
           (get(kGfxGlow) & 1u) << 18 |                  // (18: no glow layer)
           (get(kGfxFog) & 1u) << 19;                    // (19: no fog)
}

extern "C" bool WiinxPortMenuScreenshotRequested() {
    uint64_t at = g_shotAt.load(std::memory_order_relaxed);
    if (at == 0 || now_ms() < at) {
        return false;
    }
    return g_shotAt.compare_exchange_strong(at, 0);
}

extern "C" void WiinxPortMenuScreenshotTaken(const uint8_t* rgba, uint32_t width, uint32_t height, uint32_t stride) {
    if (!rgba || width == 0 || height == 0) {
        show_toast(T(T_ShotFailedGpu));
        return;
    }
    const std::string folder = WIINX_GAME_PATH("screenshots");
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    const std::string name = screenshot_name();
    const std::string path = folder + "/" + name;
    if (write_bmp(path.c_str(), rgba, width, height, stride)) {
        show_toast(Ts(T_ShotSaved, name.c_str()));
        log_line("screenshot %ux%u written to %s", width, height, path.c_str());
    } else {
        show_toast(T(T_ShotFailedWrite));
        log_line("screenshot: cannot write %s", path.c_str());
    }
}

extern "C" uint32_t WiinxPortMenuOverlays(WiinxOverlayImage* images, uint32_t max, uint32_t screenWidth,
                                          uint32_t screenHeight) {
    static uint32_t drawnView = 0, drawnStats = 0;
    static bool open = false;
    uint32_t count = 0;
    // the splash picture first, under everything else, over the whole screen
    // (scale 0: stretched, patch 0005) until the strap screen is done
    {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0, height = 0, version = 0, alpha = 0;
        if (count < max && Basara2SplashOverlay(&pixels, &width, &height, &version, &alpha)) {
            images[count++] = WiinxOverlayImage{pixels, width, height, version, 0, 0, 0, alpha == 255 ? 0u : alpha};
        }
    }
    // the pictures (drawn at twice the old layout) as they are handheld, at
    // 150% docked: a scale of 100 and up is a percentage, filtered (patch 0005)
    const uint32_t scale = screenHeight >= 1080 ? 150u : 100u;
    const auto scaled = [&](uint32_t size) { return size * scale / 100u; };
    // the splash's loading bar, centred near the bottom
    {
        const uint32_t* pixels = nullptr;
        uint32_t width = 0, height = 0, version = 0, alpha = 0;
        if (count < max && Basara2SplashBar(&pixels, &width, &height, &version, &alpha)) {
            const int32_t x = static_cast<int32_t>((screenWidth - scaled(width)) / 2);
            const int32_t y = static_cast<int32_t>(screenHeight - scaled(height + 40));
            images[count++] = WiinxOverlayImage{pixels, width, height, version, scale, x, y, alpha == 255 ? 0u : alpha};
        }
    }
    if (g_fpsMode.load(std::memory_order_relaxed) == 2 && count < max) {
        const uint32_t version = g_statsVersion.load(std::memory_order_acquire);
        if (version != drawnStats) {
            Stats stats;
            {
                std::lock_guard<std::mutex> lock(g_statsLock);
                stats = g_stats;
            }
            draw_stats(stats);
            drawnStats = version;
        }
        images[count++] = WiinxOverlayImage{g_statsPixels, kStatsWidth, kStatsHeight, drawnStats, scale,
                                            static_cast<int32_t>(scaled(8)), static_cast<int32_t>(scaled(8))};
    }
    const uint32_t version = g_viewVersion.load(std::memory_order_acquire);
    if (version != drawnView) {
        static View view;
        {
            std::lock_guard<std::mutex> lock(g_viewLock);
            view = g_view;
        }
        open = view.open;
        if (open) {
            draw_menu(view);
        }
        drawnView = version;
    }
    if (open && count < max) {
        const int32_t x = static_cast<int32_t>((screenWidth - scaled(kMenuWidth)) / 2);
        const int32_t y = static_cast<int32_t>((screenHeight - scaled(kMenuHeight)) / 2);
        images[count++] = WiinxOverlayImage{g_menuPixels, kMenuWidth, kMenuHeight, drawnView, scale, x, y};
    }
    // a message for three seconds, at the bottom
    static uint32_t drawnToast = 0;
    bool toastShown = false;
    {
        std::lock_guard<std::mutex> lock(g_toastLock);
        toastShown = !g_toast.empty() && now_ms() < g_toastUntil;
        const uint32_t version = g_toastVersion.load(std::memory_order_acquire);
        if (toastShown && version != drawnToast) {
            draw_toast(g_toast);
            drawnToast = version;
        }
    }
    if (toastShown && count < max) {
        const int32_t x = static_cast<int32_t>((screenWidth - scaled(kToastWidth)) / 2);
        const int32_t y = static_cast<int32_t>(screenHeight - scaled(kToastHeight + 16));
        images[count++] = WiinxOverlayImage{g_toastPixels, kToastWidth, kToastHeight, drawnToast, scale, x, y};
    }
    return count;
}

// gx_native_switch.cpp (patch 0005), render thread: present by itself while
// the game does not (the splash and its loading bar, during the first load)
extern "C" bool WiinxPortMenuIdlePresent() { return Basara2SplashShown(); }

// native_input_switch.cpp (patch 0005), game thread, once a pad read: the
// players the system's controller screen is asked for, once (0: not asked).
extern "C" int WiinxPortMenuControllers() {
    uint64_t at = g_controllersAt.load(std::memory_order_relaxed);
    if (at == 0 || now_ms() < at) {
        return 0;
    }
    return g_controllersAt.compare_exchange_strong(at, 0) ? 2 : 0;
}

// Watchdog thread, once a second: whether the PC sampler runs.
extern "C" bool WiinxProfilerActive() { return now_ms() < g_profileUntil.load(std::memory_order_relaxed); }

}  // namespace basara2_menu

// ---------- the start menu, before the splash (WiinxBootMenu, app/main.cpp)
//
// Start game, Settings (this menu's own panel: every tab, the language too),
// Update game (basara2_startmenu_io.cpp), Exit - in a column on the left of
// main-menu.rgba (tools/make-menu-art.ps1 from main-menu.jpg), with
// main-menu.mp3 playing. The stick, the D-pad and the touch screen all choose.
// Drawn by the CPU into libnx's framebuffer, which is given back before the
// splash takes the screen.

extern "C" void Basara2MenuMusicStart(const char* path);
extern "C" void Basara2MenuMusicStop();
extern "C" bool Basara2UpdateStart();
extern "C" bool Basara2UpdateBusy();
extern "C" int Basara2UpdateState(char* tag, size_t tagSize, char* error, size_t errorSize, uint32_t* percent);
extern "C" void Basara2UpdateFinish();
extern "C" void Basara2SplashRestartClock();
extern "C" bool Basara2DiscAvailable(int version);      // (basara2_version.cpp)
extern "C" void Basara2SelectVersion(int version);
extern "C" const uint8_t* Basara2MenuArt(const char* name, uint32_t* width, uint32_t* height);  // (basara2_menuart.cpp)

namespace basara2_menu {
namespace {

constexpr int kScreenW = 1280, kScreenH = 720;
constexpr int kStartItems = 4;
constexpr TextId kStartTexts[kStartItems] = {T_MainStart, T_MainSettings, T_MainUpdate, T_MainExit};
// (the design, 1672x941, brought to 1280x720: tools/make-menu-art.ps1)
constexpr int kItemCentre[kStartItems] = {173, 247, 319, 394};
constexpr int kRedX = 38, kDarkX = 34, kLabelX = 130, kItemRight = 434, kItemHalf = 34;
constexpr int kCardX = 320, kCardY = 193, kCardW = 640, kCardH = 334;
struct Box {
    int x, y, w, h;
    bool has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
constexpr Box kVersionBox[2] = {{424, 312, 436, 64}, {424, 382, 436, 62}};
constexpr Box kCancelBox{500, 462, 280, 44};

#ifndef WIINX_GAME_VERSION
#define WIINX_GAME_VERSION "0.2.0"
#endif
constexpr int kPanelX = (kScreenW - static_cast<int>(kMenuWidth)) / 2 + 60, kPanelY = 60;  // the settings

struct Sprite {
    const uint8_t* p = nullptr;  // RGBA, straight alpha
    int w = 0, h = 0;
};
struct HandFont {
    const uint8_t* table = nullptr;  // {u32 codepoint, u32 offset, u16 width, u16 advance}
    int height = 0, count = 0;
};
struct StartArt {
    Sprite bg, red, dark, card;
    HandFont big, small, title;
};

StartArt start_art() {
    StartArt art;
    const auto sprite = [](const char* name) {
        Sprite s;
        uint32_t w = 0, h = 0;
        s.p = Basara2MenuArt(name, &w, &h);
        s.w = static_cast<int>(w);
        s.h = static_cast<int>(h);
        return s;
    };
    const auto font = [](const char* name) {
        HandFont f;
        uint32_t h = 0, n = 0;
        f.table = Basara2MenuArt(name, &h, &n);
        f.height = static_cast<int>(h);
        f.count = static_cast<int>(n);
        return f;
    };
    art.bg = sprite("bg");
    art.red = sprite("red");
    art.dark = sprite("dark");
    art.card = sprite("card");
    art.big = font("font1");
    art.small = font("font2");
    art.title = font("font3");
    return art;
}

int start_item_at(int x, int y) {
    for (int i = 0; i < kStartItems; ++i) {
        if (x >= kDarkX && x < kItemRight && y >= kItemCentre[i] - kItemHalf && y < kItemCentre[i] + kItemHalf) {
            return i;
        }
    }
    return -1;
}

// what the settings opened here cannot do: nothing runs yet to leave, capture,
// trace or profile, and the controller screen comes with the game
bool start_menu_blocked(int id) {
    return id == kExit || id == kScreenshot || id == kGxTrace || id == kMemDump || id == kProfile || id == kSetupControllers;
}

// a tap on the settings panel: a tab, or a row (selected, or used when it
// already was)
void start_menu_touch_settings(int x, int y, uint64_t now) {
    x -= kPanelX;
    y -= kPanelY;
    const int w = static_cast<int>(kMenuWidth);
    if (x < 0 || y < 0 || x >= w || y >= static_cast<int>(kMenuHeight)) {
        return;
    }
    const int tabWidth = (w - 16 * kU - (kTabCount - 1) * 4 * kU) / kTabCount;
    if (y >= 22 * kU && y < 37 * kU) {
        const int t = (x - 8 * kU) / (tabWidth + 4 * kU);
        if (t >= 0 && t < kTabCount && t != g.tab) {
            g.tab = t;
            g.selected = 0;
            g.confirm = -1;
            set_status("", kDim);
            publish();
        }
        return;
    }
    View v;
    {
        std::lock_guard<std::mutex> lock(g_viewLock);
        v = g_view;
    }
    constexpr int kShown = 15, kTop = 42 * kU, kStep = 11 * kU;
    const int first = std::clamp(v.selected - kShown + 1, 0, std::max(v.rowCount - kShown, 0));
    if (y < kTop || y >= kTop + kShown * kStep) {
        return;
    }
    const int row = first + (y - kTop) / kStep;
    if (row >= v.rowCount || !v.rows[row].selectable) {
        return;
    }
    if (row == v.selected) {
        if (!start_menu_blocked(current_item())) {
            activate(now);
        }
    } else {
        g.selected = row;
        g.confirm = -1;
    }
    publish();
}

// the update's line, in the player's language, and its colour
std::string start_menu_update_line(uint32_t* color) {
    char tag[64], error[128];
    uint32_t percent = 0;
    const int state = Basara2UpdateState(tag, sizeof(tag), error, sizeof(error), &percent);
    *color = kWhite;
    switch (state) {
    case 1: return T(T_UpdateChecking);
    case 2: *color = kGood; return Ts(T_UpdateLatest, tag);
    case 3: *color = kWarn; return Ts(T_UpdateNoAsset, tag);
    case 4: return Ts(T_UpdateDownloading, tag, percent);
    case 5: *color = kGood; return Ts(T_UpdateDone, tag);
    case 6: *color = kBad; return Ts(T_UpdateFailed, error);
    case 7: *color = kBad; return T(T_UpdateNoNetwork);
    default: return {};
    }
}

void dim_rect(uint32_t* screen, int x0, int y0, int w, int h, uint32_t alpha) {
    for (int y = std::max(y0, 0); y < std::min(y0 + h, kScreenH); ++y) {
        for (int x = std::max(x0, 0); x < std::min(x0 + w, kScreenW); ++x) {
            uint32_t& p = screen[static_cast<size_t>(y) * kScreenW + x];
            p = blend(p, rgb(8, 9, 14), alpha);
        }
    }
}

// text at 1.5 times the menu font's size, bold (each glyph drawn twice a
// pixel apart): the glyph's alpha sampled bilinearly at a stretched grid
void text_bold(Canvas& c, int x, int y, const char* s, uint32_t color) {
    while (*s) {
        const uint32_t codepoint = next_codepoint(s);
        const MenuGlyph* g = glyph_of(codepoint);
        if (!g) {
            g = glyph_of('?');
        }
        if (!g) {
            x += 12 * kU;
            continue;
        }
        const int outW = g->width * 3 / 2 + 1, outH = kMenuFontHeight * 3 / 2 + 1;
        for (int oy = 0; oy < outH; ++oy) {
            const float sy = (oy + 0.5f) * (2.0f / 3.0f) - 0.5f;
            const int y0 = static_cast<int>(std::floor(sy));
            const float fy = sy - y0;
            for (int ox = 0; ox < outW; ++ox) {
                const float sx = (ox + 0.5f) * (2.0f / 3.0f) - 0.5f;
                const int x0 = static_cast<int>(std::floor(sx));
                const float fx = sx - x0;
                const auto at = [&](int gx, int gy) -> float {
                    return gx < 0 || gy < 0 || gx >= g->width || gy >= kMenuFontHeight
                               ? 0.0f
                               : kMenuGlyphAlpha[g->offset + gy * g->width + gx];
                };
                const float a = (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) +
                                (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
                if (a < 1.0f) {
                    continue;
                }
                const uint32_t alpha = static_cast<uint32_t>(std::min(a * 1.15f, 255.0f));
                for (int bold = 0; bold < 2; ++bold) {  // (a second copy a pixel to the right)
                    const int px = x + ox + bold, py = y + oy;
                    if (px >= 0 && px < c.width && py >= 0 && py < c.height) {
                        uint32_t& pixel = c.pixels[py * c.width + px];
                        pixel = blend(pixel, color, alpha);
                    }
                }
            }
        }
        x += g->advance * 3 / 2 + 1;
    }
}

int text_bold_width(const char* s) {
    int width = 0;
    while (*s) {
        const MenuGlyph* g = glyph_of(next_codepoint(s));
        width += (g ? g->advance : 8 * kU) * 3 / 2 + 1;
    }
    return width + 1;
}


// how a sprite is drawn: as it is, greyed (a version the player does not have),
// or as one flat colour (a glow)
enum class Paint { Plain, Grey, Glow };

void blit(Canvas& c, const Sprite& s, int x, int y, int w, int h, Paint paint = Paint::Plain, uint32_t glow = 0,
          uint32_t opacity = 255) {
    if (!s.p || w <= 0 || h <= 0) {
        return;
    }
    for (int oy = 0; oy < h; ++oy) {
        const int py = y + oy;
        if (py < 0 || py >= c.height) {
            continue;
        }
        const float sy = std::clamp((oy + 0.5f) * s.h / h - 0.5f, 0.0f, static_cast<float>(s.h - 1));
        const int y0 = static_cast<int>(sy), y1 = std::min(y0 + 1, s.h - 1);
        const float fy = sy - y0;
        for (int ox = 0; ox < w; ++ox) {
            const int px = x + ox;
            if (px < 0 || px >= c.width) {
                continue;
            }
            const float sx = std::clamp((ox + 0.5f) * s.w / w - 0.5f, 0.0f, static_cast<float>(s.w - 1));
            const int x0 = static_cast<int>(sx), x1 = std::min(x0 + 1, s.w - 1);
            const float fx = sx - x0;
            // (bilinear with the colours weighted by their alpha: the clear
            // pixels around a stroke are black and would rim it)
            float r = 0, g = 0, b = 0, a = 0;
            const auto take = [&](int tx, int ty, float weight) {
                const uint8_t* t = s.p + (static_cast<size_t>(ty) * s.w + tx) * 4;
                const float wa = weight * t[3];
                r += wa * t[0];
                g += wa * t[1];
                b += wa * t[2];
                a += wa;
            };
            take(x0, y0, (1 - fx) * (1 - fy));
            take(x1, y0, fx * (1 - fy));
            take(x0, y1, (1 - fx) * fy);
            take(x1, y1, fx * fy);
            if (a < 1.0f) {
                continue;
            }
            uint32_t color;
            if (paint == Paint::Glow) {
                color = glow;
            } else {
                float cr = r / a, cg = g / a, cb = b / a;
                if (paint == Paint::Grey) {
                    cr = cg = cb = 118.0f + (0.30f * cr + 0.59f * cg + 0.11f * cb) * 0.36f;
                }
                color = rgb(static_cast<uint32_t>(cr), static_cast<uint32_t>(cg), static_cast<uint32_t>(cb));
            }
            uint32_t& pixel = c.pixels[py * c.width + px];
            pixel = blend(pixel, color, static_cast<uint32_t>(a) * opacity / 255);
        }
    }
}

// a glyph of the handwritten font: its row in the table, or -1
int hand_glyph(const HandFont& f, uint32_t codepoint) {
    int lo = 0, hi = f.count - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) / 2;
        uint32_t cp;
        std::memcpy(&cp, f.table + mid * 12, 4);
        if (cp == codepoint) {
            return mid;
        }
        cp < codepoint ? lo = mid + 1 : hi = mid - 1;
    }
    return -1;
}

int hand_width(const HandFont& f, const char* s) {
    if (!f.table) {
        return text_bold_width(s);
    }
    int width = 0;
    while (*s) {
        const int i = hand_glyph(f, next_codepoint(s));
        if (i >= 0) {
            uint16_t advance;
            std::memcpy(&advance, f.table + i * 12 + 10, 2);
            width += advance + 1;
        } else {
            width += f.height / 3;
        }
    }
    return width;
}

// text in the handwritten font, centred on the line y
void hand_text(Canvas& c, const HandFont& f, int x, int centre, const char* s, uint32_t color) {
    if (!f.table) {
        text_bold(c, x, centre - kMenuFontHeight * 3 / 4, s, color);
        return;
    }
    const uint8_t* alpha = f.table + static_cast<size_t>(f.count) * 12;
    // (the glyphs' own line sits a little above the cell's middle)
    const int top = centre - f.height / 2;
    while (*s) {
        const int i = hand_glyph(f, next_codepoint(s));
        if (i < 0) {
            x += f.height / 3;
            continue;
        }
        uint32_t offset;
        uint16_t width, advance;
        std::memcpy(&offset, f.table + i * 12 + 4, 4);
        std::memcpy(&width, f.table + i * 12 + 8, 2);
        std::memcpy(&advance, f.table + i * 12 + 10, 2);
        const uint8_t* g = alpha + offset;
        const int left = x - f.height / 12;
        for (int gy = 0; gy < f.height; ++gy) {
            for (int gx = 0; gx < width; ++gx) {
                const uint8_t a = g[gy * width + gx];
                const int px = left + gx, py = top + gy;
                if (a != 0 && px >= 0 && px < c.width && py >= 0 && py < c.height) {
                    uint32_t& pixel = c.pixels[py * c.width + px];
                    pixel = blend(pixel, color, a);
                }
            }
        }
        x += advance + 1;
    }
}

// the d-pad, a small cross
void dpad_icon(Canvas& c, int x, int y, uint32_t color) {
    c.fill(x + 8, y - 12, 8, 24, color);
    c.fill(x, y - 4, 24, 8, color);
}

struct Popup {
    bool open = false;
    int pick = 0;
    bool have[2] = {false, false};
    std::string note;
    uint64_t noteUntil = 0;
};

void draw_popup(Canvas& c, const StartArt& art, const Popup& popup) {
    dim_rect(c.pixels, 0, 0, kScreenW, kScreenH, 140);
    if (art.card.p) {
        blit(c, art.card, kCardX, kCardY, kCardW, kCardH);
    } else {
        c.fill(kCardX, kCardY, kCardW, kCardH, rgb(236, 226, 214));
    }
    constexpr uint32_t kInk = rgb(32, 26, 26);
    const char* title = T(T_PickVersion);
    hand_text(c, art.title, kScreenW / 2 - hand_width(art.title, title) / 2, kCardY + 58, title, kInk);
    const TextId names[2] = {T_VerOriginal, T_VerIndonesia};
    for (int i = 0; i < 2; ++i) {
        const Box& box = kVersionBox[i];
        const bool on = popup.pick == i;
        const Sprite& stroke = on && popup.have[i] ? art.red : art.dark;
        if (on) {  // (the design's pink glow round the chosen one)
            blit(c, stroke, box.x - 7, box.y - 6, box.w + 14, box.h + 12, Paint::Glow, rgb(255, 92, 120), 130);
        }
        if (stroke.p) {
            blit(c, stroke, box.x, box.y, box.w, box.h, popup.have[i] ? Paint::Plain : Paint::Grey);
        } else {
            c.fill(box.x, box.y, box.w, box.h,
                   !popup.have[i] ? rgb(140, 140, 140) : on ? rgb(150, 12, 20) : rgb(40, 40, 44));
        }
        const char* name = T(names[i]);
        hand_text(c, art.big, kScreenW / 2 - hand_width(art.big, name) / 2 + 8, box.y + box.h / 2, name,
                  rgb(255, 255, 255));
    }
    // "- (B) Batal -"
    const char* cancel = T(T_PopupCancel);
    const int word = hand_width(art.small, cancel);
    const int total = 30 + 12 + word;
    const int left = kScreenW / 2 - total / 2, y = kCancelBox.y + kCancelBox.h / 2;
    c.fill(left - 100, y - 1, 80, 2, kInk);
    c.fill(left + total + 20, y - 1, 80, 2, kInk);
    c.fill(left + 2, y - 15, 26, 30, kInk);
    c.fill(left, y - 13, 30, 26, kInk);
    text_bold(c, left + 15 - text_bold_width("B") / 2, y - kMenuFontHeight * 3 / 4, "B", rgb(255, 255, 255));
    hand_text(c, art.small, left + 42, y, cancel, kInk);
    if (!popup.note.empty()) {
        const int width = hand_width(art.small, popup.note.c_str()) + 48;
        const int x = kScreenW / 2 - width / 2, top = kCardY + kCardH + 10;
        c.fill(x, top, width, 46, rgb(128, 16, 22));
        hand_text(c, art.small, x + 24, top + 23, popup.note.c_str(), rgb(255, 255, 255));
    }
}

void draw_start_menu(uint32_t* screen, const StartArt& art, int selected, bool settings, const Popup& popup,
                     const std::string& note, uint32_t noteColor) {
    Canvas c{screen, kScreenW, kScreenH};
    if (art.bg.p && art.bg.w == kScreenW && art.bg.h == kScreenH) {
        std::memcpy(screen, art.bg.p, static_cast<size_t>(kScreenW) * kScreenH * 4);
    } else {
        for (int y = 0; y < kScreenH; ++y) {
            c.fill(0, y, kScreenW, 1, rgb(236 - y / 12, 228 - y / 12, 212 - y / 12));
        }
    }
    for (int i = 0; i < kStartItems; ++i) {
        const int centre = kItemCentre[i];
        const bool on = i == selected && !settings;
        const Sprite& stroke = on ? art.red : art.dark;
        if (stroke.p) {
            blit(c, stroke, on ? kRedX : kDarkX, centre - stroke.h / 2, stroke.w, stroke.h);
        } else {
            c.fill(kDarkX, centre - 30, kItemRight - kDarkX, 60, on ? rgb(150, 12, 20) : rgb(40, 40, 44));
        }
        hand_text(c, art.big, kLabelX + (on ? 4 : 0), centre, T(kStartTexts[i]), rgb(255, 255, 255));
    }
    // who ported it and which version, top left
    {
        const std::string credit = std::string(T(T_PortBy)) + WIINX_GAME_VERSION;
        hand_text(c, art.small, 22, 30, credit.c_str(), rgb(20, 16, 16));
    }
    uint32_t updateColor = kWhite;
    std::string line = start_menu_update_line(&updateColor);
    if (!note.empty()) {
        line = note;
        updateColor = noteColor;
    }
    if (!line.empty()) {
        // (under the buttons, on a dark band)
        const int top = kItemCentre[kStartItems - 1] + 48;
        const int width = std::min(text_width(line.c_str()) + 32, kScreenW - kDarkX);
        dim_rect(screen, kDarkX, top, width, 40, 210);
        c.text(kDarkX + 16, top + (40 - kMenuFontHeight) / 2, line.c_str(), updateColor);
    }
    // the hint, bottom right, on the design's dark band
    constexpr int kHintRight = 1262, kHintY = 692;
    constexpr uint32_t kHintColor = rgb(236, 236, 236);
    if (settings) {
        const char* hint = T(T_SettingsHint);
        const int width = text_width(hint);
        dim_rect(screen, kHintRight - width - 16, kHintY - 22, width + 34, 44, 200);
        c.text(kHintRight - width, kHintY - kMenuFontHeight / 2, hint, kHintColor);
    } else {
        const char* first = T(T_HintSelect);
        const char* last = T(T_HintTouch);
        const int a = text_bold_width(first), b = text_bold_width(last);
        const int left = kHintRight - a - 8 - 24 - 2 - b;
        dim_rect(screen, left - 16, kHintY - 22, kHintRight - left + 34, 44, 140);
        text_bold(c, left, kHintY - kMenuFontHeight * 3 / 4, first, kHintColor);
        dpad_icon(c, left + a + 8, kHintY, kHintColor);
        text_bold(c, left + a + 34, kHintY - kMenuFontHeight * 3 / 4, last, kHintColor);
    }
    if (settings) {
        View v;
        {
            std::lock_guard<std::mutex> lock(g_viewLock);
            v = g_view;
        }
        draw_menu(v);
        for (uint32_t y = 0; y < kMenuHeight; ++y) {
            std::memcpy(screen + (kPanelY + static_cast<int>(y)) * kScreenW + kPanelX, g_menuPixels + y * kMenuWidth,
                        kMenuWidth * 4);
        }
    }
    if (popup.open) {
        draw_popup(c, art, popup);
    }
}

}  // namespace
}  // namespace basara2_menu

namespace basara2_menu {
namespace {

// The console's aspect setting, as the game reads it from the NAND's SYSCONF
// (IPL.AR, a byte item: 0 4:3, 1 16:9). Before the game starts, its value is
// written there; 4:3 is also pillarboxed by the renderer (option bit 16).
void apply_widescreen(bool wide) {
    const std::filesystem::path path = GetNandBasePath() / "shared2" / "sys" / "SYSCONF";
    FILE* file = std::fopen(path.c_str(), "r+b");
    if (!file) {
        log_line("widescreen: no SYSCONF yet (16:9 until the next start)");
        return;
    }
    std::vector<uint8_t> data(0x4000);
    data.resize(std::fread(data.data(), 1, data.size(), file));
    static constexpr char kName[] = "IPL.AR";
    for (size_t i = 1; i + 7 < data.size(); ++i) {
        // (the item's header byte: type byte (3) and the name's length less one)
        if (data[i - 1] == ((3u << 5) | 5u) && std::memcmp(&data[i], kName, 6) == 0) {
            const uint8_t want = wide ? 1 : 0;
            if (data[i + 6] != want) {
                std::fseek(file, static_cast<long>(i + 6), SEEK_SET);
                std::fwrite(&want, 1, 1, file);
                log_line("widescreen: SYSCONF IPL.AR set to %u", want);
            }
            std::fclose(file);
            return;
        }
    }
    log_line("widescreen: IPL.AR not found in SYSCONF");
    std::fclose(file);
}

}  // namespace
}  // namespace basara2_menu

// app/main.cpp (patch 0005), before the splash: 0 to start the game, 1 to
// leave.
extern "C" int WiinxBootMenu() {
    using namespace basara2_menu;
    start();
    g.boot = true;
    log_line("start menu");
    const StartArt art = start_art();
    log_line("start menu art: %s", art.bg.p ? "the design's" : "none in this build (plain)");
    std::vector<uint32_t> screen(static_cast<size_t>(kScreenW) * kScreenH);
    Popup popup;

    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb, nwindowGetDefault(), kScreenW, kScreenH, PIXEL_FORMAT_RGBA_8888, 2))) {
        log_line("start menu: no framebuffer, the game starts");
        return 0;
    }
    framebufferMakeLinear(&fb);
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeAny(&pad);
    hidInitializeTouchScreen();
    Basara2MenuMusicStart(WIINX_GAME_PATH("main-menu.mp3"));

    int selected = 0, result = -1;
    bool settings = false, touching = false;
    Repeat keyUp, keyDown;
    std::string note;
    uint32_t noteColor = kWhite;
    uint64_t noteUntil = 0;
    while (result < 0) {
        if (!appletMainLoop()) {
            result = 1;
            break;
        }
        padUpdate(&pad);
        const uint64_t held = padGetButtons(&pad), pressed = padGetButtonsDown(&pad);
        HidTouchScreenState touch{};
        const bool down = hidGetTouchScreenStates(&touch, 1) != 0 && touch.count > 0;
        const bool tap = down && !touching;
        touching = down;
        const int tx = down ? static_cast<int>(touch.touches[0].x) : -1;
        const int ty = down ? static_cast<int>(touch.touches[0].y) : -1;
        const uint64_t now = now_ms();
        if (now >= noteUntil) {
            note.clear();
        }
        if (now >= popup.noteUntil) {
            popup.note.clear();
        }

        if (popup.open) {
            if (keyUp.fire(held & HidNpadButton_AnyUp, now) || keyDown.fire(held & HidNpadButton_AnyDown, now)) {
                popup.pick ^= 1;
                popup.note.clear();
            }
            bool choose = (pressed & HidNpadButton_A) != 0;
            bool cancel = (pressed & HidNpadButton_B) != 0;
            if (tap) {
                if (kVersionBox[0].has(tx, ty) || kVersionBox[1].has(tx, ty)) {
                    popup.pick = kVersionBox[1].has(tx, ty) ? 1 : 0;
                    choose = true;
                } else if (kCancelBox.has(tx, ty) || !Box{kCardX, kCardY, kCardW, kCardH}.has(tx, ty)) {
                    cancel = true;
                }
            }
            if (cancel) {
                popup.open = false;
            } else if (choose) {
                if (popup.have[popup.pick]) {
                    g.settings.gameVersion = popup.pick;
                    g.dirty = true;
                    Basara2SelectVersion(popup.pick);
                    result = 0;
                } else {
                    popup.note = T(T_NoGame);
                    popup.noteUntil = now + 3000;
                }
            }
        } else if (settings) {
            if (tap) {
                start_menu_touch_settings(tx, ty, now);
            }
            uint64_t buttons = pressed;
            if ((buttons & HidNpadButton_A) && g.capture < 0 && start_menu_blocked(current_item())) {
                buttons &= ~static_cast<uint64_t>(HidNpadButton_A);
            }
            handle(buttons, held, now);
            if (!g.open) {
                settings = false;
                log_line("start menu: settings closed");
            }
        } else {
            if (keyUp.fire(held & HidNpadButton_AnyUp, now)) {
                selected = (selected + kStartItems - 1) % kStartItems;
            }
            if (keyDown.fire(held & HidNpadButton_AnyDown, now)) {
                selected = (selected + 1) % kStartItems;
            }
            int chosen = (pressed & HidNpadButton_A) ? selected : -1;
            if (tap) {
                const int i = start_item_at(tx, ty);
                if (i >= 0) {
                    selected = i;
                    chosen = i;
                }
            }
            const bool busy = Basara2UpdateBusy();
            switch (chosen) {
            case 0:
                if (busy) {
                    note = T(T_UpdateBusy);
                    noteColor = kWarn;
                    noteUntil = now + 3000;
                    break;
                }
                popup = Popup{};
                popup.open = true;
                popup.have[0] = Basara2DiscAvailable(0);
                popup.have[1] = Basara2DiscAvailable(1);
                popup.pick = g.settings.gameVersion;
                if (!popup.have[popup.pick] && popup.have[1 - popup.pick]) {
                    popup.pick = 1 - popup.pick;
                }
                log_line("versions here: original %s, Indonesia %s", popup.have[0] ? "yes" : "no",
                         popup.have[1] ? "yes" : "no");
                break;
            case 3:
                if (busy) {
                    note = T(T_UpdateBusy);
                    noteColor = kWarn;
                    noteUntil = now + 3000;
                } else {
                    result = 1;
                }
                break;
            case 1:
                open_menu();
                g.tab = kTabGraphic;
                g.selected = 0;
                publish();
                settings = true;
                break;
            case 2:
                if (!Basara2UpdateStart()) {
                    note = T(T_UpdateBusy);
                    noteColor = kWarn;
                    noteUntil = now + 3000;
                }
                break;
            default:
                break;
            }
        }

        draw_start_menu(screen.data(), art, selected, settings, popup, note, noteColor);
        u32 stride = 0;
        uint8_t* out = static_cast<uint8_t*>(framebufferBegin(&fb, &stride));
        for (int y = 0; y < kScreenH; ++y) {
            std::memcpy(out + static_cast<size_t>(y) * stride, screen.data() + static_cast<size_t>(y) * kScreenW,
                        kScreenW * 4);
        }
        framebufferEnd(&fb);
    }

    Basara2MenuMusicStop();
    Basara2UpdateFinish();
    framebufferClose(&fb);
    if (g.open) {
        close_menu();
    }
    if (g.dirty) {
        g.dirty = !save_settings(g.settings);
    }
    log_line("start menu: %s", result == 0 ? "start" : "exit");
    g.boot = false;
    if (result == 0) {
        apply_widescreen(true);  // (both choices fill the 16:9 screen)
    }
    Basara2SplashRestartClock();
    return result;
}
