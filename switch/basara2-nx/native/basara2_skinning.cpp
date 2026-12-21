// Capcom's skinning kernels in basara2-nx (Sengoku Basara 2 Heroes, RBSJ08),
// native. Hand-written paired-single assembly, and the three hottest functions
// of the game thread in battles (testing run 19: 4.4%, 4.1% and 3.7%, plus
// 2.5% in the psq helpers they call: the GQR6 pair loads and stores with a
// scale went out of line every time).
//
//   0x8016574C  normals: s16 (x, y, z) and a u16 matrix index, stride 8, by a
//               3x3 matrix (the first nine floats of a column-major 3x4,
//               48 bytes apart from r4) to s16 (x, y, z), stride 6. GQR6.
//   0x801657C4  positions: float (x, y, z) and a u32 matrix index, stride 16,
//               by the whole 3x4 (translation in its last column) to float
//               (x, y, z), stride 12. GQR0.
//   0x80165844  blended matrices: for each 16-byte entry (u16 indices at 0..4,
//               their count at 6, GQR3 weights at 8..14) the weighted sum of
//               3x4 matrices in the locked cache (0xE0000000, 80 bytes each),
//               each weight times a constant (r2 - 24944), written transposed
//               (column-major, 48 bytes) from the pointer at r13 - 21856.
//
// Each does what the assembly does, element for element: the matrix kept
// while the index repeats (and the caller's registers, converted as the
// translated code converts them, when the first index is the "none" value),
// the GQRs read at the call (any type and scale), the same ps_mul/ps_madds
// lanes, and the registers left as the assembly leaves them. Memory is read
// and written through host pointers when a range is plain memory in one page
// (MemoryInline::ResolveRangeHost), else through Memory:: one element at a
// time.
//
// Build 22 (testing run 20) still spent 9.7% of the game thread here: the
// element helpers were out of line and switched on the GQR type per element.
// Since build 23 the loops are templates on the element types, chosen once a
// call (the GQRs do not change inside one), with everything inline.
//
// No #if around the registrations: the translator reads them (see
// basara2_gxbreakpt.cpp), and a new one needs a translate.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

#define BASARA2_SKIN_INLINE inline __attribute__((always_inline))

namespace basara2_skinning {

// Element types (the GQR encodings), and kDynamic: the type read at run time.
constexpr uint32_t kF32 = 0, kU8 = 4, kU16 = 5, kS8 = 6, kS16 = 7, kDynamic = 8;

BASARA2_SKIN_INLINE float Pow2(int n) {
    const uint32_t bits = static_cast<uint32_t>(127 + n) << 23;
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// One GQR half: the element type (the reserved 1-3 read as float), its size,
// and the factor 2^-scale (load) or 2^scale (store). A float ignores the scale.
struct Quant {
    uint32_t type;
    uint32_t size;
    float factor;
};

BASARA2_SKIN_INLINE uint32_t ElementSize(uint32_t type) {
    switch (type) {
    case kU8:
    case kS8: return 1;
    case kU16:
    case kS16: return 2;
    default: return 4;
    }
}

BASARA2_SKIN_INLINE uint32_t Canonical(uint32_t type) { return type >= kU8 ? type : kF32; }

Quant LoadQuant(uint32_t gqr) {
    const uint32_t type = Canonical((gqr >> 16) & 7u), scale = (gqr >> 24) & 0x3Fu;
    return {type, ElementSize(type), scale < 32u ? Pow2(-static_cast<int>(scale)) : Pow2(static_cast<int>(64u - scale))};
}

Quant StoreQuant(uint32_t gqr) {
    const uint32_t type = Canonical(gqr & 7u), scale = (gqr >> 8) & 0x3Fu;
    return {type, ElementSize(type), scale < 32u ? Pow2(static_cast<int>(scale)) : Pow2(-static_cast<int>(64u - scale))};
}

BASARA2_SKIN_INLINE uint16_t Be16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return __builtin_bswap16(v);
}

BASARA2_SKIN_INLINE uint32_t Be32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return __builtin_bswap32(v);
}

BASARA2_SKIN_INLINE void PutBe16(uint8_t* p, uint16_t v) {
    v = __builtin_bswap16(v);
    std::memcpy(p, &v, 2);
}

