// The menu font's letters drawn again from a typeface (menu_typeface.h).
//
// The font is spr_common.spr's first texture: white letters in 12 x 24 cells, their shapes in 16 levels of alpha, the
// half width letters of a Mincho (MS Mincho's, by their shapes and the yen sign). Its typeface in the fonts folder is
// IPAMincho (ipam.ttf), the free Mincho made to MS Mincho's metrics. Each letter is a signed distance field from
// stb_truetype, so it can be drawn at any size with clean edges and thickened by moving where the edge falls:
// - one size for the font, from the capitals' ink boxes (the original's over the typeface's, medians, across and down
//   apart: the font's letters are narrower than the typeface's);
// - thickened until the capitals cover what the original's do: the typeface's strokes are thinner than the 12 x 24
//   letters', whose strokes are a whole texel;
// - each letter centred on its original's ink box; one far off it at that size (over 15% bigger, or under 60% of it:
//   the underscore's height, the yen sign's width, a full width quote) fitted to it that way;
// - the alpha a coverage ramp one output pixel wide across the edge.
#include "common/menu_typeface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

// a copy of stb_truetype of this file's own (Dear ImGui compiles one into itself, but static)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace gv {

namespace {

// the font's rows, as UTF-32 (0 past a row's end)
const char32_t* const kRows[] = {
    U"!”#$%&’()*+,-./", U"0123456789:;<=>?", U"@ABCDEFGHIJKLMNO",
    U"PQRSTUVWXYZ[¥]^_",     U"`abcdefghijklmno", U"qrstuvwxyz{|}~p",
};
constexpr uint32_t kColumns = 16, kRowCount = 6;

constexpr int kSdfPadding = 12;         // distance field pixels round each letter
constexpr unsigned char kOnEdge = 128;  // its value on the outline
constexpr float kSdfPerPixel = 10.0f;   // its values per pixel of distance
constexpr float kOver = 1.15f, kUnder = 0.6f;  // a letter's size at the font's off its original's: fitted to it

struct Box {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float w() const { return x1 - x0; }
    float h() const { return y1 - y0; }
    float cx() const { return (x0 + x1) * 0.5f; }
    float cy() const { return (y0 + y1) * 0.5f; }
};

// a letter: its cell, its original's ink box in the cell, its distance field and the box inside its outline there
struct Letter {
    char32_t c = 0;
    uint32_t x = 0, y = 0;  // the cell's top left, output pixels
    Box ink;
    int w = 0, h = 0;
    std::vector<unsigned char> sdf;
    Box box;
    float kx = 0, ky = 0;  // output pixels per distance field pixel
};

// what in a w x h map, from (x0, y0) to (x1, y1), is over half: its box; false when nothing is
bool InkBox(const float* v, int stride, int x0, int y0, int x1, int y1, Box& b) {
    int bx0 = x1, by0 = y1, bx1 = x0, by1 = y0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
            if (v[size_t(y) * size_t(stride) + size_t(x)] > 0.5f) {
                bx0 = std::min(bx0, x), by0 = std::min(by0, y);
                bx1 = std::max(bx1, x + 1), by1 = std::max(by1, y + 1);
            }
    if (bx1 <= bx0 || by1 <= by0) return false;
    b = {float(bx0 - x0), float(by0 - y0), float(bx1 - x0), float(by1 - y0)};
    return true;
}

float SdfAt(const Letter& l, float x, float y) {
    x -= 0.5f, y -= 0.5f;  // pixel centres
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - float(ix), fy = y - float(iy);
    auto at = [&](int px, int py) {
        return px < 0 || py < 0 || px >= l.w || py >= l.h ? 0.0f : float(l.sdf[size_t(py) * size_t(l.w) + size_t(px)]);
    };
    float top = at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx;
    float bottom = at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx;
    return top * (1 - fy) + bottom * fy;
}

// the letter drawn into its cell of out (stride wide, cw x ch), thickened by thick output pixels; the alpha it put down
double DrawLetter(const Letter& l, float thick, uint32_t cw, uint32_t ch, std::vector<float>& out, uint32_t stride) {
    double sum = 0;
    float k = std::sqrt(l.kx * l.ky);  // output pixels per distance field pixel, across and down alike
    for (uint32_t y = 0; y < ch; y++)
        for (uint32_t x = 0; x < cw; x++) {
            float sx = (float(x) + 0.5f - l.ink.cx()) / l.kx + l.box.cx();
            float sy = (float(y) + 0.5f - l.ink.cy()) / l.ky + l.box.cy();
            float inside = (SdfAt(l, sx, sy) - float(kOnEdge)) / kSdfPerPixel * k;  // output pixels, + inside
            float a = std::clamp(inside + thick + 0.5f, 0.0f, 1.0f);
            out[size_t(l.y + y) * stride + l.x + x] = a;
            sum += a;
        }
    return sum;
}

void Utf8(char32_t c, std::string& s) {
    if (c < 0x80) {
        s += char(c);
    } else if (c < 0x800) {
        s += char(0xC0 | (c >> 6)), s += char(0x80 | (c & 0x3F));
    } else {
        s += char(0xE0 | (c >> 12)), s += char(0x80 | ((c >> 6) & 0x3F)), s += char(0x80 | (c & 0x3F));
    }
}

float Median(std::vector<float> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    return v[v.size() / 2];
}

}  // namespace

uint32_t MenuFontChar(uint32_t column, uint32_t row) {
    if (row >= kRowCount || column >= kColumns) return 0;
    const char32_t* r = kRows[row];
    for (uint32_t i = 0; i < column; i++)
        if (!r[i]) return 0;
    return uint32_t(r[column]);
}

