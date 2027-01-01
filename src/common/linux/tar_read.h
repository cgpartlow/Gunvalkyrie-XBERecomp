#pragma once
// Reading a .tar.gz held in memory: the native Linux release, for the updater (update.cpp).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gv::tar {

struct Entry {
    std::string name;  // as the archive has it, a folder's with '/' at its end
    size_t at = 0, size = 0;  // its bytes in the unpacked archive
    bool program = false;     // it can be run
};

bool Unzip(const std::vector<uint8_t>& gz, std::vector<uint8_t>& tar);  // the .gz around it; false when damaged
// files and folders; false for anything else in it (a link, a device), or a damaged header
bool List(const std::vector<uint8_t>& tar, std::vector<Entry>& out);

}  // namespace gv::tar
