// Native Linux build: images_linux.h, PNG through SDL
#include "platform/linux/images_linux.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>

namespace linuxhost {

bool LoadPng(const std::filesystem::path& path, uint32_t& w, uint32_t& h, std::vector<uint8_t>& bgra) {
    SDL_Surface* file = SDL_LoadPNG(path.c_str());
    SDL_Surface* s = file ? SDL_ConvertSurface(file, SDL_PIXELFORMAT_BGRA32) : nullptr;
    SDL_DestroySurface(file);
    if (!s) return false;
    w = uint32_t(s->w), h = uint32_t(s->h);
    bgra.resize(size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; y++)
        std::memcpy(&bgra[size_t(y) * w * 4], static_cast<uint8_t*>(s->pixels) + size_t(y) * size_t(s->pitch), size_t(w) * 4);
    SDL_DestroySurface(s);
    return true;
}

bool SavePng(const std::filesystem::path& path, uint32_t w, uint32_t h, const std::vector<uint8_t>& bgra) {
    SDL_Surface* s = SDL_CreateSurfaceFrom(int(w), int(h), SDL_PIXELFORMAT_BGRA32, const_cast<uint8_t*>(bgra.data()), int(w) * 4);
    bool ok = s && SDL_SavePNG(s, path.c_str());
    SDL_DestroySurface(s);
    return ok;
}

namespace {
void Colours(const uint8_t* b, bool four, uint8_t out[4][4]) {
    uint32_t c[2] = {uint32_t(b[0] | b[1] << 8), uint32_t(b[2] | b[3] << 8)};
    for (int i = 0; i < 2; i++) {
        uint32_t r = c[i] >> 11, g = c[i] >> 5 & 63, bl = c[i] & 31;
        out[i][0] = uint8_t(bl << 3 | bl >> 2);
        out[i][1] = uint8_t(g << 2 | g >> 4);
        out[i][2] = uint8_t(r << 3 | r >> 2);
        out[i][3] = 255;
    }
    four |= c[0] > c[1];
    for (int k = 0; k < 3; k++) {
        out[2][k] = uint8_t(four ? (2 * out[0][k] + out[1][k] + 1) / 3 : (out[0][k] + out[1][k] + 1) / 2);
        out[3][k] = uint8_t(four ? (out[0][k] + 2 * out[1][k] + 1) / 3 : 0);
    }
    out[2][3] = 255;
    out[3][3] = four ? 255 : 0;
}
}  // namespace

void UnpackBlocks(const uint8_t* blocks, uint32_t pitch, int bc, uint32_t w, uint32_t h, uint8_t* bgra) {
    const uint32_t size = bc == 1 ? 8 : 16;
    for (uint32_t by = 0; by < (h + 3) / 4; by++) {
        for (uint32_t bx = 0; bx < (w + 3) / 4; bx++) {
            const uint8_t* b = blocks + size_t(by) * pitch + size_t(bx) * size;
            const uint8_t* rgb = b + size - 8;
            uint8_t colours[4][4], levels[8] = {b[0], b[1]};
            Colours(rgb, bc != 1, colours);
            uint64_t bits = 0;
            if (bc == 3) {
                for (int i = 0; i < 6; i++) bits |= uint64_t(b[2 + i]) << (8 * i);
                bool eight = levels[0] > levels[1];
                for (int i = 2; i < 8; i++) {
                    if (eight) levels[i] = uint8_t(((8 - i) * levels[0] + (i - 1) * levels[1] + 3) / 7);
                    else levels[i] = i == 6 ? 0 : i == 7 ? 255 : uint8_t(((6 - i) * levels[0] + (i - 1) * levels[1] + 2) / 5);
                }
            }
            for (uint32_t i = 0; i < 16; i++) {
                uint32_t x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x >= w || y >= h) continue;
                uint8_t* out = bgra + (size_t(y) * w + x) * 4;
                std::memcpy(out, colours[rgb[4 + (i >> 2)] >> ((i & 3) * 2) & 3], 4);
                if (bc == 2) out[3] = uint8_t((b[i >> 1] >> ((i & 1) * 4) & 15) * 17);
                if (bc == 3) out[3] = levels[bits >> (3 * i) & 7];
            }
        }
    }
}

}  // namespace linuxhost
