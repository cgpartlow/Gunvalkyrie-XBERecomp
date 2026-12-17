// The HUD on a wide display (src/game/widescreen.cpp has the 3D). The renderer keeps the game's screen space draws
// 4:3 in the middle (gpu/screen_fit.h); this moves the HUD's sides out to the frame's sides, so a gauge at the
// console's left edge is at the wide frame's left edge, as far in as it was (DISPLAY > HUD: WIDE).
//
// The game's 2D is made by its tasks: the task loop (0x12970) calls each task's update (vtable +4) at 0x1298A, and
// a task adds sprites to the 2D sprite layer (a class with its table at 0x1D6CC8) as it updates. 0xC4990, 0xC4A00,
// 0xC4A80 and 0xC4BF0 each take a 64 byte record that 0xC3BA0 fills, its four corners in console pixels at +0x20
// (the last two put them through the layer's 2D matrix after). The layer draws its records at the end of the frame,
// so where a sprite belongs is known only while it is made: the task being updated is kept from 0x1298A to 0x1298D
// (HudTask, HudTaskEnd), and each sprite is recorded with it (HudSprite*).
//
// The HUD task (its update calls 0x3E710 at 0x3EFCD) draws the HUD in parts, a call each from 0x3E710 (HudPart*,
// HudPartEnd). A part's sprites are moved together at its end, by its anchor: a part entirely left of the middle
// (the gauge, the shield and fuel bars) to the left, entirely right of it (the weapons) to the right, across it
// (the sights, the warnings) left in the middle. A part's extent is kept across frames, so a bar that shrinks keeps
// its side. Another task's sprites stay in the middle unless kTasks gives an anchor. Debug mode logs each task and
// part the first time it draws, with where its sprites are, which is how a new one is found for kTasks.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {
extern bool g_hud_edges;  // quick_settings.cpp: DISPLAY > HUD
}

