#pragma once
// Native Linux build: the questions app/game_files.cpp asks when it finds no game
#include <filesystem>
#include <string>

namespace linuxhost {
int AskForGame(const std::string& text);  // IDYES for Browse, IDNO for Try Again, IDCANCEL for Exit
// the desktop's file dialog; empty when cancelled. In Steam's Game Mode there is none
std::filesystem::path BrowseForGame(const std::string& xbe);
}  // namespace linuxhost
