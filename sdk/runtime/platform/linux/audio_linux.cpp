// Native Linux build: mixer output through SDL (PipeWire, PulseAudio or ALSA, as it finds them), in place of
// audio/xaudio2.cpp
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

#include "app/app.h"
#include "audio/audio.h"
#include "audio/downmix.h"
#include "audio/sub_filter.h"
#include "core/log.h"

namespace audio {

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kSub = 3;      // its channel
constexpr uint32_t kFrames = 32;  // a step, the console's own
constexpr uint32_t kSteps = 3;    // handed to SDL at once
constexpr uint32_t kBlock = kFrames * kSteps;
constexpr uint32_t kLeastAhead = kRate * 30 / 1000, kMostAhead = kRate / 10;  // frames kept queued
constexpr uint32_t kMoreAhead = kRate / 100;
constexpr auto kSettle = std::chrono::minutes(2);

std::atomic<bool> g_surround{false};
std::atomic<bool> g_mono{false};
std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<bool> g_mode_changed{false};
std::atomic<bool> g_paused{false};

int64_t FramesSince(Clock::time_point t) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t).count() * kRate / 1000000;
}

struct Output {
    SDL_AudioStream* stream = nullptr;
    uint32_t channels = 2;  // of what goes to SDL: the 5.1 mix whole, or its front pair
};

Output Open() {
    Output out;
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "game");
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return out;
    // SDL gives PulseAudio's server no more than this ahead: with 512 a busy PC was late for some, 3 ms cut out of the
    // sound each time. The environment variable SDL_AUDIO_DEVICE_SAMPLE_FRAMES overrides it
    const char* server = SDL_GetCurrentAudioDriver();
    bool pulse = server && !SDL_strcmp(server, "pulseaudio");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, pulse ? "1536" : "512");
    SDL_AudioSpec device{};
    SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, nullptr);
    uint32_t mode = g_mode;
    bool six = device.channels >= 6;
    g_surround = mode == kOutputSurround || (mode == kOutputAuto && six);
    g_mono = mode == kOutputMono;
    // a 5.1 mix on a device without 5.1 speakers is mixed down as well
    out.channels = g_surround && six ? kChannels : 2;
    SDL_AudioSpec spec{SDL_AUDIO_F32, int(out.channels), int(kRate)};  // SDL's 5.1 has the bins' order
    out.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!out.stream) return out;
    const char* driver = SDL_GetCurrentAudioDriver();
    LOGR("audio: %s output through %s, %d device channels", g_mono ? "mono" : g_surround ? "5.1" : "stereo",
         driver ? driver : "?", device.channels);
    SDL_ResumeAudioStreamDevice(out.stream);
    return out;
}

// the mix, a step at a time, as the device's speakers get it
class Mixer {
public:
    explicit Mixer(const std::function<void(float*, uint32_t)>& render) : render_(render) {}

    const float* Block(uint32_t channels) {
        for (uint32_t at = 0; at < kBlock; at += kFrames) render_(&mix_[at * kChannels], kFrames);
        for (uint32_t i = 0; i < kBlock; i++) {
            float* speakers = &mix_[i * kChannels];
            float& sub = speakers[kSub];
            if (app::Get().sub_lowpass) sub = sub_filter_.Run(sub);
            sub = CutAtFullScale(sub);
            if (channels == kChannels) continue;
            FrontPair pair = Downmix(speakers, g_mono);
            mix_[i * 2] = pair.left;
            mix_[i * 2 + 1] = pair.right;
        }
        return mix_;
    }

private:
    const std::function<void(float*, uint32_t)>& render_;
    SubFilter sub_filter_;
    float mix_[kBlock * kChannels];
};

// with no device the mix still runs at its rate for a second, so the title's sounds play out and end
void RenderUnheard(Mixer& mixer) {
    auto start = Clock::now();
    for (uint32_t done = 0; done < kRate;) {
        for (; done < kRate && done < FramesSince(start) && !g_paused; done += kBlock) mixer.Block(2);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (g_paused) start = Clock::now(), done = 0;
    }
}

// until the device goes, or the setting asks for another
void Pump(Output& out, Mixer& mixer) {
    uint32_t ahead = kLeastAhead, last = 0, least = kMostAhead;
    bool full = false, paused = false;
    auto drop = Clock::now(), changed = drop;
    const int frame = int(out.channels * sizeof(float));
    while (!g_mode_changed.exchange(false)) {
        if (g_paused != paused) {
            paused = g_paused;
            if (paused) SDL_PauseAudioStreamDevice(out.stream);
            else SDL_ResumeAudioStreamDevice(out.stream);
            drop = Clock::now();
        }
        if (paused) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }
        int bytes = SDL_GetAudioStreamQueued(out.stream);
        if (bytes < 0) return;
        uint32_t queued = uint32_t(bytes / frame);
        auto now = Clock::now();
        if (queued < last) drop = now, least = std::min(least, queued);
        last = queued;
        g_queue_ms = queued * 1000 / kRate;
        if (queued >= ahead) full = true;
        // SDL moves a stream whose device went to the new default one by itself; one that takes nothing at all is lost
        if (full && now - drop > std::chrono::seconds(2)) return;
        if (full && !queued) {
            // it ran dry: that much more queued from now on, given back after a while without
            g_starved++;
            full = false;
            if (ahead < kMostAhead) ahead += kMoreAhead;
            least = ahead;
            changed = now;
            LOGR("audio: output starved, queueing %u ms", ahead * 1000 / kRate);
        } else if (now - changed > kSettle) {
            if (least > kMoreAhead && ahead > kLeastAhead) ahead -= kMoreAhead;
            least = ahead;
            changed = now;
        }
        // the queue refills at the rate it plays, so the title's changes are heard in even steps
        int64_t wanted = std::min<int64_t>(ahead + FramesSince(drop), ahead + kRate / 20);
        if (queued < wanted) {
            SDL_PutAudioStreamData(out.stream, mixer.Block(out.channels), int(kBlock) * frame);
            last += kBlock;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

}  // namespace

bool IsSurround() { return g_surround; }
bool IsMono() { return g_mono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) g_mode_changed = true;
}

void SetPaused(bool paused) { g_paused = paused; }

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::promise<void> opened;
    std::future<void> known = opened.get_future();
    std::thread([render, opened = std::move(opened)]() mutable {
        pthread_setname_np(pthread_self(), "audio");
        SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
        g_mode_changed = false;
        Output out = Open();
        opened.set_value();
        if (!out.stream) LOGE("audio: no output device, no sound: %s", SDL_GetError());
        Mixer mixer(render);
        for (;;) {
            if (out.stream) {
                Pump(out, mixer);
                SDL_DestroyAudioStream(out.stream);
                LOGR("audio: opening the output again");
            } else {
                RenderUnheard(mixer);
            }
            out = Open();
        }
    }).detach();
    known.wait();
}

}  // namespace audio
