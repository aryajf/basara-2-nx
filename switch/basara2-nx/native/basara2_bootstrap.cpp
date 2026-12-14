// The Wii strap screen of basara2-nx (Sengoku Basara 2 Heroes, RBSJ08), let
// through at once: the player's splash picture stands in its place
// (basara2_splash.cpp).
//
// The screen is a task, cBootStrap (vtable 0x804AAAB0). Its move() at
// 0x80032C70 runs the task's state at this+0x1100 through the vtable:
//
//   0  vt+0x14 (0x80032D18)  set up the layout, state 1
//   1  vt+0x18 (0x80032D78)  the screen itself, with a step at +0x1104:
//        0  fade in from black: alpha +0x1114 = 0, speed +0x1110 > 0
//        1  fade in; then held (speed turned negative, counter +0x1108
//           counting frames) until the counter passes 1200 - 20 s - and it
//           fades out; the two pictures at +0x110C (3 and 4) take turns every
//           300 frames. A button (A on the remote, or the pad flag at
//           0x80564768+8 & 0x10) after the counter passes 60 does what 1200
//           frames would: counter = 1200, a fade in still going turned round.
//        2  pictures hidden, state 2, the "strap seen" flag 0x80530920 = 1
//   2  vt+0x1C (0x80033048)  the layout freed; move() returns 1: done
//
// This is that move(), the same states through the same vtable, with the
// button "pressed" from the first frame of step 1 on: no 60-frame wait, no
// alpha to fade back from, so the screen is gone in a few frames and the game
// goes on exactly as after a press. When it reports done, the splash picture
// fades out.
//
// No #if around the registration: the translator reads it (see
// basara2_gxbreakpt.cpp).

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <atomic>
#include <cstdint>
#include <cstdio>

void SwitchBootLogExternal(const char* text) noexcept;
extern "C" void Basara2SplashStrapDone();  // (basara2_splash.cpp)

namespace basara2_bootstrap {

constexpr uint32_t kState = 0x1100, kStep = 0x1104, kCounter = 0x1108, kSpeed = 0x1110;
constexpr uint32_t kHeldFrames = 1200;
// small data 2 (r2) floats the screen compares with: zero, and what a fade
// in's speed is multiplied by to turn it round
constexpr int32_t kZeroSda2 = -32608, kTurnSda2 = -32576;

std::atomic<uint32_t> g_logged{0};

void Trace(const char* what, uint32_t self, uint32_t value) {
    if (g_logged.fetch_add(1, std::memory_order_relaxed) >= 12) {
        return;
    }
    char line[112];
    std::snprintf(line, sizeof(line), "[basara2] strap screen 0x%08X: %s %u", self, what, value);
    SwitchBootLogExternal(line);
}

// what the game does when a button is pressed on step 1, at once
void Press(CpuContext* ctx, uint32_t self) {
    if (Memory::Read32(self + kStep) != 1) {
        return;
    }
    if (Memory::Read32(self + kCounter) < kHeldFrames) {
        Memory::Write32(self + kCounter, kHeldFrames);
        Trace("skipped at step 1, counter", self, kHeldFrames);
    }
    const float speed = Memory::ReadFloat32(self + kSpeed);
    const float zero = Memory::ReadFloat32(ctx->gpr[2] + static_cast<uint32_t>(kZeroSda2));
    if (speed > zero) {
        Memory::WriteFloat32(self + kSpeed, speed * Memory::ReadFloat32(ctx->gpr[2] + static_cast<uint32_t>(kTurnSda2)));
    }
}

}  // namespace basara2_bootstrap

// cBootStrap::move (0x80032C70): r3 this; returns 1 once the screen is done.
extern "C" void Basara2_BootStrapMove(CpuContext* ctx) {
    using namespace basara2_bootstrap;
    CpuContextScope scope(ctx);
    const uint32_t self = ctx->gpr[3];
    const uint32_t vtable = Memory::Read32(self);
    const uint32_t state = Memory::Read32(self + kState);
    uint32_t done = 0;
    switch (state) {
    case 0:
        Trace("state", self, state);
        InvokeIndirectCpu(Memory::Read32(vtable + 0x14), ctx);
        break;
    case 1:
        Press(ctx, self);
        ctx->gpr[3] = self;
        InvokeIndirectCpu(Memory::Read32(vtable + 0x18), ctx);
        break;
    case 2:
        Trace("state", self, state);
        InvokeIndirectCpu(Memory::Read32(vtable + 0x1C), ctx);
        done = 1;
        Basara2SplashStrapDone();
        break;
    default:
        // (the game prints an error of its own here, 0x8049395A, and goes on)
        Trace("unknown state", self, state);
        break;
    }
    ctx->gpr[3] = done;
}

PPC_NATIVE_OVERRIDE_VOID(80032C70, Basara2_BootStrapMove, (CpuContext* ctx), (ctx));
