#pragma once

#include <cstddef>
#include <cstdint>

// GameInfo::widens_3d: how a 4:3 title's draws onto a console screen sized target fit the wider frame. Its 3D is
// drawn wider (the title's own projection, widened); its screen space draws (HUD, menus, text, title art, made for
// 640 x 480) are kept 4:3 in the middle so they are not stretched, except a pass over the whole width that is
// untextured (a fade) or reads a render target (a screen effect): it covers the whole frame.
//
// Cutscenes the title letterboxes (bands drawn across the top and bottom of the screen over the 3D) are zoomed by
// the cutscene_zoom setting: the 3D and the passes across it grow about the middle so the picture between the bands
// fills the frame (fill), or so it is as wide as on the console with thinner bands (fit). Text stays as it is.
// D3D12Backend and the headless harness's reference renderer both take their draws' scale from here.
namespace gpu::fit {

// one draw, as the renderer sees it
struct Draw {
    bool screen = false;          // onto a console screen sized target, while the frame is widened
    bool pretransformed = false;  // screen space (FVF XYZRHW); else 3D, or a vertex program's
    bool program = false;         // a vertex program's: the title's own matrices, the console's 4:3 projection
    bool depth = false;           // ...tested against depth (3D, not a pass over the screen)
    bool wide_target = false;     // not the screen: a target of the screen's shape (the scene drawn for an effect)
    bool square_target = false;   // not the screen: a target of another shape (a reflection, read back through the
                                  // console's projection)
    bool wide_projection = false; // fixed function, through the widened camera projection (m11 / m00 is the
                                  // target's shape times WidenFactor, WideProjection)
    bool additive = false;        // blended onto what is there (destination factor one): it hides nothing
    bool textured = false;        // its pixel stage reads a texture (SampledStages)...
    bool target = false;          // ...that is a render target
    bool blend = false;
    bool known = false;           // its extent below could be read (a screen space draw's)
    float x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    bool bands = false;           // an untextured screen space draw of letterbox bands (Bands), counted for the frame
    float band_top = 0, band_bottom = 0;
};

// what to do with it: x and y scale about the target's middle (DrawConstants::scr x and z, added to 1), and when it
// is a picture across the screen, the sides outside it black over rows y0 to y1 (D3D12Backend::ClearSides).
// clip: the console's viewport and scissor move with the draw (a scissor, or a viewport short of the target); a
// viewport over the whole target clips at the target's own edges, so screen space draws moved past the 4:3 middle
// (the HUD's sides, src/game/hud.cpp) are not cut there.
// reflection: a widened camera's draw into a reflection target, drawn as wide as the frame's 3D. The renderer marks
// the target (Target::wide_reflection), and a draw that reads it back through the console's projection (the water's
// vertex program) has its reads squeezed across by 1 / WidenFactor about the middle (DrawConstants::wideread), so
// water past the 4:3 edge finds the reflection there.
struct Scale {
    float x = 0, y = 0;
    bool covers = false;
    float y0 = 0, y1 = 0;
    bool reflection = false;
};

// the projection's m11 over m00 is a widened camera's drawing into a w by h target (wide_projection): the target's
// own shape times WidenFactor. A title's camera sets m11 over m00 to its target's shape (GunValkyrie's: 640 over 480
// on the screen, 1 in its 64 x 64 water reflection) and the widening divides m00
bool WideProjection(float m00, float m11, float w, float h);

Scale ForDraw(const Draw& d, float w, float h);

// whether a screen space draw's vertices (xy pairs, stride bytes apart) are letterbox bands: each vertex at the left
// or right edge, and at the top or bottom edge or a band's inner edge. top: the top band's inner row, 0 for none;
// bottom: the bottom band's, 0 for none
bool Bands(const uint8_t* xy, size_t stride, uint32_t n, float w, float h, float& top, float& bottom);

// the end of a frame that drew onto the screen: a frame with bands of the same depth at the top and the bottom is a
// letterboxed cutscene, and the next is zoomed: at once when they are as deep as GameInfo::letterbox_rows, else once
// they have stayed that deep for a third of a second
void EndFrame();
// the 3D's zoom for this frame, 1 for none
float Zoom();

}  // namespace gpu::fit
