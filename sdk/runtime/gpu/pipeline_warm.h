// The pipelines of pipelines.list (gpu/shader_warm.h) made ahead of their first use, on worker threads. The list is
// one for Direct3D 12 and Vulkan: a pipeline either of them needed is made ahead by both. From the Demon Stone port;
// here Vulkan's alone, d3d12.cpp has its own from before it (PipelineWarmThread), with the same keys.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3dcommon.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "gpu/backend_common.h"
#include "gpu/shader_warm.h"

namespace gpu {

// Pipeline: the renderer's, false when null (a ComPtr or a Vulkan handle)
template <class Pipeline>
class PipelineWarm {
public:
    // on the worker threads; null when it can't be made
    using Make = std::function<Pipeline(const PsoKey& k, ID3DBlob* vs, ID3DBlob* ps)>;
    enum class Found { None, Making, Taken };

    // samples: what screen sized targets have now. Once warm::Start has been called
    void Start(uint32_t samples, Make make);
    void Stop();  // before anything make uses goes
    // a pipeline a worker made (Taken), or is making: waited for with wait, else Making. None when the draw is to make
    // it, now claimed
    Found Take(uint64_t hash, Pipeline& pipeline, bool wait);
    // after Stop: the pipelines no draw took
    template <class F>
    void Drain(F&& f) {
        for (auto& [hash, pipeline] : ready_) f(pipeline);
        ready_.clear();
    }

    // the render thread: the recipe of a shader, by its source hash (warm's Record calls)
    void NoteRecipe(uint64_t shader, uint64_t recipe) { recipe_of_[shader] = recipe; }
    // A new pipeline as pipelines.list keeps it, to be made ahead of its first use from the next start on: its shaders
    // by recipe (the list outlives a runtime generating them differently), none when one has no recipe. The list
    // serves any MSAA setting: a draw to a screen sized target, the ones multisampled with MSAA on, is marked and gets
    // the setting's sample count at start
    std::optional<PsoKey> Listed(const PsoKey& k, bool screen) const;

private:
    static constexpr uint32_t kScreen = 0x100;  // in a listed key's samples: drawn to a screen sized target
    using Blob = Microsoft::WRL::ComPtr<ID3DBlob>;

    void Thread(std::vector<PsoKey> keys);
    void MakeAll(const std::vector<PsoKey>& keys, std::vector<PsoKey>& waiting, bool counted);
    bool MakeOne(const PsoKey& listed, bool& slow);
    Blob Shader(uint64_t hash);

