// The Direct3D 12 backend on a thread of its own. The title's render thread records each call with what the console
// takes at call time (state changes, resource headers, indices, rects) and goes on; vertex, texture and surface memory
// are read when the draw runs, as the console's GPU reads them after the call returns. The XDK's fences, busy checks
// and locks wait for that.
//
// Frame interpolation (GameInfo::logic_rate, Settings::frame_interpolation): a game whose logic takes a step a frame
// is paced at its own rate (app::Pace), and the frames between its frames are drawn here. A frame's commands are
// kept until its Present, its draws recorded with their matrices (the world, view and projection, and a vertex
// program's constants) and a key of what they draw (their vertices, texture, shader, count). At the Present the
// frame is drawn again for each display frame that falls in it (below), at its end as it is, before that with each
// draw's matrices part way from the same draw in the frame before (the same key, the same time it came in its
// frame): the frame before shown a frame late, moving smoothly to this one. The frames drawn follow the display's clock, not a whole number a game
// frame: at an output rate R each is 1/R of a second on, LogicStep() = logic rate / R of a game frame, and each game
// frame draws those that fall in it, at that fraction of the way (at 90 against the game's 60: 2/3, then 1/3 and 1,
// then 2/3 ...; at 120: 1/2 and 1 every frame, as before). The backend draws them from what it kept of the first time
// (Backend::SetReplay), and only draws, clears and copies run again. Screen space draws (the HUD), draws with no
// match (new things, particles made afresh each frame) and a jump (a camera cut, a teleport, a part spun round) are
// drawn as they are.
// With vsync at the monitor's refresh rate the presents pace them; otherwise (no vsync, or a rate under the refresh
// rate) they are spread 1/R of a second apart, the display clock catching up when a game frame comes late.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <smmintrin.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "app/app.h"
#include "core/diag.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/capture.h"
#include "gpu/simple_dirty.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace gpu {

namespace {

// commands handed over at once, so the render thread keeps close behind and a wait is short
constexpr uint32_t kBatchCommands = 64;

// resource headers the render thread reads: common, data, lock, format, size
constexpr uint32_t kHeaderBytes = 20, kHeaderSlot = 32;
constexpr uint32_t kHeaderRing = 1u << 20;  // guest memory for header copies; a copy is renewed after half a ring

enum class WaitFor : uint8_t { ReadBack, Resource, Fence, Flush, Copy, Frame, Count };

enum class Op : uint8_t {
    State, Draw, Clear, Copy, Present, Sync, RecordLate, Flush, Gamma, ClearReport, GetReport, Command
};

struct Cmd {
    Op op;
    uint32_t a = 0, b = 0, c = 0, d = 0;
    float f = 0, g = 0;
    uint32_t data = 0, size = 0;  // bytes in Batch::bytes
    int32_t vs = -1, ps = -1;     // index in Batch::vs / ps: the shader changed
    Surface s1, s2;
};

struct Batch {
    uint64_t id = 0;
    std::vector<Cmd> cmds;
    std::vector<uint8_t> bytes;
    std::vector<std::shared_ptr<VertexShader>> vs;
    std::vector<std::shared_ptr<PixelShader>> ps;
};

// the plain data in State, around its shader pointers and the resource headers (sent as copies); of the transforms only
// view, projection, texture and world are drawn with
struct Range {
    size_t off, len;
};
size_t At(const State& s, const void* p) { return size_t(static_cast<const uint8_t*>(p) - reinterpret_cast<const uint8_t*>(&s)); }
std::vector<Range> StateRanges() {
    static const State s;
    return {
        {At(s, &s.rs), At(s, &s.textures) - At(s, &s.rs)},  // simple goes by SendSimple
        {At(s, &s.index_buffer), At(s, &s.vs) - At(s, &s.index_buffer)},
        {At(s, &s.vsc), At(s, &s.rt) - At(s, &s.vsc)},
        {At(s, &s.scissor_count), At(s, &s.transforms) - At(s, &s.scissor_count)},
        {At(s, &s.transforms[2]), 2 * sizeof(s.transforms[0])},
        {At(s, &s.transforms[16]), 4 * sizeof(s.transforms[0])},
        {At(s, &s.transforms[256]), sizeof(s.transforms[0])},
        {At(s, &s.material), sizeof(State) - At(s, &s.material)},
    };
}

// equal bytes, 16 at a time: most of the state is compared on every draw
bool Same(const uint8_t* a, const uint8_t* b, size_t n) {
    size_t i = 0;
    __m128i diff = _mm_setzero_si128();
    for (; i + 16 <= n; i += 16)
        diff = _mm_or_si128(diff, _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i)),
                                                _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i))));
    if (!_mm_testz_si128(diff, diff)) return false;
    return i == n || !std::memcmp(a + i, b + i, n - i);
}

using Clock = std::chrono::steady_clock;
uint64_t Ns(Clock::time_point t) { return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count()); }

class Threaded final : public Backend {
public:
    // live: inner follows the renderer setting and falls back to the others; renderer: the one inner is
    Threaded(std::unique_ptr<Backend> inner, bool live, app::Renderer renderer)
        : inner_(std::move(inner)), live_(live), renderer_(renderer), ranges_(StateRanges()) {
        ring_ = mem::AllocSystem(kHeaderRing, 64);
        mem::LeaveOut(kHeaderRing);
        cur_ = NewBatch();
        std::thread([this] { Run(); }).detach();
    }
    ~Threaded() override {
        {
            std::lock_guard lock(m_);
            stop_ = true;
        }
        cv_.notify_all();
        std::unique_lock lock(m_);
        // at exit the worker may be gone mid-batch: then the inner backend is left, not freed under it
        if (!done_cv_.wait_for(lock, std::chrono::milliseconds(500), [&] { return exited_; })) (void)inner_.release();
    }

    bool Init(uint32_t width, uint32_t height) override {
        width_ = width;
        height_ = height;
        if (inner_->Init(width, height)) return true;
        if (!live_) return false;
        LOGE("Renderer: %s could not be started", app::RendererName(renderer_));
        return StartOther(renderer_);
    }

