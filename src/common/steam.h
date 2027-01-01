#pragma once
// SYSTEM > STEAM in the quick menu: puts this copy of the game into the player's Steam library as a non-Steam game, with
// pictures made from their own copy of the game (steam_art.cpp), and takes it out again. The Linux Proton launcher does
// the same from its STEAM tab (github.com/cgpartlow/xbe-recomp-linux-launcher, whose steam.c this follows).
//
// Steam keeps those games in userdata/<account>/config/shortcuts.vdf, which it reads as it starts, and their pictures in
// config/grid. The list as it was is kept beside it as shortcuts.vdf.bak, and one that does not read as expected is left
// alone. A picture the player has set is never replaced: the ones put there are remembered in the steam_art folder
// beside the game, and only one still like its copy is changed or removed.
#include <cstdint>
#include <string>
#include <vector>

#include "common/quick_menu.h"

namespace gv {

std::string SteamState();           // the row's value
extern const QuickDialog kSteamDialog;

// ---- steam_art.cpp ----
struct SteamPicture {
    const char* kind;  // after the game's number in its file's name: "p" (portrait), "" (wide), "_hero", "_logo", "_icon"
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bgra;
};
bool MakeSteamPictures(std::vector<SteamPicture>& out);  // false, with the reason in the log, when one could not be made

}  // namespace gv
