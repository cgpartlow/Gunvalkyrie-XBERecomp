// DISPLAY > SKIP LOGOS: the boot's SEGA, Smilebit and CRI logos end at once.
//
// Each logo is a task of its own (updates SEGA 0x45930, Smilebit 0x45960, CRI 0x459D0), one after another, and
// each counts its frames at the task's +0x14. The shared step 0x45720 fades in to 60, holds to 180, fades out to 240
// and past 240 ends the task (vtable +8), which makes the next one. CRI past 240 starts the title itself (a task made
// at 0x45AD8) and ends when the title is up. A hook puts the count at 0xF1 where each reads it, so each ends its
// own way and CRI still starts the title. Not in the attract mode (the progress block's +0x28 bit 2), whose CRI
// logo starts a demo instead. Found and checked in the harness (SKIPLOGOS=1): the title's tasks start at frame 272
// instead of 782.
#include <cstdint>
#include <cstdlib>

#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {

bool g_skip_logos = false;  // quick_settings.cpp / game_info.cpp: skip_logos

namespace {
constexpr uint32_t kProgress = 0x233D90;  // the progress block's pointer
constexpr uint32_t kSkipped = 0xF1;       // past the step's 240: the task ends
}  // namespace

// the attract mode: its logos and its recorded demos (the progress block's +0x28 bit 2). The demos play the keys
// recorded in reckey01 to 04.bin, so nothing of the PC's controls may touch them (controls.cpp)
bool Attract() {
    uint32_t g = ::kernel::R32(kProgress);
    return g && mem::IsCommitted(g + 0x28) && (::kernel::R32(g + 0x28) & 2);
}

namespace {

void Skip(uint32_t task) {
    static const bool forced = std::getenv("SKIPLOGOS") != nullptr;  // the harness
    if (!(g_skip_logos || forced) || !task || !mem::IsCommitted(task + 0x14) || Attract()) return;
    if (::kernel::R32(task + 0x14) < kSkipped) ::kernel::W32(task + 0x14, kSkipped);
}
}  // namespace

}  // namespace gv

// 0x45933: SEGA's update, before the shared step (the task in esi)
void SkipLogoSega(X86Context& ctx, uint8_t*) { gv::Skip(ctx.esi); }
// 0x45988: Smilebit's, once its picture is loaded
void SkipLogoSmilebit(X86Context& ctx, uint8_t*) { gv::Skip(ctx.esi); }
// 0x45A47: CRI's, where it reads its count to start the title
void SkipLogoCri(X86Context& ctx, uint8_t*) { gv::Skip(ctx.esi); }
