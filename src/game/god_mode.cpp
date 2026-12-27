// DEBUG > GOD MODE: the player always in the game's Mobius state, which nothing damages, and using no energy.
//
// The player's body counts the boosts of a combo at +0x1B4 (0x586C0). The 25th starts the Mobius state: the timer at
// +0x1C0 is set to 720 frames (0x23040). While it runs, the calls that hurt the player turn away (0x1D5C0 the hits;
// 0x1CC90, 0x1CCD0, 0x1D100 and 0x1D6F0 what holds or slows), and with the combo at 25 the game draws the state's glow
// (0x1A54A, 0x289A2), writes it on the HUD (0x3AC60) and gives the shots their power (0x1D360). The player's update
// takes one off the timer each frame (0x1F70E) and at 0 clears the combo, which ends the state.
//
// Here both are set again just before that, each frame. Turned off, the timer is left at its last frame, and the game
// ends the state its own way. Only in a stage, and once the glow can be drawn: at the hub its parts have no material,
// and drawing them there stops the game (0x769CC writes through the null pointer). The shield is not touched. A fall
// out of the stage is not a hit: the game deals with it (0x2195E) as it does without this.
//
// The energy: the halo's at +0x198 of the body (its most at +0x19C), which the special attacks take 100 or 200 of
// (0x1ED10, 0x1F9B0), and the boost's at +0x20C (1.2 full), which the dashes, the jumps and flying take. The player has
// a switch of the game's own for each, at +0x24 and +0x28, which nothing turns on: with it the update fills the gauge
// each frame (0x1EFE2, 0x1F07E), and the special attacks leave theirs alone. Both are on while this is; the gauges are
// filled here too, after the frame's moves, so the HUD does not show them dip.

#include <cstdint>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "kernel/kernel.h"

namespace gv {
bool g_god_mode = false;  // DEBUG > GOD MODE; not saved: each run starts with it off
}  // namespace gv

namespace {
constexpr uint32_t kShield = 0x194;  // 0 to 500
constexpr uint32_t kCombo = 0x1B4;
constexpr uint32_t kComboWas = 0x1B8;  // the frame before's: a change sets off the boost's animation
constexpr uint32_t kTimer = 0x1C0;
constexpr uint32_t kFullCombo = 25;
constexpr uint32_t kFrames = 720;  // as the game sets it
constexpr uint32_t kHalo = 0x198, kHaloMost = 0x19C;
constexpr uint32_t kBoost = 0x20C;
constexpr uint32_t kBoostMost = 0x1C24F4;  // the game's own constant: 1.2f
constexpr uint32_t kKeepHalo = 0x24, kKeepBoost = 0x28;  // of the player: the game's switches

constexpr uint32_t kProgress = 0x233D90;  // the progress block's pointer: +0 the stage being played (levels.cpp)
constexpr int32_t kHub = 16;
constexpr uint32_t kEffects = 0x748;  // of the player: its effects, the glow's parts among them (0x27850)

bool g_held = false;  // the state is on because of this

bool InStage() {
    uint32_t g = ::kernel::R32(kProgress);
    if (!g) return false;
    int32_t stage = int32_t(::kernel::R32(g));
    return stage > 0 && stage != kHub;
}

// each of the glow's parts there and with its material, as 0x288A0 and 0x769A0 find them
bool GlowReady(uint32_t player) {
    uint32_t effects = ::kernel::R32(player + kEffects);
    if (!effects) return false;
    uint32_t count = ::kernel::R32(effects + 0x24), parts = ::kernel::R32(effects + 0x30);
    if (!count || !parts) return false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t part = ::kernel::R32(parts + i * 4);
        if (!part) return false;
        uint32_t drawn = part + ::kernel::R32(::kernel::R32(part + 4) + 4) + 4;  // the part as what draws it takes it
        if (!::kernel::R32(drawn - 0x54)) return false;
    }
    return true;
}
}  // namespace

// 0x1F70E, the player's update about to count the timer down: edi the player, esi its body
void GodMode(X86Context& ctx, uint8_t*) {
    uint32_t body = ctx.esi;
    if (gv::g_god_mode) {
        if (int32_t(::kernel::R32(body + kShield)) <= 0) return;  // dead already
        if (!InStage() || !GlowReady(ctx.edi)) return;
        if (!g_held) LOGR("debug: god mode on");
        g_held = true;
        ::kernel::W32(body + kCombo, kFullCombo);
        ::kernel::W32(body + kComboWas, kFullCombo);
        ::kernel::W32(body + kTimer, kFrames);
        ::kernel::W32(ctx.edi + kKeepHalo, 1);
        ::kernel::W32(ctx.edi + kKeepBoost, 1);
        ::kernel::W32(body + kHalo, ::kernel::R32(body + kHaloMost));
        ::kernel::W32(body + kBoost, ::kernel::R32(kBoostMost));
    } else if (g_held) {
        LOGR("debug: god mode off");
        g_held = false;
        ::kernel::W32(ctx.edi + kKeepHalo, 0);
        ::kernel::W32(ctx.edi + kKeepBoost, 0);
        if (::kernel::R32(body + kTimer)) ::kernel::W32(body + kTimer, 1);
    }
}
