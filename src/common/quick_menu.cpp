// quick_menu.h: the quick menu, drawn with ImGui over the game in the game's own look. Adapted from the Links 2004
// port's, with its KEYS page (the keyboard's and mouse's bindings) and a BUTTONS page for the controller's.
#include "common/quick_menu.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/pc_controls.h"
#include "common/ui_font.h"
#include "core/log.h"
#include "imgui.h"

namespace gv {

extern bool g_invert_right_y;  // quick_settings.cpp: CONTROLS > INVERT RIGHT STICK Y
void ModernPad(int port, input::Pad& pad);  // src/game/controls.cpp: CONTROLS > MODERN CONTROLS
extern std::atomic<bool> g_mouse_aim;       // src/game/controls.cpp: the keyboard and mouse were used last
bool PressStartUp();                        // src/game/title.cpp: the title's PRESS START is up
extern std::atomic<bool> g_auto_capture;      // quick_settings.cpp: debug mode's F5, automatic captures on
extern std::atomic<bool> g_auto_capture_hit;  // ...and fire, boost or dash pressed

namespace {

using Clock = std::chrono::steady_clock;

// ---- the controllers ----

// a pad in one mask: D-pad (the left stick counts) up, down, left, right, START, BACK, A B X Y, then the previous and
// next page (white or the left trigger, black or the right one) and anything else held
constexpr uint32_t kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kStart = 0x10, kBack = 0x20;
constexpr uint32_t kA = 0x100, kB = 0x200, kX = 0x400, kY = 0x800, kPrev = 0x1000, kNext = 0x2000, kOther = 0x4000;
constexpr int kStick = 20000;

uint32_t Mask(const input::Pad& p) {
    uint32_t m = p.buttons & 0x3F;
    if (p.buttons & 0xC0) m |= kOther;
    for (int i = 0; i < 4; i++)
        if (p.analog[i] > 0x40) m |= kA << i;
    if (p.analog[5] > 0x40 || p.analog[6] > 0x40) m |= kPrev;
    if (p.analog[4] > 0x40 || p.analog[7] > 0x40) m |= kNext;
    if (p.ly > kStick) m |= kUp;
    if (p.ly < -kStick) m |= kDown;
    if (p.lx < -kStick) m |= kLeft;
    if (p.lx > kStick) m |= kRight;
    if (std::abs(int(p.rx)) > kStick || std::abs(int(p.ry)) > kStick) m |= kOther;
    return m;
}

void Empty(input::Pad& p) {
    p.buttons = 0;
    std::fill(std::begin(p.analog), std::end(p.analog), uint8_t(0));
    p.lx = p.ly = p.rx = p.ry = 0;
}

std::atomic<uint32_t> g_pads[4];    // each controller as last polled
std::atomic<uint32_t> g_sources[4];  // and its buttons by source (pc_controls.h PadSources), for rebinding
std::atomic<uint32_t> g_game[4];     // what the game was last given, the keyboard's too
std::atomic<bool> g_chord[4];       // BACK + START was held at the last poll
std::atomic<bool> g_toggle{false};  // BACK + START went down: the menu opens or closes at the next frame
std::atomic<bool> g_open{false};
std::atomic<bool> g_release{false};  // closed, the game gets nothing until everything is let go
std::atomic<bool> g_open_asked{false};  // OpenQuickMenu: opens at the next frame
// Esc or B on the title's PRESS START: the question whether to leave the game, alone, at the next frame (ExitPrompt)
std::atomic<bool> g_exit_asked{false};
std::atomic<bool> g_exit_by_pad{false};  // and asked with a controller's B, so its buttons are named
bool g_esc_held = false;  // Esc was down at the last poll of controller 1
bool g_b_held[4] = {};    // each controller's B, as the game gets it, at its last poll
bool g_act_held[4] = {};  // each controller's fire, boost or dash, as the game gets them (debug mode's F5)

uint32_t PadsHeld() {
    uint32_t m = 0;
    for (auto& p : g_pads) m |= p.load();
    return m;
}

// ---- the menu's state: the render thread's, under the UI lock ----

enum class Kind { Setting, Action, Header, Bind, PadBind };
struct Item {
    Kind kind;
    std::string label, value;
    int index = 0;        // the page's row, the binding
    std::string button;   // a binding's controller button
    std::string keys[2];  // its keys, or (PadBind) the controller's button in keys[0]
};

int g_page = 0;
int g_row[8] = {};     // each page's selected item
int g_scroll[8] = {};  // and its first shown one
bool g_keys_up = false;  // the keyboard does nothing until every key held as the menu opened is let go
int g_slot = 0;             // a key binding's selected key, 0 or 1
enum class Capture { None, Key, Button };
Capture g_capture = Capture::None;  // waiting for the key or the controller's button a binding gets
Clock::time_point g_capture_end;    // and given up then
bool g_pad_armed = false;           // every controller button has been let go since the button capture began
struct Confirm {
    bool open = false;
    std::string text;
    void (*run)() = nullptr;
    int choice = 0;  // the button lit: 0 YES, 1 NO; A, Enter or a click presses it
};
Confirm g_confirm;
bool g_exit_only = false;  // the menu is only the question whether to leave the game (ExitPrompt)
uint32_t g_prev = ~0u;
Clock::time_point g_repeat_at;
uint32_t g_repeat = 0;
bool g_controller_last = false;  // the footer names the controller's buttons, else the keys

int Pages() { return std::min(int(QuickPages().size()), 8); }

PageKind PageOf(int page) {
    const std::vector<QuickPage>& pages = QuickPages();
    return page >= 0 && size_t(page) < pages.size() ? pages[size_t(page)].kind : PageKind::Settings;
}

std::string Upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::vector<Item> Items(int page) {
    std::vector<Item> out;
    const std::vector<QuickPage>& pages = QuickPages();
    if (page < 0 || size_t(page) >= pages.size()) return out;
    switch (pages[size_t(page)].kind) {
        case PageKind::Keys: {
            out.push_back({Kind::Header, "ACTION", {}, 0, "CONTROLLER", {"KEY", "ALTERNATE"}});
            std::vector<Binding> binds = Bindings();
            for (size_t b = 0; b < binds.size(); b++) {
                Item it{Kind::Bind, binds[b].does, {}, int(b), binds[b].button, {}};
                for (int k = 0; k < 2; k++) it.keys[k] = Upper(KeyName(binds[b].key[k]));
                out.push_back(std::move(it));
            }
            out.push_back({Kind::Action, "RESET KEYS TO DEFAULT", {}, 0, {}, {}});
            return out;
        }
        case PageKind::Buttons: {
            out.push_back({Kind::Header, "THE GAME'S BUTTON", {}, 0, "DOES", {"CONTROLLER", ""}});
            std::vector<PadBinding> binds = PadBindings();
            for (size_t b = 0; b < binds.size(); b++)
                out.push_back({Kind::PadBind, binds[b].button, {}, int(b), binds[b].does, {PadSourceName(binds[b].source), ""}});
            out.push_back({Kind::Action, "RESET BUTTONS TO DEFAULT", {}, 0, {}, {}});
            return out;
        }
        default:
            break;
    }
    int i = 0;
    for (const QuickRow& r : pages[size_t(page)].rows)
        out.push_back({r.confirm ? Kind::Action : Kind::Setting, r.label, r.value ? r.value() : std::string(), i++, {}, {}});
    return out;
}

bool ImGuiKeyDown() {
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++)
        if (k < ImGuiKey_MouseLeft && ImGui::IsKeyDown(ImGuiKey(k))) return true;
    return false;
}

void Open() {
    g_prev = ~0u;  // what is held now is not a press
    g_repeat = 0;
    g_capture = Capture::None;
    g_confirm = {};
    g_keys_up = true;
    g_open = true;
    LOGR("quick menu: open");
}

void Close() {
    g_open = false;
    g_exit_only = false;
    g_capture = Capture::None;
    g_confirm = {};
    g_release = true;
    LOGR("quick menu: closed");
}

// the question alone, over the game, YES lit: A or Enter (or a click on YES) leaves, B or Esc (or NO) goes back
void ExitPrompt() {
    Open();
    g_exit_only = true;
    g_controller_last = g_exit_by_pad;
    g_confirm = {true, "Exit Gunvalkyrie?", [] {
                     LOGR("quick menu: leaving the game");
                     QuitGame();
                 }};
}

// Left, Right or A on a setting
void Step(const Item& it, int dir) {
    if (it.kind != Kind::Setting) return;
    const QuickRow& r = QuickPages()[size_t(g_page)].rows[size_t(it.index)];
    if (!r.step) return;
    r.step(dir);
    LOGR("quick menu: %s: %s", r.label.c_str(), r.value ? r.value().c_str() : "");
    app::Save();
}

void Accept(const Item& it) {
    switch (it.kind) {
        case Kind::Setting:
            Step(it, 1);
            break;
        case Kind::Bind:
            g_capture = Capture::Key;
            g_capture_end = Clock::now() + std::chrono::seconds(5);
            BeginCapture();
            break;
        case Kind::PadBind:
            g_capture = Capture::Button;
            g_capture_end = Clock::now() + std::chrono::seconds(5);
            g_pad_armed = false;
            break;
        case Kind::Action:
            if (PageOf(g_page) == PageKind::Keys) {
                g_confirm = {true, "Put every key back as it first was?", [] {
                                 ResetBindings();
                                 app::Save();
                             }};
            } else if (PageOf(g_page) == PageKind::Buttons) {
                g_confirm = {true, "Put every controller button back as it first was?", [] {
                                 ResetPadBindings();
                                 app::Save();
                             }};
            } else {
                const QuickRow& r = QuickPages()[size_t(g_page)].rows[size_t(it.index)];
                g_confirm = {true, r.confirm, r.run};
            }
            break;
        default:
            break;
    }
}

void MovePage(int by) {
    int n = Pages();
    if (n) g_page = (g_page + n + by) % n;
    g_slot = 0;
}

void MoveRow(const std::vector<Item>& items, int by) {
    int n = int(items.size()), r = g_row[g_page];
    for (int i = 0; i < n; i++) {
        r = (r + n + by) % n;
        if (items[size_t(r)].kind != Kind::Header) break;
    }
    g_row[g_page] = r;
}

// what the player did this frame, whichever way
struct Acts {
    int row = 0, side = 0, page = 0;
    bool accept = false, back = false, clear = false;
    bool pad_back = false;  // B on a controller, not a key
};

Acts ReadInput() {
    Acts a;
    ImGuiIO& io = ImGui::GetIO();
    // the controllers, a held direction repeating as a menu's does
    uint32_t now = PadsHeld(), pressed = now & ~g_prev;
    g_prev = now;
    Clock::time_point t = Clock::now();
    uint32_t dirs = now & (kUp | kDown | kLeft | kRight);
    if (pressed & dirs) {
        g_repeat = pressed & dirs;
        g_repeat_at = t + std::chrono::milliseconds(380);
    } else if (dirs & g_repeat) {
        if (t >= g_repeat_at) {
            pressed |= dirs & g_repeat;
            g_repeat_at = t + std::chrono::milliseconds(85);
        }
    } else {
        g_repeat = 0;
    }
    if (pressed) g_controller_last = true;
    a.row += int((pressed & kDown) != 0) - int((pressed & kUp) != 0);
    a.side += int((pressed & kRight) != 0) - int((pressed & kLeft) != 0);
    a.page += int((pressed & kNext) != 0) - int((pressed & kPrev) != 0);
    a.accept |= (pressed & kA) != 0;
    a.back |= (pressed & kB) != 0;
    a.pad_back = (pressed & kB) != 0;
    a.clear |= (pressed & kX) != 0;
    // the keyboard, once every key held as the menu opened has been let go
    if (g_keys_up) {
        g_keys_up = ImGuiKeyDown();
        return a;
    }
    auto key = [](ImGuiKey k, bool repeat = false) { return ImGui::IsKeyPressed(k, repeat); };
    int row = int(key(ImGuiKey_DownArrow, true) || key(ImGuiKey_S, true)) - int(key(ImGuiKey_UpArrow, true) || key(ImGuiKey_W, true));
    int side = int(key(ImGuiKey_RightArrow, true) || key(ImGuiKey_D, true)) - int(key(ImGuiKey_LeftArrow, true) || key(ImGuiKey_A, true));
    int page = int(key(ImGuiKey_E) || key(ImGuiKey_PageDown) || key(ImGuiKey_Tab)) - int(key(ImGuiKey_Q) || key(ImGuiKey_PageUp));
    bool accept = key(ImGuiKey_Enter) || key(ImGuiKey_KeypadEnter) || key(ImGuiKey_Space);
    bool back = key(ImGuiKey_Escape) || key(ImGuiKey_Backspace);
    bool clear = key(ImGuiKey_Delete);
    if (row || side || page || accept || back || clear || io.MouseDelta.x != 0 || io.MouseDelta.y != 0)
        g_controller_last = false;
    a.clear |= clear;
    a.row += row;
    a.side += side;
    a.page += page;
    a.accept |= accept;
    a.back |= back;
    return a;
}

// ---- drawing ----
// In the game's look (its options screen and title menu, spr_optionscreen.spr and spr_title.spr): a dark navy panel in
// a brass frame with rivets and valves, a glass plaque for the title, each row a glass tube with brass caps, teal with
// teal letters, the selected one lit blue with yellow letters, yellow arrow flags, and the footer on a green circuit
// board. Labels in Okolaks (the menus' thin art deco capitals), sentences in IPAMincho (the game's text), ui_font.h.

ImU32 Rgb(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
const ImU32 kNavyTop = Rgb(20, 22, 38, 246), kNavyBottom = Rgb(7, 8, 16, 246);
const ImU32 kBrassLight = Rgb(240, 206, 132), kBrass = Rgb(184, 132, 62), kBrassDark = Rgb(84, 52, 20);
const ImU32 kCopper = Rgb(196, 104, 44), kCopperDark = Rgb(96, 44, 16);
const ImU32 kTealTop = Rgb(30, 78, 88), kTealBottom = Rgb(4, 18, 26), kTealRim = Rgb(70, 160, 160, 200);
const ImU32 kTealText = Rgb(84, 226, 206), kTealDim = Rgb(46, 130, 124);
const ImU32 kBlueTop = Rgb(120, 176, 255), kBlueBottom = Rgb(12, 36, 150), kBlueRim = Rgb(150, 200, 255);
const ImU32 kYellow = Rgb(255, 240, 84), kGreen = Rgb(156, 244, 70), kAmber = Rgb(255, 172, 72);
const ImU32 kOutline = Rgb(0, 10, 14, 230), kOutlineWarm = Rgb(40, 22, 0, 230);
const ImU32 kBoard = Rgb(30, 44, 24, 250), kBoardDark = Rgb(16, 26, 14, 250), kTrace = Rgb(62, 86, 44, 120);
const ImU32 kCream = Rgb(238, 234, 214), kRedFlag = Rgb(200, 30, 24);

enum class Face { Label, Title, Text };
ImFont* Font(Face f = Face::Label) {
    ImFont* font = f == Face::Title ? UiBoldFont() : f == Face::Text ? UiTextFont() : UiFont();
    return font ? font : ImGui::GetFont();
}
float Width(float size, const std::string& text, Face f = Face::Label) {
    return Font(f)->CalcTextSizeA(size, 1e9f, 0.0f, text.c_str()).x;
}
// text with a dark edge round it, as the game's letters have
void Text(ImDrawList* dl, float size, float x, float y, ImU32 colour, const std::string& text, Face f = Face::Label,
          ImU32 edge = kOutline) {
    float o = std::max(1.0f, size * 0.045f);
    if (edge & IM_COL32_A_MASK)
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
                if (dx || dy) dl->AddText(Font(f), size, ImVec2(x + float(dx) * o, y + float(dy) * o), edge, text.c_str());
    dl->AddText(Font(f), size, ImVec2(x, y), colour, text.c_str());
}
void Centred(ImDrawList* dl, float size, float x, float y, float w, ImU32 colour, const std::string& text,
             Face f = Face::Label, ImU32 edge = kOutline) {
    Text(dl, size, x + (w - Width(size, text, f)) / 2, y, colour, text, f, edge);
}
// the size at which text fits in w, at most size
float Fit(float size, float w, const std::string& text, Face f = Face::Label) {
    float need = Width(size, text, f);
    return need > w && need > 0 ? size * w / need : size;
}
bool Inside(ImVec2 p, float x0, float y0, float x1, float y1) { return p.x >= x0 && p.x < x1 && p.y >= y0 && p.y < y1; }

ImU32 Mix(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int s) {
        float x = float((a >> s) & 0xFF), y = float((b >> s) & 0xFF);
        return ImU32(x + (y - x) * t + 0.5f) << s;
    };
    return ch(0) | ch(8) | ch(16) | ch(24);
}

// a rounded rect filled top to bottom from one colour through a lighter band near the top (glass) to another
void Glass(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 top, ImU32 bottom, ImU32 rim, float r) {
    r = std::min(r, std::min(x1 - x0, y1 - y0) * 0.5f);
    std::vector<ImVec2> pts;
    auto corner = [&](float cx, float cy, float a0) {
        for (int k = 0; k <= 8; k++) {
            float a = a0 + float(k) * (3.14159265f / 2) / 8;
            pts.push_back(ImVec2(cx + std::cos(a) * r, cy + std::sin(a) * r));
        }
    };
    corner(x1 - r, y0 + r, -3.14159265f / 2);
    corner(x1 - r, y1 - r, 0);
    corner(x0 + r, y1 - r, 3.14159265f / 2);
    corner(x0 + r, y0 + r, 3.14159265f);
    auto colour = [&](float y) {
        float t = (y - y0) / std::max(1.0f, y1 - y0);
        ImU32 shine = Mix(top, Rgb(255, 255, 255, int((top >> 24) & 0xFF)), 0.35f);
        if (t < 0.22f) return Mix(top, shine, t / 0.22f);
        if (t < 0.42f) return Mix(shine, top, (t - 0.22f) / 0.2f);
        return Mix(top, bottom, (t - 0.42f) / 0.58f);
    };
    // a fan from the middle, each vertex coloured by its height
    ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    int n = int(pts.size());
    dl->PrimReserve(n * 3, n + 1);
    ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
    ImVec2 c((x0 + x1) / 2, (y0 + y1) / 2);
    dl->PrimWriteVtx(c, uv, colour(c.y));
    for (const ImVec2& p : pts) dl->PrimWriteVtx(p, uv, colour(p.y));
    for (int k = 0; k < n; k++) {
        dl->PrimWriteIdx(base);
        dl->PrimWriteIdx(ImDrawIdx(base + 1 + k));
        dl->PrimWriteIdx(ImDrawIdx(base + 1 + (k + 1) % n));
    }
    if (rim & IM_COL32_A_MASK) dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), rim, r, 0, std::max(1.0f, (y1 - y0) * 0.04f));
}
// a brass bar: light along its middle, dark at its edges
void Brass(ImDrawList* dl, float x0, float y0, float x1, float y1, bool across = true) {
    if (across) {
        float ym = (y0 + y1) / 2;
        dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x1, ym), kBrassDark, kBrassDark, kBrassLight, kBrassLight);
        dl->AddRectFilledMultiColor(ImVec2(x0, ym), ImVec2(x1, y1), kBrassLight, kBrassLight, kBrassDark, kBrassDark);
    } else {
        float xm = (x0 + x1) / 2;
        dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(xm, y1), kBrassDark, kBrassLight, kBrassLight, kBrassDark);
        dl->AddRectFilledMultiColor(ImVec2(xm, y0), ImVec2(x1, y1), kBrassLight, kBrassDark, kBrassDark, kBrassLight);
    }
}
void Rivet(ImDrawList* dl, float x, float y, float r) {
    dl->AddCircleFilled(ImVec2(x, y), r, kBrassDark);
    dl->AddCircleFilled(ImVec2(x, y), r * 0.8f, kBrass);
    dl->AddCircleFilled(ImVec2(x - r * 0.25f, y - r * 0.25f), r * 0.35f, kBrassLight);
}
// a valve on a pipe: a copper wheel with spokes and a lamp
void Valve(ImDrawList* dl, float x, float y, float r, ImU32 lamp) {
    dl->AddCircleFilled(ImVec2(x, y), r, kCopperDark);
    dl->AddCircle(ImVec2(x, y), r * 0.86f, kCopper, 0, r * 0.18f);
    for (int k = 0; k < 4; k++) {
        float a = float(k) * 3.14159265f / 4;
        ImVec2 d(std::cos(a) * r * 0.8f, std::sin(a) * r * 0.8f);
        dl->AddLine(ImVec2(x - d.x, y - d.y), ImVec2(x + d.x, y + d.y), kCopper, r * 0.12f);
    }
    dl->AddCircleFilled(ImVec2(x, y), r * 0.38f, lamp);
    dl->AddCircleFilled(ImVec2(x - r * 0.12f, y - r * 0.12f), r * 0.14f, Rgb(255, 255, 230, 200));
}
// a glass tube between brass caps, lit blue when on
void Tube(ImDrawList* dl, float x0, float y0, float x1, float y1, bool on) {
    float h = y1 - y0, cap = h * 0.55f;
    if (on) dl->AddRectFilled(ImVec2(x0 + cap * 0.5f, y0 - h * 0.12f), ImVec2(x1 - cap * 0.5f, y1 + h * 0.12f), Rgb(60, 120, 255, 46), h * 0.6f);
    Glass(dl, x0 + cap * 0.6f, y0 + h * 0.1f, x1 - cap * 0.6f, y1 - h * 0.1f, on ? kBlueTop : kTealTop,
          on ? kBlueBottom : kTealBottom, on ? kBlueRim : kTealRim, h * 0.4f);
    for (float cx : {x0, x1 - cap}) {
        Glass(dl, cx, y0, cx + cap, y1, kBrass, kBrassDark, kBrassDark, h * 0.18f);
        dl->AddRectFilled(ImVec2(cx + cap * 0.3f, y0 + h * 0.12f), ImVec2(cx + cap * 0.42f, y1 - h * 0.12f), kBrassLight);
    }
}
// a flag on a post: the game's arrows, pointing left (-1) or right, its tip at x
void Flag(ImDrawList* dl, float x, float y, float h, int dir, ImU32 colour) {
    float w = h * 0.8f * float(dir), post = x - w;
    dl->AddRectFilled(ImVec2(std::min(post, post - float(dir) * h * 0.14f), y - h * 0.08f),
                      ImVec2(std::max(post, post - float(dir) * h * 0.14f), y + h * 1.08f), kBrass);
    dl->AddTriangleFilled(ImVec2(x, y + h / 2), ImVec2(post, y), ImVec2(post, y + h), colour);
    dl->AddTriangleFilled(ImVec2(x - w * 0.35f, y + h / 2), ImVec2(post, y + h * 0.1f), ImVec2(post, y + h * 0.5f),
                          Mix(colour, Rgb(255, 255, 255), 0.35f));
}
// a green circuit board in a brass frame, its traces always the same
void Board(ImDrawList* dl, float x0, float y0, float x1, float y1, float u) {
    dl->AddRectFilledMultiColor(ImVec2(x0, y0), ImVec2(x1, y1), kBoard, kBoard, kBoardDark, kBoardDark);
    uint32_t seed = 0x9E3779B9u;
    auto rnd = [&]() {
        seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
        return float(seed % 10000) / 10000.0f;
    };
    float w = x1 - x0, h = y1 - y0, t = std::max(1.0f, u * 0.18f);
    for (int k = 0; k < 26; k++) {
        float x = x0 + rnd() * w, y = y0 + rnd() * h, len = (0.04f + rnd() * 0.16f) * w;
        float x2 = std::min(x1 - t, x + len), y2 = std::min(y1 - t, y + rnd() * h * 0.5f);
        dl->AddLine(ImVec2(x, y), ImVec2(x2, y), kTrace, t);
        dl->AddLine(ImVec2(x2, y), ImVec2(x2, y2), kTrace, t);
        dl->AddCircleFilled(ImVec2(x2, y2), t * 1.6f, kTrace);
    }
    float b = u * 0.7f;
    Brass(dl, x0 - b, y0 - b, x1 + b, y0);
    Brass(dl, x0 - b, y1, x1 + b, y1 + b);
    Brass(dl, x0 - b, y0, x0, y1, false);
    Brass(dl, x1, y0, x1 + b, y1, false);
}

