#pragma once
#include <dxgiformat.h>

#include <cstdint>
#include <unordered_set>
#include <vector>

namespace gpu {

// what every backend keeps of a console surface it draws into: its console and host size and format, what the CPU
// saw of it
struct TargetBase {
    bool depth = false;
    uint32_t gw = 0, gh = 0, w = 0, h = 0;
    uint32_t data = 0, bytes = 0;
    uint64_t epoch = 0, sig = 0;  // last lock seen, guest memory as last matched
    bool drawn = false;           // the GPU wrote it since the last readback
    uint64_t written = 0;         // the renderer's write count when last drawn or cleared
    float wscale = 0;  // a depth target's zparams.x from the last w buffer draw that wrote it, 0 when none has
    bool program_depth = false;   // only vertex programs wrote its depth since the clear
    std::unordered_set<uint64_t> program_meshes;  // Assembled::mesh of draws whose depth came from programs
    std::vector<uint8_t> read;    // what Sync left in guest memory
    DXGI_FORMAT fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
    float range = 1;         // colour held divided by it until the hooks resolve the target
    uint64_t tag = ~0ull;    // the hooks'
    // a widened camera drew a reflection into it since its last clear (fit::Scale::reflection): it holds the frame's
    // wide view, and reads through the console's projection are squeezed across (DrawConstants::wideread)
    bool wide_reflection = false;
    // kept at the console's size (TexelPass): the title draws it only by texel passes
    bool native = false;
    uint64_t present = 0, present_before = 0;  // the title's frames that last drew into it (MayLeaveOut)
};

// Each draw into t, the title's frame numbered present, its screen gw x gh: whether one whose pipeline isn't made yet
// may be left out (Settings::async_shaders). Not when the title may draw t this once and read it from then on
// (Naglfar's Pit's reflection, drawn as the stage loads, stayed black): a picture smaller than the scene that it was
// not drawing in the last few frames
inline bool MayLeaveOut(TargetBase& t, uint64_t present, uint32_t gw, uint32_t gh) {
    if (t.present != present) {
        t.present_before = t.present;
        t.present = present;
    }
    bool scene = t.gw * 4 >= gw * 3 && t.gh * 4 >= gh * 3;
    return scene || (t.present_before && present - t.present_before <= 4);
}

// A picture the title drew some time ago and may still read, as that reflection: kept at its size when the render
// scale or MSAA changes, as the title would not draw it again
inline bool DrawnBefore(const TargetBase& t, uint64_t present, uint32_t gw, uint32_t gh) {
    bool scene = t.gw * 4 >= gw * 3 && t.gh * 4 >= gh * 3;
    return !t.depth && !scene && t.present && present - t.present > 4;
}

}  // namespace gpu
