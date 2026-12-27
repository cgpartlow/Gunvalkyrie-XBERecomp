// The words in the game's pictures drawn again from their typeface (ui_words.h).
//
// An upscaling model has to guess at letters this small, and breaks the soft glows round them into blocks. But their
// typeface is known (Eden Mills Bold, ui_font.h), and an outline can be drawn at any size. So each line is set again:
// - where its letters are, their size and how much bolder than the outlines they came out was measured once against
//   the original's pixels, to about a twentieth of a pixel (ui_words_data.h, made by fitting; lines that are the same
//   words lit and unlit came out whole pixels apart, as the game lays them over each other);
// - its look is a stack of effects as an artist's paint program has them (Fx): a fill or a gradient, a rim, a bevel,
//   an outline, glows and shadows, whose sizes and colours were solved for from the original's pixels, one set for all
//   the lines of a kind. All follow from the distance to the nearest outline and its direction, which is worked out
//   at 8 samples to an original pixel, whatever the scale;
// - a line on nothing (most of them) replaces its box; one on a picture is put on the upscaled picture with the old
//   letters taken off it first: their pixels filled in from those round them, along the rows where the picture is
//   rows (the tubes, the scan lines), else from all sides.
// The drawing made small again is compared with the original: a line that does not match is left alone.
#include "common/ui_words.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>

// a copy of stb_truetype of this file's own (Dear ImGui compiles one into itself, but static)
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "imstb_truetype.h"

namespace gv {

namespace words {

// An effect. Sizes are in the original's pixels; d is the distance inside the letters' edge, n its direction.
enum class Fx : uint8_t {
    // inside the letters
    Flat,    // one colour
    GradY,   // a colour at each of kYKnots, in ems up from the line
    GradX,   // a colour at each of kXKnots places across the box
    Rim,     // a: from the edge, gone at a
    Bevel,   // a: a rim lit by its direction (three parts: across, down, and which of the two)
    Band,    // a: the first a of the inside, to a sharp line
    Chisel,  // a: a band lit by its direction
    // outside them
    Stroke,  // a: an outline a wide
    Glow,    // a, b: the letters grown by a, blurred by b
    Shadow,  // a, b, c: the letters moved a across and b down, blurred by c
};
struct Effect {
    Fx kind;
    float a = 0, b = 0, c = 0;
};
constexpr float kYKnots[] = {0.0f, 0.18f, 0.37f, 0.55f, 0.731f};  // 0.731: the capitals' height
constexpr int kYCount = 5, kXKnots = 9;
constexpr int kSamples = 8;       // to an original pixel, each way
constexpr int kPad = 8;           // original pixels round a line's box, for what glows in from outside it
constexpr float kReach = 9.0f;    // how far from the letters anything of them can be

int Parts(Fx k) {
    switch (k) {
        case Fx::GradY: return kYCount;
        case Fx::GradX: return kXKnots;
        case Fx::Bevel:
        case Fx::Chisel: return 3;
        default: return 1;
    }
}
bool Outside(Fx k) { return k >= Fx::Stroke; }

struct Point {
    float x, y;
};
struct Glyph {
    std::vector<std::vector<Point>> contours;  // ems, up from the line; curves as short lines
};

struct Typeface {
    stbtt_fontinfo font{};
    float em = 0;
    std::map<uint32_t, Glyph> glyphs;

    bool Open(const uint8_t* ttf, size_t size) {
        int offset = size ? stbtt_GetFontOffsetForIndex(ttf, 0) : -1;
        if (offset < 0 || !stbtt_InitFont(&font, ttf, offset)) return false;
        em = stbtt_ScaleForMappingEmToPixels(&font, 1.0f);
        return true;
    }

