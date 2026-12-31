// Native Linux build: _wfopen, in every file of the runtime (XbeRecompLinux.cmake), as on Windows <cstdio> has it
#pragma once
#include <cstdio>
#include <string>

namespace win32compat {
std::string Utf8(const wchar_t* w);
}

inline FILE* _wfopen(const wchar_t* path, const wchar_t* mode) {
    return std::fopen(win32compat::Utf8(path).c_str(), win32compat::Utf8(mode).c_str());
}
// std::filesystem::path::c_str() is narrow on Linux
inline FILE* _wfopen(const char* path, const wchar_t* mode) { return std::fopen(path, win32compat::Utf8(mode).c_str()); }
