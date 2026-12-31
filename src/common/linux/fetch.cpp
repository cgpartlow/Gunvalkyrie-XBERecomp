// Native Linux build: fetch.h on the system's libcurl, found as it is first asked for, so that the game starts without
// one. It brings its own certificates and the desktop's proxy variables. SHA-256 is worked out here
#include "common/fetch.h"

#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "platform/linux/include/wide_files.h"

namespace gv {

namespace {

// the few of <curl/curl.h>'s names this takes; their numbers never change
enum : int {
    kUrl = 10002, kWriteData = 10001, kUserAgent = 10018, kProgressData = 10057, kErrorText = 10010, kWriteFunction = 20011,
    kProgressFunction = 20219, kLowSpeedLimit = 19, kLowSpeedTime = 20, kNoProgress = 43, kFollowLocation = 52,
    kNoSignal = 99, kConnectTimeoutMs = 156, kProtocols = 181, kRedirectProtocols = 182,
};
constexpr int kResponseCode = 0x200002, kContentLength = 0x60000F;
constexpr long kHttps = 2;

struct Curl {
    int (*global_init)(long) = nullptr;
    void* (*easy_init)() = nullptr;
    int (*setopt)(void*, int, ...) = nullptr;
    int (*perform)(void*) = nullptr;
    int (*getinfo)(void*, int, ...) = nullptr;
    void (*cleanup)(void*) = nullptr;
    bool ready = false;

    Curl() {
        void* lib = nullptr;
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl-nss.so.4"})
            if (!lib) lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        auto find = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(lib ? dlsym(lib, name) : nullptr);
            return f != nullptr;
        };
        ready = find(global_init, "curl_global_init") && find(easy_init, "curl_easy_init") &&
                find(setopt, "curl_easy_setopt") && find(perform, "curl_easy_perform") &&
                find(getinfo, "curl_easy_getinfo") && find(cleanup, "curl_easy_cleanup") && global_init(3) == 0;
        if (!ready) LOGW("downloads: libcurl was not found on this system");
    }
};

struct Transfer {
    std::vector<uint8_t>& out;
    const std::atomic<bool>& cancelled;
    const std::function<void(size_t)>& progress;
};

size_t Write(const char* data, size_t size, size_t count, void* to) {
    Transfer& t = *static_cast<Transfer*>(to);
    t.out.insert(t.out.end(), data, data + size * count);
    if (t.progress) t.progress(t.out.size());
    return size * count;
}

// about once a second whatever comes: a stop is noticed while nothing does
int Alive(void* to, int64_t, int64_t, int64_t, int64_t) { return static_cast<Transfer*>(to)->cancelled ? 1 : 0; }

}  // namespace

bool Fetch(const wchar_t* address, std::vector<uint8_t>& out, const std::atomic<bool>& cancelled,
           const std::function<void(size_t)>& progress, uint32_t timeout_ms) {
    out.clear();
    static const Curl curl;
    void* c = curl.ready ? curl.easy_init() : nullptr;
    if (!c) return false;
    std::string url = win32compat::Utf8(address);
    Transfer transfer{out, cancelled, progress};
    char error[256] = "";
    curl.setopt(c, kUrl, url.c_str());
    curl.setopt(c, kUserAgent, "Gunvalkyrie-XBERecomp");
    curl.setopt(c, kProtocols, kHttps);
    curl.setopt(c, kRedirectProtocols, kHttps);
    curl.setopt(c, kFollowLocation, 1L);
    curl.setopt(c, kNoSignal, 1L);
    curl.setopt(c, kErrorText, error);
    curl.setopt(c, kWriteFunction, Write);
    curl.setopt(c, kWriteData, &transfer);
    curl.setopt(c, kNoProgress, 0L);
    curl.setopt(c, kProgressFunction, Alive);
    curl.setopt(c, kProgressData, &transfer);
    curl.setopt(c, kConnectTimeoutMs, long(timeout_ms ? timeout_ms : 60000));
    curl.setopt(c, kLowSpeedLimit, 1L);  // given up when nothing came for as long
    curl.setopt(c, kLowSpeedTime, long(timeout_ms ? std::max(1u, timeout_ms / 1000) : 60));
    int result = curl.perform(c);
    long status = 0;
    int64_t length = -1;
    curl.getinfo(c, kResponseCode, &status);
    curl.getinfo(c, kContentLength, &length);
    curl.cleanup(c);
    if (cancelled) return false;
    if (result || status != 200) {
        LOGW("downloads: %s: %s (%d, status %ld)", url.c_str(), error, result, status);
        return false;
    }
    return length < 0 || out.size() == size_t(length);
}

std::string Sha256(const std::vector<uint8_t>& data) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
        0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
        0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
        0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
        0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
        0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    auto turn = [](uint32_t v, int n) { return v >> n | v << (32 - n); };
    auto block = [&](const uint8_t* p) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = uint32_t(p[i * 4]) << 24 | uint32_t(p[i * 4 + 1]) << 16 | uint32_t(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; i++) {
            uint32_t a = turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3;
            uint32_t b = turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10;
            w[i] = w[i - 16] + a + w[i - 7] + b;
        }
        uint32_t s[8];
        std::memcpy(s, h, sizeof s);
        for (int i = 0; i < 64; i++) {
            uint32_t a = s[7] + (turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
            uint32_t b = (turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            for (int j = 7; j > 0; j--) s[j] = s[j - 1];
            s[4] += a;
            s[0] = a + b;
        }
        for (int i = 0; i < 8; i++) h[i] += s[i];
    };
    size_t whole = data.size() / 64 * 64;
    for (size_t at = 0; at < whole; at += 64) block(&data[at]);
    // what is left, a 1 bit, zeros and the length in bits
    uint8_t end[128] = {};
    size_t left = data.size() - whole, size = left < 56 ? 64 : 128;
    if (left) std::memcpy(end, &data[whole], left);
    end[left] = 0x80;
    for (int i = 0; i < 8; i++) end[size - 1 - size_t(i)] = uint8_t(uint64_t(data.size()) * 8 >> (8 * i));
    for (size_t at = 0; at < size; at += 64) block(end + at);
    char hex[65];
    for (int i = 0; i < 8; i++) std::snprintf(hex + i * 8, 9, "%08x", h[i]);
    return hex;
}

}  // namespace gv
