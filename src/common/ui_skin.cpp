// ui_skin.h: the game's look: the pictures of ui_art.h, and what is written and moves on them
#include "common/ui_skin.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "common/ui_art.h"
#include "common/ui_font.h"

namespace gv::skin {

using art::Piece;

namespace {

constexpr float kPi = 3.14159265f;

ImFont* FontFor(float size) {
    ImFont* f = UiFont(size);
    return f ? f : ImGui::GetFont();
}

// what the capitals are centred on, below the line's top, for text of that size
float CapMiddle(ImFont* f, float size) {
    const ImFontGlyph* g = f->FindGlyph('H');
    return g ? (g->Y0 + g->Y1) / 2 * size / f->FontSize : size / 2;
}

// the same number, 0 to 1, for the same three
float Hash(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u, h ^= h >> 15;
    return float(h & 0xFFFF) / 65535.0f;
}

// lightning from a to b, straying up to `stray` from the straight line: long swings with fine jags on them, thin and
// bright in a soft glow, and a fork or two that die away
void Bolt(ImDrawList* dl, ImVec2 a, ImVec2 b, float stray, float u, float alpha, uint32_t seed, uint32_t beat) {
    if (alpha <= 0.01f) return;
    constexpr int kMost = 64;
    ImVec2 p[kMost + 1];
    float dx = b.x - a.x, dy = b.y - a.y, l = std::max(1.0f, std::hypot(dx, dy));
    int n = std::clamp(int(l / std::max(2.0f, u * 0.62f)), 4, kMost);
    float swings = std::max(2.0f, l / (u * 5.5f));
    auto swing = [&](float t, uint32_t id) {  // smooth between a random height at each swing
        float at = t * swings, f = at - std::floor(at);
        uint32_t k = uint32_t(at);
        f = f * f * (3 - 2 * f);
        return (Hash(seed + id, beat, k) * (1 - f) + Hash(seed + id, beat, k + 1) * f) * 2 - 1;
    };
    for (int i = 0; i <= n; i++) {
        float t = float(i) / float(n), hold = std::min(1.0f, std::sin(kPi * t) * 3.0f);
        float o = (swing(t, 0) * 0.78f + (Hash(seed, beat, 100 + uint32_t(i)) * 2 - 1) * 0.26f) * stray * hold;
        p[i] = ImVec2(a.x + dx * t - dy / l * o, a.y + dy * t + dx / l * o);
    }
    dl->AddPolyline(p, n + 1, Rgb(24, 190, 214, int(34 * alpha)), 0, u * 0.95f);
    dl->AddPolyline(p, n + 1, Rgb(80, 226, 244, int(84 * alpha)), 0, u * 0.36f);
    dl->AddPolyline(p, n + 1, Fade(kBolt, 0.95f * alpha), 0, std::max(1.0f, u * 0.11f));
    for (uint32_t k = 0; k < 2; k++) {
        if (n < 14 || Hash(seed, beat, 200 + k) > 0.6f) continue;
        int at = 2 + int(Hash(seed, beat, 210 + k) * float(n - 12));
        ImVec2 f[7];
        f[0] = p[at];
        float side = Hash(seed, beat, 220 + k) < 0.5f ? -1.0f : 1.0f, away = 0;
        for (int i = 1; i < 7; i++) {
            away += (0.05f + 0.22f * Hash(seed, beat, 230 + k * 10 + uint32_t(i))) * stray * side;
            float t = float(at + i) / float(n);
            away = std::clamp(away, -stray * 1.2f, stray * 1.2f);
            ImVec2 on(a.x + dx * t, a.y + dy * t);
            float back = 1 - float(i) / 7, o = ((p[at].x - (a.x + dx * float(at) / float(n))) * -dy + (p[at].y - (a.y + dy * float(at) / float(n))) * dx) / l * back + away;
            f[i] = ImVec2(on.x - dy / l * o, on.y + dx / l * o);
        }
        dl->AddPolyline(f, 7, Rgb(80, 226, 244, int(60 * alpha)), 0, u * 0.28f);
        dl->AddPolyline(f, 7, Fade(kBolt, 0.55f * alpha), 0, std::max(1.0f, u * 0.08f));
    }
}

float Px(float u, float share) { return std::max(1.0f, std::floor(u * share + 0.5f)); }  // whole pixels, one at least

// without the art folder: a plain dark field with a thin brass edge
void Plain(ImDrawList* dl, const Box& b, float u, ImU32 fill = Rgb(0, 12, 48, 244), float round = 0) {
    dl->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, fill, round);
    dl->AddRect({b.x0, b.y0}, {b.x1, b.y1}, Rgb(190, 130, 66), round, 0, std::max(1.0f, u * 0.14f));
}

}  // namespace

