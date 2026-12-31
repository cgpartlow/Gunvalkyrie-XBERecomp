// Native Linux build: dxc_linux.h. Apart from the rest, as DXC's headers bring their own stand-ins for Windows' types
#define __EMULATE_UUID 1
#include <dxc/WinAdapter.h>
#include <dxc/dxcapi.h>
#include <dlfcn.h>

#include <filesystem>

#include "core/log.h"
#include "platform/linux/dxc_linux.h"

namespace app {
std::filesystem::path ExeDir();
}

namespace linuxhost {

namespace {
DxcCreateInstanceProc Dxc() {
    static DxcCreateInstanceProc create = [] {
        // libdxil.so, which only signs Direct3D's own bytecode, is not needed for SPIR-V
        std::filesystem::path own = app::ExeDir() / "lib" / "libdxcompiler.so";
        void* m = dlopen(own.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!m) m = dlopen("libdxcompiler.so", RTLD_NOW | RTLD_LOCAL);
        if (!m) LOGE("shaders: libdxcompiler.so did not load: %s", dlerror());
        return m ? reinterpret_cast<DxcCreateInstanceProc>(dlsym(m, "DxcCreateInstance")) : nullptr;
    }();
    return create;
}
}  // namespace

bool CompileDxc(const std::string& src, const wchar_t* const* args, size_t n, std::vector<uint8_t>& out, std::string& errors) {
    // a compiler is not to be shared between threads: one per build thread, never given back
    thread_local IDxcCompiler3* compiler = nullptr;
    if (!compiler && (!Dxc() || FAILED(Dxc()(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))) {
        errors = "libdxcompiler.so not found";
        return false;
    }
    DxcBuffer buf{src.data(), src.size(), DXC_CP_UTF8};
    CComPtr<IDxcResult> result;
    HRESULT status = E_FAIL;
    HRESULT hr = compiler->Compile(&buf, const_cast<LPCWSTR*>(args), UINT32(n), nullptr, IID_PPV_ARGS(&result));
    if (SUCCEEDED(hr) && result) result->GetStatus(&status);
    if (FAILED(status)) {
        CComPtr<IDxcBlobUtf8> err;
        if (result) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&err), nullptr);
        errors = err && err->GetStringLength() ? err->GetStringPointer() : "no compiler output";
        return false;
    }
    CComPtr<IDxcBlob> spirv;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&spirv), nullptr);
    if (!spirv || !spirv->GetBufferSize()) {
        errors = "no SPIR-V out";
        return false;
    }
    const uint8_t* p = static_cast<const uint8_t*>(spirv->GetBufferPointer());
    out.assign(p, p + spirv->GetBufferSize());
    return true;
}

}  // namespace linuxhost
