// Heap diagnostics (and a guarded repair) for basara2-nx on Switch.
//
// First hardware run (2026-12-12): a Data Abort in libnx itself, before any
// game code - RuntimeMain -> consoleInit -> nvInitialize -> tmemCreate ->
// memset - on the first byte of an 8 MiB block memalign had just returned
// (0x5f2bf3000). The allocator handed out heap that was not mapped RW.
//
// This file replaces libnx's weak __libnx_initheap. Before anything is
// allocated it walks the heap range hbloader hands over (svcQueryMemory) and
// records every piece that is not plain RW heap. If the only problem is an
// unmapped tail (the process heap ended before the range does), it grows the
// heap back over it; otherwise it gives newlib the largest clean run. The
// findings go to logs/heap.log, written at static-init time and again around
// consoleInit (WiinxEarlyHeapCheck, called by libdol-nx's main.cpp when a
// game defines it).
#if defined(__SWITCH__)

#include <switch.h>

#include <malloc.h>
#include <sys/stat.h>

#include <cstdint>
#include <cstdio>

#ifndef WIINX_GAME_SHELF
#define WIINX_GAME_SHELF "games"
#endif
#ifndef WIINX_GAME_DIR
#define WIINX_GAME_DIR "basara2-nx"
#endif

extern "C" {
extern char* fake_heap_start;
extern char* fake_heap_end;
}