ImU32 Fade(ImU32 colour, float share) {
    float a = float(colour >> IM_COL32_A_SHIFT & 0xFF) * std::clamp(share, 0.0f, 1.0f);
    return (colour & ~IM_COL32_A_MASK) | ImU32(a + 0.5f) << IM_COL32_A_SHIFT;
}

ImU32 Mix(ImU32 a, ImU32 b, float t) {
    auto ch = [&](int s) {
        float x = float((a >> s) & 0xFF), y = float((b >> s) & 0xFF);
        return ImU32(x + (y - x) * t + 0.5f) << s;
    };
    return ch(0) | ch(8) | ch(16) | ch(24);
}

// ---- text ----

float Width(float size, const std::string& text) {
    return FontFor(size)->CalcTextSizeA(size, 1e9f, 0.0f, text.c_str(), text.c_str() + text.size()).x;
}

float Fit(float size, float w, const std::string& text) {
    float need = Width(size, text);
    return need > w && need > 0 ? size * std::max(w, 1.0f) / need : size;
}

void Text(ImDrawList* dl, float size, float x, float mid, ImU32 colour, const std::string& text) {
    ImFont* f = FontFor(size);
    dl->AddText(f, size, ImVec2(std::floor(x + 0.5f), std::floor(mid - CapMiddle(f, size) + 0.5f)), colour, text.c_str(),
                text.c_str() + text.size());
}
void TextCentred(ImDrawList* dl, float size, float x, float mid, float w, ImU32 colour, const std::string& text) {
    Text(dl, size, x + (w - Width(size, text)) / 2, mid, colour, text);
}
void TextRight(ImDrawList* dl, float size, float right, float mid, ImU32 colour, const std::string& text) {
    Text(dl, size, right - Width(size, text), mid, colour, text);
}

void TextGlow(ImDrawList* dl, float size, float x, float mid, ImU32 colour, ImU32 glow, const std::string& text) {
    ImFont* f = FontFor(size);
    ImVec2 at(std::floor(x + 0.5f), std::floor(mid - CapMiddle(f, size) + 0.5f));
    constexpr float kFar[3] = {0.19f, 0.115f, 0.05f}, kShare[3] = {0.085f, 0.12f, 0.17f};
    for (int ring = 0; ring < 3; ring++) {
        for (int k = 0; k < 8; k++) {
            float a = kPi * (float(k) + (ring & 1 ? 0.5f : 0.0f)) / 4, r = size * kFar[ring];
            dl->AddText(f, size, ImVec2(at.x + std::cos(a) * r, at.y + std::sin(a) * r), Fade(glow, kShare[ring]), text.c_str(),
                        text.c_str() + text.size());
        }
    }
    dl->AddText(f, size, at, colour, text.c_str(), text.c_str() + text.size());
}

void TextHud(ImDrawList* dl, float size, float x, float mid, const std::string& text) {
    TextGlow(dl, size, x, mid, kFigure, Rgb(20, 6, 0), text);
}

void Title(ImDrawList* dl, float size, float x, float mid, const std::string& text) {
    int from = dl->VtxBuffer.Size;
    Text(dl, size, x, mid, IM_COL32_WHITE, text);
    for (int i = from; i < dl->VtxBuffer.Size; i++) {
        ImDrawVert& v = dl->VtxBuffer[i];
        float t = std::clamp((v.pos.y - (mid - size * 0.38f)) / (size * 0.76f), 0.0f, 1.0f);
        v.col = Mix(Rgb(255, 246, 222), Rgb(255, 170, 70), t);
    }
}