namespace {

enum Anchor : uint8_t { kMiddle, kLeft, kRight };

// 0x3E710's calls, in config/game.toml's order (HudPart0 is the first)
constexpr uint32_t kPartCalls[] = {0x3E77D, 0x3EAF2, 0x3EAFC, 0x3EB0D, 0x3EB2E, 0x3EB40, 0x3EB52,
                                   0x3EB64, 0x3EBBF, 0x3EC4C, 0x3ECEE, 0x3ED1A, 0x3ED50, 0x3ED9A,
                                   0x3EDAC, 0x3EDCE, 0x3EDF0, 0x3EE02, 0x3EE14};
constexpr int kPartCount = int(sizeof kPartCalls / sizeof kPartCalls[0]);

// tasks other than the HUD's whose sprites move, by their update function
struct TaskAnchor {
    uint32_t update;
    Anchor anchor;
};
constexpr TaskAnchor kTasks[] = {
    {0, kMiddle},  // none found yet: the audio logs' window goes right once debug mode names its task
};

float Shift(Anchor a) {
    if (a != kLeft && a != kRight) return 0;
    // the renderer squeezes console x toward the middle by 1 / widen: moved by 320 (widen - 1), the console's
    // left edge lands on the frame's
    float widen = app::WidenFactor();
    return 320.0f * (widen - 1.0f) * (a == kLeft ? -1.0f : 1.0f);
}

float* Corners(uint32_t record) { return static_cast<float*>(::kernel::HostPtr(record + 0x20)); }

void Move(uint32_t record, float shift) {
    float* c = Corners(record);
    for (int i = 0; i < 4; i++) c[i * 2] += shift;
}

struct Extent {
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    void Add(const float* c) {
        for (int i = 0; i < 4; i++) {
            x0 = std::min(x0, c[i * 2]);
            x1 = std::max(x1, c[i * 2]);
            y0 = std::min(y0, c[i * 2 + 1]);
            y1 = std::max(y1, c[i * 2 + 1]);
        }
    }
    void Add(const Extent& e) {
        x0 = std::min(x0, e.x0);
        x1 = std::max(x1, e.x1);
        y0 = std::min(y0, e.y0);
        y1 = std::max(y1, e.y1);
    }
};

std::vector<uint32_t> g_tasks;  // the tasks being updated, innermost last
int g_part = -1;                // the HUD part being drawn, -1 outside 0x3E710's calls
std::vector<uint32_t> g_part_sprites;
Extent g_part_seen[kPartCount];  // each part's sprites over every frame drawn
std::atomic<long> g_frame{0};
std::atomic<long> g_hud_frame{-1000};   // the last frame a HUD part drew
std::atomic<long> g_menu_frame{-1000};  // the last frame the in-game menu (pause) drew
constexpr uint32_t kMenuTask = 0x3A410; // the in-game menu's task (START in play: CONTINUE, RETRY, ...)

uint32_t Task() { return g_tasks.empty() ? 0 : g_tasks.back(); }

// debug mode: each task and HUD part, when it first draws and when it draws past where it had, with where its
// sprites are, into the log
std::map<std::pair<uint32_t, int>, Extent> g_named;   // what each has been logged with
std::map<std::pair<uint32_t, int>, Extent> g_naming;  // this frame's
void Name(uint32_t task, int part, const float* c) {
    static const bool on = std::getenv("XBE_CAPTURE_DIR") != nullptr;
    if (on) g_naming[std::make_pair(task, part)].Add(c);
}
void NameFrame() {
    for (auto& [key, e] : g_naming) {
        auto it = g_named.find(key);
        bool first = it == g_named.end();
        if (!first) {
            const Extent& was = it->second;
            constexpr float kPast = 16;
            if (e.x0 >= was.x0 - kPast && e.x1 <= was.x1 + kPast && e.y0 >= was.y0 - kPast && e.y1 <= was.y1 + kPast)
                continue;
        }
        static std::map<std::pair<uint32_t, int>, int> lines;
        if (++lines[key] > 3) continue;  // a moving one: its first few
        Extent& logged = g_named[key];
        logged.Add(e);
        const char* how = first ? "draws" : "now draws";
        if (key.second >= 0)
            LOGR("hud: task %05X part %d (call %05X) %s x %.0f to %.0f, y %.0f to %.0f", key.first, key.second,
                 kPartCalls[key.second], how, logged.x0, logged.x1, logged.y0, logged.y1);
        else
            LOGR("hud: task %05X %s x %.0f to %.0f, y %.0f to %.0f", key.first, how, logged.x0, logged.x1, logged.y0,
                 logged.y1);
    }
    g_naming.clear();
}

// HUDPROBE=frame (the headless harness): that frame's sprites and the next's, with their task and part, as made
void Probe(uint32_t record) {
    static const long want = std::getenv("HUDPROBE") ? std::atol(std::getenv("HUDPROBE")) : -1;
    if (want < 0 || g_frame < want || g_frame > want + 1) return;
    static FILE* f = std::fopen("hud_probe.txt", "w");
    if (!f) return;
    const float* c = Corners(record);
    std::fprintf(f, "%ld task %05X part %d %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f\n", g_frame.load(), Task(), g_part, c[0],
                 c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
    std::fflush(f);
}

void Sprite(uint32_t record) {
    Probe(record);
    if (Task() == kMenuTask) g_menu_frame = g_frame.load();
    Name(Task(), g_part, Corners(record));
    if (g_part >= 0) {
        g_part_sprites.push_back(record);  // moved with its part at the part's end
        return;
    }
    if (!gv::g_hud_edges) return;
    for (const TaskAnchor& t : kTasks)
        if (t.update && t.update == Task()) Move(record, Shift(t.anchor));
}

void PartBegin(int part) {
    g_part = part;
    g_part_sprites.clear();
}

}  // namespace

#define HUD_PART(n) \
    void HudPart##n(X86Context&, uint8_t*) { PartBegin(n); }
HUD_PART(0)
HUD_PART(1)
HUD_PART(2)
HUD_PART(3)
HUD_PART(4)
HUD_PART(5)
HUD_PART(6)
HUD_PART(7)
HUD_PART(8)
HUD_PART(9)
HUD_PART(10)
HUD_PART(11)
HUD_PART(12)
HUD_PART(13)
HUD_PART(14)
HUD_PART(15)
HUD_PART(16)
HUD_PART(17)
HUD_PART(18)
static_assert(kPartCount == 19, "a HudPart hook for each of 0x3E710's calls");

// a part's call returned: its sprites to its side, by where it has drawn
void HudPartEnd(X86Context&, uint8_t*) {
    int part = g_part;
    g_part = -1;
    if (part < 0 || g_part_sprites.empty()) return;
    g_hud_frame = g_frame.load();
    Extent now;
    for (uint32_t r : g_part_sprites) now.Add(Corners(r));
    Extent& seen = g_part_seen[part];
    seen.Add(now);
    Anchor a = seen.x1 <= 320.0f ? kLeft : seen.x0 >= 320.0f ? kRight : kMiddle;
    float shift = gv::g_hud_edges ? Shift(a) : 0.0f;
    if (shift != 0)
        for (uint32_t r : g_part_sprites) Move(r, shift);
    g_part_sprites.clear();
}

namespace gv {
// for controls.cpp: the main loop's frames, and those since a part of the HUD last drew (0 or 1 in play) and since
// the in-game menu last drew
long GameFrame() { return g_frame.load(); }
long FramesSinceHud() { return g_frame.load() - g_hud_frame.load(); }
long FramesSinceMenu() { return g_frame.load() - g_menu_frame.load(); }
}  // namespace gv

// a sprite recorded: the record in esi (0xC4990, 0xC4A80, 0xC4BF0) or edi (0xC4A00)
void HudSpriteEsi(X86Context& ctx, uint8_t*) { Sprite(ctx.esi); }
void HudSpriteEdi(X86Context& ctx, uint8_t*) { Sprite(ctx.edi); }

// 0x1298A, the task loop calling a task's update (ecx the task, its vtable's second entry), and 0x1298D back
void HudTask(X86Context& ctx, uint8_t*) {
    uint32_t vtable = ::kernel::R32(ctx.ecx);
    g_tasks.push_back(vtable ? ::kernel::R32(vtable + 4) : 0);
}
void HudTaskEnd(X86Context&, uint8_t*) {
    if (!g_tasks.empty()) g_tasks.pop_back();
}

// 0x621B0, the main loop's step
void HudFrame(X86Context&, uint8_t*) {
    g_frame++;
    g_part = -1;
    g_tasks.clear();
    NameFrame();
}
