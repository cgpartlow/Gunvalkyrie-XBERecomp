#pragma once
// A file from the internet into memory, for the UI upscaler (ui_upscale.cpp) and the updater (update.cpp).
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gv {

// over HTTPS, through the system's proxy settings and its certificate checks, following redirects; false unless the
// server answered 200 and all of it came. progress gets the bytes so far; timeout_ms 0 is the system's own
bool Fetch(const wchar_t* address, std::vector<uint8_t>& out, const std::atomic<bool>& cancelled,
           const std::function<void(size_t)>& progress = {}, uint32_t timeout_ms = 0);
std::string Sha256(const std::vector<uint8_t>& data);  // in hex, lower case

}  // namespace gv
