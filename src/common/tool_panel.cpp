// tool_window.h: what the port's windows outside the game show, and the quick menu's questions. A machine with a pressure
// gauge standing on the pipe along its foot (ui_skin.h Panel), the words on the screen to its right, and the buttons on
// the board under the pipe, as the HUD sets the round instrument beside its messages.
#include <algorithm>
#include <cmath>

#include "common/tool_window.h"

namespace gv {

namespace {

using skin::Box;
using skin::Rgb;

// where things are on the machine's picture, in units from its corner
constexpr float kDialX = 14.4f, kDialY = 18.2f, kDial = 7.2f;               // the gauge's face
constexpr float kWords = 33.6f, kWordsEnd = 85.6f;                          // the words, across the screen
constexpr float kScreenTop = 3.4f, kScreenFoot = 30.2f;                     // and it, down
constexpr float kBar = 34.01f, kBarEnd = 83.16f, kBarTop = 20.62f, kBarFoot = 23.78f;  // the glass of the bar's tube
constexpr float kButtons = 88.6f, kButtonGap = 2.4f, kButtonMid = 38.6f;    // the last button's right, and their middle

// text on as few lines as it takes to fit in w, then as even as they go: no word or two alone on the last. An empty line
// between paragraphs
std::vector<std::string> Wrapped(const std::string& text, float size, float w) {
    auto wrap = [&](const std::string& paragraph, float room) {
        std::vector<std::string> lines(1);
        for (size_t at = 0; at < paragraph.size();) {
            size_t end = std::min(paragraph.find(' ', at), paragraph.size());
            std::string word = paragraph.substr(at, end - at), longer = lines.back() + (lines.back().empty() ? "" : " ") + word;
            if (!lines.back().empty() && skin::Width(size, longer) > room) lines.push_back(word);
            else lines.back() = longer;
            at = end + 1;
        }
        return lines;
    };
    std::vector<std::string> out;
    for (size_t at = 0; at <= text.size();) {
        size_t end = std::min(text.find('\n', at), text.size());
        std::string paragraph = text.substr(at, end - at);
        std::vector<std::string> lines = wrap(paragraph, w);
        for (float room = w - size; lines.size() > 1 && room > w * 0.4f; room -= size) {
            std::vector<std::string> narrower = wrap(paragraph, room);
            if (narrower.size() > lines.size()) break;
            lines = narrower;
        }
        out.insert(out.end(), lines.begin(), lines.end());
        at = end + 1;
    }
    return out;
}

// where a text's first sentence ends
size_t FirstSentence(const std::string& text) {
    for (size_t i = 0; i + 1 < text.size(); i++)
        if ((text[i] == '.' || text[i] == '?' || text[i] == '!') && (text[i + 1] == ' ' || text[i + 1] == '\n')) return i + 1;
    return text.size();
}

// what moves from one frame to the next
skin::Swing g_needle;
constexpr size_t kMostButtons = 3;  // as many as the board has room for
float g_surge = 0, g_lit[kMostButtons] = {1, 0, 0};
int g_stage = 0;

}  // namespace

ToolPlaces ToolLayout(const ToolPanel& p, const Box& b, float u) {
    ToolPlaces at;
    auto box = [&](float x0, float y0, float x1, float y1) { return Box{b.x0 + u * x0, b.y0 + u * y0, b.x0 + u * x1, b.y0 + u * y1}; };
    float high = skin::kButtonHigh / 2, first = kButtons + kButtonGap - (skin::kButtonWide + kButtonGap) * float(p.buttons.size());
    for (size_t i = 0; i < p.buttons.size(); i++) {
        float x = first + (skin::kButtonWide + kButtonGap) * float(i);
        at.buttons.push_back(box(x, kButtonMid - high, x + skin::kButtonWide, kButtonMid + high));
    }
    if (!p.bar) return at;
    at.bar = box(kBar, kBarTop, kBarEnd, kBarFoot);
    if (!p.buttons.empty() && !p.tick_text.empty()) at.tick = box(3.4f, kButtonMid - high, first - 1.6f, kButtonMid + high);
    at.minimise = box(80.9f, 1.3f, 84.9f, 5.3f);
    at.close = box(85.1f, 1.3f, 89.1f, 5.3f);
    return at;
}

void DrawToolStill(ImDrawList* dl, const ToolPanel& p, const Box& b, float u) {
    skin::Panel(dl, b, p.bar, u);
    float x = b.x0 + u * kWords, room = u * (kWordsEnd - kWords);
    if (p.bar) {
        skin::Title(dl, skin::Fit(u * 3.3f, u * (80 - kWords), p.heading), x, b.y0 + u * 9.2f, p.heading);
        return;
    }
    // the first sentence as a heading, the rest smaller; in the middle of the room there is, an empty line half as high as
    // one with words
    float big = u * 3.0f * p.letters, body = u * 2.35f * p.letters;
    std::string first = p.text.substr(0, FirstSentence(p.text));
    size_t after = p.text.find_first_not_of(" \n", first.size());
    if (after == std::string::npos && skin::Width(big * 1.35f, first) < room) big *= 1.35f;  // a few words alone: larger
    std::vector<std::string> head = Wrapped(first, big, room), rest;
    if (after != std::string::npos) rest = Wrapped(p.text.substr(after), body, room);
    float high = big * 1.36f * float(head.size()) + (rest.empty() ? 0 : body * 0.75f), space = u * (kScreenFoot - kScreenTop - 3.2f);
    for (const std::string& l : rest) high += body * (l.empty() ? 0.75f : 1.42f);
    float k = std::min(1.0f, space / high), y = b.y0 + (u * (kScreenTop + kScreenFoot) - high * k) / 2;
    for (const std::string& l : head) {
        skin::Title(dl, big * k, x, y + big * 0.68f * k, l);
        y += big * 1.36f * k;
    }
    if (!rest.empty()) y += body * 0.75f * k;
    for (const std::string& l : rest) {
        float line = body * (l.empty() ? 0.75f : 1.42f) * k;
        skin::Text(dl, skin::Fit(body * k, room, l), x, y + line / 2, skin::kText, l);
        y += line;
    }
}

void DrawToolLive(ImDrawList* dl, const ToolPanel& p, const Box& b, float u) {
    ToolPlaces at = ToolLayout(p, b, u);
    float share = std::clamp(p.fraction, 0.0f, 1.0f);
    if (p.stage != g_stage) g_surge = 1;
    g_stage = p.stage;
    g_surge = skin::Ease(g_surge, 0, 3);
    if (p.bar) {
        const Box& r = at.bar;
        skin::Text(dl, skin::Fit(u * 2.4f, r.w(), p.status), r.x0, b.y0 + u * 15.4f, skin::kText, p.status);
        skin::Fill(dl, r, share, u);
        Box lit{r.x0, r.y0, r.x0 + r.w() * share, r.y1};
        if (share > 0.04f && share < 1) skin::Current(dl, lit, 0.45f + 0.5f * g_surge, u, 40);
        skin::Text(dl, u * 2.6f, r.x0, b.y0 + u * 27.2f, skin::kFigure, p.left);
        skin::TextRight(dl, u * 2.2f, r.x1, b.y0 + u * 27.2f, skin::kDim, p.right);
    }
    if (at.tick.w() > 0) {
        float s = std::floor(u * 3.0f), y = std::floor(at.tick.mid() - s / 2), tx = at.tick.x0 + s + u * 1.2f;
        skin::Tick(dl, {at.tick.x0, y, at.tick.x0 + s, y + s}, p.ticked, u);
        skin::Text(dl, skin::Fit(u * 2.2f, at.tick.x1 - tx, p.tick_text), tx, at.tick.mid(), skin::kText, p.tick_text);
    }
    for (size_t i = 0; i < at.buttons.size() && i < kMostButtons; i++) {
        g_lit[i] = skin::Ease(g_lit[i], int(i) == p.lit ? 1.0f : 0.0f, 20);
        skin::Button(dl, at.buttons[i], g_lit[i], p.buttons[i], u * 2.8f, u);
    }
    float to = p.bar ? share : p.buttons.size() < 2 ? 1.0f : float(p.lit) / float(p.buttons.size() - 1);
    skin::Settle(g_needle, to);
    skin::Needle(dl, {b.x0 + u * kDialX, b.y0 + u * kDialY}, u * kDial, g_needle.at, u);
}

}  // namespace gv
