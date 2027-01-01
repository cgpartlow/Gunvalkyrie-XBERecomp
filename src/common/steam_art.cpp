// steam.h: the five pictures a game has in Steam's library, made on the player's PC from their own copy of the game. None
// of the game's art is in the port: art/steam_name.png is the name in Eden Mills, this project's own, as the game's logo
// is a 3D model. The same pictures as the Linux launcher's, from linux/steam/make.py
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "common/steam.h"
#include "common/ui_font.h"
#include "common/ui_textures.h"
#include "core/log.h"
#include "gpu/texturedumper.h"
#include "kernel/disc.h"
#include "kernel/kernel.h"

namespace gv {

namespace {

namespace fs = std::filesystem;

// four floats a pixel, as the bytes they come from: blue, green, red and alpha of 0 to 255
struct Image {
    int w = 0, h = 0;
    std::vector<float> px;
    Image() = default;
    Image(int width, int height, float alpha) : w(width), h(height), px(size_t(width) * size_t(height) * 4) {
        for (size_t i = 3; i < px.size(); i += 4) px[i] = alpha;
    }
    float* At(int x, int y) { return &px[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
    const float* At(int x, int y) const { return &px[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
};

Image FromBytes(uint32_t w, uint32_t h, const std::vector<uint8_t>& bgra) {
    Image a(int(w), int(h), 0);
    std::copy_n(bgra.begin(), std::min(bgra.size(), a.px.size()), a.px.begin());
    return a;
}

Image Crop(const Image& a, int x0, int y0, int x1, int y1) {
    Image b(x1 - x0, y1 - y0, 0);
    for (int y = 0; y < b.h; y++) std::copy_n(a.At(x0, y0 + y), size_t(b.w) * 4, b.At(0, y));
    return b;
}

// one axis, `to` pixels long: Catmull-Rom, widened when there are fewer
Image Along(const Image& a, int to, bool across) {
    const int from = across ? a.w : a.h;
    Image out(across ? to : a.w, across ? a.h : to, 0);
    const double step = double(from) / to, wide = std::max(1.0, step);
    std::vector<std::pair<float, int>> taps;
    for (int i = 0; i < to; i++) {
        const double mid = (i + 0.5) * step - 0.5;
        double total = 0;
        taps.clear();
        for (int k = int(mid - 2 * wide) - 1; k < int(mid + 2 * wide) + 2; k++) {
            const double x = std::fabs(k - mid) / wide;
            const double w = x < 1 ? 1 + x * x * (1.5 * x - 2.5) : x < 2 ? 2 + x * (-4 + x * (2.5 - 0.5 * x)) : 0;
            if (w == 0) continue;
            taps.push_back({float(w), std::clamp(k, 0, from - 1)});
            total += w;
        }
        const int lines = across ? a.h : a.w;
        for (int n = 0; n < lines; n++) {
            float sum[4] = {};
            for (auto [w, k] : taps) {
                const float* p = across ? a.At(k, n) : a.At(n, k);
                for (int c = 0; c < 4; c++) sum[c] += p[c] * w;
            }
            float* o = across ? out.At(i, n) : out.At(n, i);
            for (int c = 0; c < 4; c++) o[c] = sum[c] / float(total);
        }
    }
    return out;
}

// colours are weighed by the alpha, so what is clear leaves no edge
Image Resize(Image a, int w, int h) {
    for (size_t i = 0; i < a.px.size(); i += 4)
        for (int c = 0; c < 3; c++) a.px[i + size_t(c)] *= a.px[i + 3] / 255;
    a = Along(Along(a, h, false), w, true);
    for (size_t i = 0; i < a.px.size(); i += 4) {
        const float alpha = a.px[i + 3] = std::clamp(a.px[i + 3], 0.0f, 255.0f);
        for (int c = 0; c < 3; c++)
            a.px[i + size_t(c)] = alpha > 0.5f ? std::clamp(a.px[i + size_t(c)] * 255 / alpha, 0.0f, 255.0f) : 0;
    }
    return a;
}

// b over a, its corner at x, y
void Lay(Image& a, const Image& b, int x, int y) {
    for (int j = std::max(0, -y); j < std::min(b.h, a.h - y); j++)
        for (int i = std::max(0, -x); i < std::min(b.w, a.w - x); i++) {
            const float* s = b.At(i, j);
            float* d = a.At(x + i, y + j);
            const float over = s[3] / 255, under = d[3] / 255 * (1 - over), all = over + under;
            for (int c = 0; c < 3; c++) d[c] = all > 0 ? (s[c] * over + d[c] * under) / all : 0;
            d[3] = all * 255;
        }
}

// darker from y0 down, to k of its light at y1
void Dim(Image& a, int y0, int y1, float k) {
    for (int y = y0; y < a.h; y++) {
        float t = std::min(1.0f, float(y - y0) / float(y1 - y0));
        t = 1 - (1 - k) * t * t * (3 - 2 * t);
        for (int x = 0; x < a.w; x++)
            for (int c = 0; c < 3; c++) a.At(x, y)[c] *= t;
    }
}

// ---- the words off a screen ----

using Plane = std::vector<float>;
using Mask = std::vector<uint8_t>;

// each place's sum with those up to r away, across and down
Plane Spread(Plane v, int w, int r) {
    const int h = int(v.size()) / w;
    std::vector<double> sum;
    auto runs = [&](int from, int n, int step) {
        sum.assign(size_t(n) + 1, 0);
        for (int i = 0; i < n; i++) sum[size_t(i) + 1] = sum[size_t(i)] + v[size_t(from + i * step)];
        for (int i = 0; i < n; i++)
            v[size_t(from + i * step)] = float(sum[size_t(std::min(i + r + 1, n))] - sum[size_t(std::max(i - r, 0))]);
    };
    for (int y = 0; y < h; y++) runs(y * w, w, 1);
    for (int x = 0; x < w; x++) runs(x, h, w);
    return v;
}

Mask Grown(const Mask& m, int w, int r) {
    const Plane sums = Spread(Plane(m.begin(), m.end()), w, r);
    Mask out(m.size());
    for (size_t i = 0; i < m.size(); i++) out[i] = sums[i] > 0.5f;
    return out;
}

// the gaps from what is round them: averages of ever larger squares, then smoothed. None may be at the plane's edges
Plane Filled(const Plane& p, const Mask& gaps, int w) {
    struct Level {
        Plane sum, count;
        int w, h;
    };
    std::vector<Level> levels(1, {p, Plane(p.size(), 1.0f), w, int(p.size()) / w});
    for (size_t i = 0; i < p.size(); i++)
        if (gaps[i]) levels[0].sum[i] = levels[0].count[i] = 0;
    while (std::min(levels.back().w, levels.back().h) > 2) {
        const Level& from = levels.back();
        Level to{{}, {}, (from.w + 1) / 2, (from.h + 1) / 2};
        to.sum.resize(size_t(to.w) * size_t(to.h));
        to.count = to.sum;
        for (int y = 0, i = 0; y < from.h; y++)
            for (int x = 0; x < from.w; x++, i++) {
                to.sum[size_t(y / 2 * to.w + x / 2)] += from.sum[size_t(i)];
                to.count[size_t(y / 2 * to.w + x / 2)] += from.count[size_t(i)];
            }
        levels.push_back(std::move(to));
    }
    Plane up;
    int up_w = 0;
    for (size_t l = levels.size(); l-- > 0;) {
        const Level& at = levels[l];
        Plane next(at.sum.size());
        for (int y = 0, i = 0; y < at.h; y++)
            for (int x = 0; x < at.w; x++, i++) {
                const float n = at.count[size_t(i)];
                next[size_t(i)] = n > 0 ? at.sum[size_t(i)] / n : up_w ? up[size_t(y / 2 * up_w + x / 2)] : 0;
            }
        up = std::move(next);
        up_w = at.w;
    }
    for (int pass = 0; pass < 40; pass++)
        for (size_t i = size_t(w); i + size_t(w) < up.size(); i++)
            if (gaps[i]) up[i] = (up[i - 1] + up[i + 1] + up[i - size_t(w)] + up[i + size_t(w)]) / 4;
    return up;
}

// The words MISSION CLEAR!! off their screen. They are see-through: the letters tint what is under them and their outline
// halves it, so most of the painting can be worked out, and only the edges between are filled in
void TakeWordsOff(Image& a) {
    const int X = 48, Y = 100, W = 346, H = 88;
    const size_t N = size_t(W) * size_t(H);
    struct Colours {
        Plane c[3];  // red, green, blue
        float Light(size_t i) const { return 0.3f * c[0][i] + 0.59f * c[1][i] + 0.11f * c[2][i]; }
    };
    Colours was;
    for (Plane& p : was.c) p.resize(N);
    for (size_t i = 0; i < N; i++)
        for (int k = 0; k < 3; k++) was.c[k][i] = a.At(X + int(i) % W, Y + int(i) / W)[2 - k];
    const Plane &red = was.c[0], &green = was.c[1];
    Mask letter(N), rest(N), inner(N);
    for (size_t i = 0; i < N; i++) {
        const int x = int(i) % W, y = int(i) / W;
        letter[i] = red[i] > 150 && red[i] - green[i] > 85 && x >= 18 && x < 328 && y >= 16 && y < 71;
        rest[i] = !letter[i];
    }
    const Mask edge = Grown(rest, W, 1), close = Grown(letter, W, 2), zone = Grown(letter, W, 3), wide = Grown(letter, W, 4);
    for (size_t i = 0; i < N; i++) inner[i] = letter[i] && !edge[i];
    const Plane ones = Spread(Plane(N, 1.0f), W, 3);
    auto fill = [&](const Colours& from, const Mask& gaps) {
        Colours to;
        for (int k = 0; k < 3; k++) to.c[k] = Filled(from.c[k], gaps, W);
        return to;
    };
    Colours base = fill(was, wide);
    for (int pass = 0; pass < 2; pass++) {
        Colours tint, out = was;
        for (int k = 0; k < 3; k++) {
            tint.c[k].resize(N);
            for (size_t i = 0; i < N; i++) tint.c[k][i] = base.c[k][i] / std::max(base.c[1][i], 4.0f);
            tint.c[k] = Spread(tint.c[k], W, 3);
            for (size_t i = 0; i < N; i++) tint.c[k][i] /= ones[i];
        }
        Mask gaps(N);
        for (size_t i = 0; i < N; i++) {
            if (inner[i]) {
                const float g = std::clamp(12 + (green[i] - 44) * 1.262f, 2.0f, 255.0f);
                for (int k = 0; k < 3; k++) out.c[k][i] = tint.c[k][i] * g;
            } else if (zone[i]) {
                gaps[i] = letter[i] || red[i] - green[i] > 1.35f * (tint.c[0][i] - 1) * green[i] + 10;
                float s = std::clamp(base.Light(i) / std::max(was.Light(i), 1.0f), 1.0f, 2.0f);
                if (close[i] && s > 1.6f) s = 2;
                for (int k = 0; k < 3; k++) out.c[k][i] = was.c[k][i] * s;
            }
        }
        // the letters brought to the level of what is known beside them
        for (int r : {10, 4}) {
            auto sum = [&](const Plane* p, bool letters) {
                Plane v(N);
                for (size_t i = 0; i < N; i++)
                    if (letters ? inner[i] : !inner[i] && !gaps[i]) v[i] = p ? (*p)[i] : 1;
                return Spread(Spread(std::move(v), W, r), W, r);
            };
            const Plane in_count = sum(nullptr, true), by_count = sum(nullptr, false);
            for (Plane& p : out.c) {
                const Plane in = sum(&p, true), by = sum(&p, false);
                for (size_t i = 0; i < N; i++) {
                    if (!inner[i]) continue;
                    const float f = (by[i] / std::max(by_count[i], 1e-3f) + 4) / (in[i] / std::max(in_count[i], 1e-3f) + 4);
                    p[i] = std::min(p[i] * std::clamp(f, 0.6f, 1.9f), 255.0f);
                }
            }
        }
        base = fill(out, gaps);
    }
    // the colour of what is round each place, its own light
    Colours soft;
    for (int k = 0; k < 3; k++) soft.c[k] = Spread(Spread(base.c[k], W, 5), W, 5);
    for (size_t i = 0; i < N; i++) {
        const float light = base.Light(i) / std::max(soft.Light(i), 1.0f);
        for (int k = 0; k < 3; k++)
            a.At(X + int(i) % W, Y + int(i) / W)[2 - k] = wide[i] ? std::min(light * soft.c[k][i], 255.0f) : base.c[k][i];
    }
}

SteamPicture Picture(const char* kind, const Image& a) {
    SteamPicture p{kind, uint32_t(a.w), uint32_t(a.h), {}};
    p.bgra.resize(a.px.size());
    for (size_t i = 0; i < a.px.size(); i++) p.bgra[i] = uint8_t(std::clamp(a.px[i], 0.0f, 255.0f) + 0.5f);
    return p;
}

// a file of the game's data\xbox folder, from its disc image or its folder, where names may differ in case
bool ReadData(const std::string& name, std::vector<uint8_t>& out) {
    if (const kernel::Disc* disc = kernel::MountedDisc()) return disc->Load("data\\xbox\\" + name, out);
    auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    fs::path p = kernel::GameFolder();
    const std::string path = "data\\xbox\\" + name;
    std::error_code ec;
    for (size_t at = 0; at < path.size();) {
        const size_t end = std::min(path.find('\\', at), path.size());
        const std::string part = path.substr(at, end - at);
        fs::path next = p / part;
        if (!fs::exists(next, ec))
            for (auto& e : fs::directory_iterator(p, ec))
                if (lower(e.path().filename().string()) == lower(part)) next = e.path();
        p = next;
        at = end + 1;
    }
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

// one of a file's textures
bool Texture(const std::string& file, int number, Image& out) {
    std::vector<UiTexture> textures;
    std::vector<std::string> problems;
    ReadUiTextures({file}, ReadData, textures, problems);
    for (const UiTexture& t : textures) {
        std::vector<uint8_t> bgra;
        if (t.source != file + " " + std::to_string(number)) continue;
        if (!gpu::texturedumper::DecodeBgra(t.desc, t.guest.data(), nullptr, bgra)) break;
        out = FromBytes(t.desc.width, t.desc.height, bgra);
        return true;
    }
    LOGE("steam: %s's picture %d was not read%s%s", file.c_str(), number, problems.empty() ? "" : ": ",
         problems.empty() ? "" : problems[0].c_str());
    return false;
}

}  // namespace

bool MakeSteamPictures(std::vector<SteamPicture>& out) {
    out.clear();
    Image clear, partners, emblem, words;
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> bgra;
    const fs::path name_file = FontsDir().parent_path() / "art" / "steam_name.png";  // as ui_art.cpp finds the folder
    bool ok = gpu::texturedumper::ReadPngFile(name_file, w, h, bgra) && w && h;
    if (ok) words = FromBytes(w, h, bgra);
    else LOGE("steam: the art folder has no steam_name.png");
    ok = ok && Texture("spr_missionclear.spr", 0, clear) && Texture("spr_load_st1.spr", 0, partners) &&
         Texture("spr_gamefix.spr", 1, emblem);
    // where each is cut from, as in the North American release
    ok = ok && clear.w >= 640 && clear.h >= 960 && partners.w >= 640 && partners.h >= 960 && emblem.w == 512;
    if (!ok) return false;
    emblem = Crop(emblem, 416, 233, 505, 312);
    auto name = [&](int width) { return Resize(words, width, int(std::lround(double(width) * words.h / words.w))); };

    // a whole screen is two layers, one under the other in the texture
    auto screen = [](const Image& t) {
        Image a(640, 480, 255);
        Lay(a, Crop(t, 0, 0, 640, 480), 0, 0);
        Lay(a, Crop(t, 0, 480, 640, 960), 0, 0);
        return a;
    };
    // the painting on the game's box, from the MISSION CLEAR screen, its top mirrored and darkened under the name
    clear = screen(clear);
    TakeWordsOff(clear);
    const Image box = Resize(Crop(clear, 205, 0, 625, 480), 600, 686);
    Image portrait(600, 900, 255);
    const int top = portrait.h - box.h;
    for (int y = 0; y < portrait.h; y++) {
        std::copy_n(box.At(0, y < top ? top - 1 - y : y - top), size_t(box.w) * 4, portrait.At(0, y));
        const float t = std::clamp(float(y - 60) / 230, 0.0f, 1.0f), light = t * t * (3 - 2 * t);
        for (int x = 0; x < portrait.w; x++)
            for (int c = 0; c < 3; c++) portrait.At(x, y)[c] *= light;
    }
    Lay(portrait, name(560), 20, 62);
    out.push_back(Picture("p", portrait));
    // Kelly and Saburouta, from a stage's loading screen, between its words
    partners = screen(partners);
    Image wide = Resize(Crop(partners, 40, 118, 630, 394), 920, 430);
    Dim(wide, 220, 430, 0.25f);
    Lay(wide, name(500), 390, 322);
    out.push_back(Picture("", wide));
    // the same two, to the right out of the black: Steam lays the logo at the left and its own icons at the top right
    Image hero(1280, 413, 255), both = Resize(Crop(partners, 0, 124, 515, 330), 1030, 413);
    for (int y = 0; y < both.h; y++)
        for (int x = 0; x < 200; x++) {
            const float t = float(x) / 200;
            for (int c = 0; c < 3; c++) both.At(x, y)[c] *= t * t * (3 - 2 * t);
        }
    Lay(hero, both, 250, 0);
    out.push_back(Picture("_hero", hero));
    Image logo(960, 200, 0);
    Lay(logo, Resize(emblem, 214, 190), 0, 5);
    Lay(logo, name(735), 222, 40);
    out.push_back(Picture("_logo", logo));
    Image icon(256, 256, 0);
    Lay(icon, Resize(emblem, 256, 227), 0, 14);
    out.push_back(Picture("_icon", icon));
    return true;
}

}  // namespace gv
