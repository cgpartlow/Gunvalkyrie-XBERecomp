// ui_art.h: reading the pictures (PNG), fitting them to the screen and placing them in ImGui's atlas
#include "common/ui_art.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <thread>
#include <vector>

#include "common/ui_font.h"
#include "common/zip_read.h"
#include "core/log.h"

namespace gv::art {

namespace fs = std::filesystem;

namespace {

// ---- the pictures ----

enum File { kMenu, kAsk, kWork, kParts, kFiles };
struct FileInfo {
    const char* name;
    float w;  // its width in units, which gives its pixels to a unit
};
constexpr FileInfo kInfo[kFiles] = {{"menu.png", 148}, {"ask.png", 100}, {"work.png", 100}, {"parts.png", 90}};

struct Box {
    float x0, y0, x1, y1;
};
struct PieceInfo {
    File file;
    float x, y;  // where its box's corner is in the picture
    Box box;     // from its origin
};
// in Piece's order, as art/blender/finish.py packs and prints them. The menu's and the panels' pictures are one piece
// each, with room round the plate for what stands out of it and for its shadow; the others lie on a sheet
constexpr PieceInfo kPieces[size_t(Piece::Count)] = {
    {kMenu, 0, 0, {-9, -7, 139, 91}},
    {kAsk, 0, 0, {-4, -4, 96, 47}},
    {kWork, 0, 0, {-4, -4, 96, 47}},
    {kParts, 0.5f, 11.9f, {5.0f, -5.2f, 30.8f, 5.2f}},        // Page
    {kParts, 46.5f, 11.9f, {-1.5f, -4.0f, 19.5f, 4.0f}},      // Button
    {kParts, 27.0f, 11.9f, {-0.6f, -5.0f, 18.1f, 5.0f}},      // ButtonLit
    {kParts, 0.5f, 0.5f, {-3.5f, -5.4f, 85.5f, 5.4f}},        // Row
    {kParts, 0.5f, 22.9f, {-1.2f, -3.2f, 50.35f, 3.2f}},      // Bar
    {kParts, 31.0f, 29.9f, {-1.5f, -2.0f, 19.3f, 2.0f}},      // Strip
    {kParts, 71.0f, 29.9f, {-1.2f, -1.2f, 1.2f, 1.2f}},       // LampOff
    {kParts, 74.0f, 22.9f, {-2.2f, -2.2f, 2.2f, 2.2f}},       // LampOn
    {kParts, 79.0f, 22.9f, {-1.0f, -2.2f, 7.4f, 2.2f}},       // Slot
    {kParts, 56.5f, 29.9f, {-1.6f, -1.6f, 1.6f, 1.6f}},       // KnobOff
    {kParts, 53.0f, 22.9f, {-2.8f, -2.8f, 2.8f, 2.8f}},       // KnobOn
    {kParts, 0.5f, 29.9f, {-0.8f, -2.2f, 8.8f, 2.2f}},        // Key
    {kParts, 11.0f, 29.9f, {-2.2f, -2.2f, 2.2f, 2.2f}},       // PadA
    {kParts, 16.0f, 29.9f, {-2.2f, -2.2f, 2.2f, 2.2f}},       // PadB
    {kParts, 21.0f, 29.9f, {-2.2f, -2.2f, 2.2f, 2.2f}},       // PadX
    {kParts, 26.0f, 29.9f, {-2.2f, -2.2f, 2.2f, 2.2f}},       // PadY
    {kParts, 60.5f, 29.9f, {-2.6f, -1.6f, 7.0f, 1.6f}},       // Needle
    {kParts, 59.5f, 22.9f, {-0.8f, -0.8f, 12.8f, 4.8f}},      // Well
    {kParts, 52.5f, 29.9f, {-0.7f, -1.7f, 2.3f, 1.7f}},       // Arrow
};

// what each window needs: the quick menu everything but the bar, the windows outside the game their own few
bool ForPanel(Piece p) {
    return p == Piece::Ask || p == Piece::Work || p == Piece::Button || p == Piece::ButtonLit || p == Piece::Bar || p == Piece::Needle;
}
bool OnlyOutside(Piece p) { return p == Piece::Work || p == Piece::Bar; }

// red green blue alpha, the colours multiplied by the alpha
struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// an 8 bit colour PNG, with alpha or without, not interlaced: how the art is saved
bool Decode(const std::vector<uint8_t>& f, Image& out) {
    static const uint8_t kSign[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (f.size() < 33 || std::memcmp(f.data(), kSign, 8) != 0 || std::memcmp(&f[12], "IHDR", 4) != 0) return false;
    uint32_t w = Be32(&f[16]), h = Be32(&f[20]);
    int colour = f[25], bytes = colour == 6 ? 4 : 3;
    if (!w || !h || w > 16384 || h > 16384 || f[24] != 8 || (colour != 6 && colour != 2) || f[28] != 0) return false;
    std::vector<uint8_t> packed;
    packed.reserve(f.size());
    for (size_t at = 8; at + 12 <= f.size();) {
        size_t len = Be32(&f[at]);
        if (len > f.size() - at - 12) return false;
        if (std::memcmp(&f[at + 4], "IDAT", 4) == 0) packed.insert(packed.end(), &f[at + 8], &f[at + 8] + len);
        if (std::memcmp(&f[at + 4], "IEND", 4) == 0) break;
        at += len + 12;
    }
    size_t row = size_t(w) * size_t(bytes);
    std::vector<uint8_t> raw;
    raw.reserve((row + 1) * h);
    if (packed.size() < 3 || !zip::Inflate(&packed[2], packed.size() - 2, raw) || raw.size() < (row + 1) * h) return false;  // past zlib's header
    std::vector<uint8_t> none(row, 0);
    out.w = int(w), out.h = int(h);
    out.px.resize(size_t(w) * h * 4);
    for (uint32_t y = 0; y < h; y++) {
        uint8_t* line = &raw[(row + 1) * y] + 1;
        const uint8_t* up = y ? line - row - 1 : none.data();
        size_t b = size_t(bytes);
        switch (line[-1]) {
            case 0: break;
            case 1:
                for (size_t i = b; i < row; i++) line[i] = uint8_t(line[i] + line[i - b]);
                break;
            case 2:
                for (size_t i = 0; i < row; i++) line[i] = uint8_t(line[i] + up[i]);
                break;
            case 3:
                for (size_t i = 0; i < row; i++) line[i] = uint8_t(line[i] + ((i >= b ? line[i - b] : 0) + up[i]) / 2);
                break;
            case 4:
                for (size_t i = 0; i < row; i++) {
                    int a = i >= b ? line[i - b] : 0, c = i >= b ? up[i - b] : 0, u = up[i], p = a + u - c;
                    int da = std::abs(p - a), du = std::abs(p - u), dc = std::abs(p - c);
                    line[i] = uint8_t(line[i] + (da <= du && da <= dc ? a : du <= dc ? u : c));
                }
                break;
            default: return false;
        }
        uint8_t* to = &out.px[size_t(y) * w * 4];
        for (uint32_t x = 0; x < w; x++, to += 4) {
            const uint8_t* from = line + size_t(x) * b;
            uint32_t a = bytes == 4 ? from[3] : 255;
            if (a == 255) std::memcpy(to, from, 3);
            else
                for (int k = 0; k < 3; k++) to[k] = uint8_t((from[k] * a + 127) / 255);
            to[3] = uint8_t(a);
        }
    }
    return true;
}

// the art folder: beside the exe, or above it (the repository's, for a build), where the fonts folder is
fs::path Dir() {
    fs::path fonts = FontsDir();
    return fonts.empty() ? fs::path() : fonts.parent_path() / "art";
}

std::shared_ptr<Image> Load(fs::path path) try {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    std::streamoff size = f ? std::streamoff(f.tellg()) : 0;
    if (size <= 0) return nullptr;
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    f.seekg(0);
    f.read(reinterpret_cast<char*>(bytes.data()), size);
    auto out = std::make_shared<Image>();
    if (!f || !Decode(bytes, *out)) return nullptr;
    return out;
} catch (const std::exception&) {
    return nullptr;  // a damaged one that says it is enormous: as good as missing
}

std::shared_future<std::shared_ptr<Image>> g_read[kFiles];  // the window thread's, and the threads' that show windows
                                                            // before the game: one after another, never at once

void ReadOne(File f) {
    if (g_read[f].valid()) return;
    fs::path dir = Dir();
    g_read[f] = std::async(std::launch::async, Load, dir.empty() ? fs::path() : dir / kInfo[f].name).share();
}

// ---- fitting ----

// how much each of n pixels takes of the picture's, for a stretch of it from `from`, `step` of its pixels to each: a
// cubic (Catmull-Rom), widened to step, so a smaller picture stays crisp and none of a larger one is skipped
struct Taps {
    int most = 0;
    std::vector<int> first;
    std::vector<float> share;  // most to each
};
Taps TapsFor(int n, float from, float step, int limit) {
    float wide = std::max(1.0f, step), reach = wide * 2;
    Taps t;
    t.most = int(std::ceil(reach * 2)) + 1;
    t.first.resize(size_t(n));
    t.share.assign(size_t(n) * size_t(t.most), 0.0f);
    for (int i = 0; i < n; i++) {
        float mid = from + (float(i) + 0.5f) * step - 0.5f, sum = 0;
        int a = int(std::ceil(mid - reach)), first = std::clamp(a, 0, std::max(0, limit - t.most));
        t.first[size_t(i)] = first;
        float* s = &t.share[size_t(i) * size_t(t.most)];
        for (int k = 0; k < t.most; k++) {
            float x = std::fabs(float(a + k) - mid) / wide;
            float v = x < 1 ? 1 + x * x * (1.5f * x - 2.5f) : x < 2 ? 2 + x * (-4 + x * (2.5f - 0.5f * x)) : 0;
            s[std::clamp(std::clamp(a + k, 0, limit - 1) - first, 0, t.most - 1)] += v;  // past an edge, the edge's
            sum += v;
        }
        for (int k = 0; k < t.most; k++) s[k] /= sum;
    }
    return t;
}

// a part of the picture at w x h pixels, its colours no longer multiplied by the alpha
std::vector<uint8_t> Fit(const Image& in, Box part, int w, int h) {
    Taps across = TapsFor(w, part.x0, (part.x1 - part.x0) / float(w), in.w), down = TapsFor(h, part.y0, (part.y1 - part.y0) / float(h), in.h);
    std::vector<uint8_t> out(size_t(w) * size_t(h) * 4);
    int x0 = across.first.front(), x1 = std::min(in.w, across.first.back() + across.most);
    auto rows = [&](int from, int to) {
        std::vector<float> line(size_t(x1 - x0) * 4);
        for (int y = from; y < to; y++) {
            std::fill(line.begin(), line.end(), 0.0f);
            for (int k = 0; k < down.most; k++) {
                float s = down.share[size_t(y) * size_t(down.most) + size_t(k)];
                if (s == 0) continue;
                const uint8_t* src = &in.px[(size_t(std::min(in.h - 1, down.first[size_t(y)] + k)) * size_t(in.w) + size_t(x0)) * 4];
                float* to_line = line.data();
                for (size_t i = 0, n = line.size(); i < n; i++) to_line[i] += float(src[i]) * s;
            }
            uint8_t* px = &out[size_t(y) * size_t(w) * 4];
            for (int x = 0; x < w; x++, px += 4) {
                float c[4] = {};
                const float* s = &across.share[size_t(x) * size_t(across.most)];
                const float* src = &line[size_t(across.first[size_t(x)] - x0) * 4];
                for (int k = 0, n = std::min(across.most, x1 - across.first[size_t(x)]); k < n; k++)
                    for (int j = 0; j < 4; j++) c[j] += src[k * 4 + j] * s[k];
                float a = std::clamp(c[3], 0.0f, 255.0f);
                if (a < 0.5f) continue;
                for (int j = 0; j < 3; j++) px[j] = uint8_t(std::clamp(c[j] * 255.0f / a, 0.0f, 255.0f) + 0.5f);
                px[3] = uint8_t(a + 0.5f);
            }
        }
    };
    int n = h < 200 ? 1 : std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    std::vector<std::thread> others;
    for (int i = 1; i < n; i++) others.emplace_back(rows, h * i / n, h * (i + 1) / n);
    rows(0, h / n);
    for (std::thread& t : others) t.join();
    return out;
}

// ---- in the atlas ----

struct Placed {
    ImVec2 uv0, uv1;
    int w = 0, h = 0;  // its pixels there; 0 when it is not
};
Placed g_placed[size_t(Piece::Count)];
constexpr int kGap = 1;  // clear round each, as the screen's filter reaches across its edge

const PieceInfo& Of(Piece p) { return kPieces[size_t(p)]; }

float Round(float v) { return std::floor(v + 0.5f); }

// where a piece's box goes for its origin at x, y: on whole pixels, and at the size it was fitted to, or as near as that
// makes no odds
ImVec4 Where(Piece p, float x, float y, float u) {
    const PieceInfo& i = Of(p);
    const Placed& at = g_placed[size_t(p)];
    float w = (i.box.x1 - i.box.x0) * u, h = (i.box.y1 - i.box.y0) * u;
    if (std::fabs(w - float(at.w)) < 1.5f && std::fabs(h - float(at.h)) < 1.5f) w = float(at.w), h = float(at.h);
    float x0 = Round(x + i.box.x0 * u), y0 = Round(y + i.box.y0 * u);
    return {x0, y0, x0 + w, y0 + h};
}

void Quad(ImDrawList* dl, ImVec2 a, ImVec2 b, ImVec2 ua, ImVec2 ub, ImU32 tint) {
    if (b.x > a.x && b.y > a.y) dl->AddImage(ImGui::GetIO().Fonts->TexID, a, b, ua, ub, tint);
}

}  // namespace

void Read() {
    for (int f = 0; f < kFiles; f++)
        if (f != kWork) ReadOne(File(f));  // only a window outside the game has that one: read when it opens
}

void Place(float menu, float panel) {
    for (Placed& p : g_placed) p = {};
    struct Fitted {
        Piece piece;
        int w, h, rect;
        std::vector<uint8_t> px;
    };
    std::vector<Fitted> fitted;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    int widest = 0;
    for (size_t i = 0; i < size_t(Piece::Count); i++) {
        Piece p = Piece(i);
        const PieceInfo& info = kPieces[i];
        float u = ForPanel(p) ? panel : menu > 0 ? menu : panel;
        if (u <= 0 || (menu > 0 && OnlyOutside(p)) || (menu <= 0 && p == Piece::Menu)) continue;
        ReadOne(info.file);
        std::shared_ptr<Image> image = g_read[info.file].get();
        if (!image) continue;
        float s = float(image->w) / kInfo[info.file].w;  // its pixels to a unit
        u = std::min(u, s);                              // a screen past its size enlarges it as it draws
        Box part{info.x * s, info.y * s, (info.x + info.box.x1 - info.box.x0) * s, (info.y + info.box.y1 - info.box.y0) * s};
        if (part.x1 > float(image->w) + 2 || part.y1 > float(image->h) + 2) continue;  // not the picture it should be
        int w = std::max(1, int(Round((info.box.x1 - info.box.x0) * u))), h = std::max(1, int(Round((info.box.y1 - info.box.y0) * u)));
        fitted.push_back({p, w, h, 0, Fit(*image, part, w, h)});
        fitted.back().rect = atlas->AddCustomRectRegular(w + kGap * 2, h + kGap * 2);
        widest = std::max(widest, w + kGap * 2);
    }
    if (menu > 0)
        for (auto& r : g_read) r = {};  // the game's own atlas comes last: the pictures are not needed again
    if (fitted.empty()) {
        LOGW("quick menu: the art folder's pictures were not found, plain windows instead");
        return;
    }
    atlas->Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
    atlas->TexDesiredWidth = 1024;  // left alone, it is chosen by the letters: too narrow for these
    while (atlas->TexDesiredWidth < widest + atlas->TexGlyphPadding * 2) atlas->TexDesiredWidth *= 2;
    unsigned char* px = nullptr;
    int tw = 0, th = 0;
    atlas->GetTexDataAsRGBA32(&px, &tw, &th);  // builds it, and keeps the pixels until the renderer takes them
    for (const Fitted& f : fitted) {
        const ImFontAtlasCustomRect* r = atlas->GetCustomRectByIndex(f.rect);
        if (!px || !r->IsPacked()) {
            LOGE("quick menu: no room in the atlas for picture %d, %d x %d", int(f.piece), f.w, f.h);
            continue;
        }
        int x = r->X + kGap, y = r->Y + kGap;
        for (int row = 0; row < f.h; row++)
            std::memcpy(px + (size_t(y + row) * size_t(tw) + size_t(x)) * 4, &f.px[size_t(row) * size_t(f.w) * 4], size_t(f.w) * 4);
        g_placed[size_t(f.piece)] = {ImVec2(float(x) / float(tw), float(y) / float(th)), ImVec2(float(x + f.w) / float(tw), float(y + f.h) / float(th)), f.w, f.h};
    }
}

bool Has(Piece p) { return g_placed[size_t(p)].w > 0; }

bool Draw(ImDrawList* dl, Piece p, float x, float y, float u, ImU32 tint) {
    if (!Has(p)) return false;
    ImVec4 to = Where(p, x, y, u);
    const Placed& at = g_placed[size_t(p)];
    Quad(dl, {to.x, to.y}, {to.z, to.w}, at.uv0, at.uv1, tint);
    return true;
}

bool DrawPart(ImDrawList* dl, Piece p, ImVec4 part, ImVec2 a, ImVec2 b, ImU32 tint) {
    if (!Has(p)) return false;
    const Box& box = Of(p).box;
    const Placed& at = g_placed[size_t(p)];
    auto u = [&](float x) { return at.uv0.x + (at.uv1.x - at.uv0.x) * (x - box.x0) / (box.x1 - box.x0); };
    auto v = [&](float y) { return at.uv0.y + (at.uv1.y - at.uv0.y) * (y - box.y0) / (box.y1 - box.y0); };
    Quad(dl, a, b, {u(part.x), v(part.y)}, {u(part.z), v(part.w)}, tint);
    return true;
}

bool DrawColumns(ImDrawList* dl, Piece p, float x, float y, float u, float x0, float x1, ImU32 tint) {
    if (!Has(p)) return false;
    const Box& box = Of(p).box;
    ImVec4 to = Where(p, x, y, u);
    x0 = std::clamp(x0, box.x0, box.x1), x1 = std::clamp(x1, box.x0, box.x1);
    auto at = [&](float c) { return to.x + (to.z - to.x) * (c - box.x0) / (box.x1 - box.x0); };
    return DrawPart(dl, p, {x0, box.y0, x1, box.y1}, {at(x0), to.y}, {at(x1), to.w}, tint);
}

bool DrawTurned(ImDrawList* dl, Piece p, ImVec2 at, float angle, float u, ImU32 tint) {
    if (!Has(p)) return false;
    const Box& b = Of(p).box;
    const Placed& t = g_placed[size_t(p)];
    float c = std::cos(angle) * u, s = std::sin(angle) * u;
    auto to = [&](float x, float y) { return ImVec2(at.x + x * c - y * s, at.y + x * s + y * c); };
    dl->AddImageQuad(ImGui::GetIO().Fonts->TexID, to(b.x0, b.y0), to(b.x1, b.y0), to(b.x1, b.y1), to(b.x0, b.y1), t.uv0,
                     {t.uv1.x, t.uv0.y}, t.uv1, {t.uv0.x, t.uv1.y}, tint);
    return true;
}

bool DrawStretched(ImDrawList* dl, Piece p, float x, float y, float w, float h, float u, ImU32 tint) {
    if (!Has(p)) return false;
    const Box& b = Of(p).box;
    // its frame's size without the shadow, and how much of its ends is kept: a key's round ones, a well's corners
    bool well = p == Piece::Well;
    float fw = well ? 12.0f : 8.0f, fh = well ? 4.0f : 3.1f, end = well ? 1.2f : 1.6f;
    float k = well ? u : h / fh;  // a key is as high as its line, its ends round whatever its size
    float ends = end * k * 2 > w ? w / (end * k * 2) : 1.0f;
    float cols[4] = {b.x0, end, fw - end, b.x1}, to_x[4] = {x + b.x0 * k, x + end * k * ends, x + w - end * k * ends, x + w + (b.x1 - fw) * k};
    for (float& v : to_x) v = Round(v);
    float base = well ? y : y + h / 2;
    float rows[4] = {b.y0, well ? end : 0, well ? fh - end : 0, b.y1};
    float to_y[4] = {base + b.y0 * k, well ? y + end * k : 0, well ? y + h - end * k : 0, well ? y + h + (b.y1 - fh) * k : base + b.y1 * k};
    for (float& v : to_y) v = Round(v);
    for (int c = 0; c < 3; c++) {
        if (!well) {
            DrawPart(dl, p, {cols[c], b.y0, cols[c + 1], b.y1}, {to_x[c], to_y[0]}, {to_x[c + 1], to_y[3]}, tint);
            continue;
        }
        for (int r = 0; r < 3; r++)
            DrawPart(dl, p, {cols[c], rows[r], cols[c + 1], rows[r + 1]}, {to_x[c], to_y[r]}, {to_x[c + 1], to_y[r + 1]}, tint);
    }
    return true;
}

}  // namespace gv::art