BASARA2_SKIN_INLINE void PutBe32(uint8_t* p, uint32_t v) {
    v = __builtin_bswap32(v);
    std::memcpy(p, &v, 4);
}

BASARA2_SKIN_INLINE float BitsToFloat(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

BASARA2_SKIN_INLINE uint32_t FloatToBits(float f) {
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    return bits;
}

// T: an element type, or kDynamic for q.type.
template <uint32_t T>
BASARA2_SKIN_INLINE uint32_t TypeOf(const Quant& q) {
    return T == kDynamic ? q.type : T;
}

template <uint32_t T>
BASARA2_SKIN_INLINE uint32_t SizeOf(const Quant& q) {
    return T == kDynamic ? q.size : ElementSize(T);
}

// An element's raw value (big-endian), from a host pointer or the guest.
template <uint32_t T>
BASARA2_SKIN_INLINE uint32_t RawAt(const Quant& q, const uint8_t* host, uint32_t addr) {
    const uint32_t size = SizeOf<T>(q);
    if (host != nullptr) [[likely]] {
        return size == 1 ? host[0] : size == 2 ? Be16(host) : Be32(host);
    }
    return size == 1 ? Memory::Read8(addr) : size == 2 ? Memory::Read16(addr) : Memory::Read32(addr);
}

template <uint32_t T>
BASARA2_SKIN_INLINE float Dequantize(const Quant& q, uint32_t raw) {
    switch (TypeOf<T>(q)) {
    case kU8: return static_cast<float>(static_cast<uint8_t>(raw)) * q.factor;
    case kU16: return static_cast<float>(static_cast<uint16_t>(raw)) * q.factor;
    case kS8: return static_cast<float>(static_cast<int8_t>(raw)) * q.factor;
    case kS16: return static_cast<float>(static_cast<int16_t>(raw)) * q.factor;
    default: return BitsToFloat(raw);
    }
}

template <typename I>
BASARA2_SKIN_INLINE uint32_t Clamped(float scaled) {
    constexpr float kMin = static_cast<float>(std::numeric_limits<I>::min());
    constexpr float kMax = static_cast<float>(std::numeric_limits<I>::max());
    return static_cast<uint32_t>(static_cast<I>(std::clamp(scaled, kMin, kMax)));
}

template <uint32_t T>
BASARA2_SKIN_INLINE uint32_t Quantize(const Quant& q, float value) {
    switch (TypeOf<T>(q)) {
    case kU8: return Clamped<uint8_t>(value * q.factor);
    case kU16: return Clamped<uint16_t>(value * q.factor) & 0xFFFFu;
    case kS8: return Clamped<int8_t>(value * q.factor) & 0xFFu;
    case kS16: return Clamped<int16_t>(value * q.factor) & 0xFFFFu;
    default: return FloatToBits(value);
    }
}

template <uint32_t T>
BASARA2_SKIN_INLINE void PutRaw(const Quant& q, uint8_t* host, uint32_t addr, uint32_t raw) {
    const uint32_t size = SizeOf<T>(q);
    if (host != nullptr) [[likely]] {
        if (size == 1) {
            host[0] = static_cast<uint8_t>(raw);
        } else if (size == 2) {
            PutBe16(host, static_cast<uint16_t>(raw));
        } else {
            PutBe32(host, raw);
        }
        return;
    }
    if (size == 1) {
        Memory::Write8(addr, static_cast<uint8_t>(raw));
    } else if (size == 2) {
        Memory::Write16(addr, static_cast<uint16_t>(raw));
    } else {
        Memory::Write32(addr, raw);
    }
}

// A paired register as two floats (ps0, ps1).
struct Pair {
    float p0;
    float p1;
};

BASARA2_SKIN_INLINE Pair FromFpr(const PPC_FPR& fpr) { return {fpr.paired.ps0, fpr.paired.ps1}; }

BASARA2_SKIN_INLINE void ToFpr(PPC_FPR& fpr, Pair value) {
    fpr.paired.ps0 = value.p0;
    fpr.paired.ps1 = value.p1;
}

// What the translated code does to a register it reads as a pair on entry
// (PPC_PsFromScalarInline): the scalar's single in both halves.
BASARA2_SKIN_INLINE Pair FromScalarFpr(const PPC_FPR& fpr) {
    const float single = static_cast<float>(fpr.d);
    return {single, single};
}

// A guest range as host memory, or null (then Memory:: element by element).
// `length` covers every element read or written there whatever the GQR's
// type (the widest, float, included).
BASARA2_SKIN_INLINE const uint8_t* ReadWindow(uint32_t addr, uint32_t length) {
    return MemoryInline::ResolveRangeHost(addr, 0, length, true, false);
}

BASARA2_SKIN_INLINE uint8_t* WriteWindow(uint32_t addr, uint32_t length) {
    return MemoryInline::ResolveRangeHost(addr, 0, length, false, true);
}

BASARA2_SKIN_INLINE const uint8_t* Offset(const uint8_t* host, uint32_t by) { return host != nullptr ? host + by : nullptr; }
BASARA2_SKIN_INLINE uint8_t* Offset(uint8_t* host, uint32_t by) { return host != nullptr ? host + by : nullptr; }

// psq_l at `addr` (`host`: the same address in a window, or null): W=0 a
// pair, W=1 one element and 1.0.
template <uint32_t T>
BASARA2_SKIN_INLINE Pair PsqLoad(const Quant& q, const uint8_t* host, uint32_t addr, bool single) {
    const float first = Dequantize<T>(q, RawAt<T>(q, host, addr));
    if (single) {
        return {first, 1.0f};
    }
    const uint32_t size = SizeOf<T>(q);
    return {first, Dequantize<T>(q, RawAt<T>(q, Offset(host, size), addr + size))};
}

// psq_st: W=0 both halves, W=1 ps0 alone.
template <uint32_t T>
BASARA2_SKIN_INLINE void PsqStore(const Quant& q, uint8_t* host, uint32_t addr, Pair value, bool single) {
    PutRaw<T>(q, host, addr, Quantize<T>(q, value.p0));
    if (!single) {
        const uint32_t size = SizeOf<T>(q);
        PutRaw<T>(q, Offset(host, size), addr + size, Quantize<T>(q, value.p1));
    }
}

// ps_madds0 / ps_madds1: a * c.ps0 (or c.ps1) + b, lane by lane
BASARA2_SKIN_INLINE Pair Madd(Pair a, float c, Pair b) { return {std::fma(a.p0, c, b.p0), std::fma(a.p1, c, b.p1)}; }
// ps_mul: lane by lane (ps0 * ps0, ps1 * ps1), not a broadcast
BASARA2_SKIN_INLINE Pair Mul(Pair a, Pair c) { return {a.p0 * c.p0, a.p1 * c.p1}; }

// The kernels' state: what the assembly leaves in registers.
struct Registers {
    uint32_t r3, r5, r7, r9, cr;
    uint32_t cmpA, cmpB;  // the last vertex's compare (CR0 is set once, after the loop)
    Pair m[8];
    Pair f8, f9, f12, f13;
};

// How many of `left` vertices, `stride` bytes apart and each needing `window`
// bytes, start at `addr` and stay inside its 1 MiB page: the span a window is
// resolved for once (ResolveRangeHost is for a range inside one page).
constexpr uint32_t kPageBytes = 1u << 20;
BASARA2_SKIN_INLINE uint32_t RunLength(uint32_t addr, uint32_t stride, uint32_t window, uint32_t left) {
    const uint32_t room = kPageBytes - (addr & (kPageBytes - 1));
    if (room < window) {
        return 0;
    }
    const uint32_t fit = (room - window) / stride + 1;
    return left < fit ? left : fit;
}

// `count` vertices through `step(source, destination)` (host pointers into
// windows, or null: the step then goes through Memory:: by address). The two
// windows of a span are resolved once - twice a vertex before, a few hundred
// instructions of the game thread's skinning each - and a span the host
// cannot give (a page edge, an MMIO or EFB range) goes a vertex at a time as
// it always did. `step` moves s.r3 and s.r5 on by a vertex.
template <uint32_t SrcStride, uint32_t SrcWindow, uint32_t DstStride, uint32_t DstWindow, typename Step>
BASARA2_SKIN_INLINE void RunVertices(Registers& s, uint32_t count, Step&& step) {
    uint32_t left = count;
    do {
        const uint32_t n = std::min(RunLength(s.r3, SrcStride, SrcWindow, left), RunLength(s.r5, DstStride, DstWindow, left));
        const uint8_t* source = nullptr;
        uint8_t* destination = nullptr;
        if (n != 0) {
            source = ReadWindow(s.r3, (n - 1) * SrcStride + SrcWindow);
            destination = WriteWindow(s.r5, (n - 1) * DstStride + DstWindow);
        }
        if (source != nullptr && destination != nullptr) {
            for (uint32_t i = 0; i < n; ++i) {
                step(source + i * SrcStride, destination + i * DstStride);
            }
            left -= n;
        } else {
            step(ReadWindow(s.r3, SrcWindow), WriteWindow(s.r5, DstWindow));
            left -= 1;
        }
    } while (left != 0);
}

// 0x8016574C's loop. TM: the matrices' type (GQR0), TV: the vertices' (GQR6,
// both directions).
template <uint32_t TM, uint32_t TV>
void NormalsLoop(Registers& s, uint32_t r4, uint32_t count, uint32_t xer, const Quant& matrixQ, const Quant& inQ,
                 const Quant& outQ) {
    RunVertices<8, 8, 6, 8>(s, count, [&](const uint8_t* vertex, uint8_t* out) {
        // (8 bytes: the index at 6, and the elements however wide)
        s.r7 = vertex != nullptr ? Be16(vertex + 6) : Memory::Read16(s.r3 + 6);
        s.cmpA = s.r7;
        s.cmpB = s.r9;
        if (s.r7 != s.r9) {
            s.r9 = s.r7;
            s.r7 = s.r7 * 48u + r4;
            const uint8_t* matrix = ReadWindow(s.r7, 36);
            s.m[0] = PsqLoad<TM>(matrixQ, matrix, s.r7 + 0, false);
            s.m[1] = PsqLoad<TM>(matrixQ, Offset(matrix, 8), s.r7 + 8, true);
            s.m[2] = PsqLoad<TM>(matrixQ, Offset(matrix, 12), s.r7 + 12, false);
            s.m[3] = PsqLoad<TM>(matrixQ, Offset(matrix, 20), s.r7 + 20, true);
            s.m[4] = PsqLoad<TM>(matrixQ, Offset(matrix, 24), s.r7 + 24, false);
            s.m[5] = PsqLoad<TM>(matrixQ, Offset(matrix, 32), s.r7 + 32, true);
        }
        s.f8 = PsqLoad<TV>(inQ, vertex, s.r3, false);
        s.f9 = PsqLoad<TV>(inQ, Offset(vertex, 4), s.r3 + 4, true);
        s.f12 = Mul(s.m[0], s.f8);
        s.f13 = Mul(s.m[1], s.f8);
        s.f12 = Madd(s.m[2], s.f8.p1, s.f12);
        s.f13 = Madd(s.m[3], s.f8.p1, s.f13);
        s.f12 = Madd(s.m[4], s.f9.p0, s.f12);
        s.f13 = Madd(s.m[5], s.f9.p0, s.f13);
        PsqStore<TV>(outQ, out, s.r5, s.f12, false);
        PsqStore<TV>(outQ, Offset(out, 4), s.r5 + 4, s.f13, true);
        s.r3 += 8;
        s.r5 += 6;
    });
    SetCRResident(s.cr, xer, 0, s.cmpA, s.cmpB);
}

// 0x801657C4's loop: everything GQR0 (type T).
template <uint32_t T>
void PositionsLoop(Registers& s, uint32_t r4, uint32_t count, uint32_t xer, const Quant& inQ, const Quant& outQ) {
    RunVertices<16, 16, 12, 12>(s, count, [&](const uint8_t* vertex, uint8_t* out) {
        s.r7 = vertex != nullptr ? Be32(vertex + 12) : Memory::Read32(s.r3 + 12);
        s.cmpA = s.r7;
        s.cmpB = s.r9;
        if (s.r7 != s.r9) {
            s.r9 = s.r7;
            s.r7 = s.r7 * 48u + r4;
            const uint8_t* matrix = ReadWindow(s.r7, 48);
            for (uint32_t i = 0; i < 4; ++i) {
                s.m[2 * i] = PsqLoad<T>(inQ, Offset(matrix, 12u * i), s.r7 + 12u * i, false);
                s.m[2 * i + 1] = PsqLoad<T>(inQ, Offset(matrix, 12u * i + 8u), s.r7 + 12u * i + 8u, true);
            }
        }
        s.f8 = PsqLoad<T>(inQ, vertex, s.r3, false);
        s.f9 = PsqLoad<T>(inQ, Offset(vertex, 8), s.r3 + 8, true);
        s.f12 = Madd(s.m[0], s.f8.p0, s.m[6]);
        s.f13 = Madd(s.m[1], s.f8.p0, s.m[7]);
        s.f12 = Madd(s.m[2], s.f8.p1, s.f12);
        s.f13 = Madd(s.m[3], s.f8.p1, s.f13);
        s.f12 = Madd(s.m[4], s.f9.p0, s.f12);
        s.f13 = Madd(s.m[5], s.f9.p0, s.f13);
        PsqStore<T>(outQ, out, s.r5, s.f12, false);
        PsqStore<T>(outQ, Offset(out, 8), s.r5 + 8, s.f13, true);
        s.r3 += 16;
        s.r5 += 12;
    });
    SetCRResident(s.cr, xer, 0, s.cmpA, s.cmpB);
}

// The vertices' GQR type for a kernel: the same type both ways is the case
// worth a specialization; anything else is read at run time.
template <typename F>
void WithType(uint32_t loadType, uint32_t storeType, F&& run) {
    if (loadType != storeType) {
        run.template operator()<kDynamic>();
        return;
    }
    switch (loadType) {
    case kF32: run.template operator()<kF32>(); break;
    case kU8: run.template operator()<kU8>(); break;
    case kU16: run.template operator()<kU16>(); break;
    case kS8: run.template operator()<kS8>(); break;
    case kS16: run.template operator()<kS16>(); break;
    default: run.template operator()<kDynamic>(); break;
    }
}

Registers EntryRegisters(const CpuContext* ctx, int matrices) {
    Registers s{};
    s.r3 = ctx->gpr[3];
    s.r5 = ctx->gpr[5];
    s.r7 = ctx->gpr[7];
    s.r9 = 0xFFFFFFFFu;
    s.cr = ctx->cr;
    for (int i = 0; i < matrices; ++i) {
        s.m[i] = FromScalarFpr(ctx->fpr[i]);
    }
    s.f8 = FromFpr(ctx->fpr[8]);
    s.f9 = FromFpr(ctx->fpr[9]);
    s.f12 = FromFpr(ctx->fpr[12]);
    s.f13 = FromFpr(ctx->fpr[13]);
    return s;
}

void ExitRegisters(CpuContext* ctx, const Registers& s, int matrices) {
    ctx->gpr[3] = s.r3;
    ctx->gpr[5] = s.r5;
    ctx->gpr[7] = s.r7;
    ctx->gpr[8] = 25600;
    ctx->gpr[9] = s.r9;
    for (int i = 0; i < matrices; ++i) {
        ToFpr(ctx->fpr[i], s.m[i]);
    }
    ToFpr(ctx->fpr[8], s.f8);
    ToFpr(ctx->fpr[9], s.f9);
    ToFpr(ctx->fpr[12], s.f12);
    ToFpr(ctx->fpr[13], s.f13);
    ctx->cr = s.cr;
    ctx->ctr = 0;
}

}  // namespace basara2_skinning