const char* Footer(const Item* it) {
    bool pad = g_controller_last;
    if (g_capture == Capture::Key)
        return pad ? "PRESS A KEY, A MOUSE BUTTON OR THE WHEEL FOR IT      B: CANCEL"
                   : "PRESS A KEY, A MOUSE BUTTON OR THE WHEEL FOR IT      (5 SECONDS)";
    if (g_capture == Capture::Button) return "PRESS THE CONTROLLER'S BUTTON FOR IT      ESC: CANCEL";
    if (it && it->kind == Kind::Bind)
        return pad ? "A: CHANGE KEY      X: CLEAR      LEFT / RIGHT: KEY OR ALTERNATE      B: CLOSE"
                   : "ENTER: CHANGE KEY      DELETE: CLEAR      LEFT / RIGHT: KEY OR ALTERNATE      ESC: CLOSE";
    if (it && it->kind == Kind::PadBind)
        return pad ? "A: CHANGE BUTTON (THE OTHER BUTTON SWAPS)      B: CLOSE"
                   : "ENTER: CHANGE BUTTON (THE OTHER BUTTON SWAPS)      ESC: CLOSE";
    return pad ? "D-PAD: SELECT AND CHANGE      A: CHANGE      TRIGGERS: PAGE      B: CLOSE"
               : "ARROWS: SELECT AND CHANGE      ENTER: CHANGE      Q / E: PAGE      ESC OR F1: CLOSE";
}

