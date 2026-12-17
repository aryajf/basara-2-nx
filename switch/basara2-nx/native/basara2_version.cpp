// Two versions of the game in one NRO (v0.2.0): the original disc in disc/ and
// the Indonesian translation in disc2/, chosen in the start menu. The
// translation's main.dol has the same code - only its data differs (the title
// of the save data) - so the same translated code runs both: the disc folder is
// switched (WiinxDiscDirName, runtime_config.h) and the disc's own data
// sections are put over the built-in ones (WiinxAfterDataSections,
// system_bridge.cpp). The save data is the same NAND folder for both (the same
// game id), so a save made in one is read by the other.

#include "switch_layout.h"
#include "memory.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

void SwitchBootLogExternal(const char* text) noexcept;  // (app/main.cpp) boot.log

namespace basara2_version {
namespace {

std::atomic<int> g_version{0};  // 0 the original, 1 the Indonesian translation

// FNV-1a (8 bytes a step) over the code sections of both discs' main.dol: the
// code the translator made this NRO from. Another code and nothing would run.
constexpr uint64_t kCodeHash = 0x332c83583dd12231ull;

const char* folder(int version) { return version == 1 ? "disc2" : "disc"; }

std::string path(int version, const char* file) {
    return std::string(SwitchLayout::kGameDir) + "/" + folder(version) + "/" + file;
}

std::vector<uint8_t> read(const std::string& name) {
    std::vector<uint8_t> data;
    if (FILE* file = std::fopen(name.c_str(), "rb")) {
        std::fseek(file, 0, SEEK_END);
        const long size = std::ftell(file);
        std::fseek(file, 0, SEEK_SET);
        if (size > 0 && size < 32 * 1024 * 1024) {
            data.resize(static_cast<size_t>(size));
            if (std::fread(data.data(), 1, data.size(), file) != data.size()) {
                data.clear();
            }
        }
        std::fclose(file);
    }
    return data;
}

bool exists(const std::string& name) {
    if (FILE* file = std::fopen(name.c_str(), "rb")) {
        std::fclose(file);
        return true;
    }
    return false;
}

uint32_t be32(const std::vector<uint8_t>& d, size_t at) {
    return uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3];
}

// a DOL's section i (0..6 code, 7..17 data): file offset, address, size
struct Section {
    uint32_t offset, address, size;
};

bool section(const std::vector<uint8_t>& dol, int i, Section* out) {
    if (dol.size() < 0x100) {
        return false;
    }
    *out = {be32(dol, i * 4), be32(dol, 0x48 + i * 4), be32(dol, 0x90 + i * 4)};
    return out->size == 0 || (out->offset <= dol.size() && out->size <= dol.size() - out->offset);
}

bool code_matches(const std::vector<uint8_t>& dol) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (int i = 0; i < 7; ++i) {
        Section s{};
        if (!section(dol, i, &s)) {
            return false;
        }
        for (uint32_t k = 0; k < s.size; k += 8) {
            uint64_t word = 0;
            std::memcpy(&word, dol.data() + s.offset + k, s.size - k < 8 ? s.size - k : 8);
            h = (h ^ word) * 0x100000001b3ull;
        }
    }
    return h == kCodeHash;
}

}  // namespace
}  // namespace basara2_version

// (basara2_portmenu.cpp) whether that version's folder holds the game: the
// disc's header, its file table, the main data file and code this NRO runs
extern "C" bool Basara2DiscAvailable(int version) {
    using namespace basara2_version;
    char id[6] = {};
    if (FILE* file = std::fopen(path(version, "sys/boot.bin").c_str(), "rb")) {
        const size_t got = std::fread(id, 1, sizeof(id), file);
        std::fclose(file);
        if (got != sizeof(id) || std::memcmp(id, "RBSJ08", 6) != 0) {
            return false;
        }
    } else {
        return false;
    }
    return exists(path(version, "sys/fst.bin")) && exists(path(version, "files/linkData.afs")) &&
           code_matches(read(path(version, "sys/main.dol")));
}

extern "C" void Basara2SelectVersion(int version) {
    basara2_version::g_version.store(version == 1 ? 1 : 0);
    SwitchBootLogExternal(version == 1 ? "[version] Indonesia (disc2/)" : "[version] original (disc/)");
}

// runtime_config.h (patch 0005): the disc folder beside the NRO, or null for
// the usual one
extern "C" const char* WiinxDiscDirName() {
    return basara2_version::g_version.load() == 1 ? "disc2" : nullptr;
}

// system_bridge.cpp (patch 0005), once the built-in data sections are in guest
// memory: the translation's own over them
extern "C" void WiinxAfterDataSections() {
    using namespace basara2_version;
    if (g_version.load() != 1) {
        return;
    }
    const std::vector<uint8_t> dol = read(path(1, "sys/main.dol"));
    uint32_t written = 0;
    for (int i = 7; i < 18; ++i) {
        Section s{};
        if (!section(dol, i, &s)) {
            SwitchBootLogExternal("[version] disc2/sys/main.dol unreadable: the original's text stays");
            return;
        }
        for (uint32_t k = 0; k < s.size; ++k) {
            Memory::Write8(s.address + k, dol[s.offset + k]);
        }
        written += s.size;
    }
    char line[96];
    std::snprintf(line, sizeof(line), "[version] disc2 data sections applied (%u bytes)", written);
    SwitchBootLogExternal(line);
}
