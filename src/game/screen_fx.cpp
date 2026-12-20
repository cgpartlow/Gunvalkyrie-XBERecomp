// The Void's shimmer (Yggdrasill 2): a vertex the game never finishes writing.
//
// The stage draws its scene into a 512 x 384 target and puts it on the screen through a quad (FVF XYZRHW | DIFFUSE |
// SPECULAR | TEX2, 0x28 bytes a vertex, made at 0x63850 from the template at 0x204BF8) whose stage 1 reads the scene
// through bump env map, the offsets from a 128 x 128 X8L8V8U8 ripple map on stage 0 (signed, D3DTSS_COLORSIGN
// F0000000, the matrix about 1.4 texels and breathing). Stage 0's v scrolls: each frame 0x63E8B..0x63FEE locks the
// quad and writes v from s to s + 1 down it. For the last vertex (+0x78) it writes u = 1 to +0x90, then stores s + 1
// to +0x90 again (0x63FB9, 0x63FC3), never writing +0x94, so that vertex's u is s + 1 and its v is whatever the quad
// already held there. On the console and on Series X|S the effect looks right, so what it holds there is harmless;
// here it held 384 (the target's height), and the lower right triangle of the screen read the ripple map hundreds of
// times over: each pixel's offset at random, the scene broken into grain (capture 190716, draw d221). Where the 384
// comes from in this port is not found yet. Here the vertex gets what the rest of the quad says it should: u 1,
// v s + 1.
#include <cstdint>

#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xdk/hle.h"

// 0x63FC9, after the last vertex's misplaced v (eax the locked quad)
void VoidQuadFix(X86Context& ctx, uint8_t*) {
    uint32_t q = ctx.eax;
    if (!q || !mem::IsCommitted(q + 0x9C)) return;
    uint32_t v = ::kernel::R32(q + 0x90);  // s + 1, meant for +0x94
    ::kernel::W32(q + 0x94, v);
    ::kernel::W32(q + 0x90, 0x3F800000u);  // u 1
}
