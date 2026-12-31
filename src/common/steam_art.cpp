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
    Image results, comet, london, emblem, words;
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> bgra;
    const fs::path name_file = FontsDir().parent_path() / "art" / "steam_name.png";  // as ui_art.cpp finds the folder
    bool ok = gpu::texturedumper::ReadPngFile(name_file, w, h, bgra) && w && h;
    if (ok) words = FromBytes(w, h, bgra);
    else LOGE("steam: the art folder has no steam_name.png");
    ok = ok && Texture("spr_results_k1.spr", 0, results) && Texture("Opening\\spr_op_2d.spr", 10, comet) &&
         Texture("Opening\\spr_op_2d.spr", 6, london) && Texture("spr_gamefix.spr", 1, emblem);
    // where each is cut from, as in the North American release
    ok = ok && results.w >= 640 && results.h >= 960 && comet.w == 512 && london.w == 512 && emblem.w == 512;
    if (!ok) return false;
    emblem = Crop(emblem, 416, 233, 505, 312);
    auto name = [&](int width) { return Resize(words, width, int(std::lround(double(width) * words.h / words.w))); };

    // Kelly in her blue suit with the white armour, as on the box: the results of a mission, a screen of two layers, one
    // under the other in the texture
    Image screen = Crop(results, 0, 0, 640, 480);
    Lay(screen, Crop(results, 0, 480, 640, 960), 0, 0);
    Image portrait(600, 900, 255);
    Lay(portrait, Resize(Crop(screen, 136, 30, 496, 480), 600, 750), 0, 0);
    Dim(portrait, 660, 750, 0);
    Lay(portrait, name(540), 30, 772);
    out.push_back(Picture("p", portrait));
    // the comet over Westminster: the opening's paintings are stored square and shown 4:3
    Image wide = Resize(Crop(comet, 0, 8, 512, 327), 920, 430);
    Dim(wide, 230, 430, 0.30f);
    Lay(wide, name(640), 140, 306);
    out.push_back(Picture("", wide));
    // London with its airships, darker below, where Steam lays the logo
    Image hero = Resize(Crop(london, 0, 60, 512, 280), 1280, 413);
    Dim(hero, 90, 413, 0.38f);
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
