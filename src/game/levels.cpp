// DEBUG > STAGE SELECT: play any stage from the hub, whatever the save has reached.
//
// The game keeps its progress in a block at [0x233D90]: +0 the stage being played (16 the hub, -1 between) and +8
// the stage to play next, which the hub's area select sets when an area is chosen (-1 until then; seen in the
// headless harness: +8 goes from -1 to 1 as Valley 1 is chosen, and +0 follows when the stage loads after the
// character select). With a stage chosen here, the next area chosen at the hub is swapped for it the frame the area
// select sets it, so NEXT STAGE, any area, then the character, loads the chosen stage. Seen in the harness going
// round stages: choosing an area puts -1 in +0 and the area's stage in +8 in one frame, from the title (+8 -1 before)
// and back from a stage by "Return to Briefing" alike (+0 and +8 the stage played before); so the swap is made when
// +0 turns -1 or +8 changes while it is -1. (It went by +8 leaving -1, which held only for the first stage of a
// session.) A stage that leads straight on to the next by itself is swapped too while a stage is chosen here.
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
    // the harness: DEBUGSTAGES="8,6,3" takes each in turn, the next once a stage has been swapped in
    static const char* cycle = std::getenv("DEBUGSTAGES");
    static int cycle_at = 0;
    if (cycle && !gv::g_debug_stage) {
        int n = 0, id = 0;
        for (const char* c = cycle;; c++) {
            if (*c >= '0' && *c <= '9') id = id * 10 + (*c - '0');
            else {
                if (id && n++ == cycle_at) break;
                id = 0;
                if (!*c) {
                    cycle_at = 0;  // past the end: from the start
                    c = cycle - 1;
                    n = 0;
                }
            }
        }
        gv::g_debug_stage = id;
    }
    uint32_t g = ::kernel::R32(gv::kProgress);
    if (!g || !mem::IsCommitted(g + 8)) return;
    int32_t now = int32_t(::kernel::R32(g));
    int32_t next = int32_t(::kernel::R32(g + 8));
    int32_t was = gv::g_next_was;
    gv::g_next_was = next;
    static int32_t now_was = -2;
    if (std::getenv("DEBUGSTAGES") && (now != now_was || next != was))
        LOGR("debug: progress now %d next %d", now, next);
    // an area chosen: +0 goes to -1 (between) as +8 takes the stage, or +8 changes while +0 is -1
    bool chosen = now == -1 && (now_was != -1 || next != was);
    now_was = now;
    if (!gv::g_debug_stage || !chosen || next <= 0 || next == 16 || next == gv::g_debug_stage) return;
    ::kernel::W32(g + 8, uint32_t(gv::g_debug_stage));
    gv::g_next_was = gv::g_debug_stage;
    LOGR("debug: stage %d chosen at the hub, stage %d loads instead (DEBUG > STAGE SELECT)", next, gv::g_debug_stage);
    if (cycle) {
        cycle_at++;
        gv::g_debug_stage = 0;  // the next in DEBUGSTAGES next frame
    }
}
