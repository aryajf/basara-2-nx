// The start menu's music and its update check (basara2-nx), for
// basara2_portmenu.cpp's WiinxBootMenu - both run before the game, and both are
// gone before it starts.
//
// Music: main-menu.mp3 beside the NRO, decoded by mpg123 (portlibs) and played
// through audout (the game's own audio uses audren, later), looped, resampled
// to the output's rate.
//
// Update: the latest release of a GitHub repository (system/config/update.ini:
// `repo = owner/name`, `asset = basara2-nx.nro`, `token = ...` for a private
// one; this project's repository by default), through libcurl and mbedTLS
// with the certificates in system/cacert.pem (Mozilla's bundle, staged by
// tools/build-basara.sh) - no unverified download of a program. The asset is
// written beside the NRO as .new, checked against the size GitHub gives, and
// then takes the NRO's place (the old one kept as .old); the release's tag is
// kept in system/config/installed_release.txt to tell "already the latest".

#include "switch_layout.h"

#include <switch.h>

#include <curl/curl.h>
#include <mpg123.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

void SwitchBootLogExternal(const char* text) noexcept;

#ifndef WIINX_GAME_VERSION
#define WIINX_GAME_VERSION "0.1.1"  // (nro.ini's version, from cmake/game)
#endif

namespace basara2_startmenu {

void Log(const std::string& text) { SwitchBootLogExternal(("[start] " + text).c_str()); }

// ---------- music

struct Music {
    std::thread thread;
    std::atomic<bool> stop{false};
    bool running = false;
} g_music;

void MusicLoop(std::string path) {
    if (mpg123_init() != MPG123_OK) {
        Log("music: mpg123 would not start");
        return;
    }
    int error = 0;
    mpg123_handle* mh = mpg123_new(nullptr, &error);
    if (!mh) {
        Log("music: no decoder");
        return;
    }
    mpg123_format_none(mh);
    for (long rate : {8000L, 11025L, 12000L, 16000L, 22050L, 24000L, 32000L, 44100L, 48000L}) {
        mpg123_format(mh, rate, MPG123_STEREO, MPG123_ENC_SIGNED_16);
    }
    if (mpg123_open(mh, path.c_str()) != MPG123_OK) {
        Log("music: no " + path);
        mpg123_delete(mh);
        return;
    }
    long rate = 0;
    int channels = 0, encoding = 0;
    mpg123_getformat(mh, &rate, &channels, &encoding);

    if (R_FAILED(audoutInitialize())) {
        Log("music: audout would not start");
        mpg123_close(mh);
        mpg123_delete(mh);
        return;
    }
    audoutStartAudioOut();
    const uint32_t outRate = audoutGetSampleRate() ? audoutGetSampleRate() : 48000;
    char line[96];
    std::snprintf(line, sizeof(line), "music: %ld Hz to %u Hz", rate, outRate);
    Log(line);

    constexpr int kBuffers = 4;
    constexpr size_t kFrames = 2048;                                         // per buffer
    constexpr size_t kBytes = (kFrames * 4 + 0xFFF) & ~static_cast<size_t>(0xFFF);
    void* memory[kBuffers] = {};
    AudioOutBuffer buffers[kBuffers] = {};
    for (int i = 0; i < kBuffers; ++i) {
        memory[i] = aligned_alloc(0x1000, kBytes);
        std::memset(memory[i], 0, kBytes);
        buffers[i].buffer = memory[i];
        buffers[i].buffer_size = kBytes;
    }

    // decoded frames waiting for the resampler
    std::vector<int16_t> input;
    size_t inputAt = 0;
    double phase = 0.0;
    const double step = rate > 0 ? static_cast<double>(rate) / outRate : 1.0;
    std::vector<unsigned char> chunk(16384);
    const auto decode_more = [&]() -> bool {
        size_t done = 0;
        int rc = mpg123_read(mh, chunk.data(), chunk.size(), &done);
        if (rc == MPG123_DONE) {
            mpg123_seek(mh, 0, SEEK_SET);  // (looped)
            rc = mpg123_read(mh, chunk.data(), chunk.size(), &done);
        }
        if (rc != MPG123_OK && rc != MPG123_NEW_FORMAT && rc != MPG123_DONE) {
            return false;
        }
        input.erase(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(inputAt * 2));
        inputAt = 0;
        const int16_t* samples = reinterpret_cast<const int16_t*>(chunk.data());
        input.insert(input.end(), samples, samples + done / 2);
        return true;
    };
    const auto fill = [&](int16_t* out) -> bool {
        for (size_t f = 0; f < kFrames; ++f) {
            while (inputAt + 1 >= input.size() / 2) {
                if (!decode_more()) {
                    return false;
                }
            }
            const int16_t* a = &input[inputAt * 2];
            const int16_t* b = a + 2;
            for (int c = 0; c < 2; ++c) {
                const double v = (a[c] + (b[c] - a[c]) * phase) * 0.6;  // (a little under full volume)
                out[f * 2 + c] = static_cast<int16_t>(std::clamp(v, -32768.0, 32767.0));
            }
            phase += step;
            const size_t whole = static_cast<size_t>(phase);
            inputAt += whole;
            phase -= static_cast<double>(whole);
        }
        return true;
    };

    int queued = 0;
    bool ok = true;
    while (!g_music.stop.load(std::memory_order_relaxed) && ok) {
        AudioOutBuffer* slot = nullptr;
        if (queued < kBuffers) {
            slot = &buffers[queued++];
        } else {
            u32 count = 0;
            if (R_FAILED(audoutWaitPlayFinish(&slot, &count, 50'000'000ull)) || count == 0 || !slot) {
                continue;
            }
        }
        ok = fill(static_cast<int16_t*>(slot->buffer));
        slot->data_size = kFrames * 4;
        slot->data_offset = 0;
        armDCacheFlush(slot->buffer, kBytes);
        audoutAppendAudioOutBuffer(slot);
    }
    audoutStopAudioOut();
    audoutExit();
    for (void* m : memory) {
        std::free(m);
    }
    mpg123_close(mh);
    mpg123_delete(mh);
    Log(ok ? "music: stopped" : "music: the file could not be decoded");
}

// ---------- update

struct Update {
    std::mutex lock;
    int state = 0;  // Basara2UpdateState
    std::string tag, error;
    uint32_t percent = 0;
    std::thread thread;
    bool started = false;
} g_update;

void SetState(int state, const std::string& tag = {}, const std::string& error = {}) {
    std::lock_guard<std::mutex> held(g_update.lock);
    g_update.state = state;
    if (!tag.empty()) {
        g_update.tag = tag;
    }
    g_update.error = error;
}

std::string Trim(const std::string& text) {
    const size_t a = text.find_first_not_of(" \t\r\n");
    const size_t b = text.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string{} : text.substr(a, b - a + 1);
}

struct Config {
    std::string repo = "aryajf/basara-2-nx";
    std::string asset = "basara2-nx.nro";
    std::string token;
};

Config ReadConfig() {
    Config config;
    if (FILE* file = std::fopen(WIINX_CONFIG_PATH("update.ini"), "r")) {
        char line[512];
        while (std::fgets(line, sizeof(line), file)) {
            const std::string text = line;
            const size_t eq = text.find('=');
            if (text.empty() || text[0] == '#' || eq == std::string::npos) {
                continue;
            }
            const std::string key = Trim(text.substr(0, eq)), value = Trim(text.substr(eq + 1));
            if (key == "repo" && !value.empty()) {
                config.repo = value;
            } else if (key == "asset" && !value.empty()) {
                config.asset = value;
            } else if (key == "token") {
                config.token = value;
            }
        }
        std::fclose(file);
    }
    return config;
}

// a JSON string or number value after `"key"` from `from` on (GitHub's own
// JSON: no escapes in the values read here)
std::string JsonValue(const std::string& json, const std::string& key, size_t from, size_t* at = nullptr) {
    const std::string quoted = "\"" + key + "\"";
    size_t p = json.find(quoted, from);
    if (p == std::string::npos) {
        return {};
    }
    if (at) {
        *at = p;
    }
    p += quoted.size();
    while (p < json.size() && (json[p] == ' ' || json[p] == ':')) {
        ++p;
    }
    if (p < json.size() && json[p] == '"') {
        const size_t end = json.find('"', p + 1);
        return end == std::string::npos ? std::string{} : json.substr(p + 1, end - p - 1);
    }
    size_t end = p;
    while (end < json.size() && json[end] != ',' && json[end] != '}') {
        ++end;
    }
    return Trim(json.substr(p, end - p));
}

size_t ToString(char* data, size_t size, size_t count, void* user) {
    static_cast<std::string*>(user)->append(data, size * count);
    return size * count;
}

size_t ToFile(char* data, size_t size, size_t count, void* user) {
    return std::fwrite(data, size, count, static_cast<FILE*>(user)) * size;
}

int Progress(void*, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
    if (total > 0) {
        std::lock_guard<std::mutex> held(g_update.lock);
        g_update.percent = static_cast<uint32_t>(now * 100 / total);
    }
    return 0;
}

CURL* Request(const std::string& url, const Config& config, curl_slist** headers, bool binary) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        return nullptr;
    }
    *headers = curl_slist_append(nullptr, "User-Agent: basara2-nx-updater");
    *headers = curl_slist_append(*headers, binary ? "Accept: application/octet-stream" : "Accept: application/vnd.github+json");
    if (!config.token.empty()) {
        *headers = curl_slist_append(*headers, ("Authorization: Bearer " + config.token).c_str());
    }
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, *headers);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);  // (the asset redirects to GitHub's storage; no token sent there)
    curl_easy_setopt(curl, CURLOPT_CAINFO, WIINX_GAME_PATH("system/cacert.pem"));
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    return curl;
}

