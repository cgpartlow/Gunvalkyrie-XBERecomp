// The game's late "stop every sound" stops only the sounds that were faded out for it.
//
// To fade everything out (0xC2B80 with the sound -1, as the title is left with START and as scenes end) the game turns
// the fade's frames into milliseconds (times 16), starts the fade in every sound slot, and leaves a note to stop all
// sounds once it is over. The note's countdown (+0x7C) is set to the milliseconds but counted in frames (0xC3977), so
// it runs out 16 times later than the fade: after START's 240 frames, 3840 frames on, 64 seconds. By then other
// sounds play, and 0xC3990 stops those too, a loop for good. With the time the menus took just right it fell in a
// stage's opening, and the insertion machine's electricity went silent in the middle.
//
// Here the note, when it runs out, stops the slots whose own fade has gone to silence (or is on its way there) and
// leaves the rest. The tables of looping sounds the original clears with it (0xC3600) were cleared as the fade began.

#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "kernel/kernel.h"

namespace gv {
bool g_late_stop_faded_only = true;  // settings.toml late_stop_faded_only: false, everything
}  // namespace gv

namespace {
constexpr uint32_t kStopSlot = 0x10DC80;  // ecx the slot: stops and releases its buffer
constexpr uint32_t kSlots = 0x40;
// the sound manager
constexpr uint32_t kReady = 0x68, kFirstSlot = 0x6C;
// a slot
constexpr uint32_t kBuffer = 0x04;
constexpr uint32_t kFadeWay = 0xC0;    // 1 in, -1 out, 0 over
constexpr uint32_t kFadeLevel = 0xCC;  // 0 to 1
}  // namespace

// 0xC3989, the countdown has run out: esi the game's sound object, edi its note. True goes on past the stop (0xC39D2)
bool SoundLateStop(X86Context& ctx, uint8_t*) {
    using ::kernel::R32;
    if (!gv::g_late_stop_faded_only) return false;
    uint32_t manager = R32(ctx.esi + 4);
    if (!manager || !R32(manager + kReady)) return false;
    uint32_t spared = 0;
    for (uint32_t i = 0; i < kSlots; i++) {
        uint32_t slot = R32(manager + kFirstSlot + i * 4);
        if (!slot || !R32(slot + kBuffer)) continue;
        int32_t way = int32_t(R32(slot + kFadeWay));
        float level;
        uint32_t bits = R32(slot + kFadeLevel);
        std::memcpy(&level, &bits, sizeof level);
        if (way < 0 || (way == 0 && level <= 0.0f)) {
            ctx.ecx = slot;
            ::kernel::CallGuest(ctx, kStopSlot, {});
        } else {
            spared++;
        }
    }
    ::kernel::W32(ctx.edi, 0xFFFFFFFF);  // the note is free
    if (spared) LOGR("sound: a late stop of every sound left %u playing", spared);
    return true;
}
