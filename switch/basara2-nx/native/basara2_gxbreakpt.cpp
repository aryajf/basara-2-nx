// GX FIFO breakpoints for basara2-nx (Sengoku Basara 2 Heroes, RBSJ08).
//
// Capcom's display manager (set up at 0x80338EB0) paces frames with the GPU's
// FIFO breakpoint, the way a GameCube/Wii engine double-buffers its FIFO:
//
//   GXSetBreakPtCallback(0x80344E74)    breakpoint reached -> 0x8033841C: the
//                                       frame the GPU finished is taken off the
//                                       manager's ring and the main thread woken
//                                       (or flag1 set when its XFB is on screen)
//   GXEnableBreakPt(end of next frame)  armed at each frame end
//   VI pre-retrace  0x80344E6C          -> 0x803385F8: GXReadDrawSync token
//                                       advanced -> swap XFB, flag2
//   VI post-retrace 0x80344E08          -> 0x8033866C: flag1 && flag2 -> wake
//
// On a Wii the CP raises an interrupt when its read pointer reaches the
// breakpoint. libdol-nx's native renderer runs the FIFO as it is written
// (docs/deko3d.md), so that interrupt never comes: the breakpoint callback
// never ran, and on hardware the main thread slept on the manager's queue
// (0x805768A8) forever after its third frame (testing run 5, docs/STATUS.md).
//
// The pre-retrace half waits on the draw sync token as well: GXSetDrawSync(n)
// puts token n in the FIFO, the PE copies it to PE_TOKEN (0xCC00100E) when the
// GPU gets there, and GXReadDrawSync (0x803817E0) reads it back. libdol-nx's
// GXSetDrawSync native (GX__SetDrawSync_8016ed08) keeps the SDK's dirty state
// but drops the token, so PE_TOKEN stayed 0, flag2 never came, and the main
// thread slept again after the breakpoint fix (testing run 6). Here the token
// is written to PE_TOKEN at once - the same reasoning as the breakpoint.
//
// Here a breakpoint is "reached" once the render thread has drawn everything
// queued before it was armed. The callback is delivered the way the interrupt
// would be, from interrupt context: from the scheduler's idle loop or a
// translated loop's safe point as soon as that is true (patch 0004's
// WiinxGuestInterruptPoll), or at the latest at the next VI retrace, just
// before the game's own pre-retrace callback - which is why that callback is
// replaced too. Display order stays the game's: the XFB swap still waits for
// the draw sync token.
//
// No #if around the registrations: the translator reads them with the runtime's
// defines only (not __SWITCH__), and must see them exactly as the build does.
// Game natives are only ever built for the Switch.

#include "hle_stubs.h"
#include "abi_bridge.h"
#include "guest_interrupt_context.h"
#include "ppc_runtime.h"
#include "memory.h"

#include <atomic>
#include <cstdint>
#include <cstdio>

void SwitchBootLogExternal(const char* text) noexcept;

// libdol-nx's native renderer (platform/gpu/gx_native_switch.cpp, patch 0004):
// the game thread's FIFO bytes handed to the render thread, and whether that
// thread has drawn everything it was given.
namespace dol::gx_native {
void submit();
}
extern "C" bool WiinxGxRenderIdle();
// (patch 0005) every packet queued so far, and whether those have all run
extern "C" uint64_t WiinxGxRenderMark();
extern "C" bool WiinxGxRenderReached(uint64_t mark);
extern "C" bool Basara2FramePacingFast();  // (basara2_portmenu.cpp) the GRAPHIC tab's frame pacing

namespace basara2_gxbreakpt {
// the system counter (19.2 MHz) in microseconds: differences only
inline uint64_t CounterUs() {
    uint64_t ticks;
    asm volatile("mrs %0, cntpct_el0" : "=r"(ticks));
    return ticks * 5u / 96u;
}
constexpr uint32_t kHoldCapUs = 40000;        // a retrace held at most this late
constexpr uint64_t kMakingFramesUs = 150000;  // frames are being made: a token this recent
std::atomic<bool> g_frameDone{false};         // a draw sync token since the last retrace
std::atomic<uint64_t> g_lastTokenUs{0};
std::atomic<uint32_t> g_holds{0};
}  // namespace basara2_gxbreakpt
using basara2_gxbreakpt::g_frameDone;
using basara2_gxbreakpt::g_lastTokenUs;