// Draws the menu and takes the mouse's part of the input, which needs to know where things are
void DrawConfirm(ImDrawList* dl, float W, float H, float u, float pw, Acts& acts);

void Draw(std::vector<Item>& items, Acts& acts) {
    ImGuiIO& io = ImGui::GetIO();
    float W = io.DisplaySize.x, H = io.DisplaySize.y;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), Rgb(0, 0, 0, 150));
    if (g_exit_only) {  // the question alone (ExitPrompt)
        float u = std::min(H, W / 1.5f) / 100.0f;
        DrawConfirm(dl, W, H, u, std::min(W * 0.94f, u * 112.0f), acts);
        return;
    }
    bool asking = g_confirm.open;  // as the frame began: a click that asks is not also the answer
    bool moved = !asking && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0);
    bool clicked = !asking && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (g_capture != Capture::None) clicked = moved = false;  // the click may be the key a binding gets
    ImVec2 mouse = io.MousePos;
    int pages = Pages();

    float u = std::min(H, W / 1.5f) / 100.0f;  // a hundredth of the screen's height, less on narrow screens
    float pw = std::min(W * 0.94f, u * 112.0f), ph = u * 82.0f;
    float px = (W - pw) / 2, py = (H - ph) / 2;
    // the panel in its brass frame, pipes with valves down its sides
    float fr = u * 1.1f;
    dl->AddRectFilledMultiColor(ImVec2(px, py), ImVec2(px + pw, py + ph), kNavyTop, kNavyTop, kNavyBottom, kNavyBottom);
    Brass(dl, px - fr, py - fr, px + pw + fr, py);
    Brass(dl, px - fr, py + ph, px + pw + fr, py + ph + fr);
    Brass(dl, px - fr, py, px, py + ph, false);
    Brass(dl, px + pw, py, px + pw + fr, py + ph, false);
    for (float x : {px - fr * 0.5f, px + pw + fr * 0.5f})
        for (float y : {py - fr * 0.5f, py + ph + fr * 0.5f}) Rivet(dl, x, y, fr * 0.95f);
    float pipe_l = px + u * 2.2f, pipe_r = px + pw - u * 2.2f, pipe_w = u * 0.9f;
    for (float x : {pipe_l, pipe_r}) Brass(dl, x - pipe_w / 2, py + u * 3, x + pipe_w / 2, py + ph - u * 3, false);

    // the title on a glass plaque between copper rods
    float head = u * 11.0f, plaque_w = std::min(pw * 0.5f, u * 46.0f), plaque_h = u * 6.4f;
    float plx = px + (pw - plaque_w) / 2, ply = py + (head - plaque_h) / 2 + u * 0.4f;
    dl->AddRectFilledMultiColor(ImVec2(px + u * 4, ply + plaque_h * 0.38f), ImVec2(px + pw - u * 4, ply + plaque_h * 0.62f),
                                kCopper, kCopper, kCopperDark, kCopperDark);
    Glass(dl, plx - u * 1.2f, ply - u * 0.8f, plx + plaque_w + u * 1.2f, ply + plaque_h + u * 0.8f, kCopper, kCopperDark,
          kBrassDark, u * 1.6f);
    Glass(dl, plx, ply, plx + plaque_w, ply + plaque_h, Rgb(60, 140, 220), Rgb(6, 30, 70), kBlueRim, u * 1.0f);
    Centred(dl, u * 4.4f, plx, ply + (plaque_h - u * 4.4f) / 2, plaque_w, kGreen, "QUICK MENU", Face::Title);

    // the pages, as small tubes
    float tabs = u * 6.0f, ty = py + head;
    float tx0 = px + u * 5, tx1 = px + pw - u * 5;
    float tw = pages ? (tx1 - tx0) / float(pages) : tx1 - tx0;
    for (int p = 0; p < pages; p++) {
        float x0 = tx0 + tw * float(p);
        bool on = p == g_page;
        if (clicked && Inside(mouse, x0, ty, x0 + tw, ty + tabs) && !on) {
            g_page = p;
            items = Items(g_page);
            on = true;
        }
        Tube(dl, x0 + u * 0.4f, ty + u * 0.6f, x0 + tw - u * 0.4f, ty + tabs - u * 0.6f, on);
        const char* title = QuickPages()[size_t(p)].title;
        float ts = Fit(u * 2.7f, tw - u * 5, title);
        Centred(dl, ts, x0, ty + (tabs - ts) / 2, tw, on ? kYellow : kTealDim, title, Face::Label,
                on ? kOutlineWarm : kOutline);
    }

    // the footer's circuit board (its text once the selected row is known, below)
    float foot = u * 7.0f;
    float bx0 = px + u * 5, bx1 = px + pw - u * 5, by0 = py + ph - foot - u * 0.6f, by1 = py + ph - u * 1.8f;
    Board(dl, bx0, by0, bx1, by1, u);

    // the items: as many as fit, scrolled to keep the selected one in view
    int n = int(items.size());
    int& sel = g_row[g_page];
    int& top = g_scroll[g_page];
    sel = std::clamp(sel, 0, std::max(0, n - 1));
    if (n && items[size_t(sel)].kind == Kind::Header) MoveRow(items, 1);
    bool busy = asking || g_capture != Capture::None;  // a click or the wheel is not for the rows
    if (busy) clicked = moved = false;
    float x0 = px + u * 5, x1 = px + pw - u * 5;
    float ly0 = ty + tabs + u * 1.6f, ly1 = by0 - u * 2.0f;
    float rh = u * 4.8f, size = u * 2.9f;
    int fit = std::max(1, int((ly1 - ly0) / rh));
    // the wheel moves the selection
    if (!busy && io.MouseWheel != 0 && n) MoveRow(items, io.MouseWheel > 0 ? -1 : 1);
    top = std::clamp(top, sel - fit + 1, sel);
    top = std::clamp(top, 0, std::max(0, n - fit));
    // a binding's columns: what it does, the controller's button, its two keys (a controller binding: its one button)
    float col_button = x0 + (x1 - x0) * 0.42f, key_w = (x1 - x0) * 0.155f;
    float col_key[2] = {x0 + (x1 - x0) * 0.60f, x0 + (x1 - x0) * 0.775f};
    for (int i = top; i < n && i < top + fit; i++) {
        Item& it = items[size_t(i)];
        float y = ly0 + rh * float(i - top), text_y = y + (rh - size) / 2;
        if (it.kind == Kind::Header) {
            float hs = u * 2.2f, hy = y + rh - hs - u * 1.0f;
            Text(dl, hs, x0 + u * 4.2f, hy, kTealDim, it.label);
            Text(dl, hs, col_button, hy, kTealDim, it.button);
            for (int k = 0; k < 2; k++)
                if (!it.keys[k].empty()) Centred(dl, hs, col_key[k], hy, key_w, kTealDim, it.keys[k]);
            Brass(dl, x0 + u * 2, y + rh - u * 0.6f, x1 - u * 2, y + rh - u * 0.2f);
            continue;
        }
        bool hover = Inside(mouse, x0, y, x1, y + rh);
        if (hover && moved) sel = i;
        bool on = i == sel;
        // a valve on each pipe beside its row, lit for the selected one
        Valve(dl, pipe_l, y + rh / 2, u * 1.5f, on ? Rgb(255, 226, 80) : Rgb(150, 84, 20));
        Valve(dl, pipe_r, y + rh / 2, u * 1.5f, on ? Rgb(255, 226, 80) : Rgb(150, 84, 20));
        Tube(dl, x0, y + u * 0.35f, x1, y + rh - u * 0.35f, on);
        ImU32 colour = on ? kYellow : kTealText;
        ImU32 edge = on ? kOutlineWarm : kOutline;
        if (it.kind == Kind::Bind || it.kind == Kind::PadBind) {
            float s2 = u * 2.4f;
            float ls = Fit(s2, col_button - x0 - u * 5.5f, it.label), bs = Fit(s2 * 0.9f, col_key[0] - col_button - u * 1.5f, it.button);
            Text(dl, ls, x0 + u * 4.2f, y + (rh - ls) / 2, colour, it.label, Face::Label, edge);
            Text(dl, bs, col_button, y + (rh - bs) / 2, on ? kAmber : Mix(kTealDim, kTealText, 0.4f), it.button, Face::Label,
                 kOutline);
            int cells = it.kind == Kind::Bind ? 2 : 1;
            for (int k = 0; k < cells; k++) {
                float kx = col_key[k], kw = it.kind == Kind::Bind ? key_w : col_key[1] + key_w - col_key[0];
                float ky = y + u * 0.75f, kh = rh - u * 1.5f;
                bool key_on = on && (it.kind == Kind::PadBind || g_slot == k);
                if (hover && moved && Inside(mouse, kx, y, kx + kw, y + rh) && it.kind == Kind::Bind) g_slot = k;
                Glass(dl, kx, ky, kx + kw, ky + kh, key_on ? kBlueTop : kTealTop, key_on ? kBlueBottom : kTealBottom,
                      key_on ? kYellow : kTealRim, kh * 0.3f);
                bool waiting = key_on && ((it.kind == Kind::Bind && g_capture == Capture::Key) ||
                                          (it.kind == Kind::PadBind && g_capture == Capture::Button));
                std::string label = waiting ? (it.kind == Kind::Bind ? "PRESS A KEY" : "PRESS A BUTTON")
                                            : it.keys[k].empty() ? "-" : it.keys[k];
                float ks = Fit(s2 * 0.9f, kw - u * 1.2f, label);
                Centred(dl, ks, kx, ky + (kh - ks) / 2, kw, waiting || key_on ? kYellow : kTealText, label, Face::Label,
                        key_on ? kOutlineWarm : kOutline);
                if (clicked && Inside(mouse, kx, y, kx + kw, y + rh)) {
                    sel = i;
                    g_slot = k;
                    Accept(it);
                }
            }
            continue;
        }
        Text(dl, size, x0 + u * 4.2f, text_y, colour, it.label, Face::Label, edge);
        if (it.kind == Kind::Setting) {
            float vs = Fit(size, (x1 - x0) * 0.42f, it.value);
            float vw = Width(vs, it.value), vx = x1 - u * 8.0f - vw;
            Text(dl, vs, vx, y + (rh - vs) / 2, on ? kYellow : kAmber, it.value, Face::Label, kOutlineWarm);
            if (on) {
                float ah = size * 0.78f, ay = y + (rh - ah) / 2;
                Flag(dl, vx - u * 1.4f - ah * 0.95f, ay, ah, -1, kYellow);  // its tip clear of the value
                Flag(dl, x1 - u * 4.2f, ay, ah, 1, kYellow);
            }
            if (hover && clicked) {
                sel = i;
                Step(it, mouse.x < vx - u * 0.6f && mouse.x > vx - u * 6 ? -1 : 1);
            }
        } else {
            if (on) Flag(dl, x1 - u * 4.2f, y + (rh - size * 0.78f) / 2, size * 0.78f, 1, kRedFlag);
            if (hover && clicked) {
                sel = i;
                Accept(it);
            }
        }
    }
    std::string footer = Footer(n ? &items[size_t(std::clamp(sel, 0, n - 1))] : nullptr);
    float fs = Fit(u * 2.2f, bx1 - bx0 - u * 4, footer, Face::Text);
    Centred(dl, fs, bx0, (by0 + by1 - fs) / 2, bx1 - bx0, kCream, footer, Face::Text, Rgb(0, 0, 0, 160));
    // more above or below: green arrows, as the title menu's
    float ax = px + pw / 2;
    if (top > 0) dl->AddTriangleFilled(ImVec2(ax - u * 1.4f, ly0 - u * 0.2f), ImVec2(ax + u * 1.4f, ly0 - u * 0.2f), ImVec2(ax, ly0 - u * 1.5f), kGreen);
    if (top + fit < n) dl->AddTriangleFilled(ImVec2(ax - u * 1.4f, ly1 - u * 1.3f), ImVec2(ax + u * 1.4f, ly1 - u * 1.3f), ImVec2(ax, ly1), kGreen);

    // the question an action asks first, on a circuit board
    if (asking && g_confirm.open) {
        dl->AddRectFilled(ImVec2(px, py), ImVec2(px + pw, py + ph), Rgb(0, 0, 0, 160));
        DrawConfirm(dl, W, H, u, pw, acts);
    }
}

