// The mouse in the game's own menus: the item under the cursor is selected at once, a left click chooses it, a right
// click goes back (common/pc_controls.cpp), the wheel moves the selection by one.
//
// Every list of the game moves its cursor with one of six functions of the input manager ([0x233D60], vtable
// 0x1C0630, +0x68 to +0x7C: 0x153B0, 0x154A0, 0x15590, 0x15680, 0x15770, 0x15860; up and down or left and right, held
// or not), each called every frame as (cursor, last, wrap, sound) and returning the cursor. MenuNav stands at their
// entries: when the mouse has moved onto another item it returns that item instead, so the selection goes straight
// there, through none of those between, with the game's own sound (0x10C) once. The menus are told apart by where
// they call from (the return address), and each one's items are where the game draws them, in its 640 x 480 screen
// (kMenus; read from the draw code and checked on the harness's pictures).
//
// The mouse takes the selection only as it moves, clicks or scrolls, so with it lying still over a menu the
// controller and the keys work as before.
//
// A click is a press of A: MenuAccept stands at the menus' test for A or START (0x14420) and says yes once, when the
// click was on an item of the list on screen, or where no list is (a message, a page of text, PRESS START). A menu
// that has just changed its item does not test for A in the same frame, so a click waits a few frames for the test.
// The title tests for A before it moves its cursor: over a list a click counts only once the cursor is on its item.
// Cutscenes test the same way to be skipped (0x12D239) and are left to the keys, as a stray click would skip them.
//
// Not among the six: the pause menu's own test for A (PauseAccept) and the tabs of Poe's Report (ReportTabs).
//
// Three lists scroll. Two of them work out their first shown item from the cursor alone (the cursor always at the
// bottom once past the first screenful), which would move the list under the mouse at each item, so while the mouse
// selects their first item stays unless the selection leaves the screen (PartsTop, StagesTop). Just above and below
// a list with more to show, the mouse scrolls it by one, again every kScrollFrames.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "common/pc_controls.h"
#include "common/quick_menu.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {
long GameFrame();  // hud.cpp

