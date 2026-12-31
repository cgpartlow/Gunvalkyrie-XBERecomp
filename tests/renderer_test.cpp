// The port's renderers and its render thread (sdk/runtime/gpu) on a made-up title, without the game: each picture they
// show is compared with what it should be. tests\run.bat builds and runs it.
//
//   renderer_test                 every check, on every renderer this PC has; the exit code is the number that failed
//   renderer_test vulkan skip     the checks whose name has every one of these words
//   renderer_test --scene <folder> <options>   one run of the scene, as the checks start it; with "bmp" among the
//                                 options its pictures are saved there too
//
// Each run is a process of its own, as the renderers keep state for good. It writes pictures.bin (a hash and a small
// copy of every picture shown) and values.txt (what the title read back). The scene covers what frame interpolation
// can get wrong: targets with depth and MSAA, one kept across frames, copies, a draw that reads its own target, a
// texture painted again between frames, locks that wait and that do not, visibility counts, a letterboxed cutscene; and
// with "reads", a depth buffer read as colour and a texture whose levels are drawn one by one.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <imgui.h>
#ifdef _WIN32
#include <backends/imgui_impl_win32.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>

#include "platform/linux/images_linux.h"
#include "platform/linux/linux_host.h"
#endif

#include "app/app.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/state.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace fs = std::filesystem;

namespace {
HWND g_hwnd = nullptr;
app::Settings g_settings;
uint32_t g_hz = 120;
float g_scale = 1;
bool g_wide = false;  // a 16:9 display, the title's 3D widened
constexpr float kConsole = 4.0f / 3, kWide = 16.0f / 9;

fs::path Folder() {  // beside the exe: the shader cache and each run's output
#ifndef _WIN32
    return fs::read_symlink("/proc/self/exe").parent_path() / "renderer_test_runs";
#else
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return fs::path(p).parent_path() / "renderer_test";
#endif
}
}  // namespace

// ---- what the renderers take from the rest of the runtime ----

const app::GameInfo app::kGame = {
    .title = L"Renderer test",
    .short_title = L"Renderer test",
    .name = L"RendererTest",
    .log = "renderer_test",
    .settings = "renderer_test.toml",
    .widens_3d = true,
    .letterbox_rows = 84,
    .logic_rate = 60,
};

namespace app {
Renderer DefaultRenderer() { return Renderer::D3D12; }
Settings& Get() { return g_settings; }
void Save() {}
float RenderScale(uint32_t) { return g_scale; }
float DisplayAspect() { return g_wide ? kWide : kConsole; }
float FrameAspect() { return DisplayAspect(); }
float WidenFactor() { return DisplayAspect() / kConsole; }
uint32_t OutputRate() { return g_hz; }
uint32_t RefreshRate() { return g_hz; }
fs::path ExeDir() { return Folder(); }
void* Window() { return g_hwnd; }
std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}
}  // namespace app

namespace logx {
void Write(Level level, const char* format, ...) {
    if (level == Level::Debug || level == Level::Info) return;
    va_list args;
    va_start(args, format);
    std::printf(level == Level::Error ? "error: " : "log: ");
    std::vprintf(format, args);
    std::printf("\n");
    va_end(args);
}
}  // namespace logx

namespace kernel {
uint8_t* g_base = nullptr;
const HostPicture* KeptHostDisplay(const void*, uint32_t, uint32_t, uint32_t) { return nullptr; }
void WriteState(const fs::path&) {}
Thread* Current() { return nullptr; }
std::vector<StackEntry> GuestStack(const X86Context&, int) { return {}; }
}  // namespace kernel

namespace {
constexpr uint32_t kGuestMemory = 256u << 20;
uint32_t g_top = 0x10000;  // the guest memory handed out so far; never given back
}  // namespace

namespace mem {
uint32_t AllocSystem(uint32_t size, uint32_t align) {
    g_top = (g_top + align - 1) & ~(align - 1);
    uint32_t at = g_top;
    g_top += size;
    return at;
}
bool IsCommitted(uint32_t va) { return va < kGuestMemory; }
void LeaveOut(uint32_t) {}
uint32_t VirtualFromPhysical(uint32_t pa) { return pa; }
}  // namespace mem

namespace {

using namespace gpu;

// ---- one run: what is shown, written down ----

constexpr uint32_t kThumbW = 80, kThumbH = 60;
struct Picture {
    int32_t frame = 0;  // the title's
    int32_t shown = 0;  // which of the pictures shown for it, from 0
    int32_t last = 0;   // the last of them
    int32_t pad = 0;
    uint64_t hash = 0;
    uint8_t thumb[kThumbW * kThumbH * 3] = {};
};

std::string g_options;
bool Has(const char* option) { return (" " + g_options + " ").find(" " + std::string(option) + " ") != std::string::npos; }

FILE* g_pictures = nullptr;
FILE* g_values = nullptr;
fs::path g_out;

void SaveBmp(const fs::path& path, const kernel::HostPicture& p) {
#ifndef _WIN32
    linuxhost::SavePng(fs::path(path).replace_extension(".png"), p.w, p.h, p.px);
#else
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return;
    BITMAPFILEHEADER h{};
    BITMAPINFOHEADER b{};
    h.bfType = 0x4D42;
    h.bfOffBits = sizeof(h) + sizeof(b);
    h.bfSize = h.bfOffBits + DWORD(p.px.size());
    b.biSize = sizeof(b);
    b.biWidth = LONG(p.w);
    b.biHeight = -LONG(p.h);
    b.biPlanes = 1;
    b.biBitCount = 32;
    std::fwrite(&h, sizeof(h), 1, f);
    std::fwrite(&b, sizeof(b), 1, f);
    std::fwrite(p.px.data(), 1, p.px.size(), f);
    std::fclose(f);
#endif
}

uint64_t HashColours(const uint8_t* bgra, size_t pixels) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < pixels; i++)
        for (int c = 0; c < 3; c++) h = (h ^ bgra[i * 4 + size_t(c)]) * 1099511628211ull;
    return h;
}

