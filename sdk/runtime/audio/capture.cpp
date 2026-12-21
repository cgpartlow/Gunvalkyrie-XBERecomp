#include "audio/capture.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "app/app.h"
#include "audio/audio.h"
#include "core/log.h"

namespace audio::capture {
namespace {

namespace fs = std::filesystem;

constexpr float kCentreFold = 0.707f;  // as the stereo output folds them (audio/xaudio2.cpp)
constexpr float kBackFold = 0.707f;
constexpr uint32_t kBinChannels = 5;
constexpr uint32_t kHeaderUpdate = kRate / 2;  // frames between rewrites of the sizes, so a closed game leaves a file
                                                // that reads to within half a second

// one WAV file of 32 bit float frames: WAVE_FORMAT_EXTENSIBLE with the speaker mask (0, none, for the bins)
struct Wav {
    std::FILE* f = nullptr;
    uint32_t channels = 0;
    uint64_t frames = 0, frames_at_header = 0;

    bool Open(const fs::path& path, uint32_t n, uint32_t mask) {
        f = std::fopen(path.string().c_str(), "wb");
        if (!f) return false;
        channels = n;
        frames = frames_at_header = 0;
        uint8_t h[68] = {};
        auto put16 = [&](size_t at, uint32_t v) { h[at] = uint8_t(v), h[at + 1] = uint8_t(v >> 8); };
        auto put32 = [&](size_t at, uint32_t v) { put16(at, v & 0xFFFF), put16(at + 2, v >> 16); };
        std::memcpy(h, "RIFF", 4);
        std::memcpy(h + 8, "WAVEfmt ", 8);
        put32(16, 40);       // the fmt chunk's size
        put16(20, 0xFFFE);   // WAVE_FORMAT_EXTENSIBLE
        put16(22, n);
        put32(24, kRate);
        put32(28, kRate * n * 4);
        put16(32, n * 4);
        put16(34, 32);
        put16(36, 22);       // the extension's size
        put16(38, 32);       // valid bits
        put32(40, mask);
        // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT
        static const uint8_t kFloat[16] = {3, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71};
        std::memcpy(h + 44, kFloat, 16);
        std::memcpy(h + 60, "data", 4);
        std::fwrite(h, 1, sizeof h, f);
        Sizes();
        return true;
    }
    // the RIFF and data sizes for what is written so far
    void Sizes() {
        uint32_t data = uint32_t(std::min<uint64_t>(frames * channels * 4, 0xFFFFFFFFull - 68));
        uint32_t riff = data + 60;
        long at = std::ftell(f);
        std::fseek(f, 4, SEEK_SET);
        std::fwrite(&riff, 4, 1, f);  // little endian, as the PC is
        std::fseek(f, 64, SEEK_SET);
        std::fwrite(&data, 4, 1, f);
        std::fseek(f, at, SEEK_SET);
        std::fflush(f);
        frames_at_header = frames;
    }
    void Write(const float* x, uint32_t n) {
        if (!f) return;
        std::fwrite(x, sizeof(float), size_t(n) * channels, f);
        frames += n;
        if (frames - frames_at_header >= kHeaderUpdate) Sizes();
    }
    void Close() {
        if (!f) return;
        Sizes();
        std::fclose(f);
        f = nullptr;
    }
};

std::atomic<bool> g_want{false};
std::atomic<bool> g_on{false};  // the files are open
bool g_asked = false;           // the command line was read
Wav g_speakers, g_stereo, g_bins;
std::vector<float> g_fold;

bool AskedAtStart() {
    if (const char* e = std::getenv("XBE_CAPTURE_AUDIO")) return *e && *e != '0';
#ifdef _WIN32
    return std::wcsstr(GetCommandLineW(), L"--capture-audio") != nullptr;
#else
    return false;
#endif
}

// the audio thread: the files opened or finished as asked
void Follow() {
    if (!g_asked) {
        g_asked = true;
        if (AskedAtStart()) g_want = true;
    }
    bool want = g_want.load();
    if (want == g_on.load()) return;
    if (!want) {
        g_speakers.Close();
        g_stereo.Close();
        g_bins.Close();
        g_on = false;
        LOGR("audio: capture finished (%.1f s)", double(g_speakers.frames) / kRate);
        return;
    }
    std::error_code ec;
    fs::path dir = app::ExeDir() / "capture";
    fs::create_directories(dir, ec);
    std::time_t now = std::time(nullptr);
    char stamp[16];
    std::strftime(stamp, sizeof stamp, "%H%M%S", std::localtime(&now));
    std::string base = (dir / stamp).string();
    constexpr uint32_t k51 = 0x3F;  // front left, front right, centre, low frequency, back left, back right
    constexpr uint32_t kStereo = 0x3;
    bool ok = g_speakers.Open(base + "_speakers.wav", kChannels, k51) && g_stereo.Open(base + "_stereo.wav", 2, kStereo) &&
              g_bins.Open(base + "_bins.wav", kBinChannels, 0);
    if (!ok) {
        g_speakers.Close();
        g_stereo.Close();
        g_bins.Close();
        g_want = false;
        LOGW("audio: capture files cannot be written in %s", dir.string().c_str());
        return;
    }
    g_on = true;
    LOGR("audio: capturing to %s_speakers.wav, _stereo.wav and _bins.wav", base.c_str());
}

}  // namespace

void Toggle() { g_want = !g_want.load(); }
void Set(bool on) { g_want = on; }
bool On() { return g_want.load(); }

void Bins(const float* bins, uint32_t stride, uint32_t first, uint32_t count, uint32_t frames) {
    Follow();
    if (!g_on) return;
    static std::vector<float> x;
    x.assign(size_t(frames) * kBinChannels, 0.0f);
    uint32_t n = std::min(count, kBinChannels);
    for (uint32_t i = 0; i < frames; i++)
        for (uint32_t c = 0; c < n; c++) x[size_t(i) * kBinChannels + c] = bins[size_t(i) * stride + first + c];
    g_bins.Write(x.data(), frames);
}

// after Bins in the same block, which opened or finished the files
void Speakers(const float* six, uint32_t frames) {
    if (!g_on) return;
    g_speakers.Write(six, frames);
    g_fold.resize(size_t(frames) * 2);
    for (uint32_t i = 0; i < frames; i++) {
        const float* s = six + size_t(i) * kChannels;
        g_fold[size_t(i) * 2] = s[0] + kCentreFold * s[2] + kBackFold * s[4];
        g_fold[size_t(i) * 2 + 1] = s[1] + kCentreFold * s[2] + kBackFold * s[5];
    }
    g_stereo.Write(g_fold.data(), frames);
}

}  // namespace audio::capture