// 0x8016574C: r3 source (s16 x, y, z, u16 index; GQR6), r4 matrices,
// r5 destination (s16 x, y, z; GQR6), r6 count.
extern "C" void Basara2_SkinNormals(CpuContext* ctx) {
    using namespace basara2_skinning;
    Registers s = EntryRegisters(ctx, 6);
    const uint32_t r4 = ctx->gpr[4], count = ctx->gpr[6], xer = ctx->xer;
    const Quant matrixQ = LoadQuant(ctx->gqr[0]);
    const Quant inQ = LoadQuant(ctx->gqr[6]);
    const Quant outQ = StoreQuant(ctx->gqr[6]);
    WithType(inQ.type, outQ.type, [&]<uint32_t TV>() {
        if (matrixQ.type == kF32) {
            NormalsLoop<kF32, TV>(s, r4, count, xer, matrixQ, inQ, outQ);
        } else {
            NormalsLoop<kDynamic, TV>(s, r4, count, xer, matrixQ, inQ, outQ);
        }
    });
    ExitRegisters(ctx, s, 6);
}

// 0x801657C4: r3 source (float x, y, z, u32 index; GQR0), r4 matrices,
// r5 destination (float x, y, z; GQR0), r6 count.
extern "C" void Basara2_SkinPositions(CpuContext* ctx) {
    using namespace basara2_skinning;
    Registers s = EntryRegisters(ctx, 8);
    const uint32_t r4 = ctx->gpr[4], count = ctx->gpr[6], xer = ctx->xer;
    const Quant inQ = LoadQuant(ctx->gqr[0]);
    const Quant outQ = StoreQuant(ctx->gqr[0]);
    WithType(inQ.type, outQ.type, [&]<uint32_t T>() { PositionsLoop<T>(s, r4, count, xer, inQ, outQ); });
    ExitRegisters(ctx, s, 8);
}

