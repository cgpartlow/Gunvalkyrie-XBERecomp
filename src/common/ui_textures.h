#pragma once
// The textures of GunValkyrie's 2D (the menus, the HUD, the loading screens, the briefings, the fonts), read from the
// game's own files as the game loads them, for the UI upscaler (ui_upscale.cpp): each with the runtime's texture key's
// inputs, the texture as the game makes it and its level 0 as the game writes it into the texture's memory.
//
// The game's textures come in TXRB blocks: the .spr sprite packs (data\xbox\spr_*.spr: "SPR\0", the sprite count,
// the TXRB's offset, then 32 bytes a sprite: its texture, its UV rectangle and size in pixels) and the .txb files (a
// TXRB alone). A TXRB is "TXRB", the texture count and 8 bytes, then for each texture 16 bytes (a word, its size: the
// textures are square, its format word, its levels) and its data. The loader (0x12B810, 0x12B290 for the size,
// 0x1504D0 to make the texture, 0x14F4F0 for its format) takes the low 6 bits of the format word as the format:
// 1 X1R5G5B5, 2 R5G6B5, 3 A1R5G5B5, 4 A4R4G4B4, 5 X8R8G8B8, 6 A8R8G8B8 (15 L8, 16 and 17 others), 0x100 compressed
// (DXT3 for 4 and 6, else DXT1), 0x400 with mipmaps, and 0x10000 data already swizzled: without it the data is in rows
// and the game swizzles it as it copies it into the texture, which it makes in the swizzled format.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "gpu/texture.h"

namespace gv {

struct UiTexture {
    std::string source;          // its file and number, for the log
    gpu::TextureDesc desc;       // as the game makes it (no address)
    std::vector<uint8_t> guest;  // level 0 as it is in the texture's memory: what the runtime's key is of
    bool font = false;           // the menus' text (spr_common's first texture): its letters are its alpha
    bool solid = false;          // drawn without blending (the SEGA logo): its transparent pixels show, as black
};

// a file of the game's data\xbox folder by name, into out
using ReadDataFile = std::function<bool(const std::string& name, std::vector<uint8_t>& out)>;

// of a list of the data\xbox folder's files, those with 2D textures: the sprite packs and the 2D .txb files
std::vector<std::string> UiFiles(const std::vector<std::string>& names);

// every texture the runtime can replace in those files; log gets a line for each file that did not read
void ReadUiTextures(const std::vector<std::string>& files, const ReadDataFile& read, std::vector<UiTexture>& out,
                    std::vector<std::string>& log);

}  // namespace gv
