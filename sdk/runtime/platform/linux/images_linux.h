#pragma once
// Native Linux build: what Windows' imaging component does for the texture packs: PNG files, and BC blocks as pixels
#include <cstdint>
#include <filesystem>
#include <vector>

namespace linuxhost {
// BGRA rows of w * 4
bool LoadPng(const std::filesystem::path& path, uint32_t& w, uint32_t& h, std::vector<uint8_t>& bgra);
bool SavePng(const std::filesystem::path& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& bgra);
// bc 1, 2 or 3
void UnpackBlocks(const uint8_t* blocks, uint32_t pitch, int bc, uint32_t w, uint32_t h, uint8_t* bgra);
}  // namespace linuxhost
