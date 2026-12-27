// OPTIONS > PC GRAPHICS: a row of the game's options screen that opens the quick menu (src/common/quick_menu.cpp).
//
// The options screen is a task (update 0xBFA80, vtable 0x1D43B8). Its rows are VIBRATION, VOICE, MUSIC and EFFECTS
// VOLUME, BACK TO THE DEFAULT SETTING and BACK, its cursor at +0xA0 (0 to 5, BACK, 5, when it opens). The screen's
// picture (spr_optionscreen.spr: two 512 x 512 A8R8G8B8 textures) holds every row in one 508 x 480 sprite, labels
// and all, with a gap between EFFECTS VOLUME and BACK TO THE DEFAULT SETTING where a sixth setting once was (the
// second texture still has its lit label, ANALOG STICK, sprite 9). The selected row's label is lit by a second sprite
// over it, its alpha pulsing (0xBEDC0, the rects at 0x21BE08 by cursor).
//
// The row is drawn in the gap from the screen's own textures, through the 2D sprite layer the game draws with
// ([0x233D5C], its method 0xC3EA0 takes a sheet of sprites, a position and a list of rects, as the screen's draws do):
// the BACK row's tube (texture 0, x 96 to 508, y 324 to 356), and over it "PC GRAPHICS" put together from the
// letters of BACK TO THE DEFAULT SETTING and VIBRATION, unlit from the first texture, lit from the second. The game's
// labels have no P: it is the R's top over the F's bottom (the art deco R has a straight leg, the F a bare stem).
// The sprites are this file's own (a sheet in guest memory with the textures' ids from the screen's sheet, +0x6C),
// so the upscaled UI's textures, which replace the same two, apply to them too.
//
// The cursor: the rows are counted 0 to 6 with this one at 4 while the game's navigation runs (0x153B0, called at
// 0xBFE05: the cursor, the last row, wrap and sound), and the game keeps 6 for it, past its jump table (0xBFE10), so
// none of its actions run and B still goes to BACK (0xC0137). A or START on it (the pads' pressed masks, as 0x14420
// reads them) opens the quick menu with the screen's accept sound (0xC0880, 0x10B). The help panel's text (0xBEBE0
// gets it by the cursor's message from 0x21BDB0) is this file's while it is selected.
#include <cstdint>
#include <cstring>

#include "common/quick_menu.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