namespace basara2_skinning {

// 0x80165844's loop. TW: the weights' type (GQR3), TM: the matrices' and
// the output's (GQR0).
template <uint32_t TW, uint32_t TM>
void BlendLoop(CpuContext* ctx, uint32_t& r0, uint32_t& r3, uint32_t& r4, uint32_t& r5, uint32_t& r6, uint32_t& r7,
               uint32_t& r8, uint32_t& cr, uint32_t xer, uint32_t count, float factor, Pair (&out)[6], Pair (&acc)[6],
               Pair& f12, double& f13) {
    const Quant weightQ = LoadQuant(ctx->gqr[3]);
    const Quant matrixQ = LoadQuant(ctx->gqr[0]);
    const Quant outQ = StoreQuant(ctx->gqr[0]);
    do {
        for (Pair& a : acc) {
            a = {a.p0 - a.p0, a.p1 - a.p1};  // ps_sub x, x, x: 0 (NaN stays NaN)
        }
        const uint8_t* entry = ReadWindow(r4, 16);
        r0 = entry != nullptr ? Be16(entry + 6) : Memory::Read16(r4 + 6);
        r8 = 0;
        SetCRResident(cr, xer, 0, static_cast<int32_t>(r0), 0);
        if (r0 != 0) {
            const uint32_t n = r0;
            r7 = r4;
            r5 = r4 + 8;
            for (;;) {
                // (the entry's 16 bytes hold at most this weight and this index;
                // a count past them reads on, through Memory:: as the original)
                const uint32_t weightAt = 8 + 2 * r8;
                const bool weightInEntry = entry != nullptr && weightAt + SizeOf<TW>(weightQ) <= 16;
                const Pair weight = PsqLoad<TW>(weightQ, weightInEntry ? entry + weightAt : nullptr, r5, true);
                r0 = entry != nullptr && 2 * r8 + 2 <= 16 ? Be16(entry + 2 * r8) : Memory::Read16(r7);
                const float scaled = weight.p0 * factor;
                f13 = scaled;
                r3 = r0 * 80u + 0xE0000000u;
                const uint8_t* matrix = ReadWindow(r3, 48);
                for (uint32_t i = 0; i < 6; ++i) {
                    out[i] = PsqLoad<TM>(matrixQ, Offset(matrix, 8u * i), r3 + 8u * i, false);
                    acc[i] = Madd(out[i], scaled, acc[i]);
                }
                f12 = {scaled, 1.0f};
                r5 += 2;
                r7 += 2;
                r8 += 1;
                r0 = n;  // (lhz 6(r4) again: the loop writes only to the stack)
                SetCRResident(cr, xer, 0, r8, r0);
                if (r8 >= r0) {
                    break;
                }
            }
        }
        // the sums, transposed: ps_merge00/01/11 as at 0x80165910
        out[0] = {acc[0].p0, acc[2].p0};
        out[1] = {acc[4].p0, acc[0].p1};
        out[2] = {acc[2].p1, acc[4].p1};
        out[3] = {acc[1].p0, acc[3].p0};
        out[4] = {acc[5].p0, acc[1].p1};
        out[5] = {acc[3].p1, acc[5].p1};
        uint8_t* destination = WriteWindow(r6, 48);
        for (uint32_t i = 0; i < 6; ++i) {
            PsqStore<TM>(outQ, Offset(destination, 8u * i), r6 + 8u * i, out[i], false);
        }
        r4 += 16;
        r6 += 48;
    } while (--count != 0);
}

}  // namespace basara2_skinning

