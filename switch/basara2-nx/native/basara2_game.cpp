// Sengoku Basara 2 Heroes (RBSJ08): what the libraries cannot know about this game.
//
// The scheduler's globals, from `libdol-nx/tools/wiinx-scan os-globals
// disc/sys/main.dol` (found at SelectThread, 0x80362CB4). The SDK's VI, GX,
// AX, DSP and other variables are in ../globals.json.
#include "guest_os_layout.h"

namespace {

RuntimeGuestOs::Layout GuestOsLayout() {
    RuntimeGuestOs::Layout layout;
    layout.run_queue = 0x805A11B0u;
    layout.run_queue_bits = 0x80662988u;
    layout.reschedule = 0x80662984u;
    layout.scheduler_disable_count = 0x80662980u;
    layout.default_thread = 0x805A0E98u;
    layout.idle_thread = 0x805A12B0u;
    layout.interrupt_handler_table_ptr = 0x80662960u;
    layout.alarm_queue_r13_offset = 0x00005378u;
    layout.load_context = 0x8035C6A0u;
    // switch_thread_callback_ptr: not confirmed by the scanner, so left out
    return layout;
}

struct Install {
    Install() { RuntimeGuestOs::install(GuestOsLayout()); }
};
const Install g_install;

}  // namespace
