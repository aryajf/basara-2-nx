// The movie player's colour conversion in basara2-nx (Sengoku Basara 2
// Heroes, RBSJ08), native. 0x80407CD4 was 37.5% of the game thread while a
// movie played (testing run 21: the opening and the map screen, the game
// thread 100% busy at 49-55 fps).
//
// It turns a decoded YUV 4:2:0 frame into a GX RGBA8 texture (4x4 tiles of
// 64 bytes: the 16 texels' A,R pairs, then their G,B pairs) through five
// tables of 256 floats at 0x806287C0:
//
//   T0[y]  luma          R = T0[y] + T3[v]
//   T1[u]  G from u      G = T0[y] + (T4[v] + T1[u])
//   T2[u]  B from u      B = T0[y] + T2[u]
//   T3[v]  R from v      A = the float at 0x804A4E48
//   T4[v]  G from v
//
// each stored as u8 through GQR4, which it sets to 0x00040004 for the call
// (and keeps the old value at table + 5120): clamped to 0..255 and truncated.
// The sums are the original's paired-single adds, in its order, so the
// texels are the same bits.
//
//   r3  the source: +0 Y, +4 u (Cb), +8 v (Cr), +12 the Y pitch and width
//       (A), +16 the chroma pitch (D)
//   r4  the texture: +0 its address, +8 the height (B), +12 its width (C)
//
// A tile row is four Y rows (row 1 at + (A & ~3), row 2 at + (2A & ~7), row 3
// at row 2 + (A & ~3); the next tile row at + (4A & ~15)) and two chroma rows
// (the second at + (D & ~1), the next pair at + (2D & ~3)); two chroma
// samples (a halfword) cover a tile's four columns. A / 4 tiles a row, then
// (C - A) / 4 tiles skipped; B / 4 tile rows.
//
// No #if around the registration: the translator reads it (see
// basara2_gxbreakpt.cpp), and a new one needs a translate.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace basara2_movie {

constexpr uint32_t kTables = 0x806287C0u;
constexpr uint32_t kAlpha = 0x804A4E48u;
constexpr uint32_t kSavedGqr = 5120;

// psq_st through GQR4 = u8, scale 0 (the runtime's PpcScaleAndClampPsqInline)
inline uint8_t ToU8(float value) {
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 255.0f));
}

// A guest row as host memory (one 1 MiB page), or null: Memory:: then.
inline const uint8_t* ReadRow(uint32_t addr, uint32_t length) {
    return length == 0 ? nullptr : MemoryInline::ResolveRangeHost(addr, 0, length, true, false);
}

inline uint8_t* WriteRow(uint32_t addr, uint32_t length) {
    return length == 0 ? nullptr : MemoryInline::ResolveRangeHost(addr, 0, length, false, true);
}

inline uint8_t ByteAt(const uint8_t* host, uint32_t addr, uint32_t offset) {
    return host != nullptr ? host[offset] : Memory::Read8(addr + offset);
}

inline uint16_t HalfAt(const uint8_t* host, uint32_t addr, uint32_t offset) {
    return host != nullptr ? static_cast<uint16_t>(host[offset] << 8 | host[offset + 1]) : Memory::Read16(addr + offset);
}

inline void PutPair(uint8_t* host, uint32_t addr, uint32_t offset, uint8_t first, uint8_t second) {
    if (host != nullptr) {
        host[offset] = first;
        host[offset + 1] = second;
    } else {
        Memory::Write8(addr + offset, first);
        Memory::Write8(addr + offset + 1, second);
    }
}

// (srawi + addze: a signed divide by 4, rounded toward zero)
inline int32_t Quarter(uint32_t value) { return static_cast<int32_t>(value) / 4; }

}  // namespace basara2_movie

