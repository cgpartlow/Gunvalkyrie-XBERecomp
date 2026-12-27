#pragma once
// The font of everything the port draws itself (ui_skin.h), from the fonts folder (fonts/README.md): Eden Mills Bold by
// Ray Larabie, the typeface of the game's own menus, HUD and credits. Segoe UI from the Windows fonts folder when the
// folder is missing.
#include <filesystem>

struct ImFont;

namespace gv {

// GameInfo::window: adds them to ImGui's atlas (the first font stays ImGui's default, debug mode's clock's), and the
// pictures of ui_art.h, for a quick menu and for windows drawn at those pixels to a hundredth of the screen's height; 0
// for the ones not shown
void LoadUiFont(float menu, float panel);
// the font made for letters drawn at that size (it is made at several); null when there is none
ImFont* UiFont(float size);

// the fonts folder: beside the exe, or above it (the repository's, for a build); empty when there is none
std::filesystem::path FontsDir();

}  // namespace gv