int DrawMenuTypeface(const std::vector<float>& orig_alpha, const std::vector<float>& edges, uint32_t w, uint32_t h,
                     uint32_t scale, const std::vector<uint8_t>& ttf, std::vector<float>& out, std::string& log) {
    stbtt_fontinfo font;
    int offset = ttf.empty() ? -1 : stbtt_GetFontOffsetForIndex(ttf.data(), 0);
    if (offset < 0 || !stbtt_InitFont(&font, ttf.data(), offset)) {
        log = "the typeface could not be read";
        return -1;
    }
    uint32_t ow = w * scale, oh = h * scale, cw = kMenuFontCellW * scale, ch = kMenuFontCellH * scale;
    if (edges.size() != size_t(ow) * oh || orig_alpha.size() != size_t(w) * h) {
        log = "the font's sizes do not match";
        return -1;
    }
    out = edges;
    // the distance fields at about two of them to an output pixel's height of the cell
    float em = 2.0f * float(ch);
    float sc = stbtt_ScaleForMappingEmToPixels(&font, em);
    std::vector<Letter> letters;
    int missing = 0;
    for (uint32_t row = 0; row < kRowCount && (row + 1) * ch <= oh; row++)
        for (uint32_t col = 0; col < kColumns && (col + 1) * cw <= ow; col++) {
            Letter l;
            l.c = char32_t(MenuFontChar(col, row));
            if (!l.c) continue;
            l.x = col * cw, l.y = row * ch;
            if (!InkBox(edges.data(), int(ow), int(l.x), int(l.y), int(l.x + cw), int(l.y + ch), l.ink)) continue;
            if (!stbtt_FindGlyphIndex(&font, int(l.c))) {
                missing++;
                continue;
            }
            int xo = 0, yo = 0;
            unsigned char* sdf = stbtt_GetCodepointSDF(&font, sc, int(l.c), kSdfPadding, kOnEdge, kSdfPerPixel, &l.w,
                                                       &l.h, &xo, &yo);
            if (!sdf) {
                missing++;
                continue;
            }
            l.sdf.assign(sdf, sdf + size_t(l.w) * size_t(l.h));
            stbtt_FreeSDF(sdf, nullptr);
            std::vector<float> inside(l.sdf.size());
            for (size_t i = 0; i < inside.size(); i++) inside[i] = l.sdf[i] >= kOnEdge ? 1.0f : 0.0f;
            if (!InkBox(inside.data(), l.w, 0, 0, l.w, l.h, l.box)) continue;
            letters.push_back(std::move(l));
        }
    // the capitals' coverage in the original, at the output's scale
    double want = 0;
    for (const Letter& l : letters) {
        if (l.c < U'A' || l.c > U'Z') continue;
        uint32_t x0 = l.x / scale, y0 = l.y / scale;
        for (uint32_t y = 0; y < kMenuFontCellH; y++)
            for (uint32_t x = 0; x < kMenuFontCellW; x++) want += orig_alpha[size_t(y0 + y) * w + x0 + x];
    }
    want *= double(scale) * scale;
    // one size, the capitals' medians of the original's ink over the typeface's outline (the ink less the thickening),
    // and the thickening that makes the capitals cover what the original's do; twice, as each moves the other
    float kx = 0, ky = 0, thick = 0;
    for (int pass = 0; pass < 2; pass++) {
        std::vector<float> rx, ry;
        for (const Letter& l : letters)
            if (l.c >= U'A' && l.c <= U'Z') {
                rx.push_back(std::max(l.ink.w() - 2 * thick, 1.0f) / l.box.w());
                ry.push_back(std::max(l.ink.h() - 2 * thick, 1.0f) / l.box.h());
            }
        kx = Median(rx), ky = Median(ry);
        if (!(kx > 0) || !(ky > 0)) {
            log = "the typeface's capitals could not be measured";
            return 0;
        }
        for (Letter& l : letters) l.kx = kx, l.ky = ky;
        float lo = -1.0f, hi = 4.0f;
        for (int i = 0; i < 24; i++) {
            float mid = (lo + hi) * 0.5f;
            double got = 0;
            for (const Letter& l : letters)
                if (l.c >= U'A' && l.c <= U'Z') got += DrawLetter(l, mid, cw, ch, out, ow);
            (got < want ? lo : hi) = mid;
        }
        thick = (lo + hi) * 0.5f;
    }
    // a letter far off its original's box at the font's size fitted to it that way (its ink less the thickening)
    int fitted = 0;
    std::string which;
    for (Letter& l : letters) {
        float iw = std::max(l.ink.w() - 2 * thick, 1.0f), ih = std::max(l.ink.h() - 2 * thick, 1.0f);
        float sw = l.box.w() * kx, sh = l.box.h() * ky;
        bool fit = false;
        if (sw > iw * kOver || sw < iw * kUnder) l.kx = iw / l.box.w(), fit = true;
        if (sh > ih * kOver || sh < ih * kUnder) l.ky = ih / l.box.h(), fit = true;
        fitted += fit;
        if (fit) Utf8(l.c, which);
    }
    out = edges;
    for (const Letter& l : letters) DrawLetter(l, thick, cw, ch, out, ow);
    char line[192];
    std::snprintf(line, sizeof line,
                  "%d letters drawn from the typeface (%d it lacks), at %.4f x %.4f, thickened %.2f pixels; %d fitted "
                  "to their boxes: ",
                  int(letters.size()), missing, double(kx), double(ky), double(thick), fitted);
    log = line + which;
    return int(letters.size());
}

}  // namespace gv
