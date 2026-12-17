// DEBUG > STAGE SELECT: play any stage from the hub, whatever the save has reached.
//
// The game keeps its progress in a block at [0x233D90]: +0 the stage being played (16 the hub, -1 between) and +8
// the stage to play next, which the hub's area select sets when an area is chosen (-1 until then; seen in the
// headless harness: +8 goes from -1 to 1 as Valley 1 is chosen, and +0 follows when the stage loads after the
// character select). With a stage chosen here, the next area chosen at the hub is swapped for it the frame the area
// select sets it, so NEXT STAGE, any area, then the character, loads the chosen stage.
//
// The stages, numbered as the game numbers them (its files st01_ to st10_, and the bosses' st21_ to st25_), named
// as the game names them (its table at 0x218014: the areas in stage order, then the bosses, taken to be in the order
// of their stages and of its spr_load_boss1 to 5). Each was loaded this way in the harness: the ten areas, four boss
// arenas with a boss's health bar, and 25 opening on the last boss's scene.
#include <cstdint>
#include <cstdlib>

#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {

struct Stage {
    int id;
    const char* name;
};
extern const Stage kStages[];
extern const int kStageCount;
const Stage kStages[] = {
    {1, "1 VALLEY 1"},          {2, "2 VALLEY 2"},           {3, "3 CIVILIAN BASE 1"}, {4, "4 CIVILIAN BASE 2"},
    {5, "5 VALLEY 3"},          {6, "6 NAGLFAR'S PIT 1"},    {7, "7 CIVILIAN BASE 3"}, {8, "8 NAGLFAR'S PIT 2"},
    {9, "9 YGGDRASILL 1"},      {10, "10 YGGDRASILL 2"},     {21, "BOSS 1 DAIHELLM"},  {22, "BOSS 2 NIDHOGG"},
    {23, "BOSS 3 MIMIR"},       {24, "BOSS 4 SVART"},        {25, "BOSS 5 IVALDI"},
};
const int kStageCount = int(sizeof kStages / sizeof kStages[0]);

int g_debug_stage = 0;  // quick_settings.cpp: DEBUG > STAGE SELECT, a kStages id, 0 off

namespace {
constexpr uint32_t kProgress = 0x233D90;  // the progress block's pointer
int32_t g_next_was = -1;
}  // namespace

}  // namespace gv

// 0x63780, BeginFrame: the area select's choice, swapped for the stage chosen here
void LevelFrame(X86Context&, uint8_t*) {
    static const int forced = std::getenv("DEBUGSTAGE") ? std::atoi(std::getenv("DEBUGSTAGE")) : 0;  // the harness
    if (forced) gv::g_debug_stage = forced;
    uint32_t g = ::kernel::R32(gv::kProgress);
    if (!g || !mem::IsCommitted(g + 8)) return;
    int32_t next = int32_t(::kernel::R32(g + 8));
    int32_t was = gv::g_next_was;
    gv::g_next_was = next;
    if (!gv::g_debug_stage || was != -1 || next <= 0 || next == 16 || next == gv::g_debug_stage) return;
    ::kernel::W32(g + 8, uint32_t(gv::g_debug_stage));
    gv::g_next_was = gv::g_debug_stage;
    LOGR("debug: stage %d chosen at the hub, stage %d loads instead (DEBUG > STAGE SELECT)", next, gv::g_debug_stage);
}