// the question on its circuit board, in the middle of the screen, pw wide at most: YES and NO, the lit one pressed by
// A or Enter; the mouse lights the one it moves onto, and a click presses it
void DrawConfirm(ImDrawList* dl, float W, float H, float u, float pw, Acts& acts) {
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool moved = ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0;
    {
        float qs = u * 2.7f;
        float cw = std::min(pw * 0.86f, std::max(u * 70.0f, Width(qs, g_confirm.text, Face::Text) + u * 12)), ch = u * 22.0f;
        float cx = (W - cw) / 2, cy = (H - ch) / 2;
        Board(dl, cx, cy, cx + cw, cy + ch, u);
        float ts = Fit(qs, cw - u * 8, g_confirm.text, Face::Text);
        Centred(dl, ts, cx, cy + u * 5.0f, cw, kCream, g_confirm.text, Face::Text, Rgb(0, 0, 0, 160));
        float bw = u * 18.0f, bh = u * 5.2f, by = cy + ch - bh - u * 3.4f;
        float yes_x = cx + cw / 2 - bw - u * 2, no_x = cx + cw / 2 + u * 2;
        bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const float xs[2] = {yes_x, no_x};
        const char* labels[2] = {"YES", "NO"};
        for (int i = 0; i < 2; i++) {
            bool over = Inside(mouse, xs[i], by, xs[i] + bw, by + bh);
            if (over && (moved || click)) g_confirm.choice = i;
            if (over && click) acts.accept = true;
        }
        for (int i = 0; i < 2; i++) {
            bool lit = g_confirm.choice == i;
            Tube(dl, xs[i], by, xs[i] + bw, by + bh, lit);
            if (lit)
                Centred(dl, u * 2.6f, xs[i], by + (bh - u * 2.6f) / 2, bw, kYellow, labels[i], Face::Label, kOutlineWarm);
            else
                Centred(dl, u * 2.6f, xs[i], by + (bh - u * 2.6f) / 2, bw, kTealText, labels[i]);
        }
    }
}