    const Glyph& Get(uint32_t c) {
        auto it = glyphs.find(c);
        if (it != glyphs.end()) return it->second;
        Glyph g;
        stbtt_vertex* v = nullptr;
        int n = stbtt_GetCodepointShape(&font, int(c), &v);
        Point at{0, 0};
        auto curve = [&](Point b, Point k, Point to, int steps) {
            for (int i = 1; i <= steps; i++) {
                float t = float(i) / float(steps), u = 1 - t;
                float w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
                g.contours.back().push_back({w0 * at.x + w1 * b.x + w2 * k.x + w3 * to.x,
                                             w0 * at.y + w1 * b.y + w2 * k.y + w3 * to.y});
            }
        };
        for (int i = 0; i < n; i++) {
            Point to{float(v[i].x) * em, float(v[i].y) * em}, c0{float(v[i].cx) * em, float(v[i].cy) * em};
            if (v[i].type == STBTT_vmove) {
                g.contours.push_back({to});
            } else if (v[i].type == STBTT_vline) {
                g.contours.back().push_back(to);
            } else if (v[i].type == STBTT_vcurve) {  // a quadratic as a cubic
                curve({at.x + 2 * (c0.x - at.x) / 3, at.y + 2 * (c0.y - at.y) / 3},
                      {to.x + 2 * (c0.x - to.x) / 3, to.y + 2 * (c0.y - to.y) / 3}, to, 12);
            } else if (v[i].type == STBTT_vcubic) {
                curve(c0, {float(v[i].cx1) * em, float(v[i].cy1) * em}, to, 14);
            }
            at = to;
        }
        stbtt_FreeShape(&font, v);
        return glyphs[c] = std::move(g);
    }
};

// a line's letters: each one's place across, all on one line, their size (pixels to the em across and up)
struct Letters {
    const char* text = "";
    const float* x = nullptr;
    int count = 0;
    float y = 0, size_x = 0, size_y = 0;
    float bold = 0;  // the outlines moved out by this
};

// at every sample of a w x h box of original pixels: the distance to the letters' edge (+ inside) and the way to it
struct Field {
    int w = 0, h = 0;  // samples
    std::vector<float> d, nx, ny;
};

struct Segment {
    Point a, b;
    float x0, x1, y0, y1;
};

void Measure(Typeface& face, const Letters& l, int w, int h, Field& f) {
    f.w = w * kSamples, f.h = h * kSamples;
    size_t n = size_t(f.w) * size_t(f.h);
    f.d.assign(n, -1e9f);
    f.nx.assign(n, 0.0f);
    f.ny.assign(n, 0.0f);
    std::vector<Segment> segs;
    for (int i = 0; i < l.count; i++) {
        const Glyph& g = face.Get(l.text[i] == '\x97' ? 0x2014u : uint32_t(uint8_t(l.text[i])));
        segs.clear();
        float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
        for (const auto& c : g.contours)
            for (size_t j = 0; j < c.size(); j++) {
                Point p = c[j], q = c[(j + 1) % c.size()];
                p = {(l.x[i] + p.x * l.size_x) * kSamples, (l.y - p.y * l.size_y) * kSamples};
                q = {(l.x[i] + q.x * l.size_x) * kSamples, (l.y - q.y * l.size_y) * kSamples};
                if (std::fabs(p.x - q.x) + std::fabs(p.y - q.y) < 1e-4f) continue;
                Segment s{p, q, std::min(p.x, q.x), std::max(p.x, q.x), std::min(p.y, q.y), std::max(p.y, q.y)};
                bx0 = std::min(bx0, s.x0), bx1 = std::max(bx1, s.x1);
                by0 = std::min(by0, s.y0), by1 = std::max(by1, s.y1);
                segs.push_back(s);
            }
        if (segs.empty()) continue;
        constexpr float reach = kReach * kSamples;
        int x0 = std::max(0, int(bx0 - reach)), x1 = std::min(f.w, int(bx1 + reach) + 1);
        int y0 = std::max(0, int(by0 - reach)), y1 = std::min(f.h, int(by1 + reach) + 1);
        for (int y = y0; y < y1; y++) {
            float py = float(y) + 0.5f;
            size_t nearest = 0;  // the last sample's nearest segment, tried first
            for (int x = x0; x < x1; x++) {
                float px = float(x) + 0.5f, best = 1e18f;
                Point at{0, 0};
                auto to = [&](const Segment& s) {
                    float dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
                    float t = std::clamp(((px - s.a.x) * dx + (py - s.a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
                    Point q{s.a.x + t * dx, s.a.y + t * dy};
                    float d = (px - q.x) * (px - q.x) + (py - q.y) * (py - q.y);
                    if (d >= best) return false;
                    best = d, at = q;
                    return true;
                };
                to(segs[nearest]);
                int winding = 0;
                for (size_t j = 0; j < segs.size(); j++) {
                    const Segment& s = segs[j];
                    if ((s.a.y <= py) != (s.b.y <= py)) {
                        float t = (py - s.a.y) / (s.b.y - s.a.y);
                        if (s.a.x + t * (s.b.x - s.a.x) > px) winding += s.b.y > s.a.y ? 1 : -1;
                    }
                    float ex = std::max({s.x0 - px, 0.0f, px - s.x1}), ey = std::max({s.y0 - py, 0.0f, py - s.y1});
                    if (ex * ex + ey * ey < best && to(s)) nearest = j;
                }
                bool inside = winding != 0;
                float d = std::sqrt(best), sd = (inside ? d : -d) / kSamples + l.bold;
                size_t o = size_t(y) * size_t(f.w) + size_t(x);
                if (sd <= f.d[o]) continue;
                f.d[o] = sd;
                float k = (inside ? -1.0f : 1.0f) / std::max(d, 1e-4f);
                f.nx[o] = (px - at.x) * k, f.ny[o] = (py - at.y) * k;
            }
        }
    }
}

// how much of a sample is on the near side of a line v pixels away
float Cover(float v) { return std::clamp(v * kSamples + 0.5f, 0.0f, 1.0f); }

// a Gaussian of sigma original pixels, done on fewer samples when it is wide
void Blur(std::vector<float>& m, int w, int h, float sigma) {
    int step = 1;
    while (step < 4 && sigma * kSamples / float(step * 2) >= 1.2f) step *= 2;
    int sw = w / step, sh = h / step;
    std::vector<float> s(size_t(sw) * size_t(sh)), t(s.size());
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) {
            float v = 0;
            for (int j = 0; j < step; j++)
                for (int i = 0; i < step; i++) v += m[size_t(y * step + j) * size_t(w) + size_t(x * step + i)];
            s[size_t(y) * size_t(sw) + size_t(x)] = v / float(step * step);
        }
    float sd = sigma * kSamples / float(step);
    int radius = std::max(1, int(std::ceil(sd * 3.5f)));
    std::vector<float> k(size_t(radius) + 1);
    float sum = 0;
    for (int i = 0; i <= radius; i++) {
        k[size_t(i)] = std::exp(-0.5f * float(i * i) / (sd * sd));
        sum += k[size_t(i)] * (i ? 2.0f : 1.0f);
    }
    for (float& v : k) v /= sum;
    for (int y = 0; y < sh; y++) {
        const float* row = &s[size_t(y) * size_t(sw)];
        for (int x = 0; x < sw; x++) {
            float v = row[x] * k[0];
            for (int i = 1; i <= radius; i++)
                v += k[size_t(i)] * ((x >= i ? row[x - i] : 0.0f) + (x + i < sw ? row[x + i] : 0.0f));
            t[size_t(y) * size_t(sw) + size_t(x)] = v;
        }
    }
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) {
            size_t o = size_t(y) * size_t(sw) + size_t(x);
            float v = t[o] * k[0];
            for (int i = 1; i <= radius; i++)
                v += k[size_t(i)] * ((y >= i ? t[o - size_t(i) * size_t(sw)] : 0.0f) +
                                     (y + i < sh ? t[o + size_t(i) * size_t(sw)] : 0.0f));
            s[o] = v;
        }
    for (int y = 0; y < h; y++) {
        float fy = std::clamp((float(y) + 0.5f) / float(step) - 0.5f, 0.0f, float(sh - 1));
        int y0 = int(fy), y1 = std::min(y0 + 1, sh - 1);
        fy -= float(y0);
        for (int x = 0; x < w; x++) {
            float fx = std::clamp((float(x) + 0.5f) / float(step) - 0.5f, 0.0f, float(sw - 1));
            int x0 = int(fx), x1 = std::min(x0 + 1, sw - 1);
            fx -= float(x0);
            auto at = [&](int xx, int yy) { return s[size_t(yy) * size_t(sw) + size_t(xx)]; };
            float a = at(x0, y0) * (1 - fx) + at(x1, y0) * fx, b = at(x0, y1) * (1 - fx) + at(x1, y1) * fx;
            m[size_t(y) * size_t(w) + size_t(x)] = a * (1 - fy) + b * fy;
        }
    }
}

// where v is among count knots: the one before it, and how far to the next
int Knot(const float* knots, int count, float v, float& t) {
    v = std::clamp(v, knots[0], knots[count - 1]);
    int i = 0;
    while (i < count - 2 && v >= knots[i + 1]) i++;
    t = (v - knots[i]) / (knots[i + 1] - knots[i]);
    return i;
}

// an effect's parts at every sample, one after the other. box_x and box_w are the line's box across, of the field
void Layer(const Effect& e, const Field& f, const Letters& l, float box_x, float box_w, std::vector<float>* parts) {
    size_t n = f.d.size();
    int count = Parts(e.kind);
    for (int p = 0; p < count; p++) parts[p].assign(n, 0.0f);
    if (e.kind == Fx::Glow || e.kind == Fx::Shadow) {
        std::vector<float>& m = parts[0];
        if (e.kind == Fx::Glow) {
            for (size_t i = 0; i < n; i++) m[i] = Cover(f.d[i] + e.a);
        } else {
            int dx = int(std::lround(e.a * kSamples)), dy = int(std::lround(e.b * kSamples));
            for (int y = std::max(0, dy); y < std::min(f.h, f.h + dy); y++)
                for (int x = std::max(0, dx); x < std::min(f.w, f.w + dx); x++)
                    m[size_t(y) * size_t(f.w) + size_t(x)] =
                        Cover(f.d[size_t(y - dy) * size_t(f.w) + size_t(x - dx)]);
        }
        Blur(m, f.w, f.h, e.kind == Fx::Glow ? e.b : e.c);
        for (size_t i = 0; i < n; i++) m[i] *= 1 - Cover(f.d[i]);
        return;
    }
    float xk[kXKnots];
    for (int i = 0; i < kXKnots; i++) xk[i] = box_x + box_w * float(i) / float(kXKnots - 1);
    for (int y = 0; y < f.h; y++) {
        float t = 0;
        int k = Knot(kYKnots, kYCount, (l.y - (float(y) + 0.5f) / kSamples) / l.size_y, t);
        for (int x = 0; x < f.w; x++) {
            size_t i = size_t(y) * size_t(f.w) + size_t(x);
            float d = f.d[i], in = Cover(d);
            if (e.kind == Fx::Stroke) {
                parts[0][i] = Cover(d + e.a) * (1 - in);
                continue;
            }
            if (in <= 0) continue;
            float nx = f.nx[i], ny = f.ny[i], v = in;
            switch (e.kind) {
                case Fx::Flat: parts[0][i] = in; break;
                case Fx::GradY: parts[k][i] = in * (1 - t), parts[k + 1][i] = in * t; break;
                case Fx::GradX: {
                    float u = 0;
                    int j = Knot(xk, kXKnots, (float(x) + 0.5f) / kSamples, u);
                    parts[j][i] = in * (1 - u), parts[j + 1][i] = in * u;
                    break;
                }
                case Fx::Rim: parts[0][i] = in * std::clamp(1 - d / e.a, 0.0f, 1.0f); break;
                case Fx::Band: parts[0][i] = in * Cover(e.a - d); break;
                default:
                    v *= e.kind == Fx::Bevel ? std::clamp(1 - d / e.a, 0.0f, 1.0f) : Cover(e.a - d);
                    parts[0][i] = v * nx, parts[1][i] = v * ny, parts[2][i] = v * (nx * nx - ny * ny);
            }
        }
    }
}

// What a kind of line looks like: its effects, their parts' colours (premultiplied red, green, blue, and alpha; an
// effect can take away), and what is behind it
enum class Back : uint8_t {
    None,    // nothing: the line is its box
    Rows,    // a picture of rows: filled in along them
    Around,  // a picture: filled in from round the letters
    Own,     // as Around, on the original smoothly enlarged: patterns the model makes a mess of
    OwnRows, // as Rows, the same way
    Over     // what is there stays, and there is no original to compare: a label of the port's own, on a Ground
};
struct Look {
    float bold;
    Back back;
    float reach;  // on a picture: how far from the letters it is filled in
    bool grain;   // the original's own texture inside the letters goes on them
    const Effect* effects;
    int effect_count;
    const float (*colours)[4];
};

struct Line {
    const char* source;
    short x0, y0, x1, y1;  // its box in the texture
    bool more;             // drawn together with the line before it: another colour in the same box
    const char* text;
    uint8_t look;
    float y, size_x, size_y;  // in the box: where the letters stand, pixels to the em
    const int* x;             // in the box: each letter, hundredths of a pixel
};

// A place in a picture that the game draws nothing from, for a label it does not have (the options screen's PC
// GRAPHICS, game/options_menu.cpp, which without the upscaled UI is pieces of the other labels, their glow cut off at
// the sides): each row the average of the picture's own between two columns, fading out at both ends
struct Ground {
    const char* source;
    short x0, y0, x1, y1;
    short from_x0, from_x1, from_y;
};

// a picture in floats, premultiplied, red first
struct Picture {
    int w = 0, h = 0;
    std::vector<float> px;
    float* at(int x, int y) { return &px[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
    const float* at(int x, int y) const { return &px[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
};

Picture Cut(const std::vector<uint8_t>& bgra, uint32_t w, int x0, int y0, int x1, int y1) {
    Picture p;
    p.w = x1 - x0, p.h = y1 - y0;
    p.px.resize(size_t(p.w) * size_t(p.h) * 4);
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++) {
            const uint8_t* s = &bgra[(size_t(y0 + y) * w + size_t(x0 + x)) * 4];
            float a = s[3] / 255.0f, *d = p.at(x, y);
            d[0] = s[2] / 255.0f * a, d[1] = s[1] / 255.0f * a, d[2] = s[0] / 255.0f * a, d[3] = a;
        }
    return p;
}

// a picture enlarged by a whole number with a Catmull-Rom, pixel centres lined up as an image scaler does
Picture Enlarged(const Picture& in, int by) {
    Picture out;
    out.w = in.w * by, out.h = in.h * by;
    out.px.resize(size_t(out.w) * size_t(out.h) * 4);
    auto weights = [&](int o, int n, int* at, float* wt) {
        float src = (float(o) + 0.5f) / float(by) - 0.5f;
        int base = int(std::floor(src));
        float t = src - float(base);
        wt[0] = ((-0.5f * t + 1) * t - 0.5f) * t, wt[1] = (1.5f * t - 2.5f) * t * t + 1;
        wt[2] = ((-1.5f * t + 2) * t + 0.5f) * t, wt[3] = (0.5f * t - 0.5f) * t * t;
        for (int k = 0; k < 4; k++) at[k] = std::clamp(base - 1 + k, 0, n - 1);
    };
    for (int y = 0; y < out.h; y++) {
        int ay[4], ax[4];
        float wy[4], wx[4];
        weights(y, in.h, ay, wy);
        for (int x = 0; x < out.w; x++) {
            weights(x, in.w, ax, wx);
            float* d = out.at(x, y);
            for (int c = 0; c < 4; c++) {
                float v = 0;
                for (int j = 0; j < 4; j++)
                    for (int i = 0; i < 4; i++) v += wy[j] * wx[i] * in.at(ax[i], ay[j])[c];
                d[c] = v;
            }
        }
    }
    return out;
}

// the field's nearest distance in each pixel of a picture of the line's box at scale pixels to an original one
std::vector<float> Nearest(const Field& f, int w, int h, int scale) {
    std::vector<float> d(size_t(w) * size_t(h), -1e9f);
    int step = kSamples / scale, pad = kPad * kSamples;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float& v = d[size_t(y) * size_t(w) + size_t(x)];
            for (int j = 0; j < step; j++)
                for (int i = 0; i < step; i++)
                    v = std::max(v, f.d[size_t(pad + y * step + j) * size_t(f.w) + size_t(pad + x * step + i)]);
        }
    return d;
}

// the picture without its letters: what is within reach of them filled in from what is not
void TakeOff(Picture& p, const std::vector<float>& d, int scale, Back back, float reach) {
    std::vector<float> keep(d.size());  // 1 where the picture stays, 0 near the letters, an original half pixel between
    for (size_t i = 0; i < keep.size(); i++) keep[i] = std::clamp((-d[i] - reach) * 2, 0.0f, 1.0f);
    Picture fill = p;
    if (back == Back::Rows || back == Back::OwnRows) {
        int mean = 6 * scale;  // the pixels each end of a gap is the average of
        for (int y = 0; y < p.h; y++) {
            auto kept = [&](int x) { return keep[size_t(y) * size_t(p.w) + size_t(x)] >= 1; };
            auto side = [&](int from, int dir, float* c) {
                int n = 0;
                for (int k = 0; k < 4; k++) c[k] = 0;
                for (int x = from; x >= 0 && x < p.w && n < mean && kept(x); x += dir, n++)
                    for (int k = 0; k < 4; k++) c[k] += p.at(x, y)[k];
                for (int k = 0; k < 4 && n; k++) c[k] /= float(n);
                return n > 0;
            };
            for (int x = 0; x < p.w;) {
                if (kept(x)) {
                    x++;
                    continue;
                }
                int end = x;
                while (end < p.w && !kept(end)) end++;
                float a[4], b[4];
                bool left = side(x - 1, -1, a), right = side(end, 1, b);
                for (int i = x; i < end; i++) {
                    float t = !right ? 0.0f : !left ? 1.0f : (float(i - x) + 0.5f) / float(end - x);
                    for (int k = 0; k < 4; k++)
                        fill.at(i, y)[k] = (left ? a[k] * (1 - t) : 0.0f) + (right ? b[k] * t : 0.0f);
                }
                x = end;
            }
        }
    } else {
        // from all sides: averages of what is kept over wider and wider squares, the narrowest that has any
        struct Level {
            int w, h;
            std::vector<float> px, k;
        };
        std::vector<Level> levels(1);
        levels[0] = {p.w, p.h, p.px, keep};
        for (size_t i = 0; i < keep.size(); i++)
            for (int c = 0; c < 4; c++) levels[0].px[i * 4 + size_t(c)] *= keep[i];
        while (levels.back().w > 1 || levels.back().h > 1) {
            const Level& u = levels.back();
            Level l{(u.w + 1) / 2, (u.h + 1) / 2, {}, {}};
            l.px.assign(size_t(l.w) * size_t(l.h) * 4, 0.0f);
            l.k.assign(size_t(l.w) * size_t(l.h), 0.0f);
            for (int y = 0; y < u.h; y++)
                for (int x = 0; x < u.w; x++) {
                    size_t s = size_t(y) * size_t(u.w) + size_t(x), t = size_t(y / 2) * size_t(l.w) + size_t(x / 2);
                    l.k[t] += u.k[s];
                    for (size_t c = 0; c < 4; c++) l.px[t * 4 + c] += u.px[s * 4 + c];
                }
            // a square that is full counts once, so near pixels are not drowned by far ones
            for (size_t i = 0; i < l.k.size(); i++)
                if (l.k[i] > 1) {
                    for (size_t c = 0; c < 4; c++) l.px[i * 4 + c] /= l.k[i];
                    l.k[i] = 1;
                }
            levels.push_back(std::move(l));
        }
        for (size_t n = levels.size() - 1; n-- > 0;) {
            Level &l = levels[n], &u = levels[n + 1];
            for (int y = 0; y < l.h; y++)
                for (int x = 0; x < l.w; x++) {
                    size_t s = size_t(y) * size_t(l.w) + size_t(x);
                    float need = 1 - l.k[s];
                    if (need <= 0) continue;
                    float fx = std::clamp((float(x) + 0.5f) / 2 - 0.5f, 0.0f, float(u.w - 1));
                    float fy = std::clamp((float(y) + 0.5f) / 2 - 0.5f, 0.0f, float(u.h - 1));
                    int ix = int(fx), iy = int(fy), jx = std::min(ix + 1, u.w - 1), jy = std::min(iy + 1, u.h - 1);
                    fx -= float(ix), fy -= float(iy);
                    float wt[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy}, sum = 0, c[4] = {};
                    size_t at[4] = {size_t(iy) * size_t(u.w) + size_t(ix), size_t(iy) * size_t(u.w) + size_t(jx),
                                    size_t(jy) * size_t(u.w) + size_t(ix), size_t(jy) * size_t(u.w) + size_t(jx)};
                    for (int i = 0; i < 4; i++) {
                        sum += wt[i] * u.k[at[i]];
                        for (size_t k = 0; k < 4; k++) c[k] += wt[i] * u.px[at[i] * 4 + k];
                    }
                    if (sum <= 0) continue;
                    for (size_t k = 0; k < 4; k++) l.px[s * 4 + k] += need * c[k] / sum;
                    l.k[s] = 1;
                }
        }
        fill.px = levels[0].px;
    }
    for (size_t i = 0; i < keep.size(); i++)
        for (size_t c = 0; c < 4; c++)
            p.px[i * 4 + c] = p.px[i * 4 + c] * keep[i] + fill.px[i * 4 + c] * (1 - keep[i]);
}

// a line's effects added up at every sample, five numbers each: into sum the colour (premultiplied, red first) and how
// much of what is behind it is covered, all of it inside the letters
constexpr size_t kSum = 5;
void Draw(const Look& look, const Field& f, const Letters& l, float box_x, float box_w, std::vector<float>& sum) {
    std::vector<float> parts[kXKnots];
    int colour = 0;
    for (int e = 0; e < look.effect_count; e++) {
        Layer(look.effects[e], f, l, box_x, box_w, parts);
        bool outside = Outside(look.effects[e].kind);
        for (int p = 0; p < Parts(look.effects[e].kind); p++, colour++) {
            const float* c = look.colours[colour];
            for (size_t i = 0; i < f.d.size(); i++) {
                float v = parts[p][i];
                if (v == 0) continue;
                for (size_t k = 0; k < 4; k++) sum[i * kSum + k] += c[k] * v;
                if (outside) sum[i * kSum + 4] += c[3] * v;
            }
        }
    }
    for (size_t i = 0; i < f.d.size(); i++) sum[i * kSum + 4] += Cover(f.d[i]);
}

// the samples made pixels of a picture of the box, scale to an original one, over what is there: each sample first kept
// to what a colour can be
void Put(const std::vector<float>& sum, const Field& f, int scale, Picture& p) {
    int step = kSamples / scale, pad = kPad * kSamples;
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++) {
            float t[kSum] = {};
            for (int j = 0; j < step; j++)
                for (int i = 0; i < step; i++) {
                    size_t at = size_t(pad + y * step + j) * size_t(f.w) + size_t(pad + x * step + i);
                    const float* s = &sum[at * kSum];
                    float a = std::clamp(s[3], 0.0f, 1.0f);
                    for (int c = 0; c < 3; c++) t[c] += std::clamp(s[c], 0.0f, a);
                    t[3] += a;
                    t[4] += std::clamp(s[4], 0.0f, 1.0f);
                }
            float n = float(step * step), under = 1 - t[4] / n, *d = p.at(x, y);
            for (int c = 0; c < 4; c++) d[c] = t[c] / n + under * d[c];
        }
}

void Lay(const Ground& g, uint32_t w, int scale, std::vector<uint8_t>& big) {
    size_t row = size_t(w) * size_t(scale);
    int width = (g.x1 - g.x0) * scale, fade = 8 * scale, n = (g.from_x1 - g.from_x0) * scale;
    for (int y = 0; y < (g.y1 - g.y0) * scale; y++) {
        const uint8_t* from = &big[(size_t(g.from_y * scale + y) * row + size_t(g.from_x0 * scale)) * 4];
        int sum[3] = {};
        for (int x = 0; x < n; x++)
            for (int c = 0; c < 3; c++) sum[c] += from[x * 4 + c];
        uint8_t* to = &big[(size_t(g.y0 * scale + y) * row + size_t(g.x0 * scale)) * 4];
        for (int x = 0; x < width; x++) {
            float t = std::min((float(std::min(x, width - 1 - x)) + 0.5f) / float(fade), 1.0f);
            for (int c = 0; c < 3; c++) to[x * 4 + c] = uint8_t((sum[c] + n / 2) / n);
            to[x * 4 + 3] = uint8_t(t * t * (3 - 2 * t) * 255 + 0.5f);
        }
    }
}

// what the drawing leaves out of the inside of the letters (a marbling), enlarged and put back
void Grain(const Picture& was, const Picture& drawn, const Field& f, int scale, Picture& p) {
    Picture rest = was;
    auto inside = [&](int x, int y, int sc) {  // the distance at the middle of a pixel
        int step = kSamples / sc;
        return f.d[size_t(kPad * kSamples + y * step + step / 2) * size_t(f.w) +
                   size_t(kPad * kSamples + x * step + step / 2)];
    };
    for (int y = 0; y < was.h; y++)
        for (int x = 0; x < was.w; x++) {
            float k = std::clamp((inside(x, y, 1) - 0.6f) / 0.6f, 0.0f, 1.0f);
            for (int c = 0; c < 3; c++) rest.at(x, y)[c] = (was.at(x, y)[c] - drawn.at(x, y)[c]) * k;
        }
    Picture big = Enlarged(rest, scale);
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++) {
            float k = std::clamp((inside(x, y, scale) - 0.6f) / 0.6f, 0.0f, 1.0f), *d = p.at(x, y);
            for (int c = 0; c < 3; c++) d[c] = std::clamp(d[c] + big.at(x, y)[c] * k, 0.0f, d[3]);
        }
}

// how alike a box's letters and what is just round them are in the drawing and in the original: 1 the same, 0 unrelated
float Alike(const Picture& was, const Picture& drawn, const std::vector<float>& nearest) {
    double ma[4] = {}, mb[4] = {}, n = 0, aa = 0, bb = 0, ab = 0;
    auto each = [&](auto&& f) {
        for (size_t i = 0; i < nearest.size(); i++)
            if (nearest[i] > -2.5f) f(&was.px[i * 4], &drawn.px[i * 4]);
    };
    each([&](const float* a, const float* b) {
        n++;
        for (int c = 0; c < 4; c++) ma[c] += a[c], mb[c] += b[c];
    });
    each([&](const float* a, const float* b) {
        for (int c = 0; c < 4; c++) {
            double x = a[c] - ma[c] / n, y = b[c] - mb[c] / n;
            aa += x * x, bb += y * y, ab += x * y;
        }
    });
    return aa > 0 && bb > 0 ? float(ab / std::sqrt(aa * bb)) : 0.0f;
}

#include "common/ui_words_data.h"  // kEffects, kColours, kLooks, kX, kLines, kGrounds

// a line less like its original is left alone: the right ones are 0.92 and over, on other pictures 0.71 at most
constexpr float kAlike = 0.82f;

// "spr_mapprint*_e.spr 0" is any of the maps
bool Named(const char* pattern, const std::string& source) {
    const char* star = std::strchr(pattern, '*');
    if (!star) return source == pattern;
    size_t head = size_t(star - pattern), end = std::strlen(star + 1);
    return source.size() >= head + end && source.compare(0, head, pattern, head) == 0 &&
           source.compare(source.size() - end, end, star + 1) == 0;
}

}  // namespace words

bool HasWords(const std::string& source) {
    for (const words::Line& l : words::kLines)
        if (words::Named(l.source, source)) return true;
    return false;
}

int DrawWords(const std::string& source, const std::vector<uint8_t>& orig, uint32_t w, uint32_t h, uint32_t scale,
              const std::vector<uint8_t>& ttf, std::vector<uint8_t>& big, std::string& log) {
    using namespace words;
    Typeface face;
    if (!face.Open(ttf.data(), ttf.size())) {
        log = "the typeface could not be read";
        return -1;
    }
    if (!scale || kSamples % scale || orig.size() < size_t(w) * h * 4 ||
        big.size() < size_t(w) * h * scale * scale * 4) {
        log = "the sizes do not match";
        return -1;
    }
    int sc = int(scale), drawn = 0, left = 0;
    for (const Ground& g : kGrounds)
        if (Named(g.source, source) && uint32_t(g.x1) <= w && uint32_t(g.y1) <= h) Lay(g, w, sc, big);
    std::string which;
    constexpr size_t count = std::size(kLines);
    for (size_t i = 0; i < count;) {
        size_t end = i + 1;
        while (end < count && kLines[end].more) end++;
        const Line& box = kLines[i];
        size_t first = i;
        i = end;
        if (!Named(box.source, source) || uint32_t(box.x1) > w || uint32_t(box.y1) > h) continue;
        int bw = box.x1 - box.x0, bh = box.y1 - box.y0;
        const Look& look = kLooks[box.look];
        // all the box's letters, a colour at a time, on one set of samples
        Field whole;
        std::vector<float> sum;
        for (size_t k = first; k < end; k++) {
            const Line& l = kLines[k];
            int n = int(std::strlen(l.text));
            std::vector<float> x(static_cast<size_t>(n));
            for (int c = 0; c < n; c++) x[size_t(c)] = float(l.x[c]) / 100 + kPad;
            Letters letters{l.text, x.data(), n, l.y + kPad, l.size_x, l.size_y, kLooks[l.look].bold};
            Field f;
            Measure(face, letters, bw + 2 * kPad, bh + 2 * kPad, f);
            if (sum.empty()) sum.assign(f.d.size() * kSum, 0.0f);
            Draw(kLooks[l.look], f, letters, kPad, float(bw), sum);
            if (whole.d.empty()) {
                whole = std::move(f);
            } else {
                for (size_t s = 0; s < f.d.size(); s++) whole.d[s] = std::max(whole.d[s], f.d[s]);
            }
        }
        Picture was = Cut(orig, w, box.x0, box.y0, box.x1, box.y1);
        // the line at the original's size, on the original without its letters, against the original
        std::vector<float> nearest = Nearest(whole, bw, bh, 1);
        Picture low = was;
        if (look.back == Back::None) {
            std::fill(low.px.begin(), low.px.end(), 0.0f);
        } else if (look.back != Back::Over) {  // where only what is close is taken off, what is round it stays here
            TakeOff(low, nearest, 1, look.back, look.reach > 2 ? look.reach + 0.5f : 0.0f);
        }
        Put(sum, whole, 1, low);
        // without text only a pattern is drawn again
        float alike = *box.text && look.back != Back::Over ? Alike(was, low, nearest) : 1.0f;
        if (alike < kAlike) {
            left++;
            char line[96];
            std::snprintf(line, sizeof line, " %s (%.2f)", box.text, double(alike));
            which += line;
            continue;
        }
        // and at the upscaled one's
        Picture p;
        if (look.back == Back::None) {
            p.w = bw * sc, p.h = bh * sc;
            p.px.assign(size_t(p.w) * size_t(p.h) * 4, 0.0f);
        } else {
            p = look.back == Back::Own || look.back == Back::OwnRows
                    ? Enlarged(was, sc)
                    : Cut(big, w * scale, box.x0 * sc, box.y0 * sc, box.x1 * sc, box.y1 * sc);
            if (look.back != Back::Over) TakeOff(p, Nearest(whole, p.w, p.h, sc), sc, look.back, look.reach);
        }
        Put(sum, whole, sc, p);
        if (look.grain) Grain(was, low, whole, sc, p);
        // the colour where there is none: that of the outermost effect, so nothing dark is blended in at the edges
        const float* edge = look.colours[0];
        for (int e = 0, c = 0; e < look.effect_count; c += Parts(look.effects[e].kind), e++)
            if (Outside(look.effects[e].kind) && look.colours[c][3] > 0) edge = look.colours[c];
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) {
                const float* s = p.at(x, y);
                uint8_t* d = &big[(size_t(box.y0 * sc + y) * w * scale + size_t(box.x0 * sc + x)) * 4];
                float a = std::clamp(s[3], 0.0f, 1.0f);
                bool any = a >= 1.0f / 255;
                for (int c = 0; c < 3; c++) {
                    float v = any ? s[c] / a : edge[c] / std::max(edge[3], 0.01f);
                    d[2 - c] = uint8_t(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f);
                }
                d[3] = uint8_t(a * 255 + 0.5f);
            }
        drawn++;
    }
    log = std::to_string(drawn) + " lines of words drawn from the typeface";
    if (left) log += ", " + std::to_string(left) + " not like their originals left as they were:" + which;
    return drawn;
}

}  // namespace gv