void UpdateRun() {
    SetState(1);
    if (FILE* ca = std::fopen(WIINX_GAME_PATH("system/cacert.pem"), "r")) {
        std::fclose(ca);
    } else {
        SetState(6, {}, "system/cacert.pem missing");
        return;
    }
    bool sockets = R_SUCCEEDED(socketInitializeDefault());
    bool online = false;
    if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        NifmInternetConnectionType type;
        u32 strength = 0;
        NifmInternetConnectionStatus status;
        online = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) &&
                 status == NifmInternetConnectionStatus_Connected;
        nifmExit();
    }
    if (!online) {
        SetState(7);
        if (sockets) {
            socketExit();
        }
        return;
    }
    curl_global_init(CURL_GLOBAL_DEFAULT);
    const Config config = ReadConfig();
    std::string json;
    curl_slist* headers = nullptr;
    // (the newest release, prereleases too: /releases/latest leaves those out
    // and answers 404 when there is no other - testing run 23)
    CURL* curl = Request("https://api.github.com/repos/" + config.repo + "/releases?per_page=1", config, &headers, false);
    CURLcode rc = CURLE_FAILED_INIT;
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ToString);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &json);
        rc = curl_easy_perform(curl);
        curl_easy_cleanup(curl);
    }
    curl_slist_free_all(headers);
    const auto finish = [&] {
        curl_global_cleanup();
        if (sockets) {
            socketExit();
        }
    };
    if (rc != CURLE_OK) {
        Log(std::string("update: release query failed: ") + curl_easy_strerror(rc));
        SetState(6, {}, curl_easy_strerror(rc));
        finish();
        return;
    }
    const std::string tag = JsonValue(json, "tag_name", 0);
    std::string installed, installedAsset;  // (the tag, and the asset's url: a release rebuilt under its tag)
    if (FILE* file = std::fopen(WIINX_CONFIG_PATH("installed_release.txt"), "r")) {
        char line[256] = {};
        if (std::fgets(line, sizeof(line), file)) {
            installed = Trim(line);
        }
        if (std::fgets(line, sizeof(line), file)) {
            installedAsset = Trim(line);
        }
        std::fclose(file);
    }
    // the asset: its API url (just before its name) and its size (after)
    size_t nameAt = std::string::npos;
    const size_t assets = json.find("\"assets\"");
    std::string url, size;
    for (size_t from = assets; assets != std::string::npos;) {
        size_t at = 0;
        const std::string name = JsonValue(json, "name", from, &at);
        if (name.empty()) {
            break;
        }
        if (name == config.asset) {
            nameAt = at;
            break;
        }
        from = at + 1;
    }
    if (nameAt != std::string::npos) {
        const size_t urlAt = json.rfind("\"url\"", nameAt);
        if (urlAt != std::string::npos && urlAt > assets) {
            url = JsonValue(json, "url", urlAt);
        }
        size = JsonValue(json, "size", nameAt);
    }
    if (url.empty()) {
        Log("update: release " + tag + " of " + config.repo + " has no " + config.asset);
        SetState(3, tag);
        finish();
        return;
    }
    // the running NRO's own version against the tag ("v0.1.0" or "0.1.0"),
    // or the release last installed here
    const std::string bare = !tag.empty() && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
    if ((!installed.empty() && installed == tag && (installedAsset.empty() || installedAsset == url)) || (installed.empty() && bare == WIINX_GAME_VERSION)) {
        SetState(2, tag);
        finish();
        return;
    }
    SetState(4, tag);
    const std::string nro = WIINX_GAME_PATH(WIINX_GAME_DIR ".nro");
    const std::string fresh = nro + ".new", old = nro + ".old";
    FILE* out = std::fopen(fresh.c_str(), "wb");
    if (!out) {
        SetState(6, tag, "cannot write " + fresh);
        finish();
        return;
    }
    headers = nullptr;
    curl = Request(url, config, &headers, true);
    rc = CURLE_FAILED_INIT;
    if (curl) {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ToFile);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Progress);
        rc = curl_easy_perform(curl);
        curl_easy_cleanup(curl);
    }
    curl_slist_free_all(headers);
    const long written = std::ftell(out);
    std::fclose(out);
    const long expected = std::atol(size.c_str());
    if (rc != CURLE_OK || written <= 0 || (expected > 0 && written != expected)) {
        std::remove(fresh.c_str());
        SetState(6, tag, rc != CURLE_OK ? curl_easy_strerror(rc) : "size mismatch");
        finish();
        return;
    }
    std::remove(old.c_str());
    std::rename(nro.c_str(), old.c_str());
    if (std::rename(fresh.c_str(), nro.c_str()) != 0) {
        std::rename(old.c_str(), nro.c_str());
        SetState(6, tag, "cannot replace the NRO");
        finish();
        return;
    }
    if (FILE* file = std::fopen(WIINX_CONFIG_PATH("installed_release.txt"), "w")) {
        std::fprintf(file, "%s\n%s\n", tag.c_str(), url.c_str());
        std::fclose(file);
    }
    Log("update: " + config.repo + " " + tag + " installed (" + std::to_string(written) + " bytes)");
    SetState(5, tag);
    finish();
}

}  // namespace basara2_startmenu