void TextSign(ImDrawList* dl, float size, float x, float mid, const std::string& text) {
    TextGlow(dl, size, x, mid, Rgb(220, 255, 168), Rgb(30, 210, 60), text);
}

void TextUnlit(ImDrawList* dl, float size, float x, float mid, const std::string& text, float bright) {
    TextGlow(dl, size, x, mid, Mix(Rgb(46, 190, 170), Rgb(170, 255, 240), bright), Rgb(0, 120, 110), text);
}

// ---- the machines ----

void Line(ImDrawList* dl, float x0, float x1, float y, float u, ImU32 left, ImU32 right) {
    y = std::floor(y);
    dl->AddRectFilledMultiColor(ImVec2(x0, y), ImVec2(x1, y + Px(u, 0.12f)), left, right, right, left);
}

void Backdrop(ImDrawList* dl, float share) {
    ImVec2 s = ImGui::GetIO().DisplaySize;
    ImU32 top = Fade(Rgb(2, 6, 18, 120), share), bottom = Fade(Rgb(2, 6, 18, 196), share);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), s, top, top, bottom, bottom);
}

Box MenuPage(const Box& p, int page, float u) {
    float mid = p.y0 + (17.2f + 6.8f * float(page)) * u;
    return {p.x0 + 8.55f * u, mid - 1.85f * u, p.x0 + 27.25f * u, mid + 1.85f * u};
}

void Menu(ImDrawList* dl, const Box& p, float u) {
    if (art::Draw(dl, Piece::Menu, p.x0, p.y0, u)) return;
    Plain(dl, p, u);
    dl->AddLine({p.x0 + 36.8f * u, p.y0}, {p.x0 + 36.8f * u, p.y1}, Rgb(190, 130, 66), std::max(1.0f, u * 0.14f));
    dl->AddLine({p.x0 + 36.8f * u, p.y0 + 75.3f * u}, {p.x1, p.y0 + 75.3f * u}, Rgb(190, 130, 66), std::max(1.0f, u * 0.14f));
    for (int i = 0; i < kMenuPages; i++) Plain(dl, MenuPage(p, i, u), u, Rgb(0, 4, 20));
    dl->AddCircleFilled({p.x0 + 36.8f * u, p.y0 + 75.3f * u}, u * 5.2f, Rgb(0, 12, 48));
    dl->AddCircle({p.x0 + 36.8f * u, p.y0 + 75.3f * u}, u * 5.2f, Rgb(190, 130, 66), 0, std::max(1.0f, u * 0.3f));
    TextCentred(dl, u * 4.6f, p.x0, p.y0 + 7.8f * u, 36.8f * u, kFigure, "QUICK MENU");
}

void MenuPageLit(ImDrawList* dl, const Box& p, int page, float lit, float u) {
    if (lit < 0.01f) return;
    Box b = MenuPage(p, page, u);
    if (!art::Draw(dl, Piece::Page, p.x0, b.mid(), u, Fade(IM_COL32_WHITE, lit)))
        dl->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, Fade(Rgb(0, 84, 232), lit));
}

void Panel(ImDrawList* dl, const Box& p, bool bar, float u) {
    if (art::Draw(dl, bar ? Piece::Work : Piece::Ask, p.x0, p.y0, u)) return;
    Plain(dl, p, u);
    dl->AddLine({p.x0, p.y0 + 33.4f * u}, {p.x1, p.y0 + 33.4f * u}, Rgb(190, 130, 66), std::max(1.0f, u * 0.14f));
    dl->AddCircle({p.x0 + 14.4f * u, p.y0 + 18.2f * u}, u * 7.6f, Rgb(190, 130, 66), 0, std::max(1.0f, u * 0.3f));
    if (!bar) return;
    Plain(dl, {p.x0 + 34.0f * u, p.y0 + 20.6f * u, p.x0 + 83.2f * u, p.y0 + 23.8f * u}, u, Rgb(0, 4, 20));
    for (float x : {82.9f, 87.1f}) {
        ImVec2 c(p.x0 + x * u, p.y0 + 3.3f * u);
        float a = u * 0.62f, t = std::max(1.0f, u * 0.2f);
        if (x > 85) dl->AddLine({c.x - a, c.y - a}, {c.x + a, c.y + a}, kText, t), dl->AddLine({c.x - a, c.y + a}, {c.x + a, c.y - a}, kText, t);
        else dl->AddLine({c.x - a, c.y + a}, {c.x + a, c.y + a}, kText, t);
    }
}