    void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override {
        if (g_calls) NoteDraw(s, prim, count);
        auto t = Clock::now();
        SendState(s);
        Cmd c{Op::Draw};
        c.a = prim;
        c.b = start;
        c.c = count;
        if (indices) {
            c.d = 1;
            c.data = Put(indices, size_t(count) * 2);
        }
        cur_->cmds.push_back(c);
        for (uint32_t tex : s.textures) Use(tex);
        for (uint32_t pal : s.palettes) Use(pal);
        for (const auto& st : s.streams) Use(st.vb);
        Use(s.rt.header);
        Use(s.zs.header);
        Written(s.rt);
        if (cur_->cmds.size() >= kBatchCommands) Submit();
        g_perf_capture_ns += Ns(t);
    }

    void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z, uint32_t stencil) override {
        if (g_calls) {
            g_calls.Add("clear rt %08X ds %08X flags %X colour %08X z %g stencil %u", s.rt.data, s.zs.data, flags, color, z,
                        stencil);
        }
        auto t = Clock::now();
        SendState(s);
        Cmd c{Op::Clear};
        c.a = count;
        c.b = flags;
        c.c = color;
        c.d = stencil;
        c.f = z;
        if (count && rects) {
            c.data = Put(rects, size_t(count) * 16);
            c.size = count * 16;
        }
        cur_->cmds.push_back(c);
        Use(s.rt.header);
        Use(s.zs.header);
        if (flags & kClearTarget) Written(s.rt);
        g_perf_capture_ns += Ns(t);
    }

    // passes it runs may draw into the bound targets
    void Command(const State& s, uint32_t id, const float* p, uint32_t n) override {
        if (g_calls) g_calls.Add("command %u rt %08X ds %08X", id, s.rt.data, s.zs.data);
        auto t = Clock::now();
        SendState(s);
        Cmd c{Op::Command};
        c.a = id;
        c.b = n;
        if (n) c.data = Put(p, n * sizeof(float));
        cur_->cmds.push_back(c);
        Use(s.rt.header);
        Use(s.zs.header);
        Written(s.rt);
        g_perf_capture_ns += Ns(t);
    }

    // rects and points are taken now; the copy itself, CPU or GPU, runs in order like the console's
    void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects, uint32_t dst_points,
              float src_kx, float src_ky) override {
        if (g_calls) g_calls.Add("copy %08X to %08X rects %u", src.data, dst.data, count);
        auto t = Clock::now();
        Cmd c{Op::Copy};
        c.a = count;
        c.f = src_kx;
        c.g = src_ky;
        c.b = count && src_rects ? Scratch(kernel::HostPtr(src_rects), count * 16) : 0;
        c.c = count && dst_points ? Scratch(kernel::HostPtr(dst_points), count * 8) : 0;
        c.s1 = src;
        c.s1.header = Header(src.header);
        c.s2 = dst;
        c.s2.header = Header(dst.header);
        cur_->cmds.push_back(c);
        Use(src.header);
        Use(dst.header);
        Written(dst);
        g_perf_capture_ns += Ns(t);
    }

    void Present(const Surface& front) override {
        bool capture = !g_calls && g_capture.exchange(false);
        if (g_calls) FinishCalls(front);
        if (capture) {
            g_capture_dir = CaptureFolder();
            g_calls.Open(g_capture_dir);
        }
        auto t = Clock::now();
        Cmd c{Op::Present};
        c.a = capture;
        c.s1 = front;
        c.s1.header = Header(front.header);
        cur_->cmds.push_back(c);
        Use(front.header);
        uint64_t id = Submit();
        g_perf_capture_ns += Ns(t);
        // the title records one frame while the one before it draws, on the GPU too: a GPU bound frame rate then paces
        // the game like a frame rate cap, and the frame times the game measures match the frames shown
        Wait(last_present_, WaitFor::Frame, nullptr);
        if (presents_) inner_->WaitGpuFrame(presents_ - 1);
        presents_++;
        last_present_ = id;
        if (!live_) return;
        if (inner_->Lost()) {
            Recover();
        } else if (Renderer(app::Get().renderer) != renderer_) {
            SwapRenderer();
        }
    }

    void Sync(uint32_t data, uint32_t) override { ReadBack(data, false); }

    bool ReadPicture(uint32_t data, kernel::HostPicture& out) override {
        Wait(Submit(), WaitFor::Flush, nullptr);  // inner_ is this thread's while the render thread is idle
        return inner_->ReadPicture(data, out);
    }

    void SyncLate(uint32_t data) override {
        if (g_calls) g_calls.Add("lock of %08X without a wait", data);
        if (!inner_->DeliverLate(data)) {
            if (diag::Perf()) LOG_FIRST(16, "render thread: no finished copy of %08X for a NOOVERWRITE lock, reading it back now", data);
            // guest memory is current for a surface the GPU never drew
            if (read_.count(data)) written_.insert(data);
            ReadBack(data, true);
        }
        Cmd c{Op::RecordLate};
        c.a = data;
        cur_->cmds.push_back(c);
    }

    void Flush() override {
        if (g_calls) g_calls.Add("wait until the gpu is idle");
        cur_->cmds.push_back(Cmd{Op::Flush});
        Wait(Submit(), WaitFor::Flush, "flush");
    }

    void SetGamma(const uint8_t* ramp) override {
        ramp_.assign(ramp, ramp + 768);
        Cmd c{Op::Gamma};
        c.data = Put(ramp, 768);
        cur_->cmds.push_back(c);
    }

    void ClearReport() override {
        if (g_calls) g_calls.Add("visibility count cleared");
        cur_->cmds.push_back(Cmd{Op::ClearReport});
    }
    void GetReport(uint32_t report) override {
        if (g_calls) g_calls.Add("visibility count to %08X", report);
        Cmd c{Op::GetReport};
        c.a = report;
        cur_->cmds.push_back(c);
    }

    uint32_t Fence() override { return uint32_t(cur_->id); }
    bool FencePending(uint32_t fence) override { return fence > done_.load(); }
    void WaitFence(uint32_t fence) override { Wait(fence, WaitFor::Fence, "fence"); }
    bool Busy(uint32_t resource) override {
        auto it = last_use_.find(resource);
        return it != last_use_.end() && it->second > done_.load();
    }
    void WaitResource(uint32_t resource) override {
        auto it = last_use_.find(resource);
        if (it != last_use_.end()) Wait(it->second, WaitFor::Resource, "resource");
    }

