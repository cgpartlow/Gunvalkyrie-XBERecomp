// The loading screens' sideways slide stops in the middle.
//
// A loading screen's picture comes in as two halves that meet (class 0x1C550C, step 0x45EA0): the left one's place at
// +0x38 (across) and +0x3C (down), the right or lower one's at +0x40 and +0x44, each moved by a fifteenth of the
// screen (+0x48) a frame while the left one's is below 0 and the other's above. Down, that is 32 a frame and they meet
// at 0. Across it is 42.666668, and as the sums are rounded the 15th step ends at -0.0000076: still below 0, so a
// 16th was taken and drawn, the halves 42 pixels past each other for a frame before they were put at 0. They are held
// at 0 there instead. The step after ends the slide as before, so nothing takes a frame more or less.
#include <cstdint>
#include <cstring>

#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {

bool g_slide_stops = true;  // game_info.cpp: slide_stops

namespace {
float Place(uint32_t at) {
    uint32_t bits = ::kernel::R32(at);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}
}  // namespace

}  // namespace gv

// 0x46069: the step's places are worked out, before both halves are drawn (the slide in esi). Opening, the halves go
// the other way, off the screen, and never come here past 0
void SlideStops(X86Context& ctx, uint8_t*) {
    if (!gv::g_slide_stops) return;
    for (uint32_t at : {0x38u, 0x3Cu})
        if (gv::Place(ctx.esi + at) > 0) ::kernel::W32(ctx.esi + at, 0);
    for (uint32_t at : {0x40u, 0x44u})
        if (gv::Place(ctx.esi + at) < 0) ::kernel::W32(ctx.esi + at, 0);
}
