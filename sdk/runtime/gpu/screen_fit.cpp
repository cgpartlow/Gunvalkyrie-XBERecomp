#include "gpu/screen_fit.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app/app.h"
#include "app/game_info.h"

namespace gpu::fit {

namespace {

// the frame being drawn: whether it drew onto the screen, and the inner rows of the letterbox bands it drew
struct Frame {
    bool drew = false;
    float h = 480;
    float top = 0;     // the deepest top band's inner row
    float bottom = 0;  // the deepest bottom band's, 0 for none
};
Frame g_frame;
float g_zoom = 1;          // this frame's, from the last that drew
bool g_letterbox = false;  // ...and whether that one was a letterboxed cutscene
float g_bar = 0;           // the last frame's bars, in rows of 480, and for how many frames they have been that deep
uint32_t g_held = 0;

// bars the title does not name (GameInfo::letterbox_rows) are a cutscene's once they have stayed for this many frames
constexpr uint32_t kHeldFrames = 20;

}  // namespace

bool WideProjection(float m00, float m11, float w, float h) {
    float widen = app::WidenFactor();
    if (widen <= 1.001f || !(std::fabs(m00) > 1e-6f) || !(h > 0)) return false;
    float want = w / h * widen;
    return std::fabs(std::fabs(m11 / m00) - want) < 0.01f * want;
}

Scale ForDraw(const Draw& d, float w, float h) {
    Scale r;
    float widen = app::WidenFactor();
    if (widen <= 1.001f) return r;
    if (!d.screen) {
        // the scene drawn into a target of the screen's shape for an effect is widened as on the screen: a vertex
        // program's 3D through the console's projection is squeezed to it. A reflection drawn into another target
        // by the widened camera is kept as wide as the frame's 3D (drawn through the console's projection it held
        // only the 4:3 middle, and water past the 4:3 edge reflected nothing); its reads are squeezed instead
        if (d.program && d.depth && d.wide_target) r.x = 1 / widen - 1;
        else if (!d.program && !d.pretransformed && d.square_target && d.wide_projection) r.reflection = true;
        return r;
    }
    g_frame.drew = true;
    g_frame.h = h;
    if (d.bands) {
        if (d.band_top > 0) g_frame.top = std::max(g_frame.top, d.band_top);
        if (d.band_bottom > 0) g_frame.bottom = g_frame.bottom > 0 ? std::min(g_frame.bottom, d.band_bottom) : d.band_bottom;
    }
    float z = g_zoom;
    // 3D, and a pass over the whole width that is untextured (a fade, the bands) or reads a render target (a screen
    // effect): drawn as wide as the frame, zoomed with a cutscene. A vertex program's 3D comes through the title's
    // own matrices, the console's 4:3 projection (the water, the floating spores): squeezed to the widened 3D
    if (!d.pretransformed) {
        r.x = (d.program && d.depth ? z / widen : z) - 1;
        r.y = z - 1;
        return r;
    }
    bool across = d.known && d.x0 <= 1.0f && d.x1 >= w - 1.0f;
    if ((!d.textured || d.target) && (!d.known || across)) {
        r.x = r.y = z - 1;
        return r;
    }
    // title art, text and the HUD: 4:3 in the middle. A picture across the screen in a zoomed cutscene grows with
    // it, as wide as the zoomed 4:3 frame (wider than the frame itself when filled); text keeps its place and size
    if (across && z > 1.001f) {
        r.x = z / widen - 1;
        r.y = z - 1;
    } else {
        r.x = 1 / widen - 1;
    }
    // a picture across the screen hid what was beside it on the console: its sides go black over the rows it covers
    // when it is narrower than the frame. A whole screen one even blended (a loading screen fading in over the still
    // drawn game), as is one between a cutscene's bands (its stills, fading in over the 3D); another band of the
    // screen only when opaque (a translucent band, a text box, keeps what is beside it)
    bool whole = across && d.y0 <= 1.0f && d.y1 >= h - 1.0f;
    // An additive one (a lens flare's glow) hides nothing.
    r.covers = d.textured && !d.target && !d.additive && r.x < -0.001f && (whole || (across && (!d.blend || g_letterbox)));
    float mid = h * 0.5f;
    r.y0 = std::clamp(mid + (d.y0 - mid) * (1 + r.y), 0.0f, h);
    r.y1 = std::clamp(mid + (d.y1 - mid) * (1 + r.y), 0.0f, h);
    return r;
}

bool Bands(const uint8_t* xy, size_t stride, uint32_t n, float w, float h, float& top, float& bottom) {
    top = bottom = 0;
    if (!xy || n < 3) return false;
    constexpr float kEdge = 1.5f;
    bool any_top = false, any_bottom = false;
    float t = 0, b = 0;
    for (uint32_t v = 0; v < n; v++) {
        float p[2];
        std::memcpy(p, xy + size_t(v) * stride, sizeof(p));
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return false;
        if (p[0] > kEdge && p[0] < w - kEdge) return false;   // every vertex at the left or right edge
        if (p[1] <= kEdge || p[1] >= h - kEdge) continue;    // at the top or bottom edge
        float& row = p[1] < h * 0.5f ? t : b;                  // else at a band's inner edge, one row each
        bool& any = p[1] < h * 0.5f ? any_top : any_bottom;
        if (any && std::fabs(p[1] - row) > kEdge) return false;
        row = p[1];
        any = true;
    }
    if (!any_top && !any_bottom) return false;
    if ((any_top && t > h * 0.35f) || (any_bottom && b < h * 0.65f)) return false;
    top = any_top ? t : 0;
    bottom = any_bottom ? b : 0;
    return true;
}

void EndFrame() {
    if (!g_frame.drew) return;  // nothing drawn onto the screen (a repeated present): as it was
    const Frame f = g_frame;
    g_frame = {};
    float z = 1;
    float half = (f.bottom - f.top) * 0.5f;
    bool bars = f.top > 0 && f.bottom > 0 && half >= f.h * 0.15f && std::fabs(f.top - (f.h - f.bottom)) <= 4.0f;
    // bars on the move are a wipe, or a cutscene's opening and closing, each depth there for a frame or two. Taken for
    // a cutscene, they zoomed the frame after: a loading screen's picture jumped to the full width and back
    float bar = bars ? f.top * 480.0f / f.h : 0;
    g_held = bars && std::fabs(bar - g_bar) <= 1.0f ? g_held + 1 : 0;
    g_bar = bar;
    const float named = app::kGame.letterbox_rows;
    bool letterbox = bars && ((named > 0 && std::fabs(bar - named) <= 1.0f) || g_held >= kHeldFrames);
    uint32_t mode = app::Get().cutscene_zoom;
    if (letterbox && mode != app::kCutsceneOff) {
        float fill = f.h * 0.5f / half;  // the picture between the bands the frame's height
        // fit: as wide as on the console, so as much of it as the console showed, between thinner bands
        z = mode == app::kCutsceneFit ? std::min(app::WidenFactor(), fill) : fill;
        z = std::max(z, 1.0f);
    }
    g_zoom = z;
    g_letterbox = letterbox;
}

float Zoom() { return g_zoom; }

}  // namespace gpu::fit
