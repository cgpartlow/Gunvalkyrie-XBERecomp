// quick_menu.h: the quick menu, drawn with ImGui over the game in the look ui_skin.h takes from the game's own menus. Adapted
// from the Links 2004 port's, with its KEYS page (the keyboard's and mouse's bindings) and a BUTTONS page for the
// controller's.
#include "common/quick_menu.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "app/app.h"
#include "common/pc_controls.h"
#include "common/tool_window.h"
#include "common/ui_skin.h"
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
// a row's dialog (QuickDialog) while it is up
struct Shown {
    const QuickDialog* dialog = nullptr;
    std::vector<std::string> buttons;
    int choice = 0;
};
Shown g_shown;
bool g_exit_only = false;  // the menu is only the question whether to leave the game (ExitPrompt)
uint32_t g_prev = ~0u;
Clock::time_point g_repeat_at;
uint32_t g_repeat = 0;
bool g_controller_last = false;  // the footer names the controller's buttons, else the keys

// what moves: each eased towards where it belongs, and drawn only (the input acts at once)
struct Motion {
    float open = 0;                      // the menu, 0 to 1 as it appears
    float tube[8] = {};                  // each page's tube, dark to lit
    skin::Swing needle;                  // the gauge's
    float surge = 0;                     // the current in the lit tube: 1 as the page changes, dying down
    float page = 1;                      // a page's rows, 0 to 1 as they appear
    float row = 0;                       // the light on the selected row, in rows down the list as shown
    int shown = -1, top = 0;             // the page and the first row that light was last on
    std::map<std::string, float> knobs;  // each switch's lamp, each level's share
    float ask = 0;                       // the question
};
Motion g_motion;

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
    for (const QuickRow& r : pages[size_t(page)].rows) {
        if (!r.shown || r.shown())
            out.push_back({r.confirm || r.dialog ? Kind::Action : Kind::Setting, r.label, r.value ? r.value() : std::string(), i, {}, {}});
        i++;
    }
    return out;
}

bool ImGuiKeyDown() {
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++)
        if (k < ImGuiKey_MouseLeft && ImGui::IsKeyDown(ImGuiKey(k))) return true;
    return false;
}

void Open() {
    g_motion = {};
    g_prev = ~0u;  // what is held now is not a press
    g_repeat = 0;
    g_capture = Capture::None;
    g_confirm = {};
    g_shown = {};
    g_keys_up = true;
    g_open = true;
    LOGR("quick menu: open");
}

