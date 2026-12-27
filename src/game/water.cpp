// Naglfar's Pit's water: ripples without squares.
//
// The game keeps the pool's ripples as floats, 128 by 128 (0xFBA90 moves them on a frame, times 0.995), and writes them
// for the GPU as bytes, 128 plus the height (0xFBB80, a L8 texture). A combiner pass takes the differences of
// neighbouring bytes as du and dv, and the water bends what it shows by them through stage 3's bump matrix (0.4 on the
// diagonal, 0x22296C). Squares come from both ends of that:
//  - A splash is one texel set to -128 (0xFBE30), and ripples a texel or two long hardly travel in such a simulation.
//    They stay behind the ring as a grid of texels, up and down in turn.
//  - Whole numbers are enough for a splash, but as it dies away the heights are a step or none: a lone texel a step off
//    its neighbours shows as a diamond, coming and going until all round to flat.
//
// Here the heights written for the GPU (not the game's own) are smoothed over their neighbours, 1 2 1 each way, which
// takes the grid out and leaves waves of 8 texels and more nearly whole. They are written larger, by as much as the
// highest leaves room for in a byte, and the matrix is made smaller by the same: the water bends as much, in steps up
// to 64 times finer.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "cpu/x86_context.h"
#include "kernel/kernel.h"

namespace gv {
bool g_smooth_ripples = true;  // settings.toml smooth_ripples, DEBUG > WATER RIPPLES: false, as the game writes them
}  // namespace gv

namespace {
constexpr int kSize = 128;
constexpr uint32_t kRow = 0x210;          // bytes a row of heights, 4 more floats than kSize
constexpr uint32_t kFirst = 0x220;        // the first height: a row and 4 floats in
constexpr uint32_t kStrength = 0x22296C;  // 0.4
constexpr float kMost = 64.0f;            // times larger
constexpr float kRoom = 120.0f;           // of the 127 a byte has either way

using Heights = float[kSize][kSize];
float g_times = 1.0f;  // how much larger the heights in the texture are

int Edge(int i) { return std::clamp(i, 0, kSize - 1); }
}  // namespace

// 0xFCF96, the call of 0xFBB80: eax the texture's bytes, edx the heights. True goes on past the call (0xFCF9B)
bool WaterHeights(X86Context& ctx, uint8_t*) {
    g_times = 1.0f;
    if (!gv::g_smooth_ripples) return false;
    static Heights h, across;
    const uint8_t* from = static_cast<const uint8_t*>(::kernel::HostPtr(ctx.edx + kFirst));
    for (int y = 0; y < kSize; y++) {
        float row[kSize];
        std::memcpy(row, from + y * kRow, sizeof row);
        for (float& v : row) v = std::fmin(std::fmax(v, -128.0f), 127.0f);  // all a byte holds, as the game's
        for (int x = 0; x < kSize; x++) across[y][x] = (row[Edge(x - 1)] + 2 * row[x] + row[Edge(x + 1)]) / 4;
    }
    for (int y = 0; y < kSize; y++)
        for (int x = 0; x < kSize; x++) h[y][x] = (across[Edge(y - 1)][x] + 2 * across[y][x] + across[Edge(y + 1)][x]) / 4;
    // the highest, and the steepest over the two texels the pass may take a difference across
    float most = 0.0f;
    for (int y = 0; y < kSize; y++) {
        for (int x = 0; x < kSize; x++) {
            float v = h[y][x];
            most = std::max({most, std::fabs(v), std::fabs(v - h[y][Edge(x + 1)]), std::fabs(v - h[y][Edge(x + 2)]),
                             std::fabs(v - h[Edge(y + 1)][x]), std::fabs(v - h[Edge(y + 2)][x])});
        }
    }
    g_times = most * kMost > kRoom ? kRoom / most : kMost;
    uint8_t* to = static_cast<uint8_t*>(::kernel::HostPtr(ctx.eax));
    for (int y = 0; y < kSize; y++)
        for (int x = 0; x < kSize; x++) to[y * kSize + x] = uint8_t(std::lrint(h[y][x] * g_times + 128.0f));
    return true;
}

// 0xFC0EF, the water about to be drawn: edx the matrix for stage 3, whose first and last the game sets to the strength
// each frame (0xFD3B9, 0xFD3D1)
void WaterStrength(X86Context& ctx, uint8_t*) {
    if (g_times == 1.0f) return;
    float strength;
    uint32_t bits = ::kernel::R32(kStrength);
    std::memcpy(&strength, &bits, sizeof strength);
    strength /= g_times;
    std::memcpy(&bits, &strength, sizeof bits);
    ::kernel::W32(ctx.edx, bits);
    ::kernel::W32(ctx.edx + 12, bits);
}
