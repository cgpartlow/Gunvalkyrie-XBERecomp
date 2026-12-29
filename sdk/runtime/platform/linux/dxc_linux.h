#pragma once
// Native Linux build: Microsoft's shader compiler as its Linux library, libdxcompiler.so in lib beside the executable
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace linuxhost {
// HLSL compiled with these arguments; false with the compiler's errors
bool CompileDxc(const std::string& src, const wchar_t* const* args, size_t n, std::vector<uint8_t>& out, std::string& errors);
}  // namespace linuxhost
