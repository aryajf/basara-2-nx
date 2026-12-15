// The player's own splash picture for basara2-nx (Sengoku Basara 2 Heroes,
// RBSJ08), in place of the runtime's boot text and the Wii strap screen.
//
// splash.rgba (games/basara2-nx/, 1280x720 RGBA8, top row first) is made from
// splashscreen.jpg by tools/make-splash.ps1. It is shown:
//
//   - from boot, instead of the "GITHUB | NX-MOD | WII-NX" console text
//     (WiinxBootSplash, libdol-nx patch 0005: app/main.cpp draws it with
//     libnx's framebuffer and leaves it up until deko3d takes the screen, which
//     presents it again at once);
//   - over every frame the renderer presents after that, through the port
//     menu's overlay hook, stretched over the whole screen, with a loading bar
//     under it; while the game loads (about 7 s without a frame of its own) the
//     renderer presents it by itself every few frames
//     (WiinxPortMenuIdlePresent), so the bar moves;
//   - until the game's strap screen (cBootStrap, basara2_bootstrap.cpp) has
//     finished, which that native makes happen at once; then it fades out over
//     the game's own frames in 0.5 s (blended, patch 0005) - to the game, not to
//     black, which showed as a black blink between the two (testing run 14).
//
// The bar: the time since boot against how long the last boot took to reach
// the strap screen (splash_time.txt beside the picture; 8.6 s the first time),
// never past 97% until the game gets there.
//
// Without the picture nothing is shown and the boot text comes back. Should the
// strap screen never come, the picture goes after 30 s all the same.

#include "switch_layout.h"

#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <vector>

void SwitchBootLogExternal(const char* text) noexcept;  // (app/main.cpp) boot.log

namespace basara2_splash {
namespace {

constexpr uint32_t kWidth = 1280, kHeight = 720;
constexpr uint32_t kBarWidth = 640, kBarHeight = 10;
constexpr const char* kPath = WIINX_GAME_PATH("splash.rgba");
constexpr const char* kTimePath = WIINX_GAME_PATH("splash_time.txt");
constexpr uint64_t kFadeMs = 500;
constexpr uint64_t kGiveUpMs = 30000;
constexpr uint64_t kDefaultLoadMs = 8600;

uint64_t now_ms() { return armTicksToNs(armGetSystemTick()) / 1000000ull; }

void log_line(const char* format, ...) __attribute__((format(printf, 1, 2)));
void log_line(const char* format, ...) {
    char text[160] = "[splash] ";
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text + 9, sizeof(text) - 9, format, arguments);
    va_end(arguments);
    SwitchBootLogExternal(text);
}

std::mutex g_lock;
std::vector<uint32_t> g_pixels;  // (g_lock until shown; then the render thread's)
bool g_tried = false, g_loaded = false;
uint64_t g_bootMs = now_ms();  // (restarted when the start menu lets the game begin: Basara2SplashRestartClock)
uint64_t g_expectedMs = kDefaultLoadMs;  // (read with the picture)

// 0 shown, 1 fading out since g_fadeFrom, 2 gone
std::atomic<int> g_stage{0};
std::atomic<uint64_t> g_fadeFrom{0};

uint32_t g_bar[kBarWidth * kBarHeight];  // (render thread)
uint32_t g_barFilled = ~0u;

constexpr uint32_t rgb(uint32_t r, uint32_t g, uint32_t b) { return 0xFF000000u | b << 16 | g << 8 | r; }

bool load_locked() {
    if (g_tried) {
        return g_loaded;
    }
    g_tried = true;
    if (FILE* file = std::fopen(kTimePath, "r")) {
        char line[32] = {};
        if (std::fgets(line, sizeof(line), file)) {
            const long ms = std::atol(line);
            if (ms >= 1000 && ms <= 60000) {
                g_expectedMs = static_cast<uint64_t>(ms);
            }
        }
        std::fclose(file);
    }
    FILE* file = std::fopen(kPath, "rb");
    if (!file) {
        log_line("no %s: the boot text instead", kPath);
        g_stage.store(2, std::memory_order_relaxed);
        return false;
    }
    g_pixels.resize(static_cast<size_t>(kWidth) * kHeight);
    const size_t read = std::fread(g_pixels.data(), 4, g_pixels.size(), file);
    std::fclose(file);
    if (read != g_pixels.size()) {
        log_line("%s: %zu of %zu pixels, not shown", kPath, read, g_pixels.size());
        std::vector<uint32_t>().swap(g_pixels);
        g_stage.store(2, std::memory_order_relaxed);
        return false;
    }
    g_loaded = true;
    log_line("%ux%u read in %llu ms since boot; loading expected to take %llu ms", kWidth, kHeight,
             static_cast<unsigned long long>(now_ms() - g_bootMs), static_cast<unsigned long long>(g_expectedMs));
    return true;
}

// how far the loading is, of 1000
uint32_t progress() {
    if (g_stage.load(std::memory_order_acquire) != 0) {
        return 1000;
    }
    const uint64_t elapsed = now_ms() - g_bootMs;
    return static_cast<uint32_t>(std::min<uint64_t>(elapsed * 1000 / std::max<uint64_t>(g_expectedMs, 1), 970));
}

// the splash's opacity now, of 255 (0: gone)
uint32_t opacity() {
    const int stage = g_stage.load(std::memory_order_acquire);
    if (stage == 2) {
        return 0;
    }
    if (stage == 0) {
        return 255;
    }
    const uint64_t since = now_ms() - g_fadeFrom.load(std::memory_order_acquire);
    return since >= kFadeMs ? 0 : static_cast<uint32_t>(255 - since * 255 / kFadeMs);
}

void draw_bar(uint32_t filled) {
    std::fill(std::begin(g_bar), std::end(g_bar), rgb(14, 15, 20));
    for (uint32_t y = 0; y < kBarHeight; ++y) {
        for (uint32_t x = 0; x < kBarWidth; ++x) {
            const bool edge = y == 0 || y == kBarHeight - 1 || x == 0 || x == kBarWidth - 1;
            if (edge) {
                g_bar[y * kBarWidth + x] = rgb(214, 170, 64);
            } else if (x >= 2 && x < 2 + filled && y >= 2 && y < kBarHeight - 2) {
                // gold, a little lighter at the top
                g_bar[y * kBarWidth + x] = y < 4 ? rgb(245, 210, 120) : rgb(214, 170, 64);
            }
        }
    }
}

}  // namespace
}  // namespace basara2_splash