void WriteDown(const kernel::HostPicture& p, int frame, int shown, bool last) {
    auto out = std::make_unique<Picture>();
    out->frame = frame;
    out->shown = shown;
    out->last = last;
    out->hash = HashColours(p.px.data(), size_t(p.w) * p.h);
    for (uint32_t ty = 0; ty < kThumbH; ty++)
        for (uint32_t tx = 0; tx < kThumbW; tx++) {
            uint32_t x0 = tx * p.w / kThumbW, x1 = (tx + 1) * p.w / kThumbW, y0 = ty * p.h / kThumbH, y1 = (ty + 1) * p.h / kThumbH;
            uint32_t sum[3] = {}, n = 0;
            for (uint32_t y = y0; y < y1; y++)
                for (uint32_t x = x0; x < x1; x++, n++)
                    for (size_t c = 0; c < 3; c++) sum[c] += p.px[(size_t(y) * p.w + x) * 4 + c];
            for (size_t c = 0; c < 3; c++) out->thumb[(ty * kThumbW + tx) * 3 + c] = uint8_t(sum[c] / std::max(n, 1u));
        }
    std::fwrite(out.get(), sizeof(Picture), 1, g_pictures);
    if (Has("bmp")) SaveBmp(g_out / (std::to_string(frame) + "_" + std::to_string(shown) + ".bmp"), p);
}

// between the render thread and the renderer: every present's picture is written down before it goes
class Watched final : public Backend {
public:
    explicit Watched(std::unique_ptr<Backend> inner) : inner_(std::move(inner)) {}
    bool Init(uint32_t w, uint32_t h) override { return inner_->Init(w, h); }
    void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
               uint32_t stencil) override {
        inner_->Clear(s, count, rects, flags, color, z, stencil);
    }
    void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override {
        inner_->Draw(s, prim, start, count, indices);
    }
    void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t rects, uint32_t points, float kx,
              float ky) override {
        inner_->Copy(src, dst, count, rects, points, kx, ky);
    }
    void Present(const Surface& front) override {
        kernel::HostPicture p;
        if (inner_->ReadPicture(front.data, p)) WriteDown(p, frame_, shown_, !replay_);
        inner_->Present(front);
        shown_++;
        if (!replay_) frame_++, shown_ = 0;
    }
    void Command(const State& s, uint32_t id, const float* p, uint32_t n) override { inner_->Command(s, id, p, n); }
    void Sync(uint32_t data, uint32_t size) override { inner_->Sync(data, size); }
    bool ReadPicture(uint32_t data, kernel::HostPicture& out) override { return inner_->ReadPicture(data, out); }
    void SyncLate(uint32_t data) override { inner_->SyncLate(data); }
    bool DeliverLate(uint32_t data) override { return inner_->DeliverLate(data); }
    void RecordLate(uint32_t data) override { inner_->RecordLate(data); }
    void Flush() override { inner_->Flush(); }
    void SetGamma(const uint8_t* ramp) override { inner_->SetGamma(ramp); }
    void ClearReport() override { inner_->ClearReport(); }
    void GetReport(uint32_t report) override { inner_->GetReport(report); }
    void WaitGpuFrame(uint64_t n) override { inner_->WaitGpuFrame(n); }
    bool Lost() override { return inner_->Lost(); }
    bool CanReplay() const override { return inner_->CanReplay(); }
    void BeginRecord(bool on) override { inner_->BeginRecord(on); }
    bool Replayable() const override { return inner_->Replayable(); }
    void DropRecorded() override { inner_->DropRecorded(); }
    void SetReplay(bool on) override {
        replay_ = on;
        inner_->SetReplay(on);
    }
    void SetDrawIndex(uint32_t i) override { inner_->SetDrawIndex(i); }
    bool Capturing() const override { return inner_->Capturing(); }
    void CaptureNote(const char* note) override { inner_->CaptureNote(note); }

private:
    std::unique_ptr<Backend> inner_;
    bool replay_ = false;
    int frame_ = 0, shown_ = 0;
};

// ---- the made-up title ----

constexpr uint32_t kW = 640, kH = 480;
constexpr uint32_t kFmtA8R8G8B8 = 0x06, kFmtLinA8R8G8B8 = 0x12, kFmtLinD24S8 = 0x2E;
constexpr uint32_t kTriangles = 5, kStrip = 6;  // D3DPRIMITIVETYPE
constexpr uint32_t kFvf3d = 0x002 | 0x040 | 0x100, kFvf2d = 0x004 | 0x040 | 0x100;  // XYZ or XYZRHW, DIFFUSE, TEX1
constexpr uint32_t kClearAll = kClearTarget | kClearZ | kClearStencil;
constexpr uint32_t kView = 2, kProjection = 3, kWorld = 256;  // D3DTS_*

struct Vertex3d {
    float x, y, z;
    uint32_t colour;
    float u, v;
};
struct Vertex2d {
    float x, y, z, rhw;
    uint32_t colour;
    float u, v;
};

uint32_t MakeHeader(uint32_t common, uint32_t data, uint32_t format, uint32_t size) {
    uint32_t h = mem::AllocSystem(32, 32);
    const uint32_t words[5] = {common, data, 0, format, size};
    for (uint32_t i = 0; i < 5; i++) kernel::W32(h + i * 4, words[i]);
    return h;
}