// the controllers' buttons held now, by source, any of them
uint32_t SourcesHeld() {
    uint32_t m = 0;
    for (auto& p : g_sources) m |= p.load();
    return m;
}

void Frame() {
    Acts acts = ReadInput();
    std::vector<Item> items = Items(g_page);
    int n = int(items.size());
    const Item* cur = n ? &items[size_t(std::clamp(g_row[g_page], 0, n - 1))] : nullptr;
    // a binding waiting for its key or button: any key (Esc too) for a key, the controller's B leaves it as it was;
    // any controller button for a button, Esc leaves it; and either after 5 seconds
    if (g_capture != Capture::None) {
        bool timeout = Clock::now() > g_capture_end;
        if (g_capture == Capture::Key) {
            if (acts.pad_back || timeout || !cur || cur->kind != Kind::Bind) {
                g_capture = Capture::None;
            } else if (int key = CaptureKey(); key) {
                SetBinding(size_t(cur->index), g_slot, key);
                app::Save();
                LOGR("quick menu: %s is now %s", cur->label.c_str(), KeyName(key).c_str());
                g_capture = Capture::None;
            }
        } else {
            uint32_t held = SourcesHeld();
            bool esc = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            if (esc || timeout || !cur || cur->kind != Kind::PadBind) {
                g_capture = Capture::None;
            } else if (!g_pad_armed) {
                g_pad_armed = held == 0;
            } else if (held) {
                int source = 0;
                while (!(held & (1u << source))) source++;
                SetPadBinding(size_t(cur->index), source);
                app::Save();
                LOGR("quick menu: %s is now the controller's %s", cur->label.c_str(), PadSourceName(source));
                g_capture = Capture::None;
            }
        }
        if (g_capture == Capture::None) {
            g_keys_up = true;   // the key that bound is not also the menu's
            g_prev = ~0u;       // nor the button
            items = Items(g_page);
        }
        acts = {};
    }
    Draw(items, acts);
    if (g_capture != Capture::None) return;
    if (g_confirm.open) {
        // left and right (or up and down) move between YES and NO; A presses the lit one, B is NO
        if (acts.side) g_confirm.choice = acts.side < 0 ? 0 : 1;
        else if (acts.row) g_confirm.choice ^= 1;
        if (acts.accept && g_confirm.choice == 0) {
            void (*run)() = g_confirm.run;
            g_confirm = {};
            if (run) run();
            if (g_exit_only) Close();
        } else if (acts.back || acts.accept) {
            g_confirm = {};
            if (g_exit_only) Close();
        }
        return;
    }
    if (acts.back) {
        Close();
        return;
    }
    if (acts.page) {
        MovePage(acts.page);
        items = Items(g_page);
    }
    n = int(items.size());
    if (!n) return;
    if (acts.row) MoveRow(items, acts.row);
    const Item& it = items[size_t(std::clamp(g_row[g_page], 0, n - 1))];
    if (it.kind == Kind::Bind) {
        if (acts.side) g_slot = std::clamp(g_slot + acts.side, 0, 1);
        if (acts.clear) {
            SetBinding(size_t(it.index), g_slot, 0);
            app::Save();
        }
    } else if (it.kind == Kind::Setting && acts.side) {
        Step(it, acts.side);
    }
    if (acts.accept) Accept(it);
}

}  // namespace

