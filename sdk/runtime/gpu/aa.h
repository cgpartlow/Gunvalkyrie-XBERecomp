#pragma once
// Anti-aliasing over the finished frame, at the size it was rendered, before it is scaled to the window: FXAA (one
// pass) or SMAA 1x (three: edges, blending weights, blending). The console drew without any, the game's own frames
// and these passes only meet in the last blit.
#include <cstdint>

#include "gpu/ext.h"

namespace gpu {

enum class AntiAliasing : uint32_t { Off = 0, Fxaa = 1, Smaa = 2 };

// the passes as another renderer runs them (vulkan.cpp): their HLSL (b1 the frame's size as SMAA_RT_METRICS, t0 to t2
// the images, s0 linear and s1 point, clamped), and SMAA's lookup images
namespace aa {
const char* FxaaSource();               // entry "fxaa", out BGRA8
const char* SmaaSource(int pass);       // 0 "edges" (out RG8), 1 "weights" (RGBA8, from edges, area, search), 2 "blend"
struct Lookup {
    const unsigned char* bytes;
    uint32_t w, h, bpp;                 // area: RG8 (bpp 2), search: R8 (bpp 1)
};
Lookup AreaLookup();
Lookup SearchLookup();
const char* ModeName(uint32_t mode);
}  // namespace aa

// what PostAA needs of the Direct3D 12 renderer
class PassContext {
public:
    virtual ID3D12Device* Device() = 0;
    virtual ID3D12GraphicsCommandList* List() = 0;
    virtual void Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES& cur, D3D12_RESOURCE_STATES want) = 0;
    virtual void Release(Microsoft::WRL::ComPtr<ID3D12Resource> r) = 0;  // once the GPU is past this frame
    // a full screen pass: hlsl holds vs and entry, src is t0 to t2, p is b1, blend >= 0 blends by that factor; false
    // when its pipeline could not be made, and nothing was drawn
    virtual bool Pass(const char* hlsl, const char* entry, DXGI_FORMAT rtv, D3D12_CPU_DESCRIPTOR_HANDLE rh, uint32_t w,
                      uint32_t h, ID3D12Resource* const src[3], const DXGI_FORMAT fmt[3], const float p[8],
                      float blend) = 0;
};

class PostAA {
public:
    // src (w x h, a shader resource) anti-aliased into a texture of the same size kept here, which is returned as a
    // shader resource with its format in fmt; src itself when the mode is off or its passes could not be made
    ID3D12Resource* Apply(PassContext& c, ID3D12Resource* src, DXGI_FORMAT& fmt, uint32_t w, uint32_t h, uint32_t mode);

private:
    struct Image {
        Microsoft::WRL::ComPtr<ID3D12Resource> res;
        D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    };
    bool EnsureTargets(PassContext& c, uint32_t w, uint32_t h);
    bool EnsureLookups(PassContext& c);
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv(uint32_t i) const;
    ID3D12Resource* Fxaa(PassContext& c, ID3D12Resource* src, DXGI_FORMAT fmt, uint32_t w, uint32_t h);
    ID3D12Resource* Smaa(PassContext& c, ID3D12Resource* src, DXGI_FORMAT fmt, uint32_t w, uint32_t h);

    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv_heap_;  // views of edges_, weights_ and out_, in that order
    uint32_t rtv_inc_ = 0;
    uint32_t w_ = 0, h_ = 0;
    Image edges_, weights_, out_;          // at the frame's size
    Image area_, search_;                  // SMAA's lookup textures
    Microsoft::WRL::ComPtr<ID3D12Resource> upload_;  // their bytes, kept for the copy the frame's list records
    bool fxaa_failed_ = false, smaa_failed_ = false, lookups_failed_ = false;
    uint32_t logged_mode_ = ~0u;
};

}  // namespace gpu
