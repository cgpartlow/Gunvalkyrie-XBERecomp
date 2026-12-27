// fetch.h, on WinINet and Windows' own SHA-256
#include "common/fetch.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <wininet.h>

#include <cstdio>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "wininet.lib")

namespace gv {

bool Fetch(const wchar_t* address, std::vector<uint8_t>& out, const std::atomic<bool>& cancelled,
           const std::function<void(size_t)>& progress, uint32_t timeout_ms) {
    out.clear();
    HINTERNET net = InternetOpenW(L"Gunvalkyrie-XBERecomp", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!net) return false;
    if (DWORD ms = timeout_ms)
        for (DWORD option : {INTERNET_OPTION_CONNECT_TIMEOUT, INTERNET_OPTION_SEND_TIMEOUT, INTERNET_OPTION_RECEIVE_TIMEOUT})
            InternetSetOptionW(net, option, &ms, sizeof ms);
    HINTERNET url = InternetOpenUrlW(net, address, nullptr, 0,
                                     INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE |
                                         INTERNET_FLAG_NO_UI | INTERNET_FLAG_NO_COOKIES, 0);
    DWORD status = 0, size = sizeof status, length = 0;
    bool ok = url && HttpQueryInfoW(url, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status, &size, nullptr) &&
              status == 200;
    size = sizeof length;
    if (!ok || !HttpQueryInfoW(url, HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER, &length, &size, nullptr)) length = 0;
    std::vector<uint8_t> chunk(65536);
    DWORD got = 0;
    while (ok && !cancelled) {
        if (!InternetReadFile(url, chunk.data(), DWORD(chunk.size()), &got)) ok = false;
        else if (got == 0) break;
        else {
            out.insert(out.end(), chunk.begin(), chunk.begin() + got);
            if (progress) progress(out.size());
        }
    }
    if (url) InternetCloseHandle(url);
    InternetCloseHandle(net);
    return ok && !cancelled && (!length || out.size() == length);
}

std::string Sha256(const std::vector<uint8_t>& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    uint8_t digest[32] = {};
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
              BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(hash, const_cast<PUCHAR>(data.data()), ULONG(data.size()), 0) == 0 &&
              BCryptFinishHash(hash, digest, sizeof digest, 0) == 0;
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return {};
    char hex[65];
    for (int i = 0; i < 32; i++) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return hex;
}

}  // namespace gv
