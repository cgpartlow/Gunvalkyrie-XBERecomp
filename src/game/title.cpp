// Esc or B on the title's PRESS START asks whether to leave the game (the question is the quick menu's,
// common/quick_menu.cpp ExitPrompt).
//
// The title is a task (vtable 0x1EDB50, update 0x138C50, the title's object in ecx), its state at +0x10 (a jump table
// at 0x13967C for 0 to 8) and +0x588 0 until its files have loaded. "Please press START to begin." shows in states 10
// (where it starts), 0 and 1 (left alone past 520 frames, 0x22A020: the character, then the logo put together) and 2
// (the logo at rest); START (the input manager's [0x233D60] method +0x5C, with the accept sound 0x10B) goes from 10, 0
// or 1 to 2, and from 2 to the title menu, 3 (NEW GAME, LOAD GAME, OPTIONS; left alone it goes back to 2). 5 goes on
// to the attract mode. Seen in the harness (SKIPLOGOS=1, START at frames 400 and 600). The update notes the frame it
// last saw PRESS START up.
#include <atomic>
#include <cstdint>

#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {
long GameFrame();  // hud.cpp

namespace {
std::atomic<long> g_press_start{-1000};  // the game frame PRESS START was last up
std::atomic<long> g_title{-1000};        // the game frame the title last updated, in any state
}  // namespace

// PRESS START is up: the title's update saw it this frame or the last few
bool PressStartUp() { return GameFrame() - g_press_start.load() <= 3; }
// the title is up (PRESS START, its menu, the logo coming together): its update ran this frame or the last few
bool TitleUp() { return GameFrame() - g_title.load() <= 3; }

}  // namespace gv

// 0x138C50, the title's update (ecx the title)
void TitleUpdate(X86Context& ctx, uint8_t*) {
    uint32_t title = ctx.ecx;
    if (!title || !mem::IsCommitted(title + 0x58C)) return;
    uint32_t state = ::kernel::R32(title + 0x10);
    gv::g_title = gv::GameFrame();
    if (::kernel::R32(title + 0x588) && (state <= 2 || (state >= 10 && state < 16))) gv::g_press_start = gv::GameFrame();
}
