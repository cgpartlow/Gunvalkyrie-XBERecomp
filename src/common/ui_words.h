#pragma once
// The words in the game's pictures drawn again from their typeface, for the UI upscaler (ui_upscale.cpp): the title's,
// the options', the hub's, the HUD's, the results' and the save and load screens' lettering is part of their
// textures, all of it Eden Mills Bold (ui_font.h) with an artist's layer effects. Portable (no Windows), so it is
// checked in the harness's build too.
#include <cstdint>
#include <string>
#include <vector>

namespace gv {

// raised when ui_words_data.h changes: upscaled images made with an older one get their words drawn again
constexpr int kWordsVersion = 1;

// source: a texture's file and number as UiTexture has them ("spr_title.spr 0"); true when it has words
bool HasWords(const std::string& source);

// The words of a texture drawn into big, its upscaled image (BGRA, scale times w x h), from ttf (the typeface's
// bytes). orig is the texture itself (BGRA, w x h): a line whose drawing does not come out as its original there, in
// another version of the game, is left as it was. Returns the lines drawn, -1 when ttf cannot be read; log gets a line.
int DrawWords(const std::string& source, const std::vector<uint8_t>& orig, uint32_t w, uint32_t h, uint32_t scale,
              const std::vector<uint8_t>& ttf, std::vector<uint8_t>& big, std::string& log);

}  // namespace gv
