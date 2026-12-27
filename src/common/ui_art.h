#pragma once
// The pictures the port's own windows are put together from (the art folder, art/README.md): copper frames, brass pipes,
// porcelain, glass and boards of circuits in the manner of the game's own menus, but none of the game's art. They are
// drawn large, for a screen 2160 pixels high, and fitted here to the size they are shown at, so nothing is blurred.
// They go into ImGui's atlas beside the letters, which every renderer and the windows outside the game draw from.
//
// All sizes are in units of a hundredth of the screen's height (the quick menu's u), y down.
#include <cstdint>

#include "imgui.h"

namespace gv::art {

enum class Piece {
    Menu,       // the quick menu's machine, its origin the plate's top left
    Ask, Work,  // a question's, and the windows' with a bar, likewise
    Page,       // a page's tube lit: the light in it and round it, laid over the menu; origin at the tube's left, middle
    Button, ButtonLit,  // origin at its left, middle
    Row,        // the tube of light round the selected setting, likewise
    Bar,        // the light in the progress bar's tube, likewise
    Strip, LampOff, LampOn,  // a level's ten sockets, and the lamps in them; origins at the first one's left, their middles
    Slot, KnobOff, KnobOn,   // an on or off switch, and its knob; origins at its left, middle, and the knob's middle
    Key,        // a key's cap, its middle stretched to the name's width; origin at its left, middle
    PadA, PadB, PadX, PadY,  // a controller's four buttons; origins at their middles
    Needle,     // a gauge's, pointing right; origin at the pin it turns on
    Well,       // the frame round a binding, stretched to its size; origin at its top left
    Arrow,      // pointing right; origin at its base, middle
    Count
};

// starts reading the pictures on threads of their own: early in the start, as the largest takes a moment
void Read();
// puts them in ImGui's atlas, once its fonts are added: the quick menu's fitted to `menu` pixels a unit, the windows' and
// questions' to `panel`; 0 leaves them out. Without the art folder nothing is placed, and the windows are drawn plain
void Place(float menu, float panel);

bool Has(Piece p);
// a piece with its origin at x, y, `u` pixels a unit; false when there is none
bool Draw(ImDrawList* dl, Piece p, float x, float y, float u, ImU32 tint = IM_COL32_WHITE);
// only its columns from x0 to x1, in units from its origin
bool DrawColumns(ImDrawList* dl, Piece p, float x, float y, float u, float x0, float x1, ImU32 tint = IM_COL32_WHITE);
// turned about its origin
bool DrawTurned(ImDrawList* dl, Piece p, ImVec2 at, float angle, float u, ImU32 tint = IM_COL32_WHITE);
// stretched over a box w wide and h high from x, y (its frame there, not the shadow round it), its ends `end` units long
// and, for the well, its top and foot kept as they are
bool DrawStretched(ImDrawList* dl, Piece p, float x, float y, float w, float h, float u, ImU32 tint = IM_COL32_WHITE);
// a box of the piece, in units from its origin, laid over a box of the screen
bool DrawPart(ImDrawList* dl, Piece p, ImVec4 part, ImVec2 a, ImVec2 b, ImU32 tint = IM_COL32_WHITE);

}  // namespace gv::art