namespace gv {
bool MenuClick();  // menu_mouse.cpp

namespace {

constexpr uint32_t kSpriteLayer = 0x233D5C;  // the 2D sprite layer's pointer
constexpr uint32_t kLayerDraw = 0xC3EA0;     // its rect list draw (vtable +0x18): sheet, position, list, count, 1
constexpr uint32_t kPads = 0x233CA0;         // the pads' object: each port's pressed buttons at +0x294 to +0x2A0
constexpr uint32_t kAcceptOrStart = 0x28000;
constexpr uint32_t kPlaySound = 0xC0880;  // the screen's sound (this, id)
constexpr uint32_t kAcceptSound = 0x10B;

constexpr uint32_t kOurs = 6;     // the game's cursor on this row
constexpr int kVirtualRow = 4;    // and its place while the game moves the cursor
constexpr int kGameRows = 6;

constexpr float kTexture = 512.0f;
constexpr int kTubeY = 245;  // the gap is y 244 to 277; the tube is 32 high
constexpr int kLabelY = kTubeY + 3;
constexpr int kCenterX = 322;  // the BACK and BACK TO THE DEFAULT SETTING labels' middle

// A letter's rect in the lit label texture (the second); the unlit one is at the same place in the screen's picture
// (the first texture, drawn at x 18): BACK TO THE DEFAULT SETTING lit at y 16 is unlit at x + 56, y 283; VIBRATION
// lit at y 40 is unlit at x + 0, y 97.
struct Row {
    int lit_y, unlit_dx, unlit_y;
};
constexpr Row kDefault{16, 56, 283}, kVibration{40, 0, 97};
struct Piece {
    const Row* row;
    int x0, x1, r0, r1;  // columns of the lit texture, rows of the letter's 24
    int dx = 0, dy = 0;  // drawn this far from there, dx from the letter's left
};
struct Letter {
    Piece parts[4];  // the first as wide as the letter
    int count;
};
// P: R's top, its last row without the start of the leg, which takes the glow beside F's stem; F's bottom
constexpr Letter kP = {{{&kVibration, 150, 162, 0, 11},
                         {&kVibration, 150, 159, 11, 12},
                         {&kDefault, 263, 266, 12, 13, 9, -1},
                         {&kDefault, 254, 266, 12, 24}},
                        4};
constexpr Letter kLabel[] = {
    kP,
    {{{&kDefault, 129, 140, 0, 24}}, 1},                                     // C
    {{{&kDefault, 152, 160, 0, 24}}, 1},                                     // the space between BACK and TO
    {{{&kDefault, 379, 392, 0, 24}}, 1},                                     // G
    {{{&kVibration, 150, 163, 0, 24}}, 1},                                   // R
    {{{&kDefault, 118, 129, 0, 24}}, 1},                                     // A
    kP,
    {{{&kDefault, 202, 216, 0, 24}}, 1},                                     // H
    {{{&kDefault, 358, 366, 0, 24}}, 1},                                     // I
    {{{&kDefault, 129, 140, 0, 24}}, 1},                                     // C
    {{{&kDefault, 313, 325, 0, 24}}, 1},                                     // S
};
constexpr int kPieces = [] {  // parts in kLabel
    int n = 0;
    for (const Letter& l : kLabel) n += l.count;
    return n;
}();

constexpr char kHelp[] = "Open the PC settings: display,\rgraphics, sound and controls.";

// The upscaled UI has the unlit label whole, in a part of the picture the game draws nothing from (common/ui_words.cpp's
// kGrounds): laid over the pieces, whose glow is cut off at their sides. The game's own picture is empty there
constexpr int kWholeX = 8, kWholeY = 484, kWholeW = 152, kWholeLeft = 14;  // the first piece is this far into it

// guest memory: the sheet (the tube, then each piece unlit, then each lit, then the whole label), the rect lists, the
// position, the text
struct Guest {
    uint32_t sheet = 0, list = 0, pos = 0, help = 0;
    uint32_t textures[2] = {};
};
Guest g;
constexpr int kSprites = 2 + 2 * kPieces;

void Def(uint32_t at, uint32_t texture, int x0, int y0, int x1, int y1) {
    float d[6] = {x0 / kTexture, y0 / kTexture, x1 / kTexture, y1 / kTexture, float(x1 - x0), float(y1 - y0)};
    ::kernel::W32(at, 1);
    ::kernel::W32(at + 4, texture);
    std::memcpy(::kernel::HostPtr(at + 8), d, sizeof d);
}

// the sheet for the textures the screen's sheet has now (they are loaded with the screen)
bool Ready(uint32_t screen_sheet) {
    if (!screen_sheet || !mem::IsCommitted(screen_sheet + 2 * 32 + 4)) return false;
    uint32_t t0 = ::kernel::R32(screen_sheet + 4), t1 = ::kernel::R32(screen_sheet + 2 * 32 + 4);
    if (!g.sheet) {
        g.sheet = mem::AllocSystem(kSprites * 32);
        g.list = mem::AllocSystem(kSprites * 16);
        g.pos = mem::AllocSystem(16);
        g.help = mem::AllocSystem(sizeof kHelp);
        if (!g.sheet || !g.list || !g.pos || !g.help) {
            LOGE("options: no guest memory for the PC GRAPHICS row");
            g.sheet = 0;
            return false;
        }
        std::memcpy(::kernel::HostPtr(g.help), kHelp, sizeof kHelp);
    }
    if (g.textures[0] == t0 && g.textures[1] == t1) return true;
    g.textures[0] = t0;
    g.textures[1] = t1;
    Def(g.sheet, t0, 96, 324, 508, 356);
    int n = 1;
    for (int lit = 0; lit < 2; lit++)
        for (const Letter& l : kLabel)
            for (int i = 0; i < l.count; i++) {
                const Piece& p = l.parts[i];
                if (lit) Def(g.sheet + n * 32, t1, p.x0, p.row->lit_y + p.r0, p.x1, p.row->lit_y + p.r1);
                else Def(g.sheet + n * 32, t0, p.x0 + p.row->unlit_dx, p.row->unlit_y + p.r0, p.x1 + p.row->unlit_dx,
                         p.row->unlit_y + p.r1);
                n++;
            }
    Def(g.sheet + n * 32, t0, kWholeX, kWholeY, kWholeX + kWholeW, kWholeY + 24);
    return true;
}

void Entry(uint32_t at, int x0, int y0, int x1, int y1, int sprite, uint32_t flags) {
    ::kernel::W16(at, uint16_t(int16_t(x0)));
    ::kernel::W16(at + 2, uint16_t(int16_t(y0)));
    ::kernel::W16(at + 4, uint16_t(int16_t(x1)));
    ::kernel::W16(at + 6, uint16_t(int16_t(y1)));
    ::kernel::W32(at + 8, 0xFFFFFFFF);
    ::kernel::W32(at + 12, (uint32_t(sprite) << 16) | flags);
}

// the layer's draw of g.list's first count rects at (x, y), in the colour given
void Draw(X86Context& ctx, float x, float y, uint32_t color, int count) {
    uint32_t layer = ::kernel::R32(kSpriteLayer);
    if (!layer) return;
    std::memcpy(::kernel::HostPtr(g.pos), &x, 4);
    std::memcpy(::kernel::HostPtr(g.pos + 4), &y, 4);
    ::kernel::W32(g.pos + 8, 0x10);  // the screen's layer
    ::kernel::W32(g.pos + 12, color);
    uint32_t ecx = ctx.ecx;
    ctx.ecx = layer;
    ::kernel::CallGuest(ctx, kLayerDraw, {g.sheet, g.pos, g.list, uint32_t(count), 1});
    ctx.ecx = ecx;
}

// the label's left edge
int LabelX() {
    int width = 0;
    for (const Letter& l : kLabel) width += l.parts[0].x1 - l.parts[0].x0;
    return kCenterX - width / 2;
}

// the label's rects from its first sprite: the unlit pieces (sprite 1 on) or the lit ones
int LabelEntries(uint32_t at, int first_sprite, uint32_t flags) {
    int x = LabelX(), n = 0, sprite = first_sprite;
    for (const Letter& l : kLabel) {
        for (int i = 0; i < l.count; i++) {
            const Piece& p = l.parts[i];
            Entry(at + n * 16, x + p.dx, kLabelY + p.r0 + p.dy, x + p.dx + p.x1 - p.x0, kLabelY + p.r1 + p.dy,
                  sprite++, flags);
            n++;
        }
        x += l.parts[0].x1 - l.parts[0].x0;
    }
    return n;
}

float F32(uint32_t va) {
    float f;
    std::memcpy(&f, ::kernel::HostPtr(va), 4);
    return f;
}

bool Pressed() {
    uint32_t pads = ::kernel::R32(kPads);
    if (!pads) return false;
    uint32_t m = 0;
    for (uint32_t off = 0x294; off <= 0x2A0; off += 4) m |= ::kernel::R32(pads + off);
    return (m & kAcceptOrStart) != 0;
}

}  // namespace
}  // namespace gv

