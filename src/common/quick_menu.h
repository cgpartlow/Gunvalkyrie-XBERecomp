#pragma once
// The quick menu: the port's settings at any time, opened with F1 or BACK + START on a controller, so display and
// graphics settings can be tried without the game's own menus, and from OPTIONS > PC GRAPHICS (game/options_menu.cpp).
// Its pages and rows are in quick_settings.cpp. A controller, the keyboard or the mouse works it; the game gets no
// controller input while it is open, and stands still (game/pause.cpp).
// Adapted from the Links 2004 port's quick menu.
#include <string>
#include <vector>

#include "core/input.h"

namespace gv {

// what a row opens over the menu, for more than a yes or no: words and buttons that may change while it is up
struct QuickDialog {
    void (*opened)();
    std::string (*text)();
    std::vector<std::string> (*buttons)();  // the last one closes it, as B and Esc do; none while it is at work
    bool (*press)(const std::string& button);  // false closes it
};
// a setting on a page: Left and Right step it; with `confirm`, A asks that and runs `run` on yes
struct QuickRow {
    std::string label;
    std::string (*value)();
    void (*step)(int dir);
    const char* confirm = nullptr;
    void (*run)() = nullptr;
    bool (*shown)() = nullptr;  // on the page only while this says so
    bool toggle = false;           // its values are ON and OFF alone: drawn as a switch
    const QuickDialog* dialog = nullptr;  // A opens it
    float (*level)() = nullptr;    // how far up its range it is, 0 to 1: drawn as a row of lamps too
};
// a page of settings, or the keyboard's and mouse's keys (pc_controls.h), or the controller's buttons
enum class PageKind { Settings, Keys, Buttons };
struct QuickPage {
    const char* title;
    std::vector<QuickRow> rows;
    PageKind kind = PageKind::Settings;
};
const std::vector<QuickPage>& QuickPages();  // quick_settings.cpp

// open, or about to be; or the question whether to leave the game, which Esc or B on the title's PRESS START asks
// (src/game/title.cpp)
bool QuickMenuOpen();
// from the game's thread: opens the menu at the next frame (OPTIONS > PC GRAPHICS)
void OpenQuickMenu();
// GameInfo::ui: opens and closes the menu and draws it, inside the ImGui frame
void DrawQuickMenu();
// GameInfo::pad: BACK + START, the menu's own reading of the controllers, and nothing to the game while the menu is
// open or until every button is let go after it closes
void QuickPad(int port, input::Pad& pad);

}  // namespace gv