// app/main.cpp (patch 0005), at boot on the main thread: the picture for the
// framebuffer, or null for the console text.
extern "C" const uint32_t* WiinxBootSplash(uint32_t* width, uint32_t* height) {
    using namespace basara2_splash;
    std::lock_guard<std::mutex> lock(g_lock);
    if (!load_locked()) {
        return nullptr;
    }
    *width = kWidth;
    *height = kHeight;
    return g_pixels.data();
}

// basara2_bootstrap.cpp, game thread: the strap screen has finished. How long
// that took is the next boot's bar.
extern "C" void Basara2SplashStrapDone() {
    using namespace basara2_splash;
    int shown = 0;
    if (g_stage.compare_exchange_strong(shown, 1)) {
        const uint64_t now = now_ms();
        g_fadeFrom.store(now, std::memory_order_release);
        log_line("strap screen done at %llu ms: fading out", static_cast<unsigned long long>(now - g_bootMs));
        if (FILE* file = std::fopen(kTimePath, "w")) {
            std::fprintf(file, "%llu\n", static_cast<unsigned long long>(now - g_bootMs));
            std::fclose(file);
        }
    }
}

// whether the splash is on the screen (the renderer then presents by itself
// while the game does not)
extern "C" bool Basara2SplashShown() {
    return basara2_splash::g_stage.load(std::memory_order_acquire) != 2 && basara2_splash::g_loaded;
}

// The port menu's overlay hook (render thread), before its own pictures: the
// splash as the first picture, stretched, at `alpha` of 255, or false once it
// is gone.
extern "C" bool Basara2SplashOverlay(const uint32_t** pixels, uint32_t* width, uint32_t* height,
                                     uint32_t* version, uint32_t* alpha) {
    using namespace basara2_splash;
    if (g_stage.load(std::memory_order_acquire) == 2) {
        // (the picture freed once, here: the renderer has its own copy)
        static bool freed = false;
        if (!freed) {
            freed = true;
            std::lock_guard<std::mutex> lock(g_lock);
            std::vector<uint32_t>().swap(g_pixels);
        }
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (!load_locked()) {
            return false;
        }
    }
    if (g_stage.load(std::memory_order_acquire) == 0 && now_ms() - g_bootMs > kGiveUpMs) {
        log_line("no strap screen in %llu s: taken down", static_cast<unsigned long long>(kGiveUpMs / 1000));
        g_stage.store(2, std::memory_order_release);
        return false;
    }
    const uint32_t a = opacity();
    if (a == 0) {
        g_stage.store(2, std::memory_order_release);
        log_line("gone");
        return false;
    }
    *pixels = g_pixels.data();
    *width = kWidth;
    *height = kHeight;
    *version = 0x5A000001u;
    *alpha = a;
    return true;
}

// The loading bar under it (render thread): kBarWidth x kBarHeight, as
// opaque as the splash.
extern "C" bool Basara2SplashBar(const uint32_t** pixels, uint32_t* width, uint32_t* height, uint32_t* version,
                                 uint32_t* alpha) {
    using namespace basara2_splash;
    if (!g_loaded || g_stage.load(std::memory_order_acquire) == 2) {
        return false;
    }
    const uint32_t a = opacity();
    if (a == 0) {
        return false;
    }
    const uint32_t filled = (kBarWidth - 4) * progress() / 1000;
    if (filled != g_barFilled) {
        draw_bar(filled);
        g_barFilled = filled;
    }
    *pixels = g_bar;
    *width = kBarWidth;
    *height = kBarHeight;
    *version = 0x5B000000u | filled;
    *alpha = a;
    return true;
}

// basara2_portmenu.cpp's start menu, before the splash: the loading bar counts
// from when the game begins, not from when the program did.
extern "C" void Basara2SplashRestartClock() { basara2_splash::g_bootMs = basara2_splash::now_ms(); }