extern "C" void Basara2MenuMusicStart(const char* path) {
    using namespace basara2_startmenu;
    if (g_music.running) {
        return;
    }
    g_music.stop.store(false);
    g_music.thread = std::thread(MusicLoop, std::string(path));
    g_music.running = true;
}

extern "C" void Basara2MenuMusicStop() {
    using namespace basara2_startmenu;
    if (!g_music.running) {
        return;
    }
    g_music.stop.store(true);
    g_music.thread.join();
    g_music.running = false;
}

// 0 idle, 1 checking, 2 the latest already, 3 the release has no NRO,
// 4 downloading (`percent`), 5 installed, 6 failed (`error`), 7 offline
extern "C" int Basara2UpdateState(char* tag, size_t tagSize, char* error, size_t errorSize, uint32_t* percent) {
    using namespace basara2_startmenu;
    std::lock_guard<std::mutex> held(g_update.lock);
    std::snprintf(tag, tagSize, "%s", g_update.tag.c_str());
    std::snprintf(error, errorSize, "%s", g_update.error.c_str());
    *percent = g_update.percent;
    return g_update.state;
}

extern "C" bool Basara2UpdateStart() {
    using namespace basara2_startmenu;
    {
        std::lock_guard<std::mutex> held(g_update.lock);
        if (g_update.state == 1 || g_update.state == 4) {
            return false;
        }
        g_update.state = 1;
        g_update.percent = 0;
    }
    if (g_update.started) {
        g_update.thread.join();
    }
    g_update.thread = std::thread(UpdateRun);
    g_update.started = true;
    return true;
}

extern "C" bool Basara2UpdateBusy() {
    using namespace basara2_startmenu;
    std::lock_guard<std::mutex> held(g_update.lock);
    return g_update.state == 1 || g_update.state == 4;
}

extern "C" void Basara2UpdateFinish() {
    using namespace basara2_startmenu;
    if (g_update.started) {
        g_update.thread.join();
        g_update.started = false;
    }
}