struct Canvas {  // a surface and the texture that reads it
    Surface surface;
    uint32_t texture = 0;
    uint32_t w = 0, h = 0;
};
Canvas MakeCanvas(uint32_t w, uint32_t h, uint32_t format) {
    uint32_t pitch = (w * 4 + 63) & ~63u;
    uint32_t data = mem::AllocSystem(pitch * h, 4096);
    uint32_t fmt = format << 8 | 0x20 | 1 << 16, size = (w - 1) | (h - 1) << 12 | (pitch / 64 - 1) << 24;
    Canvas c;
    c.w = w;
    c.h = h;
    c.texture = MakeHeader(0x40001, data, fmt, size);
    c.surface = {MakeHeader(0x50001, data, fmt, size), data, fmt, size};
    return c;
}

class Title {
public:
    explicit Title(Backend& backend) : b_(backend) {
        const uint32_t cube = mem::AllocSystem(sizeof(Vertex3d) * 36, 64);
        MakeCube(static_cast<Vertex3d*>(kernel::HostPtr(cube)));
        cube_ = MakeHeader(1, cube, 0, 0);
        ring_data_ = mem::AllocSystem(sizeof(Vertex2d) * kRing, 64);
        ring_ = MakeHeader(1, ring_data_, 0, 0);
        texels_ = mem::AllocSystem(64 * 64 * 4, 4096);
        texture_ = MakeHeader(0x40001, texels_, kFmtA8R8G8B8 << 8 | 0x20 | 1 << 16 | 6 << 20 | 6 << 24, 0);
        // small_z_'s memory as a colour texture, and a 64 x 64 texture with a surface for each of its 4 levels
        words_ = MakeHeader(0x40001, small_z_.surface.data, kFmtLinA8R8G8B8 << 8 | 0x20 | 1 << 16, small_z_.surface.size);
        uint32_t at = mem::AllocSystem(64 * 64 * 4 * 2, 4096);
        levels_ = MakeHeader(0x40001, at, kFmtA8R8G8B8 << 8 | 0x20 | kLevels << 16 | 6 << 20 | 6 << 24, 0);
        for (uint32_t l = 0; l < kLevels; l++) {
            uint32_t log2 = 6 - l, format = kFmtA8R8G8B8 << 8 | 0x20 | 1 << 16 | log2 << 20 | log2 << 24;
            level_[l].w = level_[l].h = 1u << log2;
            level_[l].surface = {MakeHeader(0x50001, at, format, 0), at, format, 0};
            at += level_[l].w * level_[l].h * 4;
        }
        report_ = mem::AllocSystem(64, 64);
        FirstState();
    }

    void Frame(uint32_t n) {
        const float t = float(n) * 0.05f;
        Blend(false);
        if (n % 5 == 0) Paint(n);
        // a small picture with depth, off the screen
        Target(small_, &small_z_);
        b_.Clear(s_, 0, nullptr, kClearAll, 0xFF203000u + n % 64, 1, 0);
        Texture(texture_);
        Place(t * 2, 0, 0, 4, 1);
        Cube();
        // one drawn every eighth frame and read in every one; "early" reads it before it is drawn in those too
        const bool redraw = n % 8 == 0, early = Has("early");
        if (redraw && (!early || !n)) DrawKept(n, t);
        const bool reads = Has("reads");
        if (reads && n % 3 == 0)  // each level a colour of its own, not drawn every frame
            for (uint32_t l = 0; l < kLevels; l++) {
                Target(level_[l], nullptr);
                const uint32_t colours[kLevels] = {0xFFE03020, 0xFF30E020, 0xFF2030E0, 0xFFE0E020};
                b_.Clear(s_, 0, nullptr, kClearTarget, colours[l] + n * 0x000102, 1, 0);
                Texture(0);
                Quad(0, 0, float(level_[l].w) / 2, float(level_[l].h) / 2, 0xFFFFFFFF);
            }
        // the scene
        Screen();
        b_.Clear(s_, 0, nullptr, kClearAll, 0xFF101828, 1, 0);
        for (int i = 0; i < 6; i++) {
            Texture(texture_);
            const float at = t + float(i);
            Place(at, std::sin(at) * 3.5f, std::cos(t * 1.3f + float(i)) * 2, 8 + float(i) * 0.7f, 0.8f);
            Cube();
        }
        s_.rs[kRsZEnable] = 0;
        Show(kept_, 420, 20, 200, 150);
        if (redraw && early && n) {
            DrawKept(n, t);
            Screen();
            s_.rs[kRsZEnable] = 0;
        }
        Show(small_, 240, 10, 128, 128);
        if (reads) {
            Texture(words_);
            Quad(330, 150, 80, 80, 0xFFFF0000, float(small_z_.w), float(small_z_.h));  // the depth's middle byte
            Texture(levels_);
            s_.tss[0][kTssMipFilter] = 1;
            for (int i = 0; i < 4; i++) Quad(100 + float(i) * 70, 250, float(64 >> i), float(64 >> i), 0xFFFFFFFF);
            s_.tss[0][kTssMipFilter] = 0;
        }
        const bool count = Has("count") && n % 6 == 3;
        if (count) {
            b_.ClearReport();
            s_.simple[kMCountEnable >> 2] = 1;
            Texture(0);
            Quad(10, 400, 40, 20, 0xFF00FF00);
            s_.simple[kMCountEnable >> 2] = 0;
            kernel::W32(report_ + 12, 1);
            b_.GetReport(report_);
        }
        if (Has("lock") && n % 7 == 2) {  // waits for what was drawn
            b_.Sync(small_.surface.data, 0);
            std::fprintf(g_values, "lock in frame %u: %016llx\n", n,
                         static_cast<unsigned long long>(HashColours(
                             static_cast<const uint8_t*>(kernel::HostPtr(small_.surface.data)), size_t(small_.w) * small_.h)));
        }
        if (Has("late") && n > 20) b_.SyncLate(small_.surface.data);  // does not
        b_.Copy(screen_.surface, copy_.surface, 0, 0, 0, 1, 1);
        Show(copy_, 20, 20, 160, 120);
        if (n % 9 == 4) PaintByHand(n);
        Show(by_hand_, 500, 340, 100, 100);
        Show(screen_, 200, 330, 200, 130, 0xFFC0FFC0);  // the screen, onto itself
        Blend(true);
        Texture(0);
        Quad(0, 440, float(kW), 40, 0x80FF8000);
        Blend(false);
        // as many draws as fill a batch of the render thread's (kBatchCommands): the title goes on, and may paint the
        // texture again, while the frame's last batch still draws the frames between
        for (int i = 0; i < 80; i++) Quad(float(i) * 8, 470, 6, 6, 0xFF000000u | uint32_t(i) * 0x030201);
        if (Has("bands")) Bands();
        b_.Present(screen_.surface);
        if (count) {
            b_.Flush();
            std::fprintf(g_values, "count in frame %u: %u, status %u\n", n, kernel::R32(report_ + 8), kernel::R32(report_ + 12));
        }
    }

