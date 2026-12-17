#pragma once
// The menu font's letters drawn again from a typeface, for the UI upscaler (ui_upscale.cpp): UI FONT > TYPEFACE.
// Portable (no Windows), so it is checked in the harness's build too.
#include <cstdint>
#include <string>
#include <vector>

namespace gv {

// spr_common.spr's first texture: the menus' letters in 12 x 24 cells, 16 across and 6 down (MenuFontCell)
constexpr uint32_t kMenuFontCellW = 12, kMenuFontCellH = 24;

// The character in a cell of the menu font (column, row), 0 for an empty one: ASCII from '!' in rows of 16 as the
// font has them, with a yen sign for the backslash, curly quotes and p moved to the end of the last row.
uint32_t MenuFontChar(uint32_t column, uint32_t row);

// The menu font's alpha at scale times its size (w x h texels), its letters drawn from ttf (a TrueType or OpenType
// font's bytes): edges is the font's own alpha at that scale with its edges rebuilt (ui_upscale.cpp's Edges), which
// gives where each letter is and how big. All the letters at one size, the capitals' (a letter far off its original's
// box that way fitted to it, as the underscore's height and the yen sign's width are), each centred on its original,
// thickened by as much as makes the capitals cover what the original's do (orig_alpha, w x h, 0 to 1). Cells whose
// character the font lacks keep edges. Returns the letters drawn, -1 when ttf cannot be read; log gets a line.
int DrawMenuTypeface(const std::vector<float>& orig_alpha, const std::vector<float>& edges, uint32_t w, uint32_t h,
                     uint32_t scale, const std::vector<uint8_t>& ttf, std::vector<float>& out, std::string& log);

}  // namespace gv