void Needle(ImDrawList* dl, ImVec2 c, float r, float at, float u) {
    float a = kPi * (0.80f + 1.40f * at);  // the scale, from the lower left over the top
    if (!art::DrawTurned(dl, Piece::Needle, c, a, r / 7.2f)) {
        dl->AddLine(c, {c.x + std::cos(a) * r * 0.84f, c.y + std::sin(a) * r * 0.84f}, Rgb(206, 20, 16), std::max(1.5f, u * 0.3f));
        return;
    }
    // the glass over it: a soft light across its upper left
    dl->PathArcTo(c, r * 0.80f, kPi * 1.08f, kPi * 1.44f, 20);
    dl->PathStroke(Rgb(255, 255, 255, 34), 0, r * 0.15f);
}

void Current(ImDrawList* dl, const Box& b, float strength, float u, uint32_t seed) {
    if (strength <= 0.01f) return;
    // a new shape 14 times a second, each fading as it goes
    double now = ImGui::GetTime() * 14;
    uint32_t beat = uint32_t(now);
    float age = float(now - double(beat)), x0 = b.x0 + u * 0.7f, x1 = b.x1 - u * 0.7f, mid = b.mid();
    for (uint32_t k = 0; k < 2; k++) {
        float alpha = strength * (1 - age * 0.4f) * (0.5f + 0.5f * Hash(seed + k, beat, 77));
        Bolt(dl, {x0, mid + b.h() * (k ? 0.10f : -0.10f)}, {x1, mid + b.h() * (k ? -0.08f : 0.12f)}, b.h() * 0.38f, u, alpha, seed * 16 + k, beat);
    }
}

void Fill(ImDrawList* dl, const Box& b, float share, float u) {
    share = std::clamp(share, 0.0f, 1.0f);
    float wide = b.w() / u, x = b.x0 + b.w() * share;
    if (share <= 0) return;
    if (!art::DrawColumns(dl, Piece::Bar, b.x0, b.mid(), u, -1.2f, share < 1 ? wide * share : wide + 1.2f)) dl->AddRectFilled({b.x0, b.y0}, {x, b.y1}, Rgb(0, 112, 250));
    if (share >= 1) return;  // the light at its head, on it and ahead of it
    float back = std::max(b.x0, x - u * 3.0f), ahead = std::min(b.x1, x + u * 2.4f);
    ImU32 on = Rgb(190, 238, 255, 150), off = Rgb(60, 160, 255, 0);
    dl->AddRectFilledMultiColor({back, b.y0}, {x, b.y1}, off, on, on, off);
    dl->AddRectFilledMultiColor({x, b.y0}, {ahead, b.y1}, Fade(on, 0.55f), off, off, Fade(on, 0.55f));
}

void Row(ImDrawList* dl, float x, float mid, float u) {
    if (art::Draw(dl, Piece::Row, x, mid, u)) return;
    dl->AddRectFilledMultiColor({x, mid - 2.2f * u}, {x + kRowWide * u, mid + 2.2f * u}, Rgb(6, 96, 250), Rgb(6, 96, 250, 40), Rgb(6, 96, 250, 40), Rgb(6, 96, 250));
}

namespace {
void Lamp(ImDrawList* dl, ImVec2 c, float u, float lit) {
    if (!art::Draw(dl, Piece::LampOff, c.x, c.y, u)) dl->AddCircleFilled(c, u * 0.62f, Rgb(70, 74, 80));
    if (lit > 0.01f && !art::Draw(dl, Piece::LampOn, c.x, c.y, u, Fade(IM_COL32_WHITE, lit))) dl->AddCircleFilled(c, u * 0.62f, Fade(kFigure, lit));
}
}  // namespace