private:
    // named as the renderer's draw lines in frame.txt
    void NoteDraw(const State& s, uint32_t prim, uint32_t count) {
        g_calls.Add("draw rt %08X ds %08X prim %u count %u vs %08X ps %08X", s.rt.data, s.zs.data, prim, count, s.vs_handle,
                    s.ps ? s.ps->handle : 0);
    }

    // the title stands still here with the frame's calls made, so its memory is what they were made from
    void FinishCalls(const Surface& front) {
        g_calls.Add("present %08X", front.data);
        g_calls.Close();
        kernel::WriteState(g_capture_dir);
    }

    // on the title's thread with the render thread idle: the title's own calls to inner_ (DeliverLate, WaitGpuFrame)
    // are on this thread too
    void SwapRenderer() {
        app::Renderer want = Renderer(app::Get().renderer);
        app::Renderer was = renderer_;
        Wait(Submit(), WaitFor::Flush, nullptr);
        LOGR("Renderer: %s to %s", app::RendererName(was), app::RendererName(want));
        inner_.reset();
        inner_ = CreateRenderer(want);
        if (!inner_->Init(width_, height_)) {
            LOGE("Renderer: %s could not be started, back to %s", app::RendererName(want), app::RendererName(was));
            inner_.reset();
            inner_ = CreateRenderer(was);
            if (!inner_->Init(width_, height_)) LOGE("Renderer: %s could not be started again", app::RendererName(was));
            want = was;
            app::Get().renderer = was;
            app::Save();
        }
        renderer_ = want;
        Restarted();
    }

    // the first renderer in order that starts, skip aside, and none an extension rules out; the settings keep it
    bool StartOther(app::Renderer skip) {
        for (app::Renderer r : {app::Renderer::D3D12, app::Renderer::D3D11, app::Renderer::Vulkan}) {
            if (r == skip || Renderer(r) != r) continue;
            inner_.reset();
            inner_ = CreateRenderer(r);
            if (!inner_->Init(width_, height_)) {
                LOGE("Renderer: %s could not be started", app::RendererName(r));
                continue;
            }
            LOGR("Renderer: %s in place of %s", app::RendererName(r), app::RendererName(skip));
            renderer_ = r;
            app::Get().renderer = r;
            app::Save();
            return true;
        }
        return false;
    }

    // the same renderer again only when none of the others starts
    void Recover() {
        app::Renderer lost = renderer_;
        LOGE("Renderer: %s lost the GPU", app::RendererName(lost));
        Wait(Submit(), WaitFor::Flush, nullptr);
        if (!StartOther(lost)) {
            inner_.reset();
            inner_ = CreateRenderer(lost);
            if (!inner_->Init(width_, height_)) LOGE("Renderer: %s could not be started again", app::RendererName(lost));
        }
        Restarted();
    }

    // the new renderer starts without the old one's targets: nothing it holds is newer than guest memory
    void Restarted() {
        if (!ramp_.empty()) inner_->SetGamma(ramp_.data());
        written_.clear();
        read_.clear();
        presents_ = 0;  // it counts its presents from 0 (WaitGpuFrame)
    }

    Batch* NewBatch() {
        Batch* b;
        {
            std::lock_guard lock(m_);
            if (free_.empty()) {
                b = new Batch;
            } else {
                b = free_.back();
                free_.pop_back();
            }
        }
        b->id = ++next_id_;
        return b;
    }

    uint32_t Put(const void* p, size_t n) {
        size_t at = (cur_->bytes.size() + 3) & ~size_t(3);
        cur_->bytes.resize(at + n);
        std::memcpy(cur_->bytes.data() + at, p, n);
        return uint32_t(at);
    }

    void ReadBack(uint32_t data, bool late) {
        // only surfaces the GPU wrote since the last read-back hold anything newer than guest memory
        if (!written_.erase(data)) return;
        read_.insert(data);
        if (g_calls) g_calls.Add("wait for what was drawn to %08X", data);
        (late ? g_perf_sync_late : g_perf_sync_block)++;
        if (diag::Perf() && logged_.insert(uint64_t(data) << 1 | (late ? 1 : 0)).second)
            LOGI("render thread: read-back of %08X for %s", data, late ? "a NOOVERWRITE lock without a finished copy" : "a lock / BlockOnResource");
        Cmd c{Op::Sync};
        c.a = data;
        cur_->cmds.push_back(c);
        Wait(Submit(), WaitFor::ReadBack, "read-back");
    }

    // bytes the render thread reads through a guest address, in the header ring
    uint32_t Scratch(const void* p, uint32_t n) {
        uint32_t size = (n + kHeaderSlot - 1) & ~(kHeaderSlot - 1);
        if (ring_pos_ % kHeaderRing + size > kHeaderRing) ring_pos_ += kHeaderRing - ring_pos_ % kHeaderRing;
        uint32_t at = ring_ + uint32_t(ring_pos_ % kHeaderRing);
        ring_pos_ += size;
        std::memcpy(kernel::HostPtr(at), p, n);
        return at;
    }

    // A header as it is now. The console's push buffer takes a texture's format and address, and a surface's or vertex
    // buffer's address, when they are set; the title points the same header elsewhere before the GPU gets there.
    uint32_t Header(uint32_t header) {
        if (!header || !ring_) return header;
        // vertex buffer, index buffer and palette headers are 12 bytes: reading 20 can run off the end of the heap
        const uint32_t type = kernel::R32(header) & 0x70000;  // 0 vertex, 0x10000 index, 0x30000 palette
        uint8_t now[kHeaderBytes] = {};
        std::memcpy(now, kernel::HostPtr(header), type < 0x20000 || type == 0x30000 ? 12 : kHeaderBytes);
        Recent<HeaderCopy>& r = recent_headers_[(header >> 3) & 63];
        HeaderCopy& c = r.key == header ? *r.value : headers_[header];
        r = {header, &c};
        if (c.made && !std::memcmp(c.bytes, now, kHeaderBytes) && ring_pos_ - c.made < kHeaderRing / 2) return c.at;
        c.at = Scratch(now, kHeaderBytes);
        c.made = ring_pos_;
        std::memcpy(c.bytes, now, kHeaderBytes);
        return c.at;
    }

    // a field of the render thread's State, when it differs from what was sent
    void Delta(const void* field, const void* value, size_t n) {
        uint8_t* sent = reinterpret_cast<uint8_t*>(&sent_) + At(sent_, field);
        if (Same(sent, static_cast<const uint8_t*>(value), n)) return;
        std::memcpy(sent, value, n);
        uint32_t head[2] = {uint32_t(At(sent_, field)), uint32_t(n)};
        size_t at = cur_->bytes.size();
        cur_->bytes.resize(at + 8 + n);
        std::memcpy(cur_->bytes.data() + at, head, 8);
        std::memcpy(cur_->bytes.data() + at + 8, value, n);
    }

    void DeltaRange(const Range& r, const uint8_t* now) {
        for (size_t off = r.off, end = r.off + r.len; off < end; off += 64)
            Delta(reinterpret_cast<const uint8_t*>(&sent_) + off, now + off, std::min<size_t>(64, end - off));
    }

    // simple whole, or only the pieces the title marked when its Direct3D layer marks every write
    void SendSimple(const State& s) {
        static_assert(sizeof(State::simple) == sizeof(g_simple_dirty) * 8 * kSimplePiece * sizeof(uint32_t));
        if (!g_simple_tracked) {
            DeltaRange({At(s, &s.simple), sizeof(s.simple)}, reinterpret_cast<const uint8_t*>(&s));
            return;
        }
        for (size_t w = 0; w < g_simple_dirty.size(); w++) {
            for (uint64_t bits = g_simple_dirty[w]; bits; bits &= bits - 1) {
                size_t first = (w * 64 + size_t(std::countr_zero(bits))) * kSimplePiece;
                Delta(&sent_.simple[first], &s.simple[first], kSimplePiece * sizeof(uint32_t));
            }
            g_simple_dirty[w] = 0;
        }
    }

    // what changed since the last command, in 64 byte pieces
    void SendState(const State& s) {
        const uint8_t* now = reinterpret_cast<const uint8_t*>(&s);
        Cmd c{Op::State};
        size_t first = cur_->bytes.size();
        SendSimple(s);
        for (const Range& r : ranges_) DeltaRange(r, now);
        std::array<uint32_t, 4> textures;
        for (size_t i = 0; i < 4; i++) textures[i] = Header(s.textures[i]);
        Delta(&sent_.textures, &textures, sizeof(textures));
        std::array<uint32_t, 4> palettes;
        for (size_t i = 0; i < 4; i++) palettes[i] = Header(s.palettes[i]);
        Delta(&sent_.palettes, &palettes, sizeof(palettes));
        auto streams = s.streams;
        for (auto& st : streams) st.vb = Header(st.vb);
        Delta(&sent_.streams, &streams, sizeof(streams));
        Surface rt = s.rt, zs = s.zs;
        rt.header = Header(rt.header);
        zs.header = Header(zs.header);
        Delta(&sent_.rt, &rt, sizeof(rt));
        Delta(&sent_.zs, &zs, sizeof(zs));
        if (s.vs.get() != sent_.vs.get()) {
            sent_.vs = s.vs;
            c.vs = int32_t(cur_->vs.size());
            cur_->vs.push_back(s.vs);
        }
        if (s.ps.get() != sent_.ps.get()) {
            sent_.ps = s.ps;
            c.ps = int32_t(cur_->ps.size());
            cur_->ps.push_back(s.ps);
        }
        if (cur_->bytes.size() == first && c.vs < 0 && c.ps < 0) return;
        c.data = uint32_t(first);
        c.size = uint32_t(cur_->bytes.size() - first);
        cur_->cmds.push_back(c);
    }

    // resources by guest header: the batch that last read them
    void Use(uint32_t header) {
        if (!header) return;
        Recent<uint64_t>& r = recent_uses_[(header >> 3) & 63];
        if (r.key != header) r = {header, &last_use_[header]};
        *r.value = cur_->id;
    }
    void Written(const Surface& s) {
        if (s.header) written_.insert(mem::VirtualFromPhysical(s.data));
    }

    uint64_t Submit() {
        uint64_t id = cur_->id;
        {
            std::lock_guard lock(m_);
            queue_.push_back(cur_);
        }
        cv_.notify_one();
        cur_ = NewBatch();
        return id;
    }

    void Wait(uint64_t id, WaitFor kind, const char* why) {
        if (!id || done_.load() >= id) return;
        if (id >= cur_->id) id = Submit();
        auto t = Clock::now();
        // the frames between frames give way to a title waiting on the GPU mid frame (not for the frame before)
        if (kind != WaitFor::Frame) title_waiting_ = true;
        {
            std::unique_lock lock(m_);
            done_cv_.wait(lock, [&] { return done_.load() >= id; });
        }
        title_waiting_ = false;
        uint64_t ns = Ns(t);
        g_perf_wait_ns += ns;
        g_perf_wait_kind_ns[size_t(kind)] += ns;
        if (why) {
            g_perf_waits++;
            if (diag::Perf()) LOG_FIRST(32, "render thread: the title waited %.2f ms for a %s", ns / 1e6, why);
        }
    }

    void Run() {
#ifndef _WIN32
        pthread_setname_np(pthread_self(), "render");
#else
        using SetDescription = HRESULT(WINAPI*)(HANDLE, PCWSTR);
        if (auto set = reinterpret_cast<SetDescription>(
                reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription"))))
            set(GetCurrentThread(), L"render");
#endif
        for (;;) {
            Batch* b;
            {
                std::unique_lock lock(m_);
                cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
                if (queue_.empty()) break;
                b = queue_.front();
                queue_.pop_front();
            }
            for (const Cmd& c : b->cmds) Execute(*b, c);
            uint64_t id = b->id;
            // kept to be drawn again at the frame's Present
            bool keep = frame_started_ && frame_interp_;
            if (keep) frame_.push_back(b);
            else Recycle(b);
            {
                std::lock_guard lock(m_);
                done_.store(id);
            }
            done_cv_.notify_all();
        }
        std::lock_guard lock(m_);
        exited_ = true;
        done_cv_.notify_all();
    }

    void Recycle(Batch* b) {
        b->cmds.clear();
        b->bytes.clear();
        b->vs.clear();
        b->ps.clear();
        std::lock_guard lock(m_);
        free_.push_back(b);
    }

    void ApplyState(const Batch& b, const Cmd& c) {
        const uint8_t* data = b.bytes.data() + c.data;
        uint8_t* s = reinterpret_cast<uint8_t*>(&state_);
        for (const uint8_t* p = data; p < data + c.size;) {
            uint32_t head[2];
            std::memcpy(head, p, 8);
            std::memcpy(s + head[0], p + 8, head[1]);
            p += 8 + head[1];
        }
        if (c.vs >= 0) state_.vs = b.vs[size_t(c.vs)];
        if (c.ps >= 0) state_.ps = b.ps[size_t(c.ps)];
    }

    void Execute(const Batch& b, const Cmd& c) {
        const uint8_t* data = b.bytes.data() + c.data;
        if (!frame_started_) StartFrame();
        switch (c.op) {
            case Op::State: ApplyState(b, c); break;
            case Op::Draw:
                if (frame_interp_) {
                    Record(c, data);
                    inner_->SetDrawIndex(draw_i_);
                }
                draw_i_++;
                inner_->Draw(state_, c.a, c.b, c.c, c.d ? data : nullptr);
                break;
            case Op::Clear: inner_->Clear(state_, c.a, c.size ? data : nullptr, c.b, c.c, c.f, c.d); break;
            case Op::Copy: inner_->Copy(c.s1, c.s2, c.a, c.b, c.c, c.f, c.g); break;
            case Op::Present:
                if (c.a) g_capture = true;  // the frame's real present starts it (replayed frames between do not)
                if (frame_interp_ && inner_->Replayable() && !prev_recs_.empty()) Interpolate(b, size_t(&c - b.cmds.data()), c.s1);
                else inner_->Present(c.s1);
                if (c.a) g_capture = false;  // a renderer already capturing leaves it
                EndFrame();
                break;
            case Op::Sync: inner_->Sync(c.a, 0); break;
            case Op::RecordLate: inner_->RecordLate(c.a); break;
            case Op::Flush: inner_->Flush(); break;
            case Op::Gamma: inner_->SetGamma(data); break;
            case Op::ClearReport: inner_->ClearReport(); break;
            case Op::GetReport: inner_->GetReport(c.a); break;
            case Op::Command: inner_->Command(state_, c.a, reinterpret_cast<const float*>(data), c.b); break;
        }
    }

    // ---- frame interpolation (the render thread) ----

    // the display's frame in game frames: the game's rate over the output rate (within the monitor's refresh rate
    // with vsync), 1 for no frames between
    static double LogicStep() {
        uint32_t logic = app::kGame.logic_rate;
        if (!logic) return 1.0;
        uint32_t rate = OutputHz();
        if (rate <= logic + logic / 20) return 1.0;  // not 5% more than the game's: nothing between
        return std::max(double(logic) / double(rate), 1.0 / kMaxMultiple);
    }
    static uint32_t OutputHz() {
        uint32_t rate = app::OutputRate();
        if (app::Get().vsync) {
            uint32_t refresh = app::RefreshRate();
            if (refresh) rate = std::min(rate, refresh);
        }
        return rate;
    }

    void StartFrame() {
        frame_started_ = true;
        frame_interp_ = app::kGame.logic_rate && app::Get().frame_interpolation && inner_->CanReplay() && LogicStep() < 1.0;
        inner_->BeginRecord(frame_interp_);
        draw_i_ = 0;
        std::swap(recs_, prev_recs_);
        std::swap(vsc_pool_, prev_vsc_pool_);
        recs_.clear();
        vsc_pool_.clear();
        if (!frame_interp_) {
            prev_recs_.clear();
            phase_ = 0;  // from the start when it comes back
        } else {
            frame_start_ = state_;
        }
    }

    void EndFrame() {
        for (Batch* fb : frame_) Recycle(fb);
        frame_.clear();
        frame_started_ = false;
    }

    // what a draw draws, to find it in the frame before: its vertices, shader, texture and count, and its first
    // indices
    uint64_t DrawKey(const Cmd& c, const uint8_t* data) const {
        uint64_t h = 1469598103934665603ull;
        auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        mix(c.a);
        mix(c.b);
        mix(c.c);
        mix(state_.vs_handle);
        mix(state_.streams[0].stride);
        mix(state_.streams[0].vb ? kernel::R32(state_.streams[0].vb + 4) : 0);  // its data
        mix(state_.textures[0] ? kernel::R32(state_.textures[0] + 4) : 0);
        if (c.d) {
            uint32_t n = std::min<uint32_t>(c.c, 16);
            for (uint32_t i = 0; i < n; i++) mix(reinterpret_cast<const uint16_t*>(data)[i]);
        }
        return h;
    }

    static bool Program(const State& s) { return (s.vs_handle & 1) && s.vs && !s.vs->program.empty(); }
    // FVF XYZRHW: screen space, drawn as it is
    static bool ScreenSpace(const State& s) { return !(s.vs_handle & 1) && (s.vs_handle & 0x00E) == 0x004; }

    void Record(const Cmd& c, const uint8_t* data) {
        Rec r;
        r.key = DrawKey(c, data);
        r.moves = !ScreenSpace(state_);
        r.program = Program(state_);
        std::memcpy(r.m[0], state_.transforms[kView].data(), sizeof(r.m[0]));
        std::memcpy(r.m[1], state_.transforms[kProjection].data(), sizeof(r.m[1]));
        std::memcpy(r.m[2], state_.transforms[kWorld].data(), sizeof(r.m[2]));
        if (r.program) {
            r.vsc = uint32_t(vsc_pool_.size());
            vsc_pool_.insert(vsc_pool_.end(), state_.vsc.begin(), state_.vsc.end());
        }
        recs_.push_back(r);
    }

    // a matrix moved too far in a frame to be the same thing moving: a camera cut, a teleport
    static bool Jump(const float* a, const float* b) {
        float turn = 0;
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) turn += std::fabs(a[r * 4 + c] - b[r * 4 + c]);
        float d = 0, len = 0;
        for (int i = 12; i < 15; i++) {
            d += (a[i] - b[i]) * (a[i] - b[i]);
            len += b[i] * b[i];
        }
        return turn > 1.2f || std::sqrt(d) > 0.5f * std::sqrt(len) + 200.0f;
    }

    // a vertex program's constants changed too much in a frame to be the same thing moving: the x, y and z of a
    // register (a row of a matrix, mostly; its w the move, drawn part way as it is) turned more than about 35
    // degrees, or grew or shrank more than 2.5 times. Drawn part way, a matrix that spun round (a part flipping
    // over, a different thing with the same key) shrinks to nothing on the way, and one with the projection in it
    // sends its vertices off to the edges of the screen
    static bool ProgramJump(const std::array<float, 4>* a, const std::array<float, 4>* b, size_t n) {
        constexpr float kCos = 0.82f;  // cos 35
        auto len = [](const std::array<float, 4>& v) { return v[0] * v[0] + v[1] * v[1] + v[2] * v[2]; };
        for (size_t i = 0; i < n; i++) {
            if (std::memcmp(a[i].data(), b[i].data(), 3 * sizeof(float)) == 0) continue;
            float la = len(a[i]), lb = len(b[i]);
            float hi = std::max(la, lb), lo = std::min(la, lb);
            if (hi < 1e-10f) continue;  // next to nothing both times
            if (lo < hi * (1.0f / 6.25f)) return true;  // 2.5 times
            float dot = a[i][0] * b[i][0] + a[i][1] * b[i][1] + a[i][2] * b[i][2];
            if (dot < kCos * std::sqrt(la * lb)) return true;  // turned
        }
        return false;
    }

    // how far apart two of a key's draws are: their world matrices, or a vertex program's constants
    float Apart(uint32_t i, uint32_t j) const {
        const auto& now = recs_[i];
        const auto& was = prev_recs_[j];
        float d = 0;
        if (now.program) {
            const float* a = vsc_pool_[now.vsc].data();
            const float* b = prev_vsc_pool_[was.vsc].data();
            for (size_t k = 0; k < kVsc * 4; k++) d += (a[k] - b[k]) * (a[k] - b[k]);
        } else {
            for (int k = 0; k < 16; k++) d += (now.m[2][k] - was.m[2][k]) * (now.m[2][k] - was.m[2][k]);
        }
        return d;
    }

    // each draw's match in the frame before: the same key; of a key drawn more than once (the same model in many
    // places, particles), the nearest not taken, of those about the same time in the frame (a thing that came or
    // went moves the rest one on, and matched in order each would be drawn part way to its neighbour). Then none if
    // it jumped
    void Match() {
        prev_by_key_.clear();
        for (uint32_t i = 0; i < prev_recs_.size(); i++) prev_by_key_[prev_recs_[i].key].push_back(i);
        taken_.clear();
        used_.assign(prev_recs_.size(), 0);
        match_.assign(recs_.size(), -1);
        const bool notes = inner_->Capturing();
        if (notes) why_.assign(recs_.size(), Why{});
        for (uint32_t i = 0; i < recs_.size(); i++) {
            const Rec& now = recs_[i];
            if (!now.moves) continue;
            auto it = prev_by_key_.find(now.key);
            if (it == prev_by_key_.end()) continue;
            if (notes) why_[i].candidates = uint32_t(it->second.size());
            const std::vector<uint32_t>& list = it->second;
            uint32_t n = taken_[now.key]++;  // its time in the frame
            int32_t best = -1;
            if (list.size() == 1) {
                if (!used_[list[0]]) best = int32_t(list[0]);
            } else {
                constexpr uint32_t kNear = 16;
                uint32_t from = n > kNear ? n - kNear : 0, to = std::min<uint32_t>(uint32_t(list.size()), n + kNear + 1);
                float bestd = 0, second = -1;
                for (uint32_t k = from; k < to; k++) {
                    uint32_t j = list[k];
                    if (used_[j] || prev_recs_[j].program != now.program) continue;
                    float d = Apart(i, j);
                    if (best < 0 || d < bestd) {
                        second = best < 0 ? second : bestd;
                        best = int32_t(j);
                        bestd = d;
                    } else if (second < 0 || d < second) {
                        second = d;
                    }
                }
                if (notes) {
                    why_[i].nth = n;
                    why_[i].bestd = bestd;
                    why_[i].second = second;
                }
            }
            if (best < 0) continue;
            used_[size_t(best)] = 1;
            if (notes) why_[i].was = best;
            const Rec& was = prev_recs_[size_t(best)];
            if (!was.moves || was.program != now.program) continue;
            if (Jump(now.m[2], was.m[2]) || Jump(now.m[0], was.m[0])) {
                if (notes) why_[i].jump = 1;
                continue;
            }
            if (now.program && ProgramJump(&vsc_pool_[now.vsc], &prev_vsc_pool_[was.vsc], kVsc)) {
                if (notes) why_[i].jump = 2;
                continue;
            }
            match_[i] = best;
        }
        if (notes) NoteMatches();
    }

    // a captured frame's matches into its frame.txt (debug mode's F3), each draw (d, its place in the frame, as the
    // draws there) drawn part way from: the frame before's draw it matched, of how many with its key, its time among
    // them (n), how far apart (Apart) it and the next nearest were; or as it is, and why
    void NoteMatches() {
        inner_->CaptureNote("interpolation: each draw part way from the frame before's (frame interpolation)");
        char line[192];
        for (uint32_t i = 0; i < recs_.size(); i++) {
            const Rec& r = recs_[i];
            const Why& w = why_[i];
            if (!r.moves) {
                std::snprintf(line, sizeof(line), "  d%u screen space, as it is", i);
            } else if (!w.candidates) {
                std::snprintf(line, sizeof(line), "  d%u new (key not in the frame before), as it is", i);
            } else if (w.was < 0) {
                std::snprintf(line, sizeof(line), "  d%u none left of %u, as it is", i, w.candidates);
            } else if (w.candidates == 1) {
                std::snprintf(line, sizeof(line), "  d%u from d%d%s%s%s", i, w.was, r.program ? " program" : "",
                              w.jump == 1 ? ", jumped: as it is" : w.jump == 2 ? ", program jumped: as it is" : "",
                              match_[i] < 0 && !w.jump ? ", as it is" : "");
            } else {
                std::snprintf(line, sizeof(line), "  d%u from d%d of %u%s n %u apart %.4g next %.4g%s%s", i, w.was,
                              w.candidates, r.program ? " program" : "", w.nth, w.bestd, w.second,
                              w.jump == 1 ? ", jumped: as it is" : w.jump == 2 ? ", program jumped: as it is" : "",
                              match_[i] < 0 && !w.jump ? ", as it is" : "");
            }
            inner_->CaptureNote(line);
        }
    }

    void Interpolate(const Batch& b, size_t at, const Surface& front) {
        Match();
        double step = LogicStep();
        if (!(phase_ > 0.0 && phase_ <= 1.0) || step != step_) phase_ = step_ = step;  // started, or a new rate
        // the display's frames in this game frame, each a fraction of the way from the frame before: phase_, then
        // step on, to 1
        ticks_.clear();
        for (double p = phase_; p <= 1.0 + 1e-6; p += step) ticks_.push_back(std::min(p, 1.0));
        phase_ = ticks_.back() + step - 1.0;
        if (phase_ <= 1e-6) phase_ += step;
        // paced by the presents with vsync at the refresh rate; otherwise by a display clock 1/R of a second a frame
        uint32_t hz = OutputHz();
        uint32_t refresh = app::RefreshRate();
        bool paced = !app::Get().vsync || !refresh || hz + 1 < refresh;
        auto frame_time = std::chrono::nanoseconds(1000000000ull / std::max<uint32_t>(hz, 1));
        auto now = Clock::now();
        if (next_show_ < now - frame_time) next_show_ = now;  // late (a slow game frame, or the start): from now
        // a captured frame keeps its frames between (debug mode's F3 saves them): the capture's own slowness has the
        // title waiting
        const bool capturing = inner_->Capturing();
        inner_->DropRecorded();
        inner_->SetReplay(true);
        for (size_t j = 0; j < ticks_.size(); j++) {
            bool last = j + 1 == ticks_.size();
            if (!last && title_waiting_ && !capturing) continue;  // the title waits on the GPU: on to the frame's last
            if (paced) {
                while (Clock::now() + std::chrono::milliseconds(2) < next_show_) std::this_thread::sleep_for(std::chrono::milliseconds(1));
                while (Clock::now() < next_show_) std::this_thread::yield();
                next_show_ += frame_time;
            }
            Replay(b, at, ticks_[j] >= 1.0 ? 1.0f : float(ticks_[j]));
            if (last) inner_->SetReplay(false);  // the frame's last: presented as any frame (a capture ends or starts)
            inner_->Present(front);
        }
        inner_->SetReplay(false);
    }

    // the frame's commands again, its draws part way (alpha) from the frame before
    void Replay(const Batch& cur, size_t at, float alpha) {
        state_ = frame_start_;
        uint32_t di = 0;
        for (Batch* fb : frame_)
            for (const Cmd& c : fb->cmds) ReplayCommand(*fb, c, di, alpha);
        for (size_t i = 0; i < at; i++) ReplayCommand(cur, cur.cmds[i], di, alpha);
    }

    void ReplayCommand(const Batch& b, const Cmd& c, uint32_t& di, float alpha) {
        const uint8_t* data = b.bytes.data() + c.data;
        switch (c.op) {
            case Op::State: ApplyState(b, c); break;
            case Op::Draw: ReplayDraw(c, data, di++, alpha); break;
            case Op::Clear: inner_->Clear(state_, c.a, c.size ? data : nullptr, c.b, c.c, c.f, c.d); break;
            case Op::Copy: inner_->Copy(c.s1, c.s2, c.a, c.b, c.c, c.f, c.g); break;
            default: break;  // presents, read-backs, flushes, gamma, reports: the first time only
        }
    }

    static void Lerp(float* out, const float* was, const float* now, size_t n, float alpha) {
        for (size_t i = 0; i < n; i++) out[i] = was[i] + (now[i] - was[i]) * alpha;
    }

    // the x, y and z of a vector drawn part way keep their length: its length goes from the one before to the one
    // now, its direction turns between. A straight line between two directions is shorter in the middle, so a turning
    // thing drawn part way with the lerp alone shrinks toward its axis (a ring spinning round the tunnel, 20 degrees a
    // frame, 1.5% smaller between frames: its edge seen twice at the edges of the screen)
    static void KeepLength(float* out, const float* was, const float* now, float alpha) {
        float la = std::sqrt(was[0] * was[0] + was[1] * was[1] + was[2] * was[2]);
        float lb = std::sqrt(now[0] * now[0] + now[1] * now[1] + now[2] * now[2]);
        float l = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
        if (la < 1e-6f || lb < 1e-6f || l < 1e-6f) return;
        float k = (la + (lb - la) * alpha) / l;
        out[0] *= k;
        out[1] *= k;
        out[2] *= k;
    }

    // a world or view matrix part way: its first three rows (the axes, turned and scaled) keep their lengths, the
    // fourth (the move) is the lerp
    static void LerpMatrix(float* out, const float* was, const float* now, float alpha) {
        Lerp(out, was, now, 16, alpha);
        for (int r = 0; r < 3; r++) KeepLength(out + r * 4, was + r * 4, now + r * 4, alpha);
    }

    // a vertex program's constants part way: each register's x, y and z keep their length (a matrix's rows, mostly,
    // each with its move in w). Registers that turned or grew too much never get here (ProgramJump)
    // A vertex program's constants part way, except the viewport's (c-38 scale, c-37 offset, which the D3D runtime
    // keeps for the render target): those are the frame's own, since they belong to the target and not to anything
    // moving. GunValkyrie draws the scene into a 512 x 384 target while boosting (for its heat haze) and straight onto
    // the 640 x 480 screen otherwise, so the frame shown between the first boosting frame and the one before it got a
    // viewport half way between the two: the whole scene moved about 20 pixels and shrank (captures 183849 and 183956,
    // "apart 1.28e+04" for every program draw: 64^2 + 48^2 in each of the two registers). Only when the registers
    // hold this draw's viewport, so a title using them for its own constants (D3DSCM_NORESERVEDCONSTANTS) still lerps
    static constexpr size_t kViewportScale = 58, kViewportOffset = 59;  // c-38, c-37
    static bool HoldsViewport(const float* c, const Viewport& v) {
        const float* scale = c + kViewportScale * 4;
        return scale[0] == float(v.w) * 0.5f && scale[1] == -float(v.h) * 0.5f;
    }
    static void LerpConstants(float* out, const float* was, const float* now, size_t regs, float alpha, bool viewport) {
        Lerp(out, was, now, regs * 4, alpha);
        for (size_t r = 0; r < regs; r++) {
            if (viewport && (r == kViewportScale || r == kViewportOffset)) {
                std::memcpy(out + r * 4, now + r * 4, 4 * sizeof(float));
                continue;
            }
            if (std::memcmp(was + r * 4, now + r * 4, 3 * sizeof(float)) == 0) continue;
            KeepLength(out + r * 4, was + r * 4, now + r * 4, alpha);
        }
    }

    void ReplayDraw(const Cmd& c, const uint8_t* data, uint32_t di, float alpha) {
        inner_->SetDrawIndex(di);
        const uint8_t* indices = c.d ? data : nullptr;
        int32_t m = di < match_.size() ? match_[di] : -1;
        if (alpha >= 1.0f || m < 0) {
            inner_->Draw(state_, c.a, c.b, c.c, indices);
            return;
        }
        const Rec& now = recs_[di];
        const Rec& was = prev_recs_[size_t(m)];
        std::array<float, 16> keep[3] = {state_.transforms[kView], state_.transforms[kProjection], state_.transforms[kWorld]};
        LerpMatrix(state_.transforms[kView].data(), was.m[0], now.m[0], alpha);
        Lerp(state_.transforms[kProjection].data(), was.m[1], now.m[1], 16, alpha);
        LerpMatrix(state_.transforms[kWorld].data(), was.m[2], now.m[2], alpha);
        bool program = now.program && was.program;
        if (program) {
            vsc_keep_ = state_.vsc;
            const float* to = vsc_pool_[now.vsc].data();
            LerpConstants(state_.vsc[0].data(), prev_vsc_pool_[was.vsc].data(), to, state_.vsc.size(), alpha,
                          HoldsViewport(to, state_.viewport));
        }
        inner_->Draw(state_, c.a, c.b, c.c, indices);
        state_.transforms[kView] = keep[0];
        state_.transforms[kProjection] = keep[1];
        state_.transforms[kWorld] = keep[2];
        if (program) state_.vsc = vsc_keep_;
    }

    static constexpr uint32_t kMaxMultiple = 8;
    static constexpr size_t kVsc = std::tuple_size_v<decltype(State::vsc)>;  // a vertex program's constants
    static constexpr size_t kView = 2, kProjection = 3, kWorld = 256;  // D3DTS_*
    struct Rec {
        uint64_t key = 0;
        bool moves = false;    // not screen space
        bool program = false;  // a vertex program's: its constants, at vsc in the pool
        float m[3][16];        // view, projection, world
        uint32_t vsc = 0;
    };
    bool frame_started_ = false;  // a command of the frame has run
    bool frame_interp_ = false;   // the frame is kept and recorded
    std::vector<Batch*> frame_;   // its batches before the one running
    State frame_start_;           // the state it started from
    uint32_t draw_i_ = 0;
    std::vector<Rec> recs_, prev_recs_;
    std::vector<std::array<float, 4>> vsc_pool_, prev_vsc_pool_;
    std::unordered_map<uint64_t, std::vector<uint32_t>> prev_by_key_;
    std::unordered_map<uint64_t, uint32_t> taken_;
    std::vector<uint8_t> used_;
    std::vector<int32_t> match_;
    struct Why {  // a captured frame's match notes (NoteMatches)
        uint32_t candidates = 0, nth = 0;
        int32_t was = -1;
        float bestd = 0, second = -1;
        uint8_t jump = 0;
    };
    std::vector<Why> why_;
    std::array<std::array<float, 4>, 192> vsc_keep_;
    std::atomic<bool> title_waiting_{false};
    double phase_ = 0, step_ = 0;    // the next display frame, as a fraction of the next game frame; LogicStep()
    std::vector<double> ticks_;      // this game frame's display frames
    Clock::time_point next_show_{};  // when the next display frame is due (not vsync paced)

    std::unique_ptr<Backend> inner_;
    bool live_;
    app::Renderer renderer_;
    uint32_t width_ = 0, height_ = 0;  // the guest size Init had, for a renderer swapped in
    std::vector<Range> ranges_;

    // the title's thread
    struct HeaderCopy {
        uint32_t at = 0;
        uint64_t made = 0;  // ring_pos_ after it was written
        uint8_t bytes[kHeaderBytes];
    };
    std::unordered_map<uint32_t, HeaderCopy> headers_;
    std::vector<uint8_t> ramp_;  // the game's last gamma ramp, given again to a swapped in renderer
    // the last few lookups, in front of the maps (their elements stay put)
    template <typename T>
    struct Recent {
        uint32_t key = 0;
        T* value = nullptr;
    };
    std::array<Recent<HeaderCopy>, 64> recent_headers_{};
    std::array<Recent<uint64_t>, 64> recent_uses_{};
    uint32_t ring_ = 0;
    uint64_t ring_pos_ = 0;
    Batch* cur_ = nullptr;
    State sent_;  // the state as the render thread will have it
    std::unordered_map<uint32_t, uint64_t> last_use_;
    std::unordered_set<uint32_t> written_;  // surfaces drawn since their last read-back, by data address
    std::unordered_set<uint32_t> read_;     // surfaces read back at least once
    std::unordered_set<uint64_t> logged_;   // perf diagnostic: read-backs named once, by address and kind
    uint64_t next_id_ = 0, last_present_ = 0;
    uint64_t presents_ = 0;

    // the render thread
    State state_;

    std::mutex m_;
    std::condition_variable cv_, done_cv_;
    std::deque<Batch*> queue_;
    std::vector<Batch*> free_;
    std::atomic<uint64_t> done_{0};
    bool stop_ = false, exited_ = false;
};

}  // namespace

std::unique_ptr<Backend> CreateThreadedBackend(std::unique_ptr<Backend> inner) {
    return std::make_unique<Threaded>(std::move(inner), false, app::Renderer::D3D12);
}

std::unique_ptr<Backend> CreateThreadedBackend(std::unique_ptr<Backend> inner, app::Renderer renderer) {
    return std::make_unique<Threaded>(std::move(inner), true, renderer);
}

}  // namespace gpu
