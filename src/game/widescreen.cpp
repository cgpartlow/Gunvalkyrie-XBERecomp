// Widescreen for Gunvalkyrie (default.xbe): the game only draws 4:3. On a wider display (app::Widescreen,
// app::DisplayAspect) its 3D is drawn wider at the same height (Hor+), and the renderer keeps its HUD, menus and text
// 4:3 in the middle of the frame (GameInfo::widens_3d, gpu D3D12Backend::ScreenSqueeze).
//
// The camera (a class whose projection build is 0x154740, ecx the camera) has its horizontal field of view as an
// angle of the game's 65536 to the turn at +0x48 and tan of half of it at +0x54. The projection it hands
// D3DDevice_SetTransform is the matrix at 0x22ACD0: m00 a constant 1, m11 the screen's width over its height (640
// over 480), the field of view in the z and w columns (+0x54). So widening the view across, the height kept, is m00
// over WidenFactor (the display's aspect over 4:3), for the SetTransform call alone: the build first copies the matrix
// to 0x271298, which the game's GetTransform (0x154B20) returns, and that copy stays 4:3 as the game's own screen
// math does (its focal lengths at 0x271288 and 0x271290 place lens flares and markers in 640 x 480, where the HUD is).
//
// The game culls against its own view frustum (0x154310 builds it; 0x1544D0, 0x154520 and 0x154580 test spheres and
// boxes against it, 0x11EF40 and 0x11EFA0 a world or view space sphere through the camera): its left and right planes
// are tan of half the field of view (0x271224 -t, 0x27122C t) and the radius factor 1 / cos of it (0x271220,
// 0x271228). Left as they are, everything past the 4:3 edges would be culled. But the game's logic asks the same
// tests too (an enemy on screen behaves differently), so widened for everything the game would play differently than
// on the console, and the attract mode's recorded demos would go off their paths. The main loop (0x621B0) runs the
// game's update (0x12A20) and then draws the frame from BeginFrame (0x63780) to Present (0x63770): the planes are the
// console's own during the update and widened only while the frame is drawn, between 0x621C5 and 0x621DD.
#include <cmath>
#include <cstdint>
#include <cstring>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"
#include "xdk/hle.h"

namespace {

constexpr uint32_t kProjection = 0x22ACD0;  // the matrix SetTransform gets; m00 first
// the frustum, eight floats: the bottom and top planes' factors, then the left plane's 1 / cos(fov / 2) and
// -tan(fov / 2), the right plane's 1 / cos(fov / 2) and tan(fov / 2), then the rest of the top and bottom
constexpr uint32_t kFrustum = 0x271218;
constexpr int kLeftRadius = 2, kLeftTan = 3, kRightRadius = 4, kRightTan = 5;

float* Float(uint32_t va) { return static_cast<float*>(::kernel::HostPtr(va)); }

float g_m00 = 1.0f;     // the matrix's own m00 while SetTransform has the widened one
float g_console[8];     // the frustum as the game last built it
bool g_built = false;
bool g_drawing = false;  // between BeginFrame and Present: the widened frustum is in place

// the console's frustum, as built
void KeepConsoleFrustum() {
    std::memcpy(g_console, Float(kFrustum), sizeof g_console);
    g_built = true;
}

// the frustum the frame is drawn with: the console's, its sides widened
void PutWideFrustum() {
    float widen = app::WidenFactor();
    if (!g_built || widen <= 1.001f || !(g_console[kRightTan] > 0)) return;
    float f[8];
    std::memcpy(f, g_console, sizeof f);
    float wide = g_console[kRightTan] * widen;
    f[kLeftRadius] = f[kRightRadius] = std::sqrt(1.0f + wide * wide);
    f[kLeftTan] = -wide;
    f[kRightTan] = wide;
    std::memcpy(Float(kFrustum), f, sizeof f);
    LOG_FIRST(4, "widescreen: the view frustum's tan %.4f is drawn as %.4f (x%.3f)", g_console[kRightTan], wide, widen);
}

void PutConsoleFrustum() {
    if (g_built) std::memcpy(Float(kFrustum), g_console, sizeof g_console);
}

// a build just ran: kept as the console's, and widened at once when the frame is being drawn
void Built() {
    KeepConsoleFrustum();
    if (g_drawing) PutWideFrustum();
}

}  // namespace

// 0x154854, the projection build's call to D3DDevice_SetTransform(D3DTS_PROJECTION, 0x22ACD0), after the copy to
// 0x271298: the matrix that is drawn with, widened. Back at 0x154859, once SetTransform has its copy.
void WideProjection(X86Context&, uint8_t*) {
    float* m00 = Float(kProjection);
    g_m00 = *m00;
    float widen = app::WidenFactor();
    if (widen > 1.001f) *m00 = g_m00 / widen;
}

void WideProjectionDone(X86Context&, uint8_t*) { *Float(kProjection) = g_m00; }

// 0x154914, just after the camera's frustum build (0x154310)
void WideFrustum(X86Context&, uint8_t*) { Built(); }

// 0x155623, after 0x154310 when edi (the call before it) is not negative; reached past it as well
void WideFrustumSet(X86Context& ctx, uint8_t*) {
    if (int32_t(ctx.edi) >= 0) Built();
}

// 0x621C5, the main loop about to draw a frame (BeginFrame 0x63780): from here the frustum is widened
void WideDrawBegin(X86Context&, uint8_t*) {
    if (g_built && !g_drawing) KeepConsoleFrustum();  // the planes as the update left them, the console's
    g_drawing = true;
    PutWideFrustum();
}

// 0x621DD, the frame drawn (or not begun): the console's frustum again for the game's update
void WideDrawEnd(X86Context&, uint8_t*) {
    g_drawing = false;
    PutConsoleFrustum();
}