namespace {

// (the game's one folder, sdmc:/switch/<game>/: switch_layout.h; this runs at
// static-init time, before that header's folders are made)
constexpr const char* kGameRoot = "sdmc:/switch/" WIINX_GAME_DIR;
constexpr const char* kLogDir = "sdmc:/switch/" WIINX_GAME_DIR "/logs";
constexpr const char* kLogPath = "sdmc:/switch/" WIINX_GAME_DIR "/logs/heap.log";
constexpr int kMaxRegions = 48;

struct Region {
    uint64_t addr;
    uint64_t size;
    uint32_t type;
    uint32_t attr;
    uint32_t perm;
};

struct ScanResult {
    Region bad[kMaxRegions];
    int badCount;       // stored entries (capped)
    int badTotal;       // all non-clean pieces seen
    uint64_t bestAddr;  // largest clean run
    uint64_t bestSize;
    uint64_t cleanTotal;
};

// Everything here is plain data in .bss: __libnx_initheap runs before the C++
// runtime, so nothing may allocate or construct.
ScanResult g_entryScan;
ScanResult g_afterRepairScan;
uint64_t g_ovAddr, g_ovSize, g_useAddr, g_useSize;
bool g_hasOverride;
bool g_triedGrow;
Result g_growRc;
uint64_t g_growBase, g_growSize;
uint64_t g_memTotal, g_memUsed;
uint64_t g_heapRegAddr, g_heapRegSize, g_aliasAddr, g_aliasSize;
uint64_t g_aslrAddr, g_aslrSize, g_stackAddr, g_stackSize;

bool IsClean(const MemoryInfo& info) {
    return (info.type & 0xFF) == MemType_Heap && (info.perm & Perm_Rw) == Perm_Rw && info.attr == 0;
}

void Scan(uint64_t begin, uint64_t end, ScanResult* out) {
    out->badCount = 0;
    out->badTotal = 0;
    out->bestAddr = 0;
    out->bestSize = 0;
    out->cleanTotal = 0;
    uint64_t cur = begin;
    uint64_t runStart = 0;
    bool inRun = false;
    while (cur < end) {
        MemoryInfo info{};
        u32 pageInfo = 0;
        if (R_FAILED(svcQueryMemory(&info, &pageInfo, cur))) {
            break;
        }
        uint64_t regionEnd = info.addr + info.size;
        if (regionEnd > end || regionEnd <= cur) {
            regionEnd = end;
        }
        if (IsClean(info)) {
            out->cleanTotal += regionEnd - cur;
            if (!inRun) {
                runStart = cur;
                inRun = true;
            }
        } else {
            if (out->badCount < kMaxRegions) {
                out->bad[out->badCount++] = Region{cur, regionEnd - cur, info.type, info.attr, info.perm};
            }
            out->badTotal++;
            if (inRun && cur - runStart > out->bestSize) {
                out->bestAddr = runStart;
                out->bestSize = cur - runStart;
            }
            inRun = false;
        }
        cur = regionEnd;
    }
    if (inRun && end - runStart > out->bestSize) {
        out->bestAddr = runStart;
        out->bestSize = end - runStart;
    }
}

void QueryLayout() {
    svcGetInfo(&g_memTotal, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_memUsed, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_heapRegAddr, InfoType_HeapRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_heapRegSize, InfoType_HeapRegionSize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_aliasAddr, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_aliasSize, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_aslrAddr, InfoType_AslrRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_aslrSize, InfoType_AslrRegionSize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_stackAddr, InfoType_StackRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&g_stackSize, InfoType_StackRegionSize, CUR_PROCESS_HANDLE, 0);
}

void WriteScan(FILE* f, const char* label, const ScanResult& scan) {
    std::fprintf(f, "%s: clean %llu MiB, largest clean run 0x%llx +0x%llx (%llu MiB), %d bad piece(s)\n", label,
                 (unsigned long long)(scan.cleanTotal >> 20), (unsigned long long)scan.bestAddr,
                 (unsigned long long)scan.bestSize, (unsigned long long)(scan.bestSize >> 20), scan.badTotal);
    for (int i = 0; i < scan.badCount; ++i) {
        const Region& r = scan.bad[i];
        std::fprintf(f, "  bad 0x%llx +0x%llx (%llu KiB) type=0x%x attr=0x%x perm=0x%x\n",
                     (unsigned long long)r.addr, (unsigned long long)r.size, (unsigned long long)(r.size >> 10),
                     r.type, r.attr, r.perm);
    }
}

FILE* OpenLog(const char* mode) {
    mkdir("sdmc:/switch", 0777);
    mkdir(kGameRoot, 0777);
    mkdir(kLogDir, 0777);
    return std::fopen(kLogPath, mode);
}

void WriteEntryReport() {
    FILE* f = OpenLog("w");
    if (f == nullptr) {
        return;
    }
    std::fprintf(f, "== basara2-nx heap report (static init)\n");
    std::fprintf(f, "memory: total %llu MiB, used at entry %llu MiB\n", (unsigned long long)(g_memTotal >> 20),
                 (unsigned long long)(g_memUsed >> 20));
    std::fprintf(f, "regions: heap 0x%llx +0x%llx, alias 0x%llx +0x%llx, aslr 0x%llx +0x%llx, stack 0x%llx +0x%llx\n",
                 (unsigned long long)g_heapRegAddr, (unsigned long long)g_heapRegSize,
                 (unsigned long long)g_aliasAddr, (unsigned long long)g_aliasSize, (unsigned long long)g_aslrAddr,
                 (unsigned long long)g_aslrSize, (unsigned long long)g_stackAddr, (unsigned long long)g_stackSize);
    std::fprintf(f, "heap from %s: 0x%llx +0x%llx (%llu MiB)\n", g_hasOverride ? "loader override" : "svcSetHeapSize",
                 (unsigned long long)g_ovAddr, (unsigned long long)g_ovSize, (unsigned long long)(g_ovSize >> 20));
    WriteScan(f, "entry scan", g_entryScan);
    if (g_triedGrow) {
        std::fprintf(f, "grow: svcSetHeapSize(0x%llx) rc=0x%x base=0x%llx\n", (unsigned long long)g_growSize,
                     (unsigned)g_growRc, (unsigned long long)g_growBase);
        WriteScan(f, "after grow", g_afterRepairScan);
    }
    std::fprintf(f, "newlib heap set to 0x%llx +0x%llx (%llu MiB)%s\n", (unsigned long long)g_useAddr,
                 (unsigned long long)g_useSize, (unsigned long long)(g_useSize >> 20),
                 (g_useAddr == g_ovAddr && g_useSize == g_ovSize) ? " (unchanged)" : " (REPAIRED)");
    std::fclose(f);
}

struct EntryReport {
    EntryReport() { WriteEntryReport(); }
};
EntryReport g_entryReport __attribute__((init_priority(101)));

}  // namespace