    // the screen after the frame, as the title's own read of it: for a run whose renderer is changed under it
    void WriteDownScreen(uint32_t n) {
        kernel::HostPicture p;
        if (b_.ReadPicture(screen_.surface.data, p)) WriteDown(p, int(n), 0, true);
    }

private:
    static constexpr uint32_t kRing = 16384, kLevels = 4;

    static void MakeCube(Vertex3d* v) {
        const float corner[4][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
        for (uint32_t f = 0; f < 6; f++)
            for (int k : {0, 1, 2, 2, 1, 3}) {
                float p[3];
                p[f / 2] = f & 1 ? 1.0f : -1.0f;
                p[(f / 2 + 1) % 3] = corner[k][0];
                p[(f / 2 + 2) % 3] = corner[k][1];
                uint32_t colour = 0xFF000000u | (0x40u + f * 30) << 16 | (0xF0u - f * 25) << 8 | (0x80u + f * 15);
                *v++ = {p[0], p[1], p[2], colour, (corner[k][0] + 1) / 2, (corner[k][1] + 1) / 2};
            }
    }

    void Transform(uint32_t which, const float (&m)[16]) { std::copy(m, m + 16, s_.transforms[which].begin()); }

    void FirstState() {
        const float one[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        Transform(kView, one);
        for (uint32_t i = 16; i < 20; i++) Transform(i, one);
        // as the port's camera hook leaves it: 4:3, or as wide as the display
        const float cot = 1.8f, near_z = 0.5f, far_z = 100, q = far_z / (far_z - near_z);
        Transform(kProjection, {cot / app::DisplayAspect(), 0, 0, 0, 0, cot, 0, 0, 0, 0, q, 1, 0, 0, -near_z * q, 0});
        const std::pair<uint32_t, uint32_t> simple[] = {{kMZFunc, 0x203},           {kMZWriteEnable, 1},
                                                        {kMColorWriteEnable, 0x01010101}, {kMAlphaFunc, 0x207},
                                                        {kMBlendOp, 0x8006},        {kMShadeMode, 0x1D01}};
        for (auto [method, value] : simple) s_.simple[method >> 2] = value;
        s_.rs[kRsFillMode] = 0x1B02;
        s_.rs[kRsColorVertex] = 1;
        s_.rs[kRsMultiSampleAntiAlias] = 1;
        s_.rs[kRsMultiSampleMask] = 0xFFFFFFFF;
        s_.rs[kRsTextureFactor] = 0xFFFFFFFF;
        s_.rs[kRsFrontFace] = 0x901;
        for (uint32_t i = 0; i < 4; i++) {
            auto& t = s_.tss[i];
            t[kTssColorOp] = t[kTssAlphaOp] = 1;  // off
            t[kTssAddressU] = t[kTssAddressV] = t[kTssAddressW] = 1;
            t[kTssMagFilter] = t[kTssMinFilter] = 2;
            t[kTssMaxAnisotropy] = t[kTssResultArg] = 1;
            t[kTssTexCoordIndex] = i;
        }
    }

    void Target(const Canvas& c, const Canvas* z) {
        s_.rt = c.surface;
        s_.zs = z ? z->surface : Surface{};
        s_.viewport = {0, 0, c.w, c.h, 0, 1};
        s_.rs[kRsZEnable] = z != nullptr;
    }
    void Screen() { Target(screen_, &screen_z_); }

    void Texture(uint32_t header) {  // times the vertex colour, or that alone
        s_.textures[0] = header;
        auto& t = s_.tss[0];
        t[kTssColorOp] = t[kTssAlphaOp] = header ? 4 : 2;
        t[kTssColorArg1] = t[kTssAlphaArg1] = header ? 2 : 0;
        t[kTssColorArg2] = t[kTssAlphaArg2] = 0;
    }

    void Blend(bool on) {
        s_.simple[kMBlendEnable >> 2] = on;
        s_.simple[kMSrcBlend >> 2] = 0x302;
        s_.simple[kMDestBlend >> 2] = 0x303;
    }

    void Place(float turn, float x, float y, float z, float size) {
        const float c = std::cos(turn) * size, s = std::sin(turn) * size;
        Transform(kWorld, {c, 0, s, 0, 0, size, 0, 0, -s, 0, c, 0, x, y, z, 1});
    }

    void Cube() {
        s_.vs_handle = kFvf3d;
        s_.streams[0] = {cube_, sizeof(Vertex3d), 0};
        b_.Draw(s_, kTriangles, 0, 36, nullptr);
    }

    // screen space vertices, each draw's in its own part of a buffer, as a title's ring
    void Draw2d(uint32_t prim, const std::vector<Vertex2d>& v) {
        uint32_t n = uint32_t(v.size());
        if (at_ + n > kRing) at_ = 0;
        std::memcpy(kernel::HostPtr(ring_data_ + at_ * uint32_t(sizeof(Vertex2d))), v.data(), n * sizeof(Vertex2d));
        s_.vs_handle = kFvf2d;
        s_.streams[0] = {ring_, sizeof(Vertex2d), 0};
        b_.Draw(s_, prim, at_, n, nullptr);
        at_ += n;
    }
    void Quad(float x, float y, float w, float h, uint32_t colour, float u = 1, float v = 1) {
        Draw2d(kStrip, {{x, y, 0.5f, 1, colour, 0, 0},
                        {x + w, y, 0.5f, 1, colour, u, 0},
                        {x, y + h, 0.5f, 1, colour, 0, v},
                        {x + w, y + h, 0.5f, 1, colour, u, v}});
    }
    void Show(const Canvas& c, float x, float y, float w, float h, uint32_t colour = 0xFFFFFFFF) {
        Texture(c.texture);
        Quad(x, y, w, h, colour, float(c.w), float(c.h));  // a linear texture is read by the texel
    }

    // a cutscene's letterbox, the two bands in one draw (screen_fit.h Bands)
    void Bands() {
        std::vector<Vertex2d> v;
        const float w = float(kW), h = float(kH);
        for (auto [top, bottom] : {std::pair{0.0f, 84.0f}, std::pair{h - 84, h}})
            for (auto [x, y] : {std::pair{0.0f, top}, {w, top}, {0.0f, bottom}, {0.0f, bottom}, {w, top}, {w, bottom}})
                v.push_back({x, y, 0.5f, 1, 0xFF000000, 0, 0});
        Texture(0);
        Draw2d(kTriangles, v);
    }

    void DrawKept(uint32_t n, float t) {
        Target(kept_, &screen_z_);
        b_.Clear(s_, 0, nullptr, kClearAll, 0xFF300000u + (n * 5 & 255), 1, 0);
        Texture(texture_);
        Place(-t, 0, 0, 5, 1.2f);
        Cube();
    }

    // locked as the XDK's Lock does: once the draws that read it are taken
    void Paint(uint32_t n) {
        b_.WaitResource(texture_);
        auto* p = static_cast<uint32_t*>(kernel::HostPtr(texels_));
        for (uint32_t i = 0; i < 64 * 64; i++) p[i] = 0xFF404040u | ((i * 2654435761u + n * 7919u) >> 8 & 0xFFFFFF);
        MarkDirty(texture_);
    }
    void PaintByHand(uint32_t n) {
        b_.WaitResource(by_hand_.texture);
        auto* p = static_cast<uint32_t*>(kernel::HostPtr(by_hand_.surface.data));
        for (uint32_t i = 0; i < by_hand_.w * by_hand_.h; i++) p[i] = 0xFF000000u | i * n * 37;
        MarkDirty(by_hand_.texture);
    }

    Backend& b_;
    State s_;
    Canvas screen_ = MakeCanvas(kW, kH, kFmtLinA8R8G8B8), screen_z_ = MakeCanvas(kW, kH, kFmtLinD24S8);
    Canvas small_ = MakeCanvas(256, 256, kFmtLinA8R8G8B8), small_z_ = MakeCanvas(256, 256, kFmtLinD24S8);
    Canvas kept_ = MakeCanvas(kW, kH, kFmtLinA8R8G8B8), copy_ = MakeCanvas(kW, kH, kFmtLinA8R8G8B8);
    Canvas by_hand_ = MakeCanvas(128, 128, kFmtLinA8R8G8B8);
    Canvas level_[kLevels];
    uint32_t words_ = 0, levels_ = 0;
    uint32_t cube_ = 0, ring_ = 0, ring_data_ = 0, at_ = 0, texels_ = 0, texture_ = 0, report_ = 0;
};

// the options: d3d12 or vulkan; hz90, hz120, hz144, hz240; off (no interpolation); skip (skip_unseen_pass); ms4; x2;
// wide; bands; zoomoff; lock; late; count; early; reads; live (the renderer switched and skip_unseen_pass flipped as it goes)
constexpr uint32_t kFrames = 60;

int RunScene(const fs::path& out) {
    std::error_code ec;
    fs::create_directories(out, ec);
    g_out = out;
    g_pictures = _wfopen((out / "pictures.bin").c_str(), L"wb");
    g_values = _wfopen((out / "values.txt").c_str(), L"wb");
    if (!g_pictures || !g_values) return 2;
    for (uint32_t hz : {90u, 144u, 240u})
        if (Has(("hz" + std::to_string(hz)).c_str())) g_hz = hz;
    if (Has("x2")) g_scale = 2;
    g_wide = Has("wide");
    app::Settings& s = g_settings;
    s.fps_cap = app::kFpsCapRefresh;
    s.vsync = false;  // paced by its own clock, whatever this monitor's rate
    s.hdr_output = s.custom_textures = s.generated_textures = s.async_shaders = s.precreate_pipelines = false;
    s.msaa = Has("ms4") ? 4 : 0;
    s.frame_interpolation = !Has("off");
    s.skip_unseen_pass = Has("skip");
    s.cutscene_zoom = Has("zoomoff") ? app::kCutsceneOff : app::kCutsceneFill;
    s.renderer = Has("vulkan") ? app::Renderer::Vulkan : app::Renderer::D3D12;
    if (Renderer(s.renderer) != s.renderer) return 3;  // not on this PC

#ifndef _WIN32
    void* memory = mmap(nullptr, kGuestMemory, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) return 2;
    kernel::g_base = static_cast<uint8_t*>(memory);
    if (!SDL_Init(SDL_INIT_VIDEO)) return 2;
    const int height = 480, width = int(std::lround(float(height) * app::DisplayAspect()));
    SDL_Window* window = SDL_CreateWindow("Renderer test", width, height, SDL_WINDOW_VULKAN | SDL_WINDOW_BORDERLESS);
    if (!window) return std::printf("no window: %s\n", SDL_GetError()), 2;
    g_hwnd = window;
    linuxhost::View().window = window;
    linuxhost::View().width = width, linuxhost::View().height = height;
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
#else
    kernel::g_base = static_cast<uint8_t*>(VirtualAlloc(nullptr, kGuestMemory, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!kernel::g_base) return 2;
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"RendererTest";
    RegisterClassW(&wc);
    const int height = 480, width = int(std::lround(float(height) * app::DisplayAspect()));
    g_hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"Renderer test", WS_POPUP, 0, 0, width,
                             height, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplWin32_Init(g_hwnd);
#endif

    const bool live = Has("live");
    std::unique_ptr<Backend> renderer = CreateRenderer(s.renderer);
    std::unique_ptr<Backend> b = live ? CreateThreadedBackend(std::move(renderer), s.renderer)
                                      : CreateThreadedBackend(std::make_unique<Watched>(std::move(renderer)));
    if (!b->Init(kW, kH)) return 2;
    Title title(*b);
    const bool both = Renderer(app::Renderer::Vulkan) == app::Renderer::Vulkan;
    for (uint32_t n = 0; n < kFrames; n++) {
#ifndef _WIN32
        for (SDL_Event e; SDL_PollEvent(&e);) {}
#else
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
#endif
        title.Frame(n);
        if (!live) continue;
        title.WriteDownScreen(n);
        if (n % 5 == 3) s.skip_unseen_pass = !s.skip_unseen_pass;
        // to Vulkan for frames 12 to 23, then back
        if (both && n == 11) s.renderer = app::Renderer::Vulkan;
        if (both && n == 23) s.renderer = app::Renderer::D3D12;
    }
    b->Flush();
    std::fclose(g_pictures);
    std::fclose(g_values);
    std::fflush(stdout);
    // the renderers' threads are left where they are
#ifndef _WIN32
    std::_Exit(0);
#else
    TerminateProcess(GetCurrentProcess(), 0);
#endif
    return 0;
}

// ---- the checks ----

struct Run {
    int code = -1;
    std::map<std::pair<int, int>, Picture> pictures;  // by frame and place in it
    std::map<int, Picture> last;                      // each frame's last
    std::string values, log;
};

std::string ReadText(const fs::path& path) {
    std::string text;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char part[4096];
        for (size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0;) text.append(part, n);
        std::fclose(f);
    }
    return text;
}

// a run of the scene with these options, once however many checks use it
const Run& RunOf(const std::string& options) {
    static std::map<std::string, Run> runs;
    auto [it, added] = runs.try_emplace(options);
    Run& r = it->second;
    if (!added) return r;
    std::string name = options;
    std::replace(name.begin(), name.end(), ' ', '_');
    fs::path out = Folder() / name, log = out / "log.txt";
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::create_directories(out, ec);
#ifndef _WIN32
    std::vector<std::string> words{fs::read_symlink("/proc/self/exe").string(), "--scene", out.string()};
    std::istringstream split(options);
    for (std::string w; split >> w;) words.push_back(w);
    std::vector<char*> argv;
    for (std::string& w : words) argv.push_back(w.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t to;
    posix_spawn_file_actions_init(&to);
    posix_spawn_file_actions_addopen(&to, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&to, 1, 2);
    pid_t pid = 0;
    if (posix_spawn(&pid, argv[0], &to, nullptr, argv.data(), environ) == 0) {
        int status = 0;
        for (int i = 0; i < 18000 && waitpid(pid, &status, WNOHANG) == 0; i++) {
            if (i == 17999) kill(pid, SIGKILL), waitpid(pid, &status, 0);
            Sleep(10);
        }
        r.code = WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status) == SIGKILL ? 4 : 128 + WTERMSIG(status);
    }
    posix_spawn_file_actions_destroy(&to);
#else
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --scene \"" + out.wstring() + L"\" " +
                           std::wstring(options.begin(), options.end());
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE file = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = file;
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        if (WaitForSingleObject(pi.hProcess, 180000) != WAIT_OBJECT_0) {
            TerminateProcess(pi.hProcess, 4);
            WaitForSingleObject(pi.hProcess, 5000);
        }
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        r.code = int(code);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
#endif
    r.log = ReadText(log);
    r.values = ReadText(out / "values.txt");
    if (FILE* f = _wfopen((out / "pictures.bin").c_str(), L"rb")) {
        for (auto p = std::make_unique<Picture>(); std::fread(p.get(), sizeof(Picture), 1, f) == 1;) {
            r.pictures[{p->frame, p->shown}] = *p;
            if (p->last) r.last[p->frame] = *p;
        }
        std::fclose(f);
    }
    return r;
}

// two pictures' small copies: their largest difference, 0 to 255, and how many of the 4800 spots differ by over 40
struct Apart {
    int most = 0;
    int spots = 0;
};
Apart Difference(const Picture& a, const Picture& b) {
    Apart d;
    for (size_t i = 0; i < std::size(a.thumb); i += 3) {
        int v = 0;
        for (size_t c = 0; c < 3; c++) v = std::max(v, std::abs(int(a.thumb[i + c]) - int(b.thumb[i + c])));
        d.most = std::max(d.most, v);
        d.spots += v > 40;
    }
    return d;
}

struct Result {
    bool ok = false;
    std::string text;
};

std::string Ran(const Run& r) {
    if (r.code == 0) return "";
    std::string end = r.log.size() > 600 ? r.log.substr(r.log.size() - 600) : r.log;
    return (r.code == 4 ? "the scene hung" : "the scene ended with code " + std::to_string(r.code)) + "\n" + end;
}

// the pictures in both, at least so many, the same to the last pixel
template <typename Key>
Result Same(const std::map<Key, Picture>& a, const std::map<Key, Picture>& b, size_t least) {
    size_t both = 0, off = 0;
    std::string where;
    for (const auto& [key, p] : a) {
        auto it = b.find(key);
        if (it == b.end()) continue;
        both++;
        if (p.hash == it->second.hash) continue;
        Apart d = Difference(p, it->second);
        if (off++ < 6) where += " " + std::to_string(p.frame) + "." + std::to_string(p.shown) + " (by " + std::to_string(d.most) + ")";
    }
    Result r;
    r.ok = both >= least && !off;
    r.text = std::to_string(both) + " pictures";
    if (both < least) r.text += ", " + std::to_string(least) + " expected";
    if (off) r.text += ", " + std::to_string(off) + " differ: frame" + where;
    return r;
}

Result SameLast(const std::string& a, const std::string& b) {
    const Run &x = RunOf(a), &y = RunOf(b);
    if (std::string bad = Ran(x) + Ran(y); !bad.empty()) return {false, bad};
    return Same(x.last, y.last, kFrames);
}

// how many pictures interpolation shows for a frame (render_thread.cpp Interpolate), the first having none before it
std::vector<int> Shown(uint32_t hz) {
    std::vector<int> n{1};
    const double step = 60.0 / hz;
    for (double phase = step; n.size() < kFrames;) {
        int shown = 0;
        double at = phase;
        for (; at <= 1.0 + 1e-6; at += step) shown++;
        n.push_back(shown);
        phase = std::min(at - step, 1.0) + step - 1.0;
        if (phase <= 1e-6) phase += step;
    }
    return n;
}

// every picture. While the title waits on the GPU the frames between are left out, not the same ones each time: a
// frame that has not all of them in both runs is compared by its last alone
Result SameAll(uint32_t hz, const std::string& a, const std::string& b) {
    const Run &x = RunOf(a), &y = RunOf(b);
    if (std::string bad = Ran(x) + Ran(y); !bad.empty()) return {false, bad};
    const std::vector<int> shown = Shown(hz);
    auto count = [](const Run& r, int frame) {
        return int(std::count_if(r.pictures.begin(), r.pictures.end(), [&](const auto& p) { return p.first.first == frame; }));
    };
    std::map<std::pair<int, int>, Picture> whole;
    int frames = 0;
    for (int f = 0; f < int(kFrames); f++) {
        int nx = count(x, f), ny = count(y, f);
        if (nx > shown[size_t(f)] || ny > shown[size_t(f)]) return {false, "frame " + std::to_string(f) + " was shown too often"};
        if (nx != shown[size_t(f)] || ny != nx) continue;
        frames++;
        for (int i = 0; i < nx; i++) whole[{f, i}] = x.pictures.at({f, i});
    }
    if (Result last = Same(x.last, y.last, kFrames); !last.ok) return last;
    if (frames < 15) return {false, "only " + std::to_string(frames) + " frames were shown whole"};
    return Same(whole, y.pictures, whole.size());
}

Result SameValues(const std::string& a, const std::string& b) {
    const Run &x = RunOf(a), &y = RunOf(b);
    if (std::string bad = Ran(x) + Ran(y); !bad.empty()) return {false, bad};
    size_t n = size_t(std::count(x.values.begin(), x.values.end(), '\n'));
    if (x.values != y.values) return {false, "what the title read differs (values.txt)"};
    return {n > 0, std::to_string(n) + " values"};
}

// how much of a row of the small copies is black
double Black(const Picture& p, uint32_t row) {
    uint32_t n = 0;
    for (uint32_t x = 0; x < kThumbW; x++) {
        const uint8_t* c = p.thumb + (row * kThumbW + x) * 3;
        n += c[0] < 4 && c[1] < 4 && c[2] < 4;
    }
    return double(n) / kThumbW;
}

// a letterboxed cutscene fills a wide display: no black at the top and the bottom from the second frame on, and bands
// there with the zoom off
Result Zooms(const std::string& renderer) {
    const Run &on = RunOf(renderer + " hz120 wide bands"), &off = RunOf(renderer + " hz120 wide bands zoomoff");
    if (std::string bad = Ran(on) + Ran(off); !bad.empty()) return {false, bad};
    int wrong_on = 0, wrong_off = 0;
    for (const auto& [frame, p] : on.last) wrong_on += frame >= 2 && (Black(p, 1) > 0.5 || Black(p, kThumbH - 2) > 0.5);
    for (const auto& [frame, p] : off.last) wrong_off += Black(p, 1) < 0.9 || Black(p, kThumbH - 2) < 0.9;
    if (wrong_on) return {false, "still has its bands in " + std::to_string(wrong_on) + " of " + std::to_string(on.last.size()) + " frames"};
    if (wrong_off) return {false, "with the zoom off its bands are missing in " + std::to_string(wrong_off) + " frames"};
    return {on.last.size() == kFrames, std::to_string(on.last.size()) + " frames"};
}

// two renderers' pictures alike: edges may fall a pixel apart, a few spots of the small copies, but no part may be wrong
Result Alike(const std::string& a, const std::string& b) {
    const Run &x = RunOf(a), &y = RunOf(b);
    if (std::string bad = Ran(x) + Ran(y); !bad.empty()) return {false, bad};
    int worst = 0, at = 0;
    size_t both = 0;
    for (const auto& [frame, p] : x.last) {
        auto it = y.last.find(frame);
        if (it == y.last.end()) continue;
        both++;
        int spots = Difference(p, it->second).spots;
        if (spots > worst) worst = spots, at = frame;
    }
    std::string text = std::to_string(both) + " frames";
    if (worst) text += ", " + std::to_string(worst) + " of 4800 spots differ in frame " + std::to_string(at);
    return {both == kFrames && worst <= 12, text};
}

// the renderer switched under the title and back: a new one starts without the old one's targets, so its pictures are
// right again once the one kept across frames is drawn anew, in frame 32
Result Switches() {
    const Run &x = RunOf("d3d12 hz120 off"), &y = RunOf("d3d12 hz120 live");
    if (std::string bad = Ran(x) + Ran(y); !bad.empty()) return {false, bad};
    std::map<int, Picture> after;
    for (const auto& [frame, p] : y.last)
        if (frame < 11 || frame >= 32) after[frame] = p;
    return Same(after, x.last, 11 + kFrames - 32);
}

int RunChecks(const std::vector<std::string>& words) {
    std::vector<std::pair<std::string, std::function<Result()>>> checks;
    for (std::string r : {"d3d12", "vulkan"}) {
        const app::Renderer which = r == "vulkan" ? app::Renderer::Vulkan : app::Renderer::D3D12;
        if (Renderer(which) != which) {
            std::printf("  --    %s is not on this PC\n", r.c_str());
            continue;
        }
        checks.push_back({r + ": interpolation keeps the game's own frames, 120 Hz", [=] { return SameLast(r + " hz120 off", r + " hz120"); }});
        checks.push_back({r + ": interpolation keeps the game's own frames, 240 Hz, MSAA, 200%",
                          [=] { return SameLast(r + " hz120 ms4 x2 off", r + " hz240 ms4 x2"); }});
        checks.push_back({r + ": locks and visibility counts with interpolation",
                          [=] { return SameValues(r + " hz120 lock late count off", r + " hz144 lock late count"); }});
        checks.push_back({r + ": letterboxed cutscene zoom", [=] { return Zooms(r); }});
        checks.push_back({r + ": depth read as colour and drawn mip levels, with interpolation",
                          [=] { return SameLast(r + " hz120 reads off", r + " hz120 reads"); }});
    }
    if (checks.empty()) return 1;
    // the rest compare with Direct3D 12's own
    if (Renderer(app::Renderer::D3D12) == app::Renderer::D3D12) {
    const std::pair<uint32_t, std::string> rates[] = {{90, "hz90 ms4"}, {120, "hz120 ms4 x2"}, {144, "hz144 lock count"}, {240, "hz240"},
                                                    {120, "hz120 reads"}};
    for (const auto& [hz, o] : rates)
        checks.push_back({"d3d12: skip_unseen_pass changes no picture, " + o,
                          [hz = hz, o = o] { return SameAll(hz, "d3d12 " + o, "d3d12 " + o + " skip"); }});
    checks.push_back({"d3d12: skip_unseen_pass, locks and visibility counts",
                      [] { return SameValues("d3d12 hz120 lock late count off", "d3d12 hz144 lock late count skip"); }});
    if (Renderer(app::Renderer::Vulkan) == app::Renderer::Vulkan) {
        checks.push_back({"vulkan as d3d12", [] { return Alike("d3d12 hz120 off", "vulkan hz120 off"); }});
        checks.push_back({"vulkan as d3d12, depth read as colour and drawn mip levels",
                          [] { return Alike("d3d12 hz120 reads off", "vulkan hz120 reads off"); }});
        checks.push_back({"vulkan as d3d12, the same with MSAA",
                          [] { return Alike("d3d12 hz120 reads ms4 off", "vulkan hz120 reads ms4 off"); }});
        checks.push_back({"vulkan as d3d12, a cutscene on a wide display",
                          [] { return Alike("d3d12 hz120 wide bands", "vulkan hz120 wide bands"); }});
    }
    checks.push_back({"d3d12: renderer switched and skip_unseen_pass flipped while it runs", Switches});
    }

    int failed = 0, ran = 0;
    for (const auto& [name, check] : checks) {
        if (!std::all_of(words.begin(), words.end(), [&, &n = name](const std::string& w) { return n.find(w) != std::string::npos; }))
            continue;
        Result r = check();
        ran++;
        failed += !r.ok;
        std::printf("  %s  %s: %s\n", r.ok ? "ok  " : "FAIL", name.c_str(), r.text.c_str());
        std::fflush(stdout);
    }
    std::printf("\n  %d checks, %d failed. Each run's output is in %s\n", ran, failed, Folder().string().c_str());
    return failed;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::error_code ec;
    fs::create_directories(Folder(), ec);
    if (argc >= 3 && !std::strcmp(argv[1], "--scene")) {
        for (int i = 3; i < argc; i++) g_options += (i > 3 ? " " : "") + std::string(argv[i]);
        return RunScene(argv[2]);
    }
    return RunChecks(std::vector<std::string>(argv + 1, argv + argc));
}
