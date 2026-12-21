// The perspective matrix of basara2-nx (Sengoku Basara 2 Heroes, RBSJ08), made
// wider for the widescreen hack where the game builds it.
//
// C_MTXPerspective (0x80366084) has one caller, the camera's wrapper
// (0x802BF3F4: fov, near, far, the aspect constant r2 - 14716). The camera
// object keeps the matrix (camera + 2604) and the game works from it: it draws
// it (GXSetProjection) and it projects what the 2D layer hangs over the 3D
// scene - the life gauges over the heads, the markers - by the same numbers.
// The widescreen hack used to scale the matrix's x row only in what went to
// the GPU (state.cpp): the world was wider, the gauges were still placed with
// the 4:3 matrix, and each sat away from its owner by a share of its distance
// from the centre of the screen (builds 44-49). Scaled here, both see one
// matrix and the gauges stay over their heads.
//
// This is the SDK's routine as the game was built with it, op for op in single
// precision (the translated function, 0x80366084):
//
//   t = tan(fovY * c1 * c2)            c1, c2: r2 - 9560, r2 - 9556 (0.5, pi/180)
//   m00 = (1 / t) / aspect             m11 = 1 / t
//   m22 = -n * (1 / (f - n))           m23 = -(f * n) * (1 / (f - n))
//   m32 = -1                           the rest 0 (r2 - 9568, r2 - 9576: 0, 1)
//
// with m00 scaled by 0.75 when the menu's Widescreen is On (graphics option
// bit 17). The tangent is the game's own (0x80395014), called as it is.
//
// No #if around the registration: the translator reads it (see
// basara2_gxbreakpt.cpp), and a new one needs a translate.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <cstdint>

extern "C" uint32_t WiinxPortMenuGraphicsOptions() __attribute__((weak));

// C_MTXPerspective (0x80366084): r3 the matrix (4x4 floats), f1 the vertical
// field of view in degrees, f2 the aspect, f3 near, f4 far
extern "C" void Basara2_MtxPerspective(CpuContext* ctx) {
    CpuContextScope scope(ctx);
    const uint32_t r2 = ctx->gpr[2];
    const uint32_t m = ctx->gpr[3];
    const float aspect = static_cast<float>(ctx->fpr[2].d);
    const float nearZ = static_cast<float>(ctx->fpr[3].d);
    const float farZ = static_cast<float>(ctx->fpr[4].d);
    float angle = Memory::ReadFloat32(r2 - 9560u) * static_cast<float>(ctx->fpr[1].d);
    angle = Memory::ReadFloat32(r2 - 9556u) * angle;
    ctx->fpr[1].d = static_cast<double>(angle);
    InvokeIndirectCpu(0x80395014u, ctx);  // tan
    const float tangent = static_cast<float>(ctx->fpr[1].d);

    const float zero = Memory::ReadFloat32(r2 - 9568u);
    const float one = Memory::ReadFloat32(r2 - 9576u);
    const float minusOne = Memory::ReadFloat32(r2 - 9564u);
    const float range = farZ - nearZ;
    const float product = farZ * nearZ;
    const float cotangent = one / tangent;
    const float inverse = one / range;
    float x = cotangent / aspect;
    if (WiinxPortMenuGraphicsOptions && (WiinxPortMenuGraphicsOptions() & 0x20000u) != 0) {
        x *= 0.75f;
    }
    const float c = (-nearZ) * inverse;
    const float d = inverse * (-product);

    Memory::WriteFloat32(m + 0, x);
    Memory::WriteFloat32(m + 4, zero);
    Memory::WriteFloat32(m + 8, zero);
    Memory::WriteFloat32(m + 12, zero);
    Memory::WriteFloat32(m + 16, zero);
    Memory::WriteFloat32(m + 20, cotangent);
    Memory::WriteFloat32(m + 24, zero);
    Memory::WriteFloat32(m + 28, zero);
    Memory::WriteFloat32(m + 32, zero);
    Memory::WriteFloat32(m + 36, zero);
    Memory::WriteFloat32(m + 40, c);
    Memory::WriteFloat32(m + 44, d);
    Memory::WriteFloat32(m + 48, zero);
    Memory::WriteFloat32(m + 52, zero);
    Memory::WriteFloat32(m + 56, minusOne);
    Memory::WriteFloat32(m + 60, zero);
}

PPC_NATIVE_OVERRIDE_VOID(80366084, Basara2_MtxPerspective, (CpuContext* ctx), (ctx));