extern "C" void __libnx_initheap(void) {
    QueryLayout();
    void* addr = nullptr;
    size_t size = 0;
    if (envHasHeapOverride()) {
        g_hasOverride = true;
        addr = envGetHeapOverrideAddr();
        size = envGetHeapOverrideSize();
    } else {
        // libnx's own default (nx/source/runtime/init.c).
        if (g_memTotal > g_memUsed + 0x200000) {
            size = (g_memTotal - g_memUsed - 0x200000) & ~0x1FFFFFull;
        }
        if (size == 0) {
            size = 0x2000000 * 16;
        }
        if (R_FAILED(svcSetHeapSize(&addr, size))) {
            diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));
        }
    }
    g_ovAddr = reinterpret_cast<uint64_t>(addr);
    g_ovSize = size;

    const uint64_t end = g_ovAddr + g_ovSize;
    Scan(g_ovAddr, end, &g_entryScan);
    const ScanResult* chosen = &g_entryScan;

    // Repair 1: the range runs past the end of the process heap (an unmapped
    // tail and nothing else wrong). Grow the heap back over it - growing only:
    // the size asked for is larger than the heap that is there.
    if (g_hasOverride && g_entryScan.badTotal == 1 && g_entryScan.badCount == 1) {
        const Region& tail = g_entryScan.bad[0];
        if ((tail.type & 0xFF) == MemType_Unmapped && tail.addr + tail.size == end && g_heapRegAddr != 0 &&
            g_heapRegAddr <= g_ovAddr && end <= g_heapRegAddr + g_heapRegSize) {
            void* base = nullptr;
            g_growSize = ((end - g_heapRegAddr) + 0x1FFFFF) & ~0x1FFFFFull;
            g_triedGrow = true;
            g_growRc = svcSetHeapSize(&base, g_growSize);
            g_growBase = reinterpret_cast<uint64_t>(base);
            Scan(g_ovAddr, end, &g_afterRepairScan);
            chosen = &g_afterRepairScan;
        }
    }

    // Repair 2: whatever is left, use the largest clean run only.
    if (chosen->badTotal == 0 || chosen->bestSize == 0) {
        g_useAddr = g_ovAddr;
        g_useSize = g_ovSize;
    } else {
        g_useAddr = chosen->bestAddr;
        g_useSize = chosen->bestSize;
    }
    fake_heap_start = reinterpret_cast<char*>(g_useAddr);
    fake_heap_end = reinterpret_cast<char*>(g_useAddr + g_useSize);
}

// Called by libdol-nx's main.cpp around consoleInit (weak there).
extern "C" void WiinxEarlyHeapCheck(const char* stage) {
    FILE* f = OpenLog("a");
    if (f == nullptr) {
        return;
    }
    uint64_t used = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    const struct mallinfo mi = mallinfo();
    std::fprintf(f, "== %s: process used %llu MiB, newlib arena %llu KiB in use %llu KiB, heap 0x%llx..0x%llx\n", stage,
                 (unsigned long long)(used >> 20), (unsigned long long)(mi.arena >> 10),
                 (unsigned long long)(mi.uordblks >> 10), (unsigned long long)(uintptr_t)fake_heap_start,
                 (unsigned long long)(uintptr_t)fake_heap_end);
    ScanResult* scan = &g_afterRepairScan;  // reused: static init is over
    Scan(reinterpret_cast<uint64_t>(fake_heap_start), reinterpret_cast<uint64_t>(fake_heap_end), scan);
    WriteScan(f, "  heap scan", *scan);
    // On the card before the probe: if the probe itself faults, this is what is left.
    std::fclose(f);

    // The allocation that crashed: 8 MiB, page aligned. Look at its pages, do
    // not touch them; a block that would fault is not freed either (free writes
    // a boundary tag inside it).
    void* probe = memalign(0x1000, 8 * 1024 * 1024);
    char line[256];
    bool ok = false;
    if (probe == nullptr) {
        std::snprintf(line, sizeof(line), "  probe memalign(8 MiB): NULL (out of heap)\n");
    } else {
        const uint64_t p = reinterpret_cast<uint64_t>(probe);
        MemoryInfo first{};
        MemoryInfo last{};
        u32 pageInfo = 0;
        const Result rc = svcQueryMemory(&first, &pageInfo, p);
        svcQueryMemory(&last, &pageInfo, p + 8 * 1024 * 1024 - 1);
        ok = IsClean(first) && IsClean(last) && first.addr + first.size >= p + 8 * 1024 * 1024;
        std::snprintf(line, sizeof(line),
                      "  probe memalign(8 MiB) = 0x%llx: first page type=0x%x perm=0x%x attr=0x%x (rc 0x%x), "
                      "last page type=0x%x perm=0x%x attr=0x%x -> %s\n",
                      (unsigned long long)p, first.type, first.perm, first.attr, (unsigned)rc, last.type,
                      last.perm, last.attr, ok ? "OK" : "WOULD FAULT");
    }
    if (FILE* again = std::fopen(kLogPath, "a")) {
        std::fputs(line, again);
        std::fclose(again);
    }
    if (probe != nullptr && ok) {
        free(probe);
    }
}

#endif  // __SWITCH__