// 0x80407CD4: r3 source, r4 texture (see above).
extern "C" void Basara2_MovieYuvToRgba(CpuContext* ctx) {
    using namespace basara2_movie;
    const uint32_t src = ctx->gpr[3], dstInfo = ctx->gpr[4];

    // GQR4 kept at table + 5120 (and set back at the end: unchanged)
    Memory::Write32(kTables + kSavedGqr, ctx->gqr[4]);

    float t[5][256];
    for (int table = 0; table < 5; ++table) {
        const uint32_t at = kTables + 1024u * static_cast<uint32_t>(table);
        const uint8_t* host = ReadRow(at, 1024);
        for (int i = 0; i < 256; ++i) {
            uint32_t bits;
            if (host != nullptr) {
                bits = static_cast<uint32_t>(host[4 * i]) << 24 | static_cast<uint32_t>(host[4 * i + 1]) << 16 |
                       static_cast<uint32_t>(host[4 * i + 2]) << 8 | host[4 * i + 3];
            } else {
                bits = Memory::Read32(at + 4u * static_cast<uint32_t>(i));
            }
            std::memcpy(&t[table][i], &bits, 4);
        }
    }
    // (T0 luma, T1 G from u, T2 B from u, T3 R from v, T4 G from v)
    const float* tY = t[0];
    const float* tGu = t[1];
    const float* tBu = t[2];
    const float* tRv = t[3];
    const float* tGv = t[4];
    const uint8_t alpha = ToU8(Memory::ReadFloat32(kAlpha));

    uint32_t yRow = Memory::Read32(src + 0);
    uint32_t uRow = Memory::Read32(src + 4);
    uint32_t vRow = Memory::Read32(src + 8);
    const uint32_t a = Memory::Read32(src + 12);
    const uint32_t d = Memory::Read32(src + 16);
    uint32_t dst = Memory::Read32(dstInfo + 0);
    const uint32_t b = Memory::Read32(dstInfo + 8);
    const uint32_t c = Memory::Read32(dstInfo + 12);

    const int32_t tilesPerRow = Quarter(a);
    const int32_t tileRows = Quarter(b);
    const uint32_t row1 = a & ~3u, row2 = (a << 1) & ~7u;
    const uint32_t nextYRows = ((a << 2) & ~15u) - (a & ~3u);  // after the row's columns
    const uint32_t chromaRow2 = d & ~1u, nextChroma = (d << 1) & ~3u;
    const uint32_t skip = static_cast<uint32_t>(Quarter(c - a)) << 6;

    for (int32_t ty = 0; ty < tileRows; ++ty) {
        if (tilesPerRow > 0) {
            const uint32_t columns = static_cast<uint32_t>(tilesPerRow);
            const uint32_t y0 = yRow, y1 = yRow + row1, y2 = yRow + row2, y3 = yRow + row2 + row1;
            const uint8_t* hy[4] = {ReadRow(y0, columns * 4), ReadRow(y1, columns * 4), ReadRow(y2, columns * 4),
                                    ReadRow(y3, columns * 4)};
            const uint32_t ya[4] = {y0, y1, y2, y3};
            const uint32_t u0 = uRow, v0 = vRow, u1 = uRow + chromaRow2, v1 = vRow + chromaRow2;
            const uint8_t* hu[2] = {ReadRow(u0, columns * 2), ReadRow(u1, columns * 2)};
            const uint8_t* hv[2] = {ReadRow(v0, columns * 2), ReadRow(v1, columns * 2)};
            const uint32_t ua[2] = {u0, u1}, va[2] = {v0, v1};
            uint8_t* out = WriteRow(dst, columns * 64);
            for (uint32_t tx = 0; tx < columns; ++tx) {
                uint8_t* tile = out != nullptr ? out + tx * 64 : nullptr;
                const uint32_t tileAddr = dst + tx * 64;
                for (uint32_t r = 0; r < 4; ++r) {
                    const uint32_t pair = r >> 1;  // (rows 0-1: chroma row 0; 2-3: row 1)
                    const uint16_t us = HalfAt(hu[pair], ua[pair], tx * 2);
                    const uint16_t vs = HalfAt(hv[pair], va[pair], tx * 2);
                    for (uint32_t x = 0; x < 4; ++x) {
                        const uint32_t sample = x >> 1;  // (columns 0-1: the first; 2-3: the second)
                        const uint8_t u = static_cast<uint8_t>(sample == 0 ? us >> 8 : us);
                        const uint8_t v = static_cast<uint8_t>(sample == 0 ? vs >> 8 : vs);
                        const float luma = tY[ByteAt(hy[r], ya[r], tx * 4 + x)];
                        const float red = luma + tRv[v];
                        const float green = luma + (tGv[v] + tGu[u]);
                        const float blue = luma + tBu[u];
                        const uint32_t texel = r * 4 + x;
                        PutPair(tile, tileAddr, texel * 2, alpha, ToU8(red));
                        PutPair(tile, tileAddr, 32 + texel * 2, ToU8(green), ToU8(blue));
                    }
                }
            }
            // (the column loop moves the texture and Y pointers on, four Y bytes
            // a tile; the chroma pointers it moves are copies)
            dst += columns * 64;
            yRow += columns * 4;
        }
        uRow += nextChroma;
        vRow += nextChroma;
        yRow += nextYRows;
        dst += skip;
    }

    // the registers as the original leaves them (r14-r31 and f14 up are
    // restored there; what a caller can see of the rest)
    ctx->gpr[3] = kTables;
    ctx->gpr[0] = Memory::Read32(kTables + kSavedGqr);
    ctx->gpr[6] = static_cast<uint32_t>(std::max(tileRows, 0));
    ctx->gpr[7] = uRow;
    ctx->gpr[8] = vRow;
    const float k = Memory::ReadFloat32(kAlpha);
    ctx->fpr[12].paired.ps0 = k;
    ctx->fpr[12].paired.ps1 = k;
}

PPC_NATIVE_OVERRIDE_VOID(80407CD4, Basara2_MovieYuvToRgba, (CpuContext* ctx), (ctx));