    Make make_;
    std::unordered_map<uint64_t, uint64_t> recipe_of_;
    // known_ holds every key made or being made, by the worker threads or the draws, so none is made twice
    std::mutex lock_;
    std::condition_variable done_;
    std::unordered_map<uint64_t, Pipeline> ready_;
    std::unordered_set<uint64_t> known_, making_;
    std::unordered_map<uint64_t, Blob> blobs_;  // the workers' shaders, from the cache
    std::thread thread_;
    std::atomic<bool> stop_{false};
};

template <class Pipeline>
std::optional<PsoKey> PipelineWarm<Pipeline>::Listed(const PsoKey& k, bool screen) const {
    auto vs = recipe_of_.find(k.vs), ps = recipe_of_.find(k.ps);
    if (vs == recipe_of_.end() || ps == recipe_of_.end()) return std::nullopt;
    PsoKey listed = k;
    listed.vs = vs->second;
    listed.ps = ps->second;
    listed.samples = screen ? 1 | kScreen : 1;  // as Direct3D 12 lists it without MSAA
    return listed;
}

template <class Pipeline>
typename PipelineWarm<Pipeline>::Found PipelineWarm<Pipeline>::Take(uint64_t hash, Pipeline& pipeline, bool wait) {
    std::unique_lock lock(lock_);
    for (;;) {
        auto it = ready_.find(hash);
        if (it != ready_.end()) {
            pipeline = std::move(it->second);
            ready_.erase(it);
            return Found::Taken;
        }
        if (!making_.count(hash)) break;
        if (!wait) return Found::Making;
        PerfScope perf_wait{g_perf.compile};
        done_.wait(lock);
    }
    known_.insert(hash);
    return Found::None;
}

template <class Pipeline>
void PipelineWarm<Pipeline>::Start(uint32_t samples, Make make) {
    make_ = std::move(make);
    // read on this thread, so the pipelines made from here on are added to the list
    std::vector<PsoKey> keys;
    std::unordered_set<uint64_t> seen;
    for (const auto& raw : warm::ListedPipelines(uint32_t(sizeof(PsoKey)), uint32_t(offsetof(PsoKey, unclipped)))) {
        PsoKey k;
        std::memcpy(&k, raw.data(), sizeof(k));
        k.samples = k.samples & kScreen ? std::max(samples, 1u) : 1;
        if (seen.insert(Hash(&k, sizeof(k))).second) keys.push_back(k);
    }
    if (keys.empty()) return;
    if (!app::Get().precreate_pipelines) {
        LOGR("pipelines: made ahead is off (precreate_pipelines in the settings file)");
        return;
    }
    thread_ = std::thread(&PipelineWarm::Thread, this, std::move(keys));
}

template <class Pipeline>
void PipelineWarm<Pipeline>::Stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

template <class Pipeline>
void PipelineWarm<Pipeline>::Thread(std::vector<PsoKey> keys) {
    // the shaders first: the workers take them from the cache
    while (!stop_ && !warm::Idle()) Sleep(50);
    auto start = std::chrono::steady_clock::now();
    std::vector<PsoKey> waiting;
    uint32_t resolved = warm::ResolvedCount();
    MakeAll(keys, waiting, true);
    if (stop_) return;
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    LOGR("pipelines: %zu of %zu listed made ahead in %.1f s%s", keys.size() - waiting.size(), keys.size(), secs,
         waiting.empty() ? "" : ", the rest once their shaders are compiled");
    // shaders still to come (a vertex program's, made once its stage loads it): their pipelines once those are made
    while (!stop_ && !waiting.empty()) {
        Sleep(250);
        if (warm::ResolvedCount() == resolved || !warm::Idle()) continue;
        resolved = warm::ResolvedCount();
        std::vector<PsoKey> again;
        again.swap(waiting);
        MakeAll(again, waiting, false);
    }
}

// keys made on worker threads; those whose shaders aren't made yet go to waiting. counted: in the notice's progress
// (the first pass; the later ones, as shaders turn up, are small and would only flash it)
template <class Pipeline>
void PipelineWarm<Pipeline>::MakeAll(const std::vector<PsoKey>& keys, std::vector<PsoKey>& waiting, bool counted) {
    std::atomic<size_t> next{0};
    std::mutex waiting_lock;
    if (counted) warm::PipelineWork(uint32_t(keys.size()));
    auto work = [&] {
        // below the game's threads: the title runs while these compile
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        for (size_t i; !stop_ && (i = next++) < keys.size();) {
            bool slow = false;
            if (!MakeOne(keys[i], slow)) {
                std::lock_guard lock(waiting_lock);
                waiting.push_back(keys[i]);
            }
            if (counted) warm::PipelineDone(slow);
        }
    };
    unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < n; i++) threads.emplace_back(work);
    work();
    for (auto& worker : threads) worker.join();
    // the shaders stay cached on disk; held here only while their pipelines are made
    std::lock_guard lock(lock_);
    blobs_.clear();
}

// false when its shaders aren't made yet; slow: making it took the driver long
template <class Pipeline>
bool PipelineWarm<Pipeline>::MakeOne(const PsoKey& listed, bool& slow) {
    // the listed key names its shaders by recipe: this runtime's shaders for them
    PsoKey k = listed;
    if (!warm::CurrentShader(listed.vs, k.vs) || !warm::CurrentShader(listed.ps, k.ps)) return false;
    uint64_t h = Hash(&k, sizeof(k));
    {
        std::lock_guard lock(lock_);
        if (!known_.insert(h).second) return true;
        making_.insert(h);
    }
    Blob vs = Shader(k.vs), ps = Shader(k.ps);
    Pipeline pipeline{};
    if (vs && ps) {
        auto t0 = std::chrono::steady_clock::now();
        pipeline = make_(k, vs.Get(), ps.Get());
        // a driver's own cache gives one back in well under a millisecond; longer is a compile
        slow = std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(8);
    }
    {
        std::lock_guard lock(lock_);
        making_.erase(h);
        if (pipeline) ready_[h] = std::move(pipeline);
        else known_.erase(h);  // a draw makes it, or a later pass
    }
    done_.notify_all();
    return vs && ps;
}

template <class Pipeline>
typename PipelineWarm<Pipeline>::Blob PipelineWarm<Pipeline>::Shader(uint64_t hash) {
    {
        std::lock_guard lock(lock_);
        auto it = blobs_.find(hash);
        if (it != blobs_.end()) return it->second;
    }
    Blob code;
    if (!warm::LoadCachedCode(hash, code)) return nullptr;
    std::lock_guard lock(lock_);
    blobs_[hash] = code;
    return code;
}

}  // namespace gpu