namespace {

struct Rect {
    float x0, y0, x1, y1;
    bool Has(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

// how a menu's items lie
enum class Lay {
    Rows,     // rows rows of pitch from the first's rect, the list's first shown item 0
    Rects,    // rows rects of their own
    Sides,    // YES and NO: the rect's left and right part, split at pitch
    Slider,   // 0 to 10 lamps from the rect's left edge, pitch apart: set where it is clicked or dragged
    Switch,   // ON and OFF, split at pitch: set by a click, not by moving over it (it is a value, not an item)
};

struct Menu {
    uint32_t from;  // the return address of its call
    Lay lay;
    Rect first;
    float pitch;
    int rows;
    const Rect* rects = nullptr;
    char top_base = 0;         // a list that scrolls: its first shown item is at [register + top_at]: 's' esi, 'b' ebx,
    uint32_t top_at = 0;       // 'p' the parts list's, [[esi + 0x14] + top_at]
};

// NEXT STAGE to EXIT, the bars of the headquarters menu
constexpr Rect kHub[] = {{155, 70, 470, 107}, {155, 107, 470, 146}, {155, 146, 470, 185}, {155, 185, 470, 227},
                         {155, 227, 470, 268}, {155, 268, 470, 305}, {215, 305, 425, 340}};
// OPTIONS, with PC GRAPHICS in its place (options_menu.cpp counts it so for the game's navigation)
constexpr Rect kOptions[] = {{95, 91, 545, 129},  {95, 129, 545, 168}, {95, 168, 545, 207}, {95, 207, 545, 244},
                             {95, 244, 545, 278}, {80, 278, 570, 317}, {80, 317, 570, 359}};
// the three saves and BACK
constexpr Rect kSaves[] = {{210, 160, 640, 208}, {225, 208, 640, 256}, {240, 256, 640, 321}, {270, 325, 640, 358}};

// the briefing's lists: 24 a row
constexpr Rect kList{88, 40, 232, 64};
constexpr Rect kYesNo{235, 225, 425, 285};

const Menu kMenus[] = {
    {0x1392A2, Lay::Rows, {212, 310, 428, 338}, 28, 3, nullptr, 's', 0x1C},  // the title, a fourth item once unlocked
    {0x1392B0, Lay::Rows, {212, 310, 428, 338}, 28, 3, nullptr, 's', 0x1C},
    {0x111B47, Lay::Rects, {}, 0, 7, kHub},
    {0x110E43, Lay::Sides, kYesNo, 315, 2},   // leave for the title?
    {0x0BFE08, Lay::Rects, {}, 0, 7, kOptions},
    {0x0BFE35, Lay::Switch, {288, 91, 545, 129}, 422, 2},     // VIBRATION
    {0x0BFE78, Lay::Slider, {317, 129, 545, 168}, 22.2f, 11},  // VOICE VOLUME
    {0x0BFED4, Lay::Slider, {317, 168, 545, 207}, 22.2f, 11},  // MUSIC VOLUME
    {0x0BFF30, Lay::Slider, {317, 207, 545, 244}, 22.2f, 11},  // EFFECTS VOLUME
    {0x0C2363, Lay::Rects, {}, 0, 4, kSaves},
    {0x0C16A4, Lay::Sides, kYesNo, 315, 2},   // overwrite?
    {0x0C1A18, Lay::Sides, kYesNo, 315, 2},
    {0x115597, Lay::Rows, kList, 24, 4},      // POWER UP: GUN, GEARSKIN, EXTRA ITEM, BACK
    {0x115674, Lay::Rows, {240, 52, 548, 84}, 32, 7, nullptr, 'p', 0x28},  // its parts
    {0x119EBB, Lay::Rows, kList, 24, 5},      // the areas
    {0x118725, Lay::Rows, kList, 24, 6},      // GO, MISSION, OUTLINE, ENEMY, CAUTION, BACK
    {0x116989, Lay::Rows, kList, 24, 3},      // KELLY, SABUROUTA, BACK
    {0x117154, Lay::Rows, kList, 24, 2},      // YES, NO
    // the title's fourth item: every stage in one list, then the same lists as the briefing's
    {0x173C5D, Lay::Rows, {88, 56, 232, 80}, 24, 4, nullptr, 'b', 0x52C},
    {0x172CA5, Lay::Rows, kList, 24, 6},
    {0x170BFB, Lay::Rows, kList, 24, 5},
    {0x1716F5, Lay::Rows, kList, 24, 2},
    {0x039CF5, Lay::Rows, {212, 144, 428, 192}, 48, 4},  // the pause menu
    {0x039F65, Lay::Sides, kYesNo, 315, 2},              // and its question
};

constexpr uint32_t kSound = 0x233CA4;        // the sound manager's pointer, its play method +0x2C (id, 0)
constexpr uint32_t kMoveSound = 0x10C;
constexpr long kClickAsks = 10;     // a click waits this many frames in which a menu asks, for its test for A (the
                                    // pilots' lists ask nothing while the pilots turn),
constexpr long kClickFrames = 90;   // and this long at most
constexpr long kScrollFrames = 12;  // between two steps of a list scrolled from its edge
constexpr float kScrollEdge = 16;   // the height of the place above and below a list that scrolls it

// the mouse, read once a frame by the first menu that asks
struct Mouse {
    long frame = -1;
    long asks = 0;  // frames in which a menu asked
    bool over = false, held = false, moved = false;
    float x = -1, y = -1;
    int wheel = 0;
    long click = -1000;      // the frame of a click not used yet
    long click_ask = 0;      // and its place in asks
    long accepted = -1000;   // the frame a click was given to a menu as A: the same answer for all of it
    long menu = -1000;       // the frame a menu last asked
};
Mouse g_mouse;
long g_list_frame = -1000;  // a list last asked where the cursor is
long g_landed = -1000;      // the click (its frame) that has put the cursor on its item, and the item
int64_t g_landed_on = -1;
uint32_t g_drag = 0;        // the slider being dragged, by its call
long g_scrolled = -1000;    // the frame a list was last scrolled from its edge
long g_took = -1000;        // the frame the mouse last chose an item, and in which menu
uint32_t g_took_in = 0;

void Update() {
    long frame = GameFrame();
    Mouse& m = g_mouse;
    if (m.frame == frame) return;
    bool fresh = frame - m.menu <= 2;  // a menu was up already: a place the mouse was before is known
    m.frame = m.menu = frame;
    m.asks++;
    MenuShown();
    MenuPointer p = ReadMenuPointer();
    m.moved = p.over && m.over && fresh && (std::fabs(p.x - m.x) > 0.4f || std::fabs(p.y - m.y) > 0.4f);
    // a slow movement adds up: the place moves on only when it counted
    if (m.moved || !fresh || p.over != m.over) m.x = p.x, m.y = p.y;
    m.over = p.over;
    m.held = p.over && p.held;
    m.wheel = TakeMenuWheel();
    if (TakeMenuClick() && p.over) {
        m.click = frame;
        m.click_ask = m.asks;
        m.x = p.x, m.y = p.y;
    }
    if (!m.held) g_drag = 0;
}

bool Clicked() {
    return g_mouse.frame - g_mouse.click <= kClickFrames && g_mouse.asks - g_mouse.click_ask <= kClickAsks;
}

// over a list: a click has put the cursor on its item (what it is, a number or a tab), or has come to nothing, on no
// item or with the mouse gone on to another
void Land(int64_t item) {
    if (!Clicked()) return;
    if (item < 0 || (g_landed == g_mouse.click && g_landed_on != item)) {
        g_mouse.click = -1000;
        return;
    }
    g_landed = g_mouse.click;
    g_landed_on = item;
}

uint32_t Top(const Menu& menu, X86Context& ctx) {
    uint32_t base = menu.top_base == 's' ? ctx.esi : menu.top_base == 'b' ? ctx.ebx : 0;
    if (menu.top_base == 'p') base = mem::IsCommitted(ctx.esi + 0x14) ? ::kernel::R32(ctx.esi + 0x14) : 0;
    if (!base || !mem::IsCommitted(base + menu.top_at)) return 0;
    uint32_t top = ::kernel::R32(base + menu.top_at);
    return top < 64 ? top : 0;
}

// the item under the mouse, or -1
int ItemAt(const Menu& menu, uint32_t top, uint32_t last) {
    float x = g_mouse.x, y = g_mouse.y;
    int item = -1;
    if (!g_mouse.over) return -1;
    if (menu.lay == Lay::Rects) {
        for (int i = 0; i < menu.rows && item < 0; i++)
            if (menu.rects[i].Has(x, y)) item = i;
    } else if (menu.lay == Lay::Sides) {
        if (menu.first.Has(x, y)) item = x < menu.pitch ? 0 : 1;
    } else if (menu.lay == Lay::Rows) {
        Rect all = menu.first;
        all.y1 = all.y0 + menu.pitch * float(menu.rows);
        if (all.Has(x, y)) item = int(top) + int((y - all.y0) / menu.pitch);
    }
    return item >= 0 && uint32_t(item) <= last ? item : -1;
}

// -1 or 1 with the mouse just above or below a list with more to show that way
int EdgeAt(const Menu& menu, uint32_t top, uint32_t last) {
    if (!menu.top_base || !g_mouse.over) return 0;
    const Rect& r = menu.first;
    float x = g_mouse.x, y = g_mouse.y, end = r.y0 + menu.pitch * float(menu.rows);
    if (x < r.x0 || x >= r.x1) return 0;
    if (top > 0 && y >= r.y0 - kScrollEdge && y < r.y0) return -1;
    if (top + uint32_t(menu.rows) <= last && y >= end && y < end + kScrollEdge) return 1;
    return 0;
}

void MoveSound(X86Context& ctx) {
    uint32_t sound = ::kernel::R32(kSound);
    if (!sound) return;
    uint32_t ecx = ctx.ecx;
    ctx.ecx = sound;
    ::kernel::CallGuest(ctx, ::kernel::R32(::kernel::R32(sound) + 0x2C), {kMoveSound, 0});
    ctx.ecx = ecx;
}

}  // namespace

// a click is A for the menu asking now
bool MenuClick() {
    Update();
    long frame = g_mouse.frame;
    if (g_mouse.accepted == frame) return true;
    if (!Clicked()) return false;
    bool list = frame - g_list_frame <= 1;
    if (list && g_landed != g_mouse.click) return false;
    g_mouse.click = -1000;
    g_mouse.accepted = frame;
    return true;
}

}  // namespace gv

// 0x153B0, 0x154A0, 0x15590, 0x15680, 0x15770, 0x15860, at their entries (the return address, the cursor, the last
// item, wrap and sound on the stack; esi and ebx still the caller's): true leaves with eax the item the mouse chose
bool MenuNav(X86Context& ctx, uint8_t*) {
    using namespace gv;
    uint32_t from = ::kernel::R32(ctx.esp);
    const Menu* menu = nullptr;
    for (const Menu& m : kMenus)
        if (m.from == from) menu = &m;
    if (!menu) return false;
    Update();
    uint32_t cur = ::kernel::R32(ctx.esp + 4), last = ::kernel::R32(ctx.esp + 8);
    bool sound = ::kernel::R32(ctx.esp + 16) != 0;
    int to = -1;
    Mouse& m = g_mouse;
    if (menu->lay == Lay::Slider || menu->lay == Lay::Switch) {
        // a value of the selected row: from a click on it, a slider's until the button is let go
        if (Clicked() && m.over && menu->first.Has(std::max(m.x, menu->first.x0), m.y) && m.x > menu->first.x0 - 22) {
            m.click = -1000;
            if (menu->lay == Lay::Slider) g_drag = from;
            else to = m.x < menu->pitch ? 0 : 1;
        }
        if (g_drag == from) to = std::clamp(int(std::ceil((m.x - menu->first.x0) / menu->pitch)), 0, int(last));
    } else if (!g_drag) {
        uint32_t top = Top(*menu, ctx);
        int item = ItemAt(*menu, top, last), edge = item < 0 ? EdgeAt(*menu, top, last) : 0;
        g_list_frame = m.frame;
        // the pause menu without RETRY to offer: its first item is not one (0x39D09 moves off it)
        if (from == 0x039CF5 && item == 0 && ::kernel::R32(ctx.esi + 0x230) == 1) item = -1;
        Land(item);
        if (item >= 0 && (m.moved || Clicked())) {
            to = item;
        } else if (m.wheel) {
            to = std::clamp(int(cur) + (m.wheel > 0 ? -1 : 1), 0, int(last));
        } else if (edge && (m.frame - g_scrolled >= kScrollFrames)) {
            to = edge < 0 ? int(top) - 1 : int(top) + menu->rows;
            g_scrolled = m.frame;
        }
    }
    if (to < 0 || uint32_t(to) == cur) return false;
    g_took = m.frame;
    g_took_in = from;
    if (sound) MoveSound(ctx);
    ctx.eax = uint32_t(to);
    return true;
}

// 0x14420, the menus' test for A or START: true leaves with eax not 0
bool MenuAccept(X86Context& ctx, uint8_t*) {
    if (::kernel::R32(ctx.esp) == 0x12D23C) return false;  // a cutscene, to be skipped
    if (!gv::MenuClick()) return false;
    ctx.eax = 0x20000;
    return true;
}

// 0x3A4FA and 0x3A621, the pause menu's and its question's test of the pad's pressed buttons (eax), 0x101 for A
void PauseAccept(X86Context& ctx, uint8_t*) {
    if (gv::MenuClick()) ctx.eax |= 1;
}

// 0x1147C8, Poe's Report with its tabs to choose from (esi the task, the chosen tab at +0x44). A tab is 0x24 bytes
// (0x226808, 12 of them): its place's number, page, label and at +0x0C whether it is there; the places are at
// 0x226A48, 16 bytes each
void ReportTabs(X86Context& ctx, uint8_t*) {
    using namespace gv;
    constexpr uint32_t kTabs = 0x226808, kPlaces = 0x226A48;
    constexpr float kWidth = 134, kHeight = 54;
    Update();
    Mouse& m = g_mouse;
    uint32_t over = 0;
    for (uint32_t tab = kTabs; tab < kTabs + 12 * 0x24 && m.over; tab += 0x24) {
        uint32_t place = ::kernel::R32(tab);
        if (!::kernel::R32(tab + 0x0C) || place >= 12) continue;
        float at[2];
        std::memcpy(at, ::kernel::HostPtr(kPlaces + place * 16), sizeof at);
        if (Rect{at[0], at[1], at[0] + kWidth, at[1] + kHeight}.Has(m.x, m.y)) over = tab;
    }
    g_list_frame = m.frame;
    Land(over ? int64_t(over) : -1);
    if (!over || !(m.moved || Clicked()) || ::kernel::R32(ctx.esi + 0x44) == over) return;
    ::kernel::W32(ctx.esi + 0x44, over);
    MoveSound(ctx);
}

// 0x170CAC, the five pilots' list (the title's fourth item) about to turn its ring of pilots to the chosen one (esi
// the task: the item before at +0x504 and now at +0x500). The game turns by one place either way, or none at all for
// an item further off, which its own cursor never makes; from one to another two away it is turned by two: each
// pilot's place to come (+0x550, five of them, from +0x53C) and the turn, in fifths (+0x578), as for one
void PilotTurn(X86Context& ctx, uint8_t*) {
    int by = (int(::kernel::R32(ctx.esi + 0x500)) - int(::kernel::R32(ctx.esi + 0x504)) + 10) % 5;
    if (by != 2 && by != 3) return;
    if (by == 3) by = -2;
    for (uint32_t i = 0; i < 5; i++)
        ::kernel::W32(ctx.esi + 0x550 + i * 4, uint32_t((int(::kernel::R32(ctx.esi + 0x53C + i * 4)) + by + 5) % 5));
    ::kernel::W32(ctx.esi + 0x578, uint32_t(by));
}

namespace {
uint32_t g_parts_top = 0;                       // the parts list's first shown item before the game changes it
uint32_t g_stages_top = 0, g_stages_at = 0;     // the stage list's, and the item it was kept for
bool g_stages_kept = false;

uint32_t Keep(uint32_t top, uint32_t cursor, uint32_t shown) {
    if (cursor < top) return cursor;
    return cursor >= top + shown ? cursor - shown + 1 : top;
}
}  // namespace

// 0x11A7A0, the parts list told its cursor (ecx the list), and 0x11A7BC in it, the first shown item (ebp the list,
// +0x28) just worked out from the cursor (eax)
void PartsBefore(X86Context& ctx, uint8_t*) { g_parts_top = ::kernel::R32(ctx.ecx + 0x28); }
void PartsTop(X86Context& ctx, uint8_t*) {
    if (gv::g_took != gv::GameFrame() || gv::g_took_in != 0x115674) return;
    ::kernel::W32(ctx.ebp + 0x28, Keep(g_parts_top, ctx.eax, 7));
}

// 0x173C7D, the stage list's (ebx the task, +0x52C), worked out from the cursor (eax) every frame
void StagesTop(X86Context& ctx, uint8_t*) {
    uint32_t top = ::kernel::R32(ctx.ebx + 0x52C);
    top = std::min(top, 12u);
    if (gv::g_took == gv::GameFrame() && gv::g_took_in == 0x173C5D) g_stages_kept = true;
    else if (ctx.eax != g_stages_at) g_stages_kept = false;
    if (g_stages_kept) top = Keep(g_stages_top, ctx.eax, 4);
    ::kernel::W32(ctx.ebx + 0x52C, top);
    g_stages_top = top;
    g_stages_at = ctx.eax;
}
