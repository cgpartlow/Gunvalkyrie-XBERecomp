#pragma once
// The port's windows' fonts: the quick menu in the game's look, from the fonts folder (fonts/README.md): Okolaks for
// its labels (the game's menus' thin art deco capitals), its bold for titles, and IPAMincho for text (the game's own
// text font). Segoe UI from the Windows fonts folder when the folder is missing.
#include <filesystem>

struct ImFont;

namespace gv {

// GameInfo::window: adds them to ImGui's atlas (the first font stays ImGui's default, the FPS counter's)
void LoadUiFont();
ImFont* UiFont();      // labels and values
ImFont* UiBoldFont();  // titles
ImFont* UiTextFont();  // sentences: the footer, a question

// the fonts folder: beside the exe, or above it (the repository's, for a build); empty when there is none
std::filesystem::path FontsDir();

}  // namespace gv