void Close() {
    g_open = false;
    g_exit_only = false;
    g_capture = Capture::None;
    g_confirm = {};
    g_shown = {};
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
                g_confirm = {true, "Reset all keys to default?", [] {
                                 ResetBindings();
                                 app::Save();
                             }};
            } else if (PageOf(g_page) == PageKind::Buttons) {
                g_confirm = {true, "Reset all controller buttons to default?", [] {
                                 ResetPadBindings();
                                 app::Save();
                             }};
            } else {
                const QuickRow& r = QuickPages()[size_t(g_page)].rows[size_t(it.index)];
                if (r.dialog) {
                    r.dialog->opened();
                    g_shown = {r.dialog, r.dialog->buttons(), 0};
                    LOGR("quick menu: %s", r.label.c_str());
                } else {
                    g_confirm = {true, r.confirm, r.run};
                }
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
// The pages are tubes plugged into the brass pipe down the left, as the choices are in the hub, the one shown lit blue
// with electricity in it; the pipe bends under them at a gauge, whose needle points at the page, and runs on over the
// boards the prompts are written on. The page's name hangs over its settings, as OPTIONS does over the game's, and they
// are on the blue of the in-game menu's window, a lit tube round the selected one.

using skin::Box;
using skin::Rgb;

std::vector<skin::Prompt> Footer(const Item* it) {
    bool pad = g_controller_last;
    if (g_capture == Capture::Key)
        return pad ? std::vector<skin::Prompt>{{"", "PRESS A KEY OR MOUSE BUTTON"}, {"B", "CANCEL"}}
                   : std::vector<skin::Prompt>{{"", "PRESS A KEY OR MOUSE BUTTON (5 SECONDS)"}};
    if (g_capture == Capture::Button) return {{"", "PRESS A CONTROLLER BUTTON"}, {"ESC", "CANCEL"}};
    if (it && it->kind == Kind::Bind)
        return pad ? std::vector<skin::Prompt>{{"A", "CHANGE KEY"}, {"X", "CLEAR"}, {"D-PAD", "KEY OR ALTERNATE"}, {"B", "CLOSE"}}
                   : std::vector<skin::Prompt>{{"ENTER", "CHANGE KEY"}, {"DEL", "CLEAR"}, {"ARROWS", "KEY OR ALTERNATE"}, {"ESC", "CLOSE"}};
    if (it && it->kind == Kind::PadBind)
        return {{pad ? "A" : "ENTER", "CHANGE BUTTON"}, {pad ? "B" : "ESC", "CLOSE"}};
    return {{pad ? "D-PAD" : "ARROWS", "SELECT AND CHANGE"}, {pad ? "A" : "ENTER", "CHANGE"}, {pad ? "B" : "ESC", "CLOSE"}};
}

// a question or a dialog: the port's other windows' panel (tool_window.h) in the middle of the screen. The lit button is
// pressed by A or Enter; the mouse lights the one it moves onto, and a click presses it
void DrawPanel(ImDrawList* dl, float W, float H, float u, Acts& acts, const std::string& text,
               const std::vector<std::string>& buttons, int& choice) {
    Motion& m = g_motion;
    m.ask = skin::Ease(m.ask, 1, 18);
    skin::Backdrop(dl, m.ask);
    ToolPanel p;
    p.bar = false;
    p.text = text;
    p.buttons = buttons;
    p.lit = choice;
    float v = u * kQuestionSize;  // a little smaller than those windows, its letters no smaller
    p.letters = 1.14f;
    Box plate{std::floor((W - v * skin::kPanelWide) / 2), std::floor((H - v * skin::kPanelHigh) / 2), 0, 0};
    plate.x1 = plate.x0 + std::floor(v * skin::kPanelWide), plate.y1 = plate.y0 + std::floor(v * skin::kPanelHigh);
    ToolPlaces at = ToolLayout(p, plate, v);
    ImVec2 mouse = ImGui::GetIO().MousePos, by = ImGui::GetIO().MouseDelta;
    bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    for (int i = 0; i < int(at.buttons.size()); i++) {
        if (!at.buttons[size_t(i)].Has(mouse)) continue;
        if (click || by.x != 0 || by.y != 0) choice = p.lit = i;
        if (click) acts.accept = true;
    }
    int from = dl->VtxBuffer.Size;
    DrawToolStill(dl, p, plate, v);
    DrawToolLive(dl, p, plate, v);
    skin::FadeFrom(dl, from, m.ask, (1 - m.ask) * u * 1.5f);
}

// the question an action asks, or whether to leave the game
void DrawConfirm(ImDrawList* dl, float W, float H, float u, Acts& acts) {
    DrawPanel(dl, W, H, u, acts, g_confirm.text, {"YES", "NO"}, g_confirm.choice);
}

// Draws the menu and takes the mouse's part of the input, which needs to know where things are
void Draw(std::vector<Item>& items, Acts& acts) {
    ImGuiIO& io = ImGui::GetIO();
    float W = io.DisplaySize.x, H = io.DisplaySize.y;
    float u = std::min(H, W / 1.5f) / 100.0f;  // a hundredth of the screen's height, less on narrow screens
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    if (g_exit_only) {  // the question alone (ExitPrompt)
        DrawConfirm(dl, W, H, u, acts);
        return;
    }
    bool asking = g_confirm.open || g_shown.dialog;  // as the frame began: a click that asks is not also the answer
    bool busy = asking || g_capture != Capture::None;  // a click or the wheel is not for the rows (it may be the key a binding gets)
    bool moved = !busy && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0);
    bool clicked = !busy && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    ImVec2 mouse = io.MousePos;
    int pages = Pages();
    Motion& m = g_motion;
    m.open = skin::Ease(m.open, 1, 16);
    if (!asking) m.ask = 0;

    skin::Backdrop(dl, m.open);
    int all = dl->VtxBuffer.Size;
    float pw = std::floor(u * skin::kMenuWide), ph = std::floor(u * skin::kMenuHigh);
    Box p{std::floor((W - pw) / 2), std::floor((H - ph) / 2), 0, 0};
    p.x1 = p.x0 + pw, p.y1 = p.y0 + ph;
    skin::Menu(dl, p, u);

    // the pages, a tube each
    for (int i = 0; i < std::min(pages, skin::kMenuPages); i++) {
        const char* title = QuickPages()[size_t(i)].title;
        Box glass = skin::MenuPage(p, i, u), hit{p.x0, glass.mid() - u * 3.4f, p.x0 + u * 35, glass.mid() + u * 3.4f};
        bool hover = !busy && !g_controller_last && hit.Has(mouse);
        if (clicked && hit.Has(mouse) && i != g_page) {
            g_page = i;
            g_slot = 0;
            items = Items(g_page);
            clicked = false;
        }
        bool on = i == g_page;
        float& lit = m.tube[i];
        lit = m.shown < 0 ? float(on) : skin::Ease(lit, float(on), 14);
        // the light in it wavers a little
        double now = ImGui::GetTime();
        float waver = 0.93f + 0.05f * float(std::sin(now * 9.1)) * float(std::sin(now * 5.3)) + 0.02f * float(std::sin(now * 31));
        skin::MenuPageLit(dl, p, i, lit * waver, u);
        if (on) skin::Current(dl, glass, 0.62f + 0.38f * m.surge, u, uint32_t(i + 1));
        float size = skin::Fit(u * 2.9f, glass.w() - u * 0.8f, title), x = glass.x0 + (glass.w() - skin::Width(size, title)) / 2;
        if (lit > 0.5f) skin::TextGlow(dl, size, x, glass.mid(), skin::kLit, Rgb(0, 16, 84), title);
        else skin::TextUnlit(dl, size, x, glass.mid(), title, hover ? 1.0f : 0.0f);
    }
    std::vector<skin::Prompt> turn = g_controller_last ? std::vector<skin::Prompt>{{"LT", ""}, {"RT", "PAGE"}}
                                                       : std::vector<skin::Prompt>{{"Q", ""}, {"E", "PAGE"}};
    float foot = p.y0 + u * 80.8f;
    skin::Prompts(dl, p.x0 + u * 3.6f, foot, u * 23.6f, u * 1.95f, turn.data(), int(turn.size()), g_controller_last);

    // the page shown, and its settings: as many as fit, scrolled to keep the selected one in view
    if (m.shown != g_page) {
        m.page = m.shown < 0 ? 1.0f : 0.0f;
        m.surge = 1;
    }
    m.page = skin::Ease(m.page, 1, 14);
    m.surge = skin::Ease(m.surge, 0, 4);
    int page_from = dl->VtxBuffer.Size;
    float x0 = std::floor(p.x0 + u * 43.6f), x1 = x0 + u * 81, text_x = x0 + u * 3.1f;
    if (g_page < pages) {  // its name in the sign over the screen
        const char* title = QuickPages()[size_t(g_page)].title;
        float size = u * 4.3f;
        skin::TextSign(dl, size, p.x0 + u * 83.65f - skin::Width(size, title) / 2, p.y0 + u * 1.6f, title);
    }
    int n = int(items.size());
    int& sel = g_row[g_page];
    int& top = g_scroll[g_page];
    sel = std::clamp(sel, 0, std::max(0, n - 1));
    if (n && items[size_t(sel)].kind == Kind::Header) MoveRow(items, 1);
    float ly0 = std::floor(p.y0 + u * 8.3f), ly1 = p.y0 + u * 71.2f;
    float rh = std::floor(u * 4.8f), size = u * 2.45f;
    int fit = std::max(1, int((ly1 - ly0) / rh));
    // the wheel moves the selection
    if (!busy && io.MouseWheel != 0 && n) MoveRow(items, io.MouseWheel > 0 ? -1 : 1);
    top = std::clamp(top, sel - fit + 1, sel);
    top = std::clamp(top, 0, std::max(0, n - fit));
    // the mouse picks what it moves over, before anything is drawn
    if (moved && mouse.x >= x0 && mouse.x < x1 && mouse.y >= ly0) {
        int i = top + int((mouse.y - ly0) / rh);
        if (i < std::min(n, top + fit) && items[size_t(i)].kind != Kind::Header) sel = i;
    }
    // more rows than fit: a rail at the right, its slide where the ones shown are
    if (n > fit) {
        float rx = std::floor(x1 + u * 0.8f), rw = std::max(3.0f, std::floor(u * 0.66f)), half = std::floor(rw / 2);
        float r1 = ly0 + rh * float(fit), e = std::max(1.0f, std::floor(u * 0.1f + 0.5f));
        float s0 = std::floor(ly0 + (r1 - ly0) * float(top) / float(n)), s1 = std::floor(ly0 + (r1 - ly0) * float(top + fit) / float(n));
        ImU32 left = Rgb(140, 88, 36), bright = Rgb(246, 204, 128), dark = Rgb(98, 54, 20);
        dl->AddRectFilled({rx - e, ly0 - e}, {rx + rw + e, r1 + e}, Rgb(112, 66, 26), rw / 2);
        dl->AddRectFilled({rx, ly0}, {rx + rw, r1}, Rgb(2, 3, 10), rw / 2);
        dl->AddRectFilledMultiColor({rx, s0}, {rx + half, s1}, left, bright, bright, left);
        dl->AddRectFilledMultiColor({rx + half, s0}, {rx + rw, s1}, bright, dark, dark, bright);
        for (int k = -2; k <= 2; k++) {  // grooves across its middle
            float gy = std::floor((s0 + s1) / 2 + float(k) * u * 0.6f);
            dl->AddRectFilled({rx, gy}, {rx + rw, gy + e}, Rgb(40, 20, 8, 200));
        }
    }
    // a binding's columns: what it does, the controller's button, its two keys (a controller binding: its one button)
    float wide = x1 - u * 2.4f - x0;  // inside the lit tube's end
    float col_button = x0 + wide * 0.40f, key_w = wide * 0.195f;
    float col_key[2] = {x0 + wide * 0.605f, x0 + wide * 0.805f};

    // the light slides to the row selected, and is there at once on a page just opened or scrolled
    float want = float(sel - top);
    m.row = m.shown != g_page || m.top != top ? want : skin::Ease(m.row, want, 30);
    m.shown = g_page;
    m.top = top;
    if (n) skin::Row(dl, x0 - u * 0.5f, ly0 + rh * (m.row + 0.5f), u);

    for (int i = top; i < n && i < top + fit; i++) {
        Item& it = items[size_t(i)];
        Box row{x0, ly0 + rh * float(i - top), x1, ly0 + rh * float(i - top + 1)};
        float mid = row.mid();
        if (it.kind == Kind::Header) {
            float hs = u * 1.8f, hy = mid + u * 0.5f;
            skin::Text(dl, hs, text_x, hy, skin::kDim, it.label);
            skin::Text(dl, hs, col_button, hy, skin::kDim, it.button);
            bool one = it.keys[1].empty();  // a controller binding's field is as wide as both keys'
            for (int k = 0; k < 2; k++)
                if (!it.keys[k].empty()) skin::TextCentred(dl, hs, col_key[k], hy, one ? x0 + wide - col_key[0] : key_w, skin::kDim, it.keys[k]);
            continue;
        }
        bool on = i == sel, hit = clicked && row.Has(mouse);
        if (!on && i + 1 != sel && i + 1 < std::min(n, top + fit))  // between rows, but not along the light
            skin::Line(dl, text_x, x1 - u * 3.0f, row.y1, u, Rgb(120, 200, 220, 36), Rgb(120, 200, 220, 14));
        ImU32 label = on ? skin::kLit : skin::kText;
        if (it.kind == Kind::Bind || it.kind == Kind::PadBind) {
            float s = u * 2.2f;
            skin::Text(dl, skin::Fit(s, col_button - text_x - u * 1.5f, it.label), text_x, mid, label, it.label);
            skin::Text(dl, skin::Fit(s * 0.92f, col_key[0] - col_button - u * 1.5f, it.button), col_button, mid,
                       on ? Rgb(190, 222, 255) : skin::kDim, it.button);
            int cells = it.kind == Kind::Bind ? 2 : 1;
            for (int k = 0; k < cells; k++) {
                Box cell{col_key[k], row.y0, it.kind == Kind::Bind ? col_key[k] + key_w : x1 - u * 2.4f, row.y1};
                if (moved && cell.Has(mouse) && it.kind == Kind::Bind) g_slot = k;
                bool chosen = on && (it.kind == Kind::PadBind || g_slot == k);
                bool waiting = chosen && ((it.kind == Kind::Bind && g_capture == Capture::Key) ||
                                          (it.kind == Kind::PadBind && g_capture == Capture::Button));
                // a window in a copper frame; the chosen one lit round its glass, and it glows amber while it waits
                Box well{std::floor(cell.x0 + u * 0.4f), std::floor(cell.y0 + u * 0.56f), std::floor(cell.x1 - u * 0.4f), std::floor(cell.y1 - u * 0.56f)};
                float beat = waiting ? 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 7) : 0, in = std::floor(u * 0.46f);
                skin::Well(dl, well, u);
                ImVec2 a(well.x0 + in, well.y0 + in), b(well.x1 - in, well.y1 - in);
                if (waiting) dl->AddRectFilled(a, b, skin::Mix(Rgb(70, 28, 4), Rgb(168, 78, 10), beat));
                if (chosen) dl->AddRect(a, b, skin::kLit, 0, 0, std::max(1.0f, u * 0.15f));
                std::string text = waiting ? (it.kind == Kind::Bind ? "PRESS A KEY" : "PRESS A BUTTON")
                                           : it.keys[k].empty() ? "-" : it.keys[k];
                skin::TextCentred(dl, skin::Fit(s * 0.94f, cell.w() - u * 2.0f, text), cell.x0, mid, cell.w(),
                                  waiting ? skin::kLit : it.keys[k].empty() ? skin::kDim : skin::kFigure, text);
                if (clicked && cell.Has(mouse)) {
                    sel = i;
                    g_slot = k;
                    Accept(it);
                }
            }
            continue;
        }
        const QuickRow* setting = PageOf(g_page) == PageKind::Settings ? &QuickPages()[size_t(g_page)].rows[size_t(it.index)] : nullptr;
        float right = x1 - u * 5.6f, room = (x1 - x0) * 0.46f;
        skin::Text(dl, skin::Fit(size, x1 - x0 - room - u * 4, it.label), text_x, mid, label, it.label);
        if (setting && setting->toggle && (it.value == "ON" || it.value == "OFF")) {  // on or off: a switch
            bool yes = it.value == "ON";
            auto [knob, made] = m.knobs.try_emplace(it.label, float(yes));
            knob->second = skin::Ease(knob->second, float(yes), 18);
            skin::Switch(dl, x1 - u * 3.2f, mid, u, knob->second);
            skin::TextRight(dl, size * 0.92f, x1 - u * (4.6f + skin::kSwitchWide), mid, yes ? skin::kFigure : skin::kDim, it.value);
            if (hit) {
                sel = i;
                Step(it, 1);
            }
            continue;
        }
        float vs = skin::Fit(size, room, it.value), vx = right - skin::Width(vs, it.value);
        if (setting && setting->level) {  // a level: the options screen's row of lamps before the number
            auto [level, made] = m.knobs.try_emplace(it.label, setting->level());
            level->second = skin::Ease(level->second, setting->level(), 18);
            vx = right - skin::Width(size, "300%");
            skin::Lamps(dl, vx - u * 1.4f, mid, level->second, u);
            skin::TextRight(dl, vs, right, mid, skin::kFigure, it.value);
            vx -= u * 1.4f + skin::Lamps(nullptr, 0, 0, 0, u);
        } else if (on) {
            skin::TextGlow(dl, vs, vx, mid, Rgb(255, 214, 122), Rgb(255, 120, 10), it.value);
        } else {
            skin::Text(dl, vs, vx, mid, skin::kFigure, it.value);
        }
        // an arrow each side of the selected one's value; an action has the one
        if (on) skin::Arrow(dl, x1 - u * 3.9f, mid, u * 2.0f, 1);
        if (it.kind == Kind::Setting) {
            if (on) skin::Arrow(dl, vx - u * 1.7f, mid, u * 2.0f, -1);
            if (hit) {
                sel = i;
                Step(it, mouse.x < vx - u * 0.6f && mouse.x > vx - u * 6 ? -1 : 1);
            }
        } else if (hit) {
            sel = i;
            Accept(it);
        }
    }
    skin::FadeFrom(dl, page_from, m.page, 0);

    std::vector<skin::Prompt> prompts = Footer(n ? &items[size_t(std::clamp(sel, 0, n - 1))] : nullptr);
    skin::Prompts(dl, p.x0 + u * 46.4f, foot, u * 80, u * 1.95f, prompts.data(), int(prompts.size()), g_controller_last);
    // the gauge where the pipe bends, a mark for each page
    skin::Settle(m.needle, pages > 1 ? float(g_page) / float(pages - 1) : 0.5f);
    skin::Needle(dl, {p.x0 + u * 36.8f, p.y0 + u * 75.3f}, u * 4.7f, m.needle.at, u);
    skin::FadeFrom(dl, all, m.open, (1 - m.open) * u * 1.5f);

    if (asking && g_confirm.open) DrawConfirm(dl, W, H, u, acts);  // the question an action asks first
    if (asking && g_shown.dialog) DrawPanel(dl, W, H, u, acts, g_shown.dialog->text(), g_shown.buttons, g_shown.choice);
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
    if (g_shown.dialog) {  // its buttons as they are now, the first of new ones lit
        std::vector<std::string> buttons = g_shown.dialog->buttons();
        if (buttons != g_shown.buttons) g_shown.buttons = buttons, g_shown.choice = 0;
    }
    const bool shown = g_shown.dialog != nullptr;  // as the frame began: a click that opens it is not also its answer
    Draw(items, acts);
    if (g_capture != Capture::None) return;
    if (shown) {
        const int buttons = int(g_shown.buttons.size()), by = acts.side ? acts.side : acts.row;
        if (buttons && by) g_shown.choice = std::clamp(g_shown.choice + (by < 0 ? -1 : 1), 0, buttons - 1);
        if (acts.back) {
            g_shown = {};
        } else if (acts.accept && buttons) {
            const std::string button = g_shown.buttons[size_t(g_shown.choice)];
            LOGR("quick menu: %s", button.c_str());
            if (!g_shown.dialog->press(button)) g_shown = {};
        }
        return;
    }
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
        if (used) {
            g_mouse_aim = false;
            PadPlays();
        }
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