float Lamps(ImDrawList* dl, float right, float mid, float share, float u) {
    constexpr int kLamps = 10;
    constexpr float kStep = 1.78f, kWide = kStep * kLamps, kEnd = 0.83f;  // a socket, all of them, and the strip's ends
    if (!dl) return (kWide + kEnd * 2) * u;
    float x = std::floor(right - (kWide + kEnd) * u + 0.5f);
    art::Draw(dl, Piece::Strip, x, mid, u);
    for (int i = 0; i < kLamps; i++) Lamp(dl, {x + kStep * (float(i) + 0.5f) * u, mid}, u, std::clamp(share * kLamps - float(i), 0.0f, 1.0f));
    return (kWide + kEnd * 2) * u;
}

void Switch(ImDrawList* dl, float right, float mid, float u, float t) {
    float x = std::floor(right - kSwitchWide * u + 0.5f), knob = x + (1.45f + (kSwitchWide - 2.9f) * t) * u, h = 1.45f * u;
    if (!art::Draw(dl, Piece::Slot, x, mid, u)) Plain(dl, {x, mid - h, right, mid + h}, u, Rgb(0, 4, 20), h);
    if (t > 0.01f) dl->AddRectFilled({x + 0.62f * u, mid - 0.83f * u}, {right - 0.62f * u, mid + 0.83f * u}, Rgb(230, 104, 14, int(120 * t)), u * 0.83f);
    if (!art::Draw(dl, Piece::KnobOff, knob, mid, u)) dl->AddCircleFilled({knob, mid}, h * 0.7f, Mix(Rgb(110, 116, 124), kFigure, t));
    else if (t > 0.01f) art::Draw(dl, Piece::KnobOn, knob, mid, u, Fade(IM_COL32_WHITE, t));
}

void Button(ImDrawList* dl, const Box& b, float lit, const std::string& text, float size, float u) {
    Box in{b.x0 + 2.68f * u, b.mid() - 1.85f * u, b.x0 + 14.84f * u, b.mid() + 1.85f * u};  // its glass
    if (!art::Draw(dl, Piece::Button, b.x0, b.mid(), u)) Plain(dl, in, u, Rgb(0, 4, 20));
    if (lit > 0.01f && !art::Draw(dl, Piece::ButtonLit, b.x0, b.mid(), u, Fade(IM_COL32_WHITE, lit)))
        dl->AddRectFilled({in.x0, in.y0}, {in.x1, in.y1}, Fade(Rgb(0, 84, 232), lit));
    Current(dl, in, lit * 0.34f, u, 900);
    float s = Fit(size, in.w() - u * 0.8f, text), x = in.x0 + (in.w() - Width(s, text)) / 2;
    if (lit > 0.5f) TextGlow(dl, s, x, in.mid(), kLit, Rgb(0, 16, 84), text);
    else TextUnlit(dl, s, x, in.mid(), text);
}

void Well(ImDrawList* dl, const Box& b, float u) {
    if (!art::DrawStretched(dl, Piece::Well, b.x0, b.y0, b.w(), b.h(), u)) Plain(dl, b, u, Rgb(0, 4, 20));
}

void Tick(ImDrawList* dl, const Box& b, bool on, float u) {
    Well(dl, b, u);
    if (!on) return;
    float s = b.h();
    ImVec2 p[3] = {{b.x0 + s * 0.27f, b.mid()}, {b.x0 + s * 0.45f, b.mid() + s * 0.19f}, {b.x0 + s * 0.75f, b.mid() - s * 0.22f}};
    dl->AddPolyline(p, 3, kLit, 0, std::max(1.5f, u * 0.40f));
}

