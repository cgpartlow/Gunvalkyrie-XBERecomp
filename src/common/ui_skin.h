#pragma once
// How everything the port draws itself looks: the quick menu, its questions, and the windows outside the game. Each is a
// machine in the manner of the game's own menus: copper framed glass on worn iron, pages in tubes plugged into a brass
// pipe, circuits, springs and a pressure gauge. The machines are pictures (ui_art.h, our own, rendered in 3D); what is
// written on them, lit and moved is drawn here. The colours of the light and the letters are read off the game's
// sprites, the lettering is its own typeface (ui_font.h). Nothing of the game's art is used or shipped. Without the art
// folder everything is drawn plain, in the same places.
#include <cstdint>
#include <string>

#include "imgui.h"

namespace gv::skin {

constexpr ImU32 Rgb(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }

inline constexpr ImU32 kText = Rgb(222, 240, 240);      // a setting's name
inline constexpr ImU32 kLit = Rgb(255, 249, 157);       // the title menu's chosen item
inline constexpr ImU32 kFigure = Rgb(255, 198, 90);     // the HUD's figures: a setting's value
inline constexpr ImU32 kDim = Rgb(150, 188, 190);       // headings, what a prompt's key does
inline constexpr ImU32 kBolt = Rgb(226, 252, 255);      // electricity

ImU32 Fade(ImU32 colour, float share);  // at a share of its alpha
ImU32 Mix(ImU32 a, ImU32 b, float t);

// ---- text; mid is the height its capitals are centred on ----
float Width(float size, const std::string& text);
float Fit(float size, float w, const std::string& text);  // the size at which text fits in w, at most size
void Text(ImDrawList* dl, float size, float x, float mid, ImU32 colour, const std::string& text);
void TextCentred(ImDrawList* dl, float size, float x, float mid, float w, ImU32 colour, const std::string& text);
void TextRight(ImDrawList* dl, float size, float right, float mid, ImU32 colour, const std::string& text);
// lit from behind by `glow`, as the game's chosen items and figures are
void TextGlow(ImDrawList* dl, float size, float x, float mid, ImU32 colour, ImU32 glow, const std::string& text);
// the sign over the game's screens (OPTIONS): pale in a green light
void TextSign(ImDrawList* dl, float size, float x, float mid, const std::string& text);
// the hub's and the options screen's items not chosen: teal in its own light; bright 1 for the one under the mouse
void TextUnlit(ImDrawList* dl, float size, float x, float mid, const std::string& text, float bright = 0);
// over the game itself, as the HUD's figures: amber, dark round the edges
void TextHud(ImDrawList* dl, float size, float x, float mid, const std::string& text);
// pale at the letters' tops, amber at their feet, as READY and STAGE 1
void Title(ImDrawList* dl, float size, float x, float mid, const std::string& text);

// ---- the machines; u is a hundredth of the screen's height ----
struct Box {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float w() const { return x1 - x0; }
    float h() const { return y1 - y0; }
    float mid() const { return (y0 + y1) / 2; }
    bool Has(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
    bool Has(ImVec2 p) const { return Has(p.x, p.y); }
};
// everything behind a window, darkened
void Backdrop(ImDrawList* dl, float share = 1);

// the quick menu's: its plate's size, how many pages its pipe has tubes for, and the glass of one
constexpr float kMenuWide = 130, kMenuHigh = 84;
constexpr int kMenuPages = 8;
void Menu(ImDrawList* dl, const Box& plate, float u);
Box MenuPage(const Box& plate, int page, float u);
void MenuPageLit(ImDrawList* dl, const Box& plate, int page, float lit, float u);  // its light at 0 to 1
// a question's or a window's: a gauge at its left, a screen for the words, a board for the buttons; `bar` with an empty
// tube on the screen and the two buttons that put a window away
constexpr float kPanelWide = 92, kPanelHigh = 43;
void Panel(ImDrawList* dl, const Box& plate, bool bar, float u);

// a gauge's needle at 0 to 1 on a face of radius r
void Needle(ImDrawList* dl, ImVec2 c, float r, float at, float u);
// electricity along a tube
void Current(ImDrawList* dl, const Box& b, float strength, float u, uint32_t seed);
// light in the bar's tube, up to a share of it
void Fill(ImDrawList* dl, const Box& b, float share, float u);
// the lit tube round the selected setting, from x
constexpr float kRowWide = 82;
void Row(ImDrawList* dl, float x, float mid, float u);
// the options screen's strip of ten lamps, lit to a share; its width
float Lamps(ImDrawList* dl, float right, float mid, float share, float u);
// a lamp that slides, for on and off
constexpr float kSwitchWide = 6.4f;  // in u
void Switch(ImDrawList* dl, float right, float mid, float u, float t);
// a tube with a word in it, lit when it is the one Enter or A presses: kButtonWide by kButtonHigh
constexpr float kButtonWide = 18, kButtonHigh = 5.4f;
void Button(ImDrawList* dl, const Box& b, float lit, const std::string& text, float size, float u);
// a dark window in a thin copper frame, for a binding or a tick
void Well(ImDrawList* dl, const Box& b, float u);
void Tick(ImDrawList* dl, const Box& b, bool on, float u);
// an arrow head: left (-1) or right (1), its middle at x
void Arrow(ImDrawList* dl, float x, float mid, float h, int dir);
// a line a whole number of pixels thick on whole pixels, from one colour to another
void Line(ImDrawList* dl, float x0, float x1, float y, float u, ImU32 left, ImU32 right);

// ---- prompts: a key's cap, or a controller's A, B, X or Y as the button, and what it does ----
struct Prompt {
    std::string key, text;  // no key: only the words
};
float Key(ImDrawList* dl, float x, float mid, float size, const std::string& name, bool pad, bool draw = true);
// from x, as wide as w at most
void Prompts(ImDrawList* dl, float x, float mid, float w, float size, const Prompt* prompts, int n, bool pad);

// ---- movement ----
float Ease(float from, float to, float speed);  // towards `to`, the same at any frame rate
// a gauge's needle on its spring: swings past `to`, and settles in half a second
struct Swing {
    float at = 0, speed = 0;
};
void Settle(Swing& needle, float to);
// everything drawn since vertex `from` (dl->VtxBuffer.Size then) at a share of its alpha, moved down
void FadeFrom(ImDrawList* dl, int from, float share, float down);

}  // namespace gv::skin
