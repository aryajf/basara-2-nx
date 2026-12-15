// A segment against a quad, native, in basara2-nx (Sengoku Basara 2 Heroes,
// RBSJ08). 0x8002A0A8 and the PSVECSubtract / PSVECDotProduct /
// PSVECCrossProduct / PSVECAdd it calls fifteen times a test were 6.8-7.5% of
// the game thread in crowded battles (testing runs 21 and 22): every call a
// translated function with its context written back and read again.
//
//   r3  out: the crossing point (16 bytes written, see below)
//   r4  A, the segment's start      r5  B, its end
//   r6  the quad: +16 v0, +32 v1, +48 v2, +64 v3, +80 its normal N
//   returns 1 with the point written, 0 without
//
//   d0 = A - v0, d1 = B - v0, s0 = d0.N, s1 = d1.N
//   0 when s0 * s1 > 0 (one side) or both are 0 (in the plane)
//   D = B - A; for each edge e_i (v1-v0, v2-v1, v3-v2, v0-v3) and p_i (A minus
//   its first corner): 0 unless cross(e_i, D) . p_i >= 0
//   t = -s0 / (D.N) (0 when either is 0); 0 unless 0 <= t <= the constant
//   out = A + D t
//
// The constants are the game's (r2 - 32748: zero, r2 - 32744: one), read
// where it reads them; the operations single precision in its order: dot
// (ax bx + ay by) + az bz, cross as PSVECCrossProduct's ps_msub lanes. The
// original stores D t as two pairs, the second taking the stack word after D
// along with D.z - out + 12 gets that word times t, as it does there (the
// word is read from the original's stack frame, below r1, never written by it).
//
// No #if around the registration: the translator reads it (see
// basara2_gxbreakpt.cpp), and a new one needs a translate.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <cmath>
#include <cstdint>

namespace basara2_collision {

struct Vec {
    float x, y, z;
};

inline Vec Load(uint32_t addr) {
    return {Memory::ReadFloat32(addr), Memory::ReadFloat32(addr + 4), Memory::ReadFloat32(addr + 8)};
}

inline Vec Sub(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

// PSVECDotProduct: ps_mul (y, z), ps_madd with (x, y), ps_sum0
inline float Dot(Vec a, Vec b) {
    const float yy = a.y * b.y, zz = a.z * b.z;
    return std::fma(a.x, b.x, yy) + zz;
}

// PSVECCrossProduct's lanes
inline Vec Cross(Vec a, Vec b) {
    const float x = std::fma(a.y, b.z, -(b.y * a.z));
    const float y = -std::fma(a.x, b.z, -(b.x * a.z));
    const float z = -std::fma(a.y, b.x, -(b.y * a.x));
    return {x, y, z};
}

}  // namespace basara2_collision

// 0x8002A0A8 (see above)
extern "C" void Basara2_SegmentQuad(CpuContext* ctx) {
    using namespace basara2_collision;
    const uint32_t out = ctx->gpr[3], quad = ctx->gpr[6];
    const Vec a = Load(ctx->gpr[4]), b = Load(ctx->gpr[5]);
    const Vec v0 = Load(quad + 16), v1 = Load(quad + 32), v2 = Load(quad + 48), v3 = Load(quad + 64);
    const Vec n = Load(quad + 80);
    const float zero = Memory::ReadFloat32(ctx->gpr[2] - 32748u);
    const float one = Memory::ReadFloat32(ctx->gpr[2] - 32744u);
    uint32_t result = 0;
    [&] {
        const Vec d0 = Sub(a, v0), d1 = Sub(b, v0);
        const float s0 = Dot(d0, n), s1 = Dot(d1, n);
        if (!(s0 * s1 <= zero)) {
            return;
        }
        if (zero == s1 && zero == s0) {
            return;
        }
        const Vec d = Sub(b, a);
        const Vec e[4] = {Sub(v1, v0), Sub(v2, v1), Sub(v3, v2), Sub(v0, v3)};
        const Vec p[4] = {d0, Sub(a, v1), Sub(a, v2), Sub(a, v3)};
        for (int i = 0; i < 4; ++i) {
            if (!(Dot(Cross(e[i], d), p[i]) >= zero)) {
                return;
            }
        }
        const float dn = Dot(d, n);
        const float t = (zero == s0 || zero == dn) ? zero : -s0 / dn;
        if (t > one || !(t >= zero)) {
            return;
        }
        // D t as the original stores it (two pairs), then PSVECAdd(out, A, out)
        const uint32_t frame = ctx->gpr[1] - 256u;
        const float after = Memory::ReadFloat32(frame + 20);
        Memory::WriteFloat32(out + 0, d.x * t);
        Memory::WriteFloat32(out + 4, d.y * t);
        Memory::WriteFloat32(out + 8, d.z * t);
        Memory::WriteFloat32(out + 12, after * t);
        const Vec scaled = Load(out);
        const Vec base = Load(ctx->gpr[4]);
        Memory::WriteFloat32(out + 0, scaled.x + base.x);
        Memory::WriteFloat32(out + 4, scaled.y + base.y);
        Memory::WriteFloat32(out + 8, scaled.z + base.z);
        result = 1;
    }();
    ctx->gpr[3] = result;
}

PPC_NATIVE_OVERRIDE_VOID(8002A0A8, Basara2_SegmentQuad, (CpuContext* ctx), (ctx));
