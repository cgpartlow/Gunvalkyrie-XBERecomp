#include "audio/hrtf.h"

#include <atomic>
#include <cmath>
#include <complex>

#include "core/log.h"

namespace audio::hrtf {
namespace {

constexpr int kEntry = 32;  // bytes: 31 taps, then the delay

Filter g_filters[kPairs * 2];  // id = pair * 2 + (on the left)
std::atomic<bool> g_loaded{false};

// the voice processor's 8 bit float tap (hrtf.h)
float Tap(uint8_t b) {
    int e = (b >> 4) & 7, m = b & 15;
    int v = e ? (16 + m) << (e - 1) : m;
    return float(b & 0x80 ? -v : v) / 2048.0f;
}

// an ear's level in a band, from its taps' response (root mean square over the band, 48 kHz)
float BandLevel(const float* taps, float lo, float hi) {
    constexpr int kPoints = 64;
    double sum = 0;
    int n = 0;
    for (int i = 0; i < kPoints; i++) {
        double f = lo + (hi - lo) * (i + 0.5) / kPoints;
        std::complex<double> h = 0;
        for (int k = 0; k < kTaps; k++) h += double(taps[k]) * std::polar(1.0, -2 * 3.14159265358979 * f / 48000 * k);
        sum += std::norm(h);
        n++;
    }
    return float(std::sqrt(sum / n));
}

}  // namespace

bool Load(const uint8_t* table) {
    g_loaded = false;
    if (!table) return false;
    Filter far_near[kPairs][2];
    int delays[kPairs];
    for (int p = 0; p < kPairs; p++) {
        const uint8_t* far = table + p * 2 * kEntry;
        const uint8_t* near = far + kEntry;
        for (int k = 0; k < kTaps; k++) {
            far_near[p][0].left[k] = Tap(far[k]);
            far_near[p][1].left[k] = Tap(near[k]);
        }
        delays[p] = far[kTaps];
        if (near[kTaps] != 0 || delays[p] > kMaxDelay) {
            LOGW("hrtf: the title's table fails its checks (pair %d delays %u and %u): 3D voices by delay alone", p,
                 far[kTaps], near[kTaps]);
            return false;
        }
    }
    // 180 and 0 degrees (the first and last pairs): both ears alike
    for (int p : {0, kPairs - 1}) {
        for (int k = 0; k < kTaps; k++) {
            if (far_near[p][0].left[k] != far_near[p][1].left[k] || delays[p] != 0) {
                LOGW("hrtf: the title's table fails its checks (pair %d not alike): 3D voices by delay alone", p);
                return false;
            }
        }
    }
    // the sides (45 to 135 degrees): the near ear the louder in the bass, the middle and the treble
    int quieter = 0, bands = 0;
    for (int p = 15; p <= 45; p++) {
        for (auto [lo, hi] : {std::pair{100.0f, 1000.0f}, {1000.0f, 4000.0f}, {4000.0f, 12000.0f}}) {
            bands++;
            if (BandLevel(far_near[p][1].left, lo, hi) < BandLevel(far_near[p][0].left, lo, hi)) quieter++;
        }
    }
    if (quieter > bands / 20) {
        LOGW("hrtf: the title's table fails its checks (the near ear quieter in %d of %d bands): 3D voices by delay alone",
             quieter, bands);
        return false;
    }
    for (int p = 0; p < kPairs; p++) {
        Filter& right = g_filters[p * 2];     // the sound on the right: the left ear far
        Filter& left = g_filters[p * 2 + 1];  // on the left: the right ear far
        for (int k = 0; k < kTaps; k++) {
            right.left[k] = left.right[k] = far_near[p][0].left[k];
            right.right[k] = left.left[k] = far_near[p][1].left[k];
        }
        right.delay = delays[p];
        left.delay = -delays[p];
    }
    g_loaded = true;
    LOGR("hrtf: the title's filters loaded (%d pairs, far ear delays up to %d samples)", kPairs, [&] {
        int most = 0;
        for (int d : delays) most = d > most ? d : most;
        return most;
    }());
    return true;
}

bool Loaded() { return g_loaded.load(); }

int Pick(float azimuth, bool surround) {
    if (!std::isfinite(azimuth)) azimuth = 0;
    int a = int(std::fabs(azimuth) + 1.5f) / 3 * 3;  // 0x192399: truncated, then a step of 3
    if (surround && a > 90) a = 180 - a;
    if (a > 180) a = 0;
    int pair = (180 - a) / 3;
    return pair * 2 + (azimuth < 0 ? 1 : 0);
}

const Filter& Get(int id) {
    if (id < 0 || id >= kPairs * 2) id = (kPairs - 1) * 2;
    return g_filters[id];
}

}  // namespace audio::hrtf
