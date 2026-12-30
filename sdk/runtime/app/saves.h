// The player's saves: the console's drive E (UDATA and TDATA), in a folder of its own beside the exe.
#pragma once
#include <filesystem>

namespace app {

// where drive E is for this start. Versions before this kept it in the hard disk's folder, as E: what is there is moved
// to saves first. No save is replaced: one that both have stays in hdd too
std::filesystem::path SavesDir(const std::filesystem::path& hdd, const std::filesystem::path& saves);

}  // namespace app
