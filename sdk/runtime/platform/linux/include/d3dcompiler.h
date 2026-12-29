// Native Linux build: ID3DBlob for the shader cache, and Direct3D's compiler, which Linux has none of (the Vulkan
// renderer's shaders go through DXC, gpu/spirv.cpp)
#pragma once
#include <windows.h>
#include <d3dcommon.h>

#include <cstddef>

#define D3DCOMPILE_OPTIMIZATION_LEVEL1 0

HRESULT D3DCreateBlob(SIZE_T size, ID3DBlob** blob);
inline HRESULT D3DCompile(const void*, SIZE_T, const char*, const void*, void*, const char*, const char*, UINT, UINT,
                          ID3DBlob** code, ID3DBlob** errors) {
    if (code) *code = nullptr;
    if (errors) *errors = nullptr;
    return E_NOTIMPL;
}
