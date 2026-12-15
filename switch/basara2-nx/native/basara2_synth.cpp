// The matrixing step of the movie audio decoder in basara2-nx (Sengoku
// Basara 2 Heroes, RBSJ08), native. 0x803F8A9C was 4.0% of the game thread in
// testing run 19 (cutscenes and battles with a movie playing): an MPEG-style
// subband synthesis, 31 dot products of 32 floats plus a sum, scalar lfs and
// fmadds in the original, each load a checked guest access when translated.
//
//   r3  32 subband samples (float)
//   r4  the cosine table: 16 rows of 32 floats, then (at +4224) 15 more
//   r5  the output, 64 floats (the V vector):
//         V[i]      =  row_i . x    V[32 - i] = -(row_i . x)   i = 0..15
//         V[16]     =  the float at 0x804A31D8
//         V[33 + j] =  V[63 - j] = row'_j . x                  j = 0..14
//         V[48]     = -(x[0] + ... + x[31])
//
// The dot products are summed four lanes at a time rather than one term
// after another, so a result can differ from the original in its last bits:
// audio, not read back by anything. The registers are left as the original
// leaves them (f24-f31, saved and restored there, are not touched).
//
// No #if around the registration: the translator reads it (see
// basara2_gxbreakpt.cpp), and a new one needs a full translate.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <atomic>
#include <cstdint>
#include <cstring>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

extern "C" void Basara2RequestProfile(const char* why);  // (basara2_portmenu.cpp)

namespace basara2_synth {

std::atomic<bool> g_profiled{false};

constexpr uint32_t kHalfConstant = 0x804A31D8u;  // V[16]
constexpr uint32_t kSecondTable = 4224;          // the 15 rows after the first 16

// `count` big-endian floats from the guest.
void ReadFloats(uint32_t addr, float* out, uint32_t count) {
    const uint8_t* host = MemoryInline::ResolveRangeHost(addr, 0, count * 4u, true, false);
    if (host == nullptr) {
        for (uint32_t i = 0; i < count; ++i) {
            out[i] = Memory::ReadFloat32(addr + 4u * i);
        }
        return;
    }
#if defined(__aarch64__)
    for (uint32_t i = 0; i + 4 <= count; i += 4) {
        const uint8x16_t raw = vld1q_u8(host + 4u * i);
        vst1q_f32(out + i, vreinterpretq_f32_u8(vrev32q_u8(raw)));
    }
#else
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t bits;
        std::memcpy(&bits, host + 4u * i, 4);
        bits = __builtin_bswap32(bits);
        std::memcpy(&out[i], &bits, 4);
    }
#endif
}

void WriteFloats(uint32_t addr, const float* values, uint32_t count) {
    uint8_t* host = MemoryInline::ResolveRangeHost(addr, 0, count * 4u, false, true);
    if (host == nullptr) {
        for (uint32_t i = 0; i < count; ++i) {
            Memory::WriteFloat32(addr + 4u * i, values[i]);
        }
        return;
    }
#if defined(__aarch64__)
    for (uint32_t i = 0; i + 4 <= count; i += 4) {
        const uint8x16_t raw = vreinterpretq_u8_f32(vld1q_f32(values + i));
        vst1q_u8(host + 4u * i, vrev32q_u8(raw));
    }
#else
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t bits;
        std::memcpy(&bits, &values[i], 4);
        bits = __builtin_bswap32(bits);
        std::memcpy(host + 4u * i, &bits, 4);
    }
#endif
}

float Dot32(const float* x, const float* row) {
#if defined(__aarch64__)
    float32x4_t a0 = vmulq_f32(vld1q_f32(x + 0), vld1q_f32(row + 0));
    float32x4_t a1 = vmulq_f32(vld1q_f32(x + 4), vld1q_f32(row + 4));
    a0 = vfmaq_f32(a0, vld1q_f32(x + 8), vld1q_f32(row + 8));
    a1 = vfmaq_f32(a1, vld1q_f32(x + 12), vld1q_f32(row + 12));
    a0 = vfmaq_f32(a0, vld1q_f32(x + 16), vld1q_f32(row + 16));
    a1 = vfmaq_f32(a1, vld1q_f32(x + 20), vld1q_f32(row + 20));
    a0 = vfmaq_f32(a0, vld1q_f32(x + 24), vld1q_f32(row + 24));
    a1 = vfmaq_f32(a1, vld1q_f32(x + 28), vld1q_f32(row + 28));
    return vaddvq_f32(vaddq_f32(a0, a1));
#else
    float sum = x[0] * row[0];
    for (int k = 1; k < 32; ++k) {
        sum = x[k] * row[k] + sum;
    }
    return sum;
#endif
}

}  // namespace basara2_synth

// 0x803F8A9C: r3 samples, r4 table, r5 output (see above).
extern "C" void Basara2_SynthMatrix(CpuContext* ctx) {
    using namespace basara2_synth;
    // (the first movie: a profile of it, for its slow motion)
    if (!g_profiled.load(std::memory_order_relaxed) && !g_profiled.exchange(true)) {
        Basara2RequestProfile("movie audio playing");
    }
    const uint32_t r3 = ctx->gpr[3], r4 = ctx->gpr[4], r5 = ctx->gpr[5];
    alignas(16) float x[32];
    alignas(16) float row[32];
    alignas(16) float v[64];
    ReadFloats(r3, x, 32);
    for (uint32_t i = 0; i < 16; ++i) {
        ReadFloats(r4 + 128u * i, row, 32);
        const float dot = Dot32(x, row);
        v[i] = dot;
        v[32 - i] = -dot;
    }
    v[16] = Memory::ReadFloat32(kHalfConstant);
    for (uint32_t j = 0; j < 15; ++j) {
        ReadFloats(r4 + kSecondTable + 128u * j, row, 32);
        const float dot = Dot32(x, row);
        v[33 + j] = dot;
        v[63 - j] = dot;
    }
    float sum = x[0];
    for (int k = 1; k < 32; ++k) {
        sum += x[k];
    }
    v[48] = -sum;
    WriteFloats(r5, v, 64);

    // the registers as the original leaves them
    ctx->gpr[0] = 0;
    ctx->gpr[4] = r4 + kSecondTable + 128u * 15;
    ctx->gpr[6] = r5 + 64;
    ctx->gpr[7] = r4;
    ctx->gpr[8] = r5 + 64;
    ctx->gpr[9] = r5 + 192;
    ctx->gpr[10] = r5 + 192;
    ctx->fpr[0].d = static_cast<double>(-sum);
    for (int k = 1; k <= 13; ++k) {
        ctx->fpr[k].d = static_cast<double>(x[31 - k]);  // f1 = x[30] ... f13 = x[18]
    }
    // (addic. r0, r0, -1 last at 1: zero, a carry)
    ctx->xer |= 0x20000000u;
    uint32_t cr = ctx->cr;
    SetCRResident(cr, ctx->xer, 0, static_cast<int32_t>(0), static_cast<int32_t>(0));
    ctx->cr = cr;
}

PPC_NATIVE_OVERRIDE_VOID(803F8A9C, Basara2_SynthMatrix, (CpuContext* ctx), (ctx));