// 0x80165844: r4 entries (16 bytes each), r5 count; the destination from the
// pointer at r13 - 21856 (also written to r13 - 21852), the weights' factor
// at r2 - 24944.
extern "C" void Basara2_SkinBlendMatrices(CpuContext* ctx) {
    using namespace basara2_skinning;
    const uint32_t r13 = ctx->gpr[13], r2 = ctx->gpr[2];
    uint32_t r0 = ctx->gpr[0], r3 = ctx->gpr[3], r4 = ctx->gpr[4], r5 = ctx->gpr[5];
    uint32_t r7 = ctx->gpr[7], r8 = ctx->gpr[8];
    uint32_t cr = ctx->cr;
    const uint32_t xer = ctx->xer;
    uint32_t r6 = Memory::Read32(r13 - 21856u);
    const float factor = Memory::ReadFloat32(r2 - 24944u);
    Memory::Write32(r13 - 21852u, r6);
    const uint32_t count = r5;
    SetCRResident(cr, xer, 0, count, 0u);
    if (count == 0) {
        ctx->gpr[6] = r6;
        ctx->cr = cr;
        ctx->ctr = 0;
        return;
    }
    Pair out[6];
    Pair acc[6];
    for (int i = 0; i < 6; ++i) {
        out[i] = FromScalarFpr(ctx->fpr[i]);
        acc[i] = FromScalarFpr(ctx->fpr[6 + i]);
    }
    Pair f12 = FromFpr(ctx->fpr[12]);
    double f13 = ctx->fpr[13].d;
    const uint32_t weightType = LoadQuant(ctx->gqr[3]).type;
    const uint32_t matrixType = LoadQuant(ctx->gqr[0]).type;
    const uint32_t outType = StoreQuant(ctx->gqr[0]).type;
    const auto run = [&]<uint32_t TW, uint32_t TM>() {
        BlendLoop<TW, TM>(ctx, r0, r3, r4, r5, r6, r7, r8, cr, xer, count, factor, out, acc, f12, f13);
    };
    if (matrixType == kF32 && outType == kF32 && weightType == kU16) {
        run.template operator()<kU16, kF32>();
    } else if (matrixType == kF32 && outType == kF32 && weightType == kS16) {
        run.template operator()<kS16, kF32>();
    } else {
        run.template operator()<kDynamic, kDynamic>();
    }
    ctx->gpr[0] = r0;
    ctx->gpr[3] = r3;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
    ctx->gpr[7] = r7;
    ctx->gpr[8] = r8;
    for (int i = 0; i < 6; ++i) {
        ToFpr(ctx->fpr[i], out[i]);
        ToFpr(ctx->fpr[6 + i], acc[i]);
    }
    ToFpr(ctx->fpr[12], f12);
    ctx->fpr[13].d = f13;
    ctx->cr = cr;
    ctx->ctr = 0;
}

PPC_NATIVE_OVERRIDE_VOID(8016574C, Basara2_SkinNormals, (CpuContext* ctx), (ctx));
PPC_NATIVE_OVERRIDE_VOID(801657C4, Basara2_SkinPositions, (CpuContext* ctx), (ctx));
PPC_NATIVE_OVERRIDE_VOID(80165844, Basara2_SkinBlendMatrices, (CpuContext* ctx), (ctx));
