#pragma once
// Keyboard and mouse play, and the controller's buttons rebound. Adapted from the Links 2004 port's pc_controls.
//
// The keyboard and mouse are controller 1 to the game: each of the controller's buttons and stick directions has up to
// two keys (or mouse buttons, or the wheel), kept in the settings file's [keys] table and changed on the quick menu's
// KEYS page. The mouse looks like a PC shooter's: across it turns the character and the view with it at once, up and
// down it aims the view (src/game/controls.cpp, with modern controls' ways). They are read into controller 1's report,
// beside a real controller there, so either can be used at any time; whichever was used last decides whether the
// mouse looks.
//
// A controller's buttons can be swapped round too: each of the game's buttons comes from the controller's button
// chosen for it, kept in [buttons] and changed on the quick menu's BUTTONS page.
#include <cstdint>
#include <string>
#include <vector>

#include "core/input.h"

namespace gv {

// one of the controller's buttons or stick directions, or the quick menu's own key
struct Binding {
    const char* id;      // its name in the settings file's [keys]
    const char* button;  // on the Xbox controller
    const char* does;    // in the game
    int key[2];          // virtual key codes (kWheelUp, kWheelDown for the wheel), 0 none
};
constexpr int kWheelUp = 0x0E, kWheelDown = 0x0F;  // codes Windows leaves unused, for the mouse wheel

extern bool g_keyboard_mouse;  // settings file keyboard_mouse: off leaves the game to the controllers

// the bindings, a copy; SetBinding changes one (taking the key from any other that had it; 0 clears the slot)
std::vector<Binding> Bindings();
void SetBinding(size_t action, int slot, int key);
void ResetBindings();
std::string KeyName(int key);  // "Enter", "Mouse Left", "Wheel Up", "F1"; empty for 0

// a game button and the controller's button it comes from
struct PadBinding {
    const char* id;      // its name in the settings file's [buttons]
    const char* button;  // the game's button, on the Xbox controller
    const char* does;    // in the game
    int source;          // the controller's button it comes from, kPadSources
};
constexpr int kPadSources = 16;
std::vector<PadBinding> PadBindings();
void SetPadBinding(size_t target, int source);  // another game button that had that source takes this one's
void ResetPadBindings();
const char* PadSourceName(int source);  // "A", "LB", "D-PAD UP"

// GameInfo::load and save: keyboard_mouse, [keys] and [buttons] in the settings file's toml::table
void LoadControls(const void* table);
void SaveControls(void* table);

// GameInfo::pad, controller 1: the keyboard and mouse into its report, which becomes a connected one
void KeyboardMousePad(input::Pad& pad);
// GameInfo::pad, each controller's own report: its buttons as rebound
void RemapPad(input::Pad& pad);
// the controller's buttons held, by source (bit n is source n), before rebinding
uint32_t PadSources(const input::Pad& pad);
// GameInfo::pad: a controller's button or stick is held. The mouse does not take over until it is let go
void PadPlays();

// GameInfo::window and message: the mouse's raw movement, and its wheel
void ControlsWindow(void* hwnd);
bool ControlsMessage(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
// each frame in the ImGui frame: the cursor held in the window and hidden while the mouse looks
void UpdateMouseCapture(bool menu_open);
bool MouseCaptured();  // the cursor is held and hidden: the mouse looks

// the mouse in the game's own menus (src/game/menu_mouse.cpp), from the game's thread. The cursor in the game's
// 640 x 480 screen, which is the middle of a wider frame (x below 0 or past 640 at its sides); not over with another
// window in front, the quick menu open or the mouse looking
struct MenuPointer {
    bool over = false;
    float x = 0, y = 0;
    bool held = false;  // the left button
};
MenuPointer ReadMenuPointer();
bool TakeMenuClick();  // the left button went down over the window since the last call
int TakeMenuWheel();   // the wheel's notches since the last call, up positive
// a menu is up (each frame): the left button and the wheel are the menu's, not the keys they are bound to, and the
// right button is B. A button pressed in a menu stays the menu's until it is let go, so the click that leaves the
// pause menu does not fire
void MenuShown();

// for the quick menu. While the game's window is not the foreground one, no key is down.
bool QuickMenuKeyPressed();  // the quick menu's key went down since the last call
bool AnyKeyDown();           // any key, mouse button or wheel notch
bool EscapeKeyDown();        // Esc, whatever it is bound to (the title's question whether to leave)
// leaves the game, as the window's close button does
void QuitGame();
// rebinding: after BeginCapture, CaptureKey gives the first key (or wheel notch) to go down once every key has been
// let go, else 0
void BeginCapture();
int CaptureKey();

}  // namespace gv
