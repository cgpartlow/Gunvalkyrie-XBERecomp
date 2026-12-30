#pragma once
// GRAPHICS > BUILD UPSCALED UI: the menus', HUD's and fonts' textures upscaled 4x with Real-ESRGAN on this PC, from
// the player's own copy of the game, into textures\generated\ui\ (the runtime's generated texture pack). Nothing of
// the game's is shipped: the tool reads data\xbox\spr_*.spr and the 2D .txb files where the game is, and downloads
// the upscaler itself.
namespace gv {

// --upscale-ui on the command line: this run is the tool, not the game
bool UpscaleUiAsked();
// the upscaled images' words are still to be drawn from their typeface (ui_words.h), or a picture is still to be put
// right: built before this, or by an older version of them
bool WordsWanted();
// the tool's window and work, or the words' alone; when it is done or cancelled it starts the game again, then ends
// this process
[[noreturn]] void RunUiUpscale(bool words = false);
// from the game: starts this exe as the tool and closes the game window; false when it could not start
bool StartUiUpscale();
// textures\generated\ui\ holds the upscaled images
bool UpscaledUiBuilt();
// GRAPHICS > UI FONT: the menu font's letters drawn from its typeface (true) or its own with rebuilt edges, put in
// place among the upscaled images; false when none was built. The texture pack picks the change up by itself
bool SetMenuFont(bool typeface);
// the build drew the menu font from its typeface (the fonts folder had it)
bool MenuTypefaceBuilt();

extern bool g_ui_typeface;  // quick_settings.cpp: UI FONT, settings file ui_typeface

}  // namespace gv