namespace {

// The game's pre-retrace callback is `lwz r3,-23968(r13); b 0x803385F8`: the
// display manager object from small data, then the body.
constexpr uint32_t kPreRetraceBody = 0x803385F8u;
constexpr int32_t kDisplayManagerSdaOffset = -23968;

std::atomic<uint32_t> g_callback{0};
std::atomic<uint32_t> g_armedAt{0};
std::atomic<uint64_t> g_armMark{0};  // the render thread's queue when armed
std::atomic<bool> g_armed{false};
std::atomic<uint32_t> g_fired{0};
std::atomic<uint32_t> g_armedRetraces{0};  // retraces seen while armed
std::atomic<uint32_t> g_logged{0};

void Trace(const char* what, uint32_t value) {
    // The first few of each are enough to see the protocol work on hardware.
    if (g_logged.fetch_add(1, std::memory_order_relaxed) >= 24) {
        return;
    }
    char line[96];
    std::snprintf(line, sizeof(line), "[basara2] gx breakpoint %s 0x%08X", what, value);
    SwitchBootLogExternal(line);
}

// The breakpoint "reached": armed, and the render thread has drawn all the
// game thread gave it up to the arming - what the CP interrupt means on a Wii.
// Then the game's callback runs once, on `ctx` (an interrupt's registers).
void Deliver(CpuContext* ctx, const char* where, bool force = false) {
    if (!g_armed.load(std::memory_order_acquire) ||
        (!force && !WiinxGxRenderReached(g_armMark.load(std::memory_order_acquire)))) {
        return;
    }
    if (!g_armed.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    const uint32_t callback = g_callback.load(std::memory_order_acquire);
    if (callback == 0) {
        return;
    }
    const uint32_t fired = g_fired.fetch_add(1, std::memory_order_relaxed) + 1;
    if (fired <= 8 || (fired % 600) == 0) {
        Trace(where, g_armedAt.load(std::memory_order_relaxed));
    }
    InvokeIndirectCpu(callback, ctx);
}

}  // namespace

// Delivered as soon as the frame is drawn, not only at the next retrace. On a
// Wii the breakpoint interrupt comes when the GPU finishes, and Capcom's
// manager then wakes the main thread at once when the next XFB is free: a
// frame of 20 ms runs at ~50 fps. Delivered only at the retrace, every frame
// over 16.7 ms waited for the next one - a hard 30 fps (then 20) that the
// player saw as the game being stuck at 30 and slow (testing runs 8-9).
// Polled from the scheduler's idle loop and from translated loops' safe
// points (libdol-nx patch 0004); the retrace below stays as a fallback.
extern "C" void WiinxGuestInterruptPoll(CpuContext* ctx, bool deferred) {
    if (ctx == nullptr || !g_armed.load(std::memory_order_relaxed)) {
        return;
    }
    if (!deferred) {
        // the idle loop: its context, as the retrace callbacks get there
        Deliver(ctx, "fired (idle)");
        return;
    }
    if (!WiinxGxRenderReached(g_armMark.load(std::memory_order_acquire))) {
        return;
    }
    // a translated loop's safe point: an interrupt of its own, thread switches
    // held until it returns (as VI_HLE_ProcessRetracesDeferred delivers)
    GuestInterruptCallbackContext interrupt;
    OS_HLE_BeginDeferredGuestCallbacks();
    try {
        Deliver(interrupt.get(), "fired (safe point)");
    } catch (...) {
        OS_HLE_EndDeferredGuestCallbacks();
        throw;
    }
    OS_HLE_EndDeferredGuestCallbacks();
}

// GXSetBreakPtCallback(cb): returns the previous callback, as the SDK does.
extern "C" uint32_t Basara2_GXSetBreakPtCallback(uint32_t callback) {
    Trace("callback", callback);
    return g_callback.exchange(callback, std::memory_order_acq_rel);
}

// GXEnableBreakPt(fifo address): armed, with the frame's last FIFO bytes
// handed to the render thread and the queue marked there: once the render
// thread has run up to the mark, the frame is drawn - whatever the game has
// queued since (until build 12 it waited for the render thread to be idle,
// which also waited for the next frame and kept the two threads taking turns).
extern "C" void Basara2_GXEnableBreakPt(uint32_t fifoAddress) {
    g_armedAt.store(fifoAddress, std::memory_order_relaxed);
    dol::gx_native::submit();
    g_armMark.store(WiinxGxRenderMark(), std::memory_order_release);
    g_armedRetraces.store(0, std::memory_order_relaxed);
    g_armed.store(true, std::memory_order_release);
    Trace("armed at", fifoAddress);
}

extern "C" void Basara2_GXDisableBreakPt() {
    g_armed.store(false, std::memory_order_release);
}

// The game's VI pre-retrace callback (0x80344E6C), with the breakpoint
// interrupt delivered first if it is due and was not yet (the polls above
// normally beat it).
extern "C" void Basara2_PreRetraceCallback(CpuContext* ctx) {
    CpuContextScope scope(ctx);
    // (never held past a second retrace: should the render thread not go idle
    // - another thread drawing all along - the frame still moves on)
    const bool late = g_armed.load(std::memory_order_acquire) &&
                      g_armedRetraces.fetch_add(1, std::memory_order_relaxed) + 1 >= 2;
    Deliver(ctx, late ? "fired (retrace, render busy)" : "fired (retrace)", late);
    ctx->gpr[3] = Memory::Read32(ctx->gpr[13] + static_cast<uint32_t>(kDisplayManagerSdaOffset));
    InvokeIndirectCpu(kPreRetraceBody, ctx);
    g_frameDone.store(false, std::memory_order_release);  // (the next frame's own token from here)
}

// Frame pacing "fast" (the GRAPHIC tab's frame pacing, Basara2FramePacingFast):
// libdol-nx's VI asks before each retrace whether to hold it
// (WiinxViHoldRetrace, patch 0005). The manager swaps XFBs and wakes the main
// thread only at a retrace, once the frame's draw sync token has come: a frame
// of 20 ms waited for the retrace at 33.3 ms (30 fps), one of 38 ms for the
// one at 50 ms (20 fps) - testing run 14, a crowded battle at 21 fps with the
// game thread 19% idle. Held until the frame is done (its token written, its
// breakpoint reached), the retrace comes as soon as it is, and the next is
// counted from it: 20 ms frames run at 50 fps, 38 ms ones at 26. Never held
// past kHoldCapUs, nor when no frame is being made (no token for a while: a
// load, a stall), so retraces never stop.
extern "C" bool WiinxViHoldRetrace(uint32_t lateUs) {
    using namespace basara2_gxbreakpt;
    if (!Basara2FramePacingFast() || lateUs >= kHoldCapUs) {
        return false;
    }
    if (CounterUs() - g_lastTokenUs.load(std::memory_order_relaxed) > kMakingFramesUs) {
        return false;
    }
    const bool drawn = !g_armed.load(std::memory_order_acquire) ||
                       WiinxGxRenderReached(g_armMark.load(std::memory_order_acquire));
    if (g_frameDone.load(std::memory_order_acquire) && drawn) {
        return false;
    }
    const uint32_t held = g_holds.fetch_add(1, std::memory_order_relaxed) + 1;
    if (held <= 4 || held % 5000 == 0) {
        Trace("retrace held for the frame, us late", lateUs);
    }
    return true;
}

// libdol-nx's own GXSetDrawSync (src/platform/gx/gx_stubs.cpp): the SDK's dirty
// state, without the token.
extern "C" void GX__SetDrawSync_8016ed08(uint32_t token);

// GXSetDrawSync(token) (0x8038172C): what libdol-nx does, then the token
// reaches PE_TOKEN at once, as it would once the GPU passed it.
extern "C" void Basara2_GXSetDrawSync(uint32_t token) {
    GX__SetDrawSync_8016ed08(token);
    constexpr uint32_t kPeToken = 0xCC00100Eu;
    Memory::Write16(kPeToken, static_cast<uint16_t>(token));
    g_frameDone.store(true, std::memory_order_release);
    g_lastTokenUs.store(basara2_gxbreakpt::CounterUs(), std::memory_order_relaxed);
    static std::atomic<uint32_t> logged{0};
    if (logged.fetch_add(1, std::memory_order_relaxed) < 6) {
        Trace("draw sync token", token & 0xFFFFu);
    }
}

PPC_NATIVE_OVERRIDE_VOID(8038172C, Basara2_GXSetDrawSync, (uint32_t token), (token));
PPC_NATIVE_OVERRIDE(803804A4, Basara2_GXSetBreakPtCallback, uint32_t, (uint32_t callback), (callback));
PPC_NATIVE_OVERRIDE_VOID(803804E8, Basara2_GXEnableBreakPt, (uint32_t fifoAddress), (fifoAddress));
PPC_NATIVE_OVERRIDE_VOID(80380588, Basara2_GXDisableBreakPt, (), ());
PPC_NATIVE_OVERRIDE_VOID(80344E6C, Basara2_PreRetraceCallback, (CpuContext* ctx), (ctx));