bool QuickMenuOpen() { return g_open || g_open_asked || g_exit_asked; }

void OpenQuickMenu() { g_open_asked = true; }

void DrawQuickMenu() {
    bool key = QuickMenuKeyPressed(), chord = g_toggle.exchange(false);
    if ((key || chord) && g_capture == Capture::None) {
        if (g_open) Close();
        else Open();
    }
    if (g_open_asked.exchange(false) && !g_open) Open();
    if (g_exit_asked.exchange(false) && !g_open) ExitPrompt();
    if (g_open) Frame();
    // the mouse looks in play: the cursor held in the window and hidden
    UpdateMouseCapture(g_open);
    if (MouseCaptured()) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
}

void QuickPad(int port, input::Pad& pad) {
    if (port < 0 || port >= 4) return;
    // A peek (the ports' watcher, every 250 ms) only asks whether the port has a controller: the keyboard and mouse
    // make port 1 one. All the rest runs for the game's own reads alone, so a peek never takes a wheel notch.
    if (input::Peeking()) {
        if (port == 0 && g_keyboard_mouse) pad.connected = true;
        return;
    }
    // the controller itself: the menu's input, BACK + START, its buttons for rebinding, and whether it was used
    uint32_t real = pad.connected ? Mask(pad) : 0;
    g_pads[port] = real;
    g_sources[port] = pad.connected ? PadSources(pad) : 0;
    bool chord = (real & (kStart | kBack)) == (kStart | kBack);
    if (chord && !g_chord[port].exchange(true)) g_toggle = true;
    else if (!chord) g_chord[port] = false;
    if (pad.connected) {
        constexpr int kUsed = 12000;  // a stick pushed this far, or any button, and the controller plays
        bool used = g_sources[port] != 0 || std::abs(int(pad.lx)) > kUsed || std::abs(int(pad.ly)) > kUsed ||
                    std::abs(int(pad.rx)) > kUsed || std::abs(int(pad.ry)) > kUsed;
        if (used) g_mouse_aim = false;
    }
    // CONTROLS > BUTTONS: the controller's buttons as rebound; then controller 1 the keyboard and mouse's too
    RemapPad(pad);
    uint16_t start = pad.buttons & 0x10;  // the controller's own START, before the keyboard's
    if (port == 0 && !g_open && !g_open_asked) KeyboardMousePad(pad);
    // Esc or B on the title's PRESS START: the question whether to leave (Esc's START, its key by default, kept from
    // the game there, or it would go on to the title menu)
    bool closed = !g_open && !g_open_asked && !g_exit_asked && !g_release;
    bool title = closed && PressStartUp();
    bool b = pad.connected && (Mask(pad) & kB);
    if (title && b && !g_b_held[port]) {
        g_exit_by_pad = true;
        g_exit_asked = true;
    }
    g_b_held[port] = b;
    if (port == 0) {
        bool esc = EscapeKeyDown();
        if (title && esc) {
            pad.buttons = uint16_t((pad.buttons & ~0x10) | start);
            if (!g_esc_held) {
                g_exit_by_pad = false;
                g_exit_asked = true;
            }
        }
        g_esc_held = esc;
    }
    g_game[port] = pad.connected ? Mask(pad) : 0;
    // debug mode's automatic captures (F5): fire (right trigger), boost (left trigger) or dash (left stick click)
    // pressed, keyboard and mouse included
    if (g_auto_capture) {
        bool act = pad.connected && (pad.analog[6] > 0x40 || pad.analog[7] > 0x40 || (pad.buttons & 0x40));
        if (act && !g_act_held[port] && closed) g_auto_capture_hit = true;
        g_act_held[port] = act;
    }
    // nothing to the game while the menu is open, nor after it closes until every button and key is let go (the B or
    // Esc that closed it, the BACK + START that opened it)
    if (g_open || g_open_asked || g_exit_asked) {
        Empty(pad);
        return;
    }
    if (g_release) {
        uint32_t held = 0;
        for (auto& g : g_game) held |= g.load();
        if (held) {
            Empty(pad);
            return;
        }
        g_release = false;
    }
    // CONTROLS > INVERT RIGHT STICK Y
    if (g_invert_right_y) pad.ry = pad.ry == INT16_MIN ? INT16_MAX : int16_t(-pad.ry);
    // CONTROLS > MODERN CONTROLS
    ModernPad(port, pad);
}

}  // namespace gv