void Arrow(ImDrawList* dl, float x, float mid, float h, int dir) {
    float k = h / 2.1f, half = 0.78f * k;  // its picture's height, and half its width
    ImVec4 part = dir > 0 ? ImVec4(-0.7f, -1.7f, 2.3f, 1.7f) : ImVec4(2.3f, -1.7f, -0.7f, 1.7f);
    float x0 = x - half - (dir > 0 ? 0.7f : 0.75f) * k;
    if (art::DrawPart(dl, Piece::Arrow, part, {x0, mid - 1.7f * k}, {x0 + 3.0f * k, mid + 1.7f * k})) return;
    float w = h * 0.40f * float(dir);
    ImVec2 a(x - w, mid - h / 2), b(x + w, mid), c(x - w, mid + h / 2);
    if (dir > 0) dl->AddTriangleFilled(a, b, c, kLit);
    else dl->AddTriangleFilled(a, c, b, kLit);
}

// ---- prompts ----

float Key(ImDrawList* dl, float x, float mid, float size, const std::string& name, bool pad, bool draw) {
    float h = std::floor(size * 1.56f + 0.5f);
    x = std::floor(x + 0.5f);
    if (pad && name.size() == 1) {
        if (!draw) return h;
        Piece face = name[0] == 'A' ? Piece::PadA : name[0] == 'B' ? Piece::PadB : name[0] == 'X' ? Piece::PadX : Piece::PadY;
        if (!art::Draw(dl, face, x + h / 2, mid, h / 3.1f)) dl->AddCircle({x + h / 2, mid}, h / 2, kFigure, 0, std::max(1.0f, h * 0.06f));
        TextGlow(dl, size * 0.94f, x + (h - Width(size * 0.94f, name)) / 2, mid, IM_COL32_WHITE, Rgb(0, 0, 0, 150), name);
        return h;
    }
    float w = std::floor(std::max(h, Width(size * 0.92f, name) + size * 1.15f) + 0.5f);
    if (!draw) return w;
    if (!art::DrawStretched(dl, Piece::Key, x, mid - h / 2, w, h, h / 3.1f)) Plain(dl, {x, mid - h / 2, x + w, mid + h / 2}, h / 3, Rgb(12, 10, 10), h / 2);
    TextCentred(dl, size * 0.92f, x, mid, w, Rgb(255, 226, 168), name);
    return w;
}

void Prompts(ImDrawList* dl, float x, float mid, float w, float size, const Prompt* prompts, int n, bool pad) {
    auto wide = [&](float s) {
        float all = 0;
        for (int i = 0; i < n; i++)
            all += (prompts[i].key.empty() ? 0 : Key(nullptr, 0, 0, s, prompts[i].key, pad, false) + s * 0.5f) + Width(s, prompts[i].text) +
                   (i + 1 < n && !prompts[i].text.empty() ? s * 1.6f : 0);
        return all;
    };
    if (float all = wide(size); all > w) size *= w / all;
    for (int i = 0; i < n; i++) {
        if (!prompts[i].key.empty()) x += Key(dl, x, mid, size, prompts[i].key, pad) + size * 0.5f;
        Text(dl, size, x, mid, prompts[i].key.empty() ? kText : kDim, prompts[i].text);
        x += prompts[i].text.empty() ? 0 : Width(size, prompts[i].text) + size * 1.6f;
    }
}

// ---- movement ----

float Ease(float from, float to, float speed) {
    float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    float next = from + (to - from) * (1.0f - std::exp(-speed * dt));
    return std::fabs(to - next) < 0.0005f * std::max(1.0f, std::fabs(to)) ? to : next;
}

void Settle(Swing& needle, float to) {
    float left = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    while (left > 0) {
        float dt = std::min(left, 0.004f);
        needle.speed += ((to - needle.at) * 240 - needle.speed * 14) * dt;
        needle.at += needle.speed * dt;
        left -= dt;
    }
    if (needle.at < -0.02f || needle.at > 1.02f) {  // against its stop
        needle.at = std::clamp(needle.at, -0.02f, 1.02f);
        needle.speed = 0;
    }
}

void FadeFrom(ImDrawList* dl, int from, float share, float down) {
    if (share >= 1.0f && down == 0) return;
    for (int i = from; i < dl->VtxBuffer.Size; i++) {
        dl->VtxBuffer[i].col = Fade(dl->VtxBuffer[i].col, share);
        dl->VtxBuffer[i].pos.y += down;
    }
}

}  // namespace gv::skin
