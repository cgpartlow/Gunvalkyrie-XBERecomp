// pc_controls.h: the bindings, the keyboard and mouse as controller 1, the mouse look and the controller's buttons
// rebound. Adapted from the Links 2004 port's.
//
// Keys and mouse buttons are read with GetAsyncKeyState when the game's window is the foreground one, from whichever
// thread polls the controller. The mouse's movement comes from raw input (WM_INPUT, so no acceleration and no edge of
// the screen) and its wheel from WM_MOUSEWHEEL, on the window's thread. While the mouse looks (in play, the keyboard
// and mouse used last, the quick menu closed, the window in front) the cursor is hidden and held in the middle of the
// window, so a click never lands outside it.
//
// The wheel's notches are keys: each notch presses what it is bound to for kNotchMs, one notch after another. The
// default binding, NEXT and PREVIOUS WEAPON, presses the next or the one before of X, Y and B (the game's three
// weapon buttons), after the one last pressed.
#include "common/pc_controls.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <toml++/toml.hpp>

#include "app/app.h"
#ifndef _WIN32
#include "platform/linux/linux_host.h"
#endif
#include "common/quick_menu.h"
#include "core/log.h"

namespace gv {

// src/game/controls.cpp: the mouse look
void AddMouseLook(float dx, float dy);
extern std::atomic<bool> g_mouse_aim;
bool InPlay();

bool g_keyboard_mouse = true;

namespace {

// what a key binding presses, in kDefaults' order
enum Action {
    kMoveUp, kMoveDown, kMoveLeft, kMoveRight, kFire, kBoost, kDash, kQuickTurn, kWeaponX, kWeaponY, kWeaponB,
    kNextWeapon, kPrevWeapon, kMap, kTime, kStart, kBack, kSelect, kCancel, kDpadUp, kDpadDown, kDpadLeft, kDpadRight,
    kLookUp, kLookDown, kLookLeft, kLookRight, kQuickMenu, kActions
};

const Binding kDefaults[kActions] = {
    {"move_forward", "LEFT STICK UP", "MOVE FORWARD", {'W', 0}},
    {"move_back", "LEFT STICK DOWN", "MOVE BACK", {'S', 0}},
    {"move_left", "LEFT STICK LEFT", "MOVE LEFT", {'A', 0}},
    {"move_right", "LEFT STICK RIGHT", "MOVE RIGHT", {'D', 0}},
    {"fire", "RIGHT TRIGGER", "FIRE (HOLD TO LOCK ON)", {VK_LBUTTON, 0}},
    {"boost", "LEFT TRIGGER", "BOOST JUMP", {VK_SPACE, 0}},
    {"dash", "LEFT STICK CLICK", "BOOST MOVES (DASH)", {VK_LSHIFT, 0}},
    {"quick_turn", "RIGHT STICK CLICK", "QUICK TURN", {'Q', 0}},
    {"weapon_x", "X", "WEAPON (X)", {'1', 0}},
    {"weapon_y", "Y", "WEAPON (Y)", {'2', 0}},
    {"weapon_b", "B", "PLASMA HOOK (B)", {'3', VK_RBUTTON}},
    {"next_weapon", "X / Y / B", "NEXT WEAPON", {kWheelDown, 0}},
    {"previous_weapon", "X / Y / B", "PREVIOUS WEAPON", {kWheelUp, 0}},
    {"map", "WHITE", "MAP", {VK_TAB, 0}},
    {"time", "BLACK", "ELAPSED TIME", {'T', 0}},
    {"start", "START", "PAUSE", {VK_ESCAPE, 0}},
    {"back", "BACK", "BACK", {0, 0}},
    {"select", "A", "MENU: SELECT", {VK_RETURN, 0}},
    {"cancel", "B", "MENU: CANCEL", {VK_BACK, 0}},
    {"dpad_up", "D-PAD UP", "MENU UP", {VK_UP, 0}},
    {"dpad_down", "D-PAD DOWN", "MENU DOWN", {VK_DOWN, 0}},
    {"dpad_left", "D-PAD LEFT", "MENU LEFT", {VK_LEFT, 0}},
    {"dpad_right", "D-PAD RIGHT", "MENU RIGHT", {VK_RIGHT, 0}},
    {"look_up", "RIGHT STICK UP", "LOOK UP", {0, 0}},
    {"look_down", "RIGHT STICK DOWN", "LOOK DOWN", {0, 0}},
    {"look_left", "RIGHT STICK LEFT", "LOOK LEFT", {0, 0}},
    {"look_right", "RIGHT STICK RIGHT", "LOOK RIGHT", {0, 0}},
    {"quick_menu", "BACK + START", "QUICK MENU", {VK_F1, 0}},
};

// the controller's buttons, as sources and as the game's buttons: A B X Y, black (RB) and white (LB), the triggers,
// START, BACK, the stick clicks, the D-pad
const char* const kSourceNames[kPadSources] = {"A",     "B",       "X",        "Y",        "RB",          "LB",
                                               "LT",    "RT",      "START",    "BACK",     "LS CLICK",    "RS CLICK",
                                               "D-PAD UP", "D-PAD DOWN", "D-PAD LEFT", "D-PAD RIGHT"};
const PadBinding kPadDefaults[kPadSources] = {
    {"a", "A", "SELECT", 0},
    {"b", "B", "PLASMA HOOK / CANCEL", 1},
    {"x", "X", "WEAPON", 2},
    {"y", "Y", "WEAPON", 3},
    {"black", "BLACK (RB)", "ELAPSED TIME", 4},
    {"white", "WHITE (LB)", "MAP", 5},
    {"left_trigger", "LEFT TRIGGER", "BOOST JUMP", 6},
    {"right_trigger", "RIGHT TRIGGER", "FIRE", 7},
    {"start", "START", "PAUSE", 8},
    {"back", "BACK", "BACK", 9},
    {"left_thumb", "LEFT STICK CLICK", "BOOST MOVES (DASH)", 10},
    {"right_thumb", "RIGHT STICK CLICK", "QUICK TURN", 11},
    {"dpad_up", "D-PAD UP", "MENU UP", 12},
    {"dpad_down", "D-PAD DOWN", "MENU DOWN", 13},
    {"dpad_left", "D-PAD LEFT", "MENU LEFT", 14},
    {"dpad_right", "D-PAD RIGHT", "MENU RIGHT", 15},
};

std::mutex g_lock;
Binding g_bindings[kActions];
bool g_bindings_set = false;
PadBinding g_pad_bindings[kPadSources];
bool g_pad_set = false;

// under g_lock
Binding* Table() {
    if (!g_bindings_set) {
        std::copy(std::begin(kDefaults), std::end(kDefaults), g_bindings);
        g_bindings_set = true;
    }
    return g_bindings;
}
PadBinding* PadTable() {
    if (!g_pad_set) {
        std::copy(std::begin(kPadDefaults), std::end(kPadDefaults), g_pad_bindings);
        g_pad_set = true;
    }
    return g_pad_bindings;
}

// ---- key names ----

struct Named {
    int key;
    const char* name;
};
const Named kNames[] = {
    {VK_RETURN, "Enter"}, {VK_SPACE, "Space"}, {VK_BACK, "Backspace"}, {VK_TAB, "Tab"}, {VK_ESCAPE, "Esc"},
    {VK_UP, "Up"}, {VK_DOWN, "Down"}, {VK_LEFT, "Left"}, {VK_RIGHT, "Right"},
    {VK_LSHIFT, "Left Shift"}, {VK_RSHIFT, "Right Shift"}, {VK_LCONTROL, "Left Ctrl"}, {VK_RCONTROL, "Right Ctrl"},
    {VK_LMENU, "Left Alt"}, {VK_RMENU, "Right Alt"}, {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"},
    {VK_HOME, "Home"}, {VK_END, "End"}, {VK_PRIOR, "Page Up"}, {VK_NEXT, "Page Down"}, {VK_CAPITAL, "Caps Lock"},
    {VK_LBUTTON, "Mouse Left"}, {VK_RBUTTON, "Mouse Right"}, {VK_MBUTTON, "Mouse Middle"}, {VK_XBUTTON1, "Mouse 4"},
    {VK_XBUTTON2, "Mouse 5"}, {kWheelUp, "Wheel Up"}, {kWheelDown, "Wheel Down"},
    {VK_OEM_1, ";"}, {VK_OEM_PLUS, "="}, {VK_OEM_COMMA, ","}, {VK_OEM_MINUS, "-"}, {VK_OEM_PERIOD, "."},
    {VK_OEM_2, "/"}, {VK_OEM_3, "`"}, {VK_OEM_4, "["}, {VK_OEM_5, "\\"}, {VK_OEM_6, "]"}, {VK_OEM_7, "'"},
    {VK_MULTIPLY, "Num *"}, {VK_ADD, "Num +"}, {VK_SUBTRACT, "Num -"}, {VK_DECIMAL, "Num ."}, {VK_DIVIDE, "Num /"},
};

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// a name from the settings file back into its key, 0 when it is none
int KeyFromName(const std::string& text) {
    std::string name = Lower(text);
    if (name.empty()) return 0;
    for (const Named& n : kNames)
        if (Lower(n.name) == name) return n.key;
    if (name.size() == 1 && ((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= '0' && name[0] <= '9')))
        return std::toupper(static_cast<unsigned char>(name[0]));
    if (name[0] == 'f' && name.size() <= 3) {
        int n = std::atoi(name.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (name.rfind("num ", 0) == 0 && name.size() == 5 && name[4] >= '0' && name[4] <= '9')
        return VK_NUMPAD0 + (name[4] - '0');
    if (name.rfind("key ", 0) == 0) {
        int k = int(std::strtol(name.c_str() + 4, nullptr, 0));
        if (k > 0 && k < 255) return k;
    }
    return 0;
}

int SourceFromName(const std::string& text) {
    std::string name = Lower(text);
    for (int s = 0; s < kPadSources; s++)
        if (Lower(kSourceNames[s]) == name) return s;
    return -1;
}

// ---- reading ----

uint64_t NowMs() { return GetTickCount64(); }
bool Foreground() { return GetForegroundWindow() == static_cast<HWND>(app::Window()); }

// the wheel: notches waiting to be pressed, up and down, and the one being pressed until a time
constexpr uint64_t kNotchMs = 70, kNotchGapMs = 40;
std::atomic<int> g_notches[2];  // up, down, from the window's thread
struct Notch {
    int key = 0;          // kWheelUp or kWheelDown being pressed, 0 none
    uint64_t until = 0;   // pressed until, then let go until + kNotchGapMs
};
Notch g_notch;  // under g_lock
std::atomic<uint32_t> g_capture_notches{0};  // notches since BeginCapture, up in the low half, down in the high

// the wheel's key pressed now (one notch at a time, a gap between), under g_lock
int WheelKey() {
    uint64_t now = NowMs();
    if (g_notch.key && now < g_notch.until) return g_notch.key;
    if (now < g_notch.until + kNotchGapMs) return 0;
    g_notch.key = 0;
    for (int i = 0; i < 2; i++) {
        int n = g_notches[i].load();
        if (n > 0 && g_notches[i].compare_exchange_strong(n, n - 1)) {
            g_notch = {i == 0 ? kWheelUp : kWheelDown, now + kNotchMs};
            return g_notch.key;
        }
    }
    return 0;
}

bool Down(int key, int wheel) {
    if (!key) return false;
    if (key == kWheelUp || key == kWheelDown) return key == wheel;
    return (GetAsyncKeyState(key) & 0x8000) != 0;
}

// keys a binding can hold: not the either-side Shift, Ctrl and Alt (their left and right ones are told apart), not
// the keys Windows keeps
bool Bindable(int key) {
    if (key == kWheelUp || key == kWheelDown) return true;
    if (key < VK_LBUTTON || key > 0xFE) return false;
    if (key == VK_CANCEL || key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU) return false;
    if (key == VK_LWIN || key == VK_RWIN || key == VK_APPS || key == VK_SNAPSHOT) return false;
    if (key == VK_NUMLOCK || key == VK_SCROLL || key == VK_PAUSE) return false;
    return true;
}

// the weapon last chosen: 0 X, 1 Y, 2 B (the game's analog buttons 2, 3 and 1)
std::atomic<int> g_weapon{0};
constexpr int kWeaponButton[3] = {2, 3, 1};

// the mouse look's cursor capture
std::atomic<bool> g_active{true};  // the window is the active one (WM_ACTIVATE)
std::atomic<bool> g_capturing{false};

// the game's menus (MenuShown): when one was last up, and clicks not yet taken, from the window's thread
constexpr uint64_t kMenuMs = 100;
std::atomic<uint64_t> g_menu_at{0};
std::atomic<int> g_menu_clicks{0};
bool InMenu() { return NowMs() - g_menu_at.load() < kMenuMs; }

}  // namespace

std::vector<Binding> Bindings() {
    std::lock_guard<std::mutex> l(g_lock);
    Binding* t = Table();
    return std::vector<Binding>(t, t + kActions);
}

void SetBinding(size_t action, int slot, int key) {
    if (action >= kActions || slot < 0 || slot > 1) return;
    std::lock_guard<std::mutex> l(g_lock);
    Binding* t = Table();
    if (key) {
        for (int a = 0; a < kActions; a++)
            for (int& k : t[a].key)
                if (k == key) k = 0;
    }
    t[action].key[slot] = key;
}

void ResetBindings() {
    std::lock_guard<std::mutex> l(g_lock);
    std::copy(std::begin(kDefaults), std::end(kDefaults), g_bindings);
    g_bindings_set = true;
}

std::string KeyName(int key) {
    if (!key) return {};
    for (const Named& n : kNames)
        if (n.key == key) return n.name;
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return std::string(1, char(key));
    char b[16];
    if (key >= VK_F1 && key <= VK_F24) std::snprintf(b, sizeof b, "F%d", key - VK_F1 + 1);
    else if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) std::snprintf(b, sizeof b, "Num %d", key - VK_NUMPAD0);
    else std::snprintf(b, sizeof b, "Key 0x%02X", key);
    return b;
}

std::vector<PadBinding> PadBindings() {
    std::lock_guard<std::mutex> l(g_lock);
    PadBinding* t = PadTable();
    return std::vector<PadBinding>(t, t + kPadSources);
}

void SetPadBinding(size_t target, int source) {
    if (target >= size_t(kPadSources) || source < 0 || source >= kPadSources) return;
    std::lock_guard<std::mutex> l(g_lock);
    PadBinding* t = PadTable();
    // a swap: the game button that had this source gets this one's old one, so every source drives one button
    for (int i = 0; i < kPadSources; i++)
        if (size_t(i) != target && t[i].source == source) t[i].source = t[target].source;
    t[target].source = source;
}

void ResetPadBindings() {
    std::lock_guard<std::mutex> l(g_lock);
    std::copy(std::begin(kPadDefaults), std::end(kPadDefaults), g_pad_bindings);
    g_pad_set = true;
}

const char* PadSourceName(int source) { return source >= 0 && source < kPadSources ? kSourceNames[source] : "-"; }

void LoadControls(const void* table) {
    const toml::table& t = *static_cast<const toml::table*>(table);
    g_keyboard_mouse = t["keyboard_mouse"].value_or(g_keyboard_mouse);
    std::lock_guard<std::mutex> l(g_lock);
    if (const toml::table* keys = t["keys"].as_table()) {
        Binding* b = Table();
        // an action the file lists has the file's keys, one name or a list of up to two; a key listed twice stays
        // with the first action that has it
        for (int a = 0; a < kActions; a++) {
            const toml::node* n = keys->get(b[a].id);
            if (!n) continue;
            int found[2] = {0, 0};
            if (const toml::array* list = n->as_array()) {
                for (size_t i = 0; i < list->size() && i < 2; i++)
                    found[i] = KeyFromName(list->get(i)->value_or(std::string()));
            } else {
                found[0] = KeyFromName(n->value_or(std::string()));
            }
            for (int i = 0; i < 2; i++) b[a].key[i] = Bindable(found[i]) ? found[i] : 0;
        }
        for (int a = 0; a < kActions; a++)
            for (int i = 0; i < 2; i++)
                for (int o = 0; o < a * 2 + i; o++)
                    if (b[a].key[i] && b[o / 2].key[o % 2] == b[a].key[i]) b[a].key[i] = 0;
    }
    if (const toml::table* buttons = t["buttons"].as_table()) {
        PadBinding* p = PadTable();
        for (int i = 0; i < kPadSources; i++) {
            int s = SourceFromName(buttons->get(p[i].id) ? (*buttons)[p[i].id].value_or(std::string()) : std::string());
            if (s >= 0) p[i].source = s;
        }
        // each source drives one button: a source listed twice, the later one goes back to a source no one has
        bool used[kPadSources] = {};
        for (int i = 0; i < kPadSources; i++) {
            if (!used[p[i].source]) {
                used[p[i].source] = true;
                continue;
            }
            p[i].source = -1;
        }
        for (int i = 0; i < kPadSources; i++) {
            if (p[i].source >= 0) continue;
            int s = 0;
            while (used[s]) s++;
            p[i].source = s;
            used[s] = true;
        }
    }
}

void SaveControls(void* table) {
    toml::table& t = *static_cast<toml::table*>(table);
    t.insert_or_assign("keyboard_mouse", g_keyboard_mouse);
    toml::table keys, buttons;
    std::lock_guard<std::mutex> l(g_lock);
    Binding* b = Table();
    for (int a = 0; a < kActions; a++) {
        toml::array list;
        for (int k : b[a].key)
            if (k) list.push_back(KeyName(k));
        keys.insert_or_assign(b[a].id, std::move(list));
    }
    PadBinding* p = PadTable();
    for (int i = 0; i < kPadSources; i++) buttons.insert_or_assign(p[i].id, std::string(kSourceNames[p[i].source]));
    t.insert_or_assign("keys", std::move(keys));
    t.insert_or_assign("buttons", std::move(buttons));
}

// the report's controller buttons by source: A B X Y black white LT RT as analog 0 to 7, then START BACK, the stick
// clicks and the D-pad from its buttons (up, down, left, right, START, BACK, left click, right click)
uint32_t PadSources(const input::Pad& pad) {
    uint32_t m = 0;
    constexpr int kAnalog[8] = {0, 1, 2, 3, 4, 5, 6, 7};  // A B X Y black white LT RT
    for (int i = 0; i < 8; i++)
        if (pad.analog[kAnalog[i]] > 0x40) m |= 1u << i;
    if (pad.buttons & 0x10) m |= 1u << 8;
    if (pad.buttons & 0x20) m |= 1u << 9;
    if (pad.buttons & 0x40) m |= 1u << 10;
    if (pad.buttons & 0x80) m |= 1u << 11;
    for (int i = 0; i < 4; i++)
        if (pad.buttons & (1u << i)) m |= 1u << (12 + i);
    return m;
}

void RemapPad(input::Pad& pad) {
    if (!pad.connected) return;
    PadBinding t[kPadSources];
    {
        std::lock_guard<std::mutex> l(g_lock);
        std::copy(PadTable(), PadTable() + kPadSources, t);
    }
    bool identity = true;
    for (int i = 0; i < kPadSources && identity; i++) identity = t[i].source == i;
    if (identity) return;
    // each source's value: the analog buttons' own pressure, the digital ones full
    uint8_t value[kPadSources];
    for (int i = 0; i < 8; i++) value[i] = pad.analog[i];
    constexpr uint16_t kBits[8] = {0x10, 0x20, 0x40, 0x80, 1, 2, 4, 8};  // START BACK clicks, then the D-pad
    for (int i = 0; i < 8; i++) value[8 + i] = (pad.buttons & kBits[i]) ? 0xFF : 0;
    pad.buttons &= ~uint16_t(0xFF);
    for (int target = 0; target < kPadSources; target++) {
        uint8_t v = value[t[target].source];
        if (target < 8) pad.analog[target] = v;
        else if (v > 0x40) pad.buttons |= kBits[target - 8];
    }
}

void KeyboardMousePad(input::Pad& pad) {
    if (!g_keyboard_mouse) return;
    pad.connected = true;
    if (!Foreground()) return;
    Binding b[kActions];
    int wheel = 0;
    // the game's menus have the mouse's buttons and wheel (pc_controls.h MenuShown)
    static bool menu_has[2] = {};  // left, right: pressed in a menu, until let go
    bool menu = InMenu(), right = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    bool left = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    menu_has[0] = left && (menu || menu_has[0]);
    menu_has[1] = right && (menu || menu_has[1]);
    {
        std::lock_guard<std::mutex> l(g_lock);
        std::copy(Table(), Table() + kActions, b);
        if (!menu) wheel = WheelKey();
    }
    auto down = [&](int key) {
        if ((key == VK_LBUTTON && menu_has[0]) || (key == VK_RBUTTON && menu_has[1])) return false;
        return Down(key, wheel);
    };
    auto held = [&](int action) { return down(b[action].key[0]) || down(b[action].key[1]); };
    bool any = false;
    if (menu && right) pad.analog[1] = 0xFF, any = true;  // B, back
    // the report's buttons: D-pad up, down, left, right, START, BACK, the stick clicks
    constexpr int kButtons[8] = {kDpadUp, kDpadDown, kDpadLeft, kDpadRight, kStart, kBack, kDash, kQuickTurn};
    for (int i = 0; i < 8; i++)
        if (held(kButtons[i])) pad.buttons |= uint16_t(1u << i), any = true;
    // its analog buttons: A B X Y black white, the triggers
    constexpr int kAnalog[8] = {kSelect, kCancel, kWeaponX, kWeaponY, kTime, kMap, kBoost, kFire};
    for (int i = 0; i < 8; i++)
        if (held(kAnalog[i])) pad.analog[i] = 0xFF, any = true;
    if (held(kWeaponB)) pad.analog[1] = 0xFF, any = true;
    // the next or previous weapon: X, Y and B in turn from the one last chosen, pressed while its key is
    static bool cycling = false;
    static int cycled = 0;
    int dir = int(held(kNextWeapon)) - int(held(kPrevWeapon));
    if (dir && !cycling) cycled = (g_weapon.load() + dir + 3) % 3;
    cycling = dir != 0;
    if (cycling) pad.analog[kWeaponButton[cycled]] = 0xFF, any = true;
    // the sticks: the keys' directions, as far as they go (a diagonal as far as one way alone)
    auto stick = [&](int up, int down, int left, int right, int16_t& x, int16_t& y) {
        int sx = int(held(right)) - int(held(left)), sy = int(held(up)) - int(held(down));
        if (!sx && !sy) return;
        float k = sx && sy ? 0.7071f : 1.0f;
        x = int16_t(std::lround(float(sx) * k * 32767.0f));
        y = int16_t(std::lround(float(sy) * k * 32767.0f));
        any = true;
    };
    stick(kMoveUp, kMoveDown, kMoveLeft, kMoveRight, pad.lx, pad.ly);
    stick(kLookUp, kLookDown, kLookLeft, kLookRight, pad.rx, pad.ry);
    for (int i = 0; i < 3; i++)
        if (pad.analog[kWeaponButton[i]] > 0x40 && !(cycling && i == cycled)) g_weapon = i;
    if (cycling) g_weapon = cycled;
    if (any) g_mouse_aim = true;
}

// ---- the window: raw mouse movement and the wheel ----

namespace {
std::atomic<int64_t> g_pad_at{INT64_MIN / 2};  // a controller's button or stick was last held (NowMs)

// the mouse moved on purpose in play, not a desk that was knocked: kTakeOver counts one way within kWithinMs (a
// jitter's counts cancel out), and no controller in use for kPadRestMs. The window's thread
bool TakesOver(LONG dx, LONG dy) {
    constexpr int64_t kWithinMs = 250, kPadRestMs = 250;
    constexpr int64_t kTakeOver = 30;  // about a millimetre at 800 counts an inch
    static int64_t since = INT64_MIN / 2, x = 0, y = 0;
    int64_t now = int64_t(NowMs());
    if (now - since > kWithinMs) since = now, x = y = 0;
    x += dx;
    y += dy;
    if (now - g_pad_at.load() < kPadRestMs || x * x + y * y < kTakeOver * kTakeOver) return false;
    since = INT64_MIN / 2;
    return true;
}
}  // namespace

// the cursor held in the middle of the window goes free
void LetMouseGo() {
#ifdef _WIN32
    ClipCursor(nullptr);
#else
    linuxhost::Relative(false);
#endif
}

void PadPlays() { g_pad_at = int64_t(NowMs()); }

#ifndef _WIN32
// the window's own thread holds and lets go of the mouse; its movement comes with WM_INPUT whether or not it is held
void ControlsWindow(void*) {}
#else
void ControlsWindow(void* hwnd) {
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;  // generic desktop
    rid.usUsage = 0x02;      // mouse
    rid.dwFlags = 0;         // the window's own messages too: the quick menu and the cursor keep working
    rid.hwndTarget = static_cast<HWND>(hwnd);
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) LOGW("controls: no raw mouse input (%lu)", GetLastError());
}
#endif

bool ControlsMessage(void*, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t*) {
    // the cursor let go here, not only at the next frame: with PAUSE IN BACKGROUND there may be none
    if (msg == WM_ACTIVATE) {
        g_active = LOWORD(wp) != WA_INACTIVE;
        if (!g_active && g_capturing.exchange(false)) LetMouseGo();
    }
    if (msg == WM_INPUT && g_keyboard_mouse) {
#ifndef _WIN32
        int dx = 0, dy = 0;
        linuxhost::Motion(lp, dx, dy);
        {
#else
        RAWINPUT ri;
        UINT size = sizeof(ri);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) != UINT(-1) &&
            ri.header.dwType == RIM_TYPEMOUSE && !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            LONG dx = ri.data.mouse.lLastX, dy = ri.data.mouse.lLastY;
#endif
            if ((dx || dy) && g_capturing) {
                AddMouseLook(float(dx), float(dy));
                g_mouse_aim = true;
            } else if ((dx || dy) && !g_mouse_aim && InPlay() && TakesOver(dx, dy)) {
                g_mouse_aim = true;  // the mouse moved in play: it looks from now (the cursor is taken next frame)
            }
        }
        return false;  // DefWindowProc still has it
    }
    if ((msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) && g_keyboard_mouse && !g_capturing && !QuickMenuOpen())
        g_menu_clicks++;  // for the game's menus: not taken
    if (msg == WM_MOUSEWHEEL && g_keyboard_mouse && Foreground()) {
        // a free turning wheel or a touchpad sends parts of a notch: added up, afresh when it turns the other way
        static int part = 0;
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if ((delta < 0) != (part < 0)) part = 0;
        part += delta;
        int notches = part / WHEEL_DELTA;
        part -= notches * WHEEL_DELTA;
        if (notches > 0) g_notches[0] += notches, g_capture_notches += uint32_t(notches);
        if (notches < 0) g_notches[1] += -notches, g_capture_notches += uint32_t(-notches) << 16;
        // the quick menu (ImGui) reads the wheel too: not taken
    }
    return false;
}

void UpdateMouseCapture(bool menu_open) {
    HWND hwnd = static_cast<HWND>(app::Window());
    bool want = g_keyboard_mouse && g_mouse_aim && !menu_open && InPlay() && g_active && Foreground();
    if (want) {
#ifndef _WIN32
        linuxhost::Relative(true);
        if (!g_capturing) g_notches[0] = g_notches[1] = 0;
#else
        RECT r{};
        GetClientRect(hwnd, &r);
        POINT c{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        ClientToScreen(hwnd, &c);
        RECT clip{c.x - 1, c.y - 1, c.x + 1, c.y + 1};
        ClipCursor(&clip);
        if (!g_capturing) {
            SetCursorPos(c.x, c.y);
            // the wheel's notches from before are not presses in play
            g_notches[0] = g_notches[1] = 0;
        }
#endif
    } else if (g_capturing) {
        LetMouseGo();
    }
    g_capturing = want;
    // the window went to the background meanwhile, on its own thread: what it let go is let go again
    if (want && !g_active) {
        g_capturing = false;
        LetMouseGo();
    }
}

bool MouseCaptured() { return g_capturing; }

void MenuShown() {
    // clicks and notches from before the menu are not for it
    if (!InMenu()) g_menu_clicks = 0, g_notches[0] = g_notches[1] = 0;
    g_menu_at = NowMs();
}

MenuPointer ReadMenuPointer() {
    MenuPointer p;
    HWND hwnd = static_cast<HWND>(app::Window());
    if (!g_keyboard_mouse || g_capturing || QuickMenuOpen() || !Foreground()) return p;
    POINT at{};
    RECT client{};
#ifndef _WIN32
    at = {LONG(linuxhost::View().mouse_x), LONG(linuxhost::View().mouse_y)};
    GetClientRect(hwnd, &client);
    if (at.x < 0 || at.y < 0 || at.x >= client.right || at.y >= client.bottom) return p;
#else
    if (!GetCursorPos(&at) || !ScreenToClient(hwnd, &at) || !GetClientRect(hwnd, &client) || !PtInRect(&client, at)) return p;
#endif
    // the frame between its bars, as the renderer shows it (d3d12.cpp BlitFrame), then the 4:3 screen in its middle
    float w = float(client.right), h = float(client.bottom), aspect = app::FrameAspect();
    float fw = std::min(w, h * aspect), fh = fw / aspect;
    p.x = 320.0f + (float(at.x) + 0.5f - w / 2) / fw * 640.0f * app::WidenFactor();
    p.y = 240.0f + (float(at.y) + 0.5f - h / 2) / fh * 480.0f;
    p.held = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    p.over = true;
    return p;
}

bool TakeMenuClick() { return g_menu_clicks.exchange(0) > 0; }

int TakeMenuWheel() { return g_notches[0].exchange(0) - g_notches[1].exchange(0); }

bool QuickMenuKeyPressed() {
    static bool was = false;
    int keys[2];
    {
        std::lock_guard<std::mutex> l(g_lock);
        std::copy(std::begin(Table()[kQuickMenu].key), std::end(Table()[kQuickMenu].key), keys);
    }
    bool now = Foreground() && (Down(keys[0], 0) || Down(keys[1], 0));
    bool pressed = now && !was;
    was = now;
    return pressed;
}

bool EscapeKeyDown() { return Foreground() && (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0; }

void QuitGame() { PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0); }

bool AnyKeyDown() {
    if (!Foreground()) return false;
    for (int k = VK_LBUTTON; k <= 0xFE; k++)
        if (k != kWheelUp && k != kWheelDown && Bindable(k) && Down(k, 0)) return true;
    return false;
}

namespace {
bool g_capture_armed = false;  // every key has been let go since BeginCapture
}

void BeginCapture() {
    g_capture_armed = false;
    g_capture_notches = 0;
}

int CaptureKey() {
    if (!Foreground()) return 0;
    if (!g_capture_armed) {
        g_capture_armed = !AnyKeyDown();
        g_capture_notches = 0;
        return 0;
    }
    uint32_t n = g_capture_notches.exchange(0);
    if (n & 0xFFFF) return kWheelUp;
    if (n >> 16) return kWheelDown;
    for (int k = VK_LBUTTON; k <= 0xFE; k++)
        if (k != kWheelUp && k != kWheelDown && Bindable(k) && Down(k, 0)) return k;
    return 0;
}

}  // namespace gv
