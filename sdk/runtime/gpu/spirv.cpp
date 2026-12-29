// HLSL to SPIR-V for the Vulkan renderer, with DXC beside the exe
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _WIN32
// IUnknown and IStream, which a lean windows.h leaves out
#include <objidl.h>
#include <dxcapi.h>
#else
#include "platform/linux/dxc_linux.h"
#endif
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstring>
#include <iterator>
#include <string>

#include "gpu/spirv.h"

using Microsoft::WRL::ComPtr;

namespace gpu {

namespace {

#ifdef _WIN32
DxcCreateInstanceProc Dxc() {
    static DxcCreateInstanceProc create = [] {
        HMODULE m = LoadLibraryW(L"dxcompiler.dll");
        auto proc = m ? reinterpret_cast<void*>(GetProcAddress(m, "DxcCreateInstance")) : nullptr;
        return reinterpret_cast<DxcCreateInstanceProc>(proc);
    }();
    return create;
}
#endif

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

}  // namespace

ComPtr<ID3DBlob> CompileSpirv(const std::string& src, const std::string& entry, const std::string& profile,
                              std::string& errors) {
#ifdef _WIN32
    // a compiler is not to be shared between threads: one per build thread
    thread_local ComPtr<IDxcCompiler3> compiler;
    if (!compiler && (!Dxc() || FAILED(Dxc()(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))) {
        errors = "dxcompiler.dll not found";
        return nullptr;
    }
#endif
    std::wstring target = Wide(profile);
    std::wstring main = Wide(entry);
    std::wstring textures = std::to_wstring(kSpirvTextureBinding);
    std::wstring samplers = std::to_wstring(kSpirvSamplerBinding);
    // HLSL 2018 reads vectors in && and ?: as the Direct3D compiler does; SV_Position.w in pixel shaders as 1 / w;
    // every module's entry point is main, whatever the HLSL calls it
    const wchar_t* args[] = {L"-spirv", L"-T", target.c_str(), L"-E", main.c_str(), L"-HV", L"2018",
                             L"-fspv-target-env=vulkan1.1", L"-fspv-entrypoint-name=main", L"-fvk-use-dx-position-w",
                             L"-fvk-b-shift", L"0", L"0", L"-fvk-t-shift", textures.c_str(), L"0",
                             L"-fvk-s-shift", samplers.c_str(), L"0"};
#ifndef _WIN32
    // DXC's own headers and DirectX's can't be in one file on Linux
    std::vector<uint8_t> out;
    if (!linuxhost::CompileDxc(src, args, std::size(args), out, errors)) return nullptr;
    ComPtr<ID3DBlob> code;
    if (FAILED(D3DCreateBlob(out.size(), &code))) return nullptr;
    std::memcpy(code->GetBufferPointer(), out.data(), out.size());
    return code;
#else
    DxcBuffer buf{src.data(), src.size(), DXC_CP_UTF8};
    ComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    HRESULT hr = compiler->Compile(&buf, args, UINT32(std::size(args)), nullptr, IID_PPV_ARGS(&result));
    if (SUCCEEDED(hr) && result) result->GetStatus(&status);
    if (FAILED(status)) {
        ComPtr<IDxcBlobUtf8> err;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&err), nullptr);
        errors = err && err->GetStringLength() ? err->GetStringPointer() : "no compiler output";
        return nullptr;
    }
    ComPtr<IDxcBlob> spirv;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&spirv), nullptr);
    ComPtr<ID3DBlob> code;
    if (!spirv || FAILED(D3DCreateBlob(spirv->GetBufferSize(), &code))) {
        errors = "no SPIR-V out";
        return nullptr;
    }
    std::memcpy(code->GetBufferPointer(), spirv->GetBufferPointer(), spirv->GetBufferSize());
    return code;
#endif
}

}  // namespace gpu