// 0xBEC21, in the screen's background draw (0xBEBE0, esi the screen) after the picture: the tube and its unlit label,
// at the screen's slide (+0x90, +0x94)
void PcRowDraw(X86Context& ctx, uint8_t*) {
    using namespace gv;
    uint32_t screen = ctx.esi;
    if (!Ready(::kernel::R32(screen + 0x6C))) return;
    // the tube and the label: from the picture, as its own sprites are (flags 0x2000)
    Entry(g.list, 18 + 96, kTubeY, 18 + 508, kTubeY + 32, 0, 0x2000);
    int n = 1 + LabelEntries(g.list + 16, 1, 0x2000), x = LabelX() - kWholeLeft;
    Entry(g.list + n++ * 16, x, kLabelY, x + kWholeW, kLabelY + 24, kSprites - 1, 0x2000);
    Draw(ctx, F32(screen + 0x90), F32(screen + 0x94), 0xFFFFFFFF, n);
}

// 0xBEE2E, in the selected row's highlight (0xBEDC0: the position at esp+4, its pulsing colour at esp+0x10): this row's
// lit label instead of the rect the cursor would index past the table; true goes to the function's end (0xBEE50)
bool PcRowHighlight(X86Context& ctx, uint8_t*) {
    using namespace gv;
    uint32_t screen = ctx.esi;
    if (::kernel::R32(screen + 0xA0) != kOurs) return false;
    if (!Ready(::kernel::R32(screen + 0x6C))) return true;
    int n = LabelEntries(g.list, 1 + kPieces, 0);
    Draw(ctx, F32(ctx.esp + 4), F32(ctx.esp + 8), ::kernel::R32(ctx.esp + 0x10), n);
    return true;
}

// 0xBFE05, the screen's call of the cursor's movement (the cursor and the last row on the stack): counted with this
// row among the game's
void PcRowNavBefore(X86Context& ctx, uint8_t*) {
    using namespace gv;
    uint32_t cur = ::kernel::R32(ctx.esp);
    uint32_t v = cur == kOurs ? kVirtualRow : cur < uint32_t(kVirtualRow) ? cur : cur + 1;
    ::kernel::W32(ctx.esp, v);
    ::kernel::W32(ctx.esp + 4, kGameRows);
}

// 0xBFE08, after it (eax the row): back to the game's count, this row 6; A or START on it opens the quick menu
void PcRowNavAfter(X86Context& ctx, uint8_t*) {
    using namespace gv;
    uint32_t v = ctx.eax;
    uint32_t cur = v < uint32_t(kVirtualRow) ? v : v == uint32_t(kVirtualRow) ? kOurs : v - 1;
    ctx.eax = cur;
    if (cur != kOurs || !(Pressed() || MenuClick()) || QuickMenuOpen()) return;
    uint32_t ecx = ctx.ecx;
    ctx.ecx = ctx.esi;
    ::kernel::CallGuest(ctx, kPlaySound, {kAcceptSound});
    ctx.ecx = ecx;
    LOGR("options: PC GRAPHICS opens the quick menu");
    OpenQuickMenu();
}

// 0xBED22, the help panel's text just fetched (eax): this row's while it is selected
void PcRowHelp(X86Context& ctx, uint8_t*) {
    using namespace gv;
    if (::kernel::R32(ctx.esi + 0xA0) == kOurs && g.help) ctx.eax = g.help;
}
