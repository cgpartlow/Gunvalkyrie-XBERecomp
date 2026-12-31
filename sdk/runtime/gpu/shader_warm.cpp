// shader_warm.h: the shader cache's files, the recipe list and the background compiles
#include "gpu/shader_warm.h"
#include "gpu/spirv.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "app/app.h"
#include "core/log.h"

namespace gpu {

std::string SpriteSizeHlsl(std::string s) {
    const char* tc3 = "    o.tc3 = oT3;\n";
    size_t at = s.find(tc3);
    if (at == std::string::npos) {
        LOGE("d3d12: a vertex shader no longer fits SpriteSizeHlsl");
        return s;
    }
    s.replace(at, std::strlen(tc3), "    o.tc3 = oPts;\n");
    return s;
}

namespace warm {

static_assert(kCompileFlags == D3DCOMPILE_OPTIMIZATION_LEVEL1, "the cache was made with optimization level 1");

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

// ---- the cache: shader_cache\<hash>.bin, a header and the compiled code ----

namespace {

struct CacheHeader {
    uint32_t magic;  // "XSC2": the compiler's flags are part of the version
    uint32_t source_size;
    uint64_t check;
    uint32_t code_size;
};
constexpr uint32_t kCacheMagic = 0x32435358;

fs::path CachePath(uint64_t hash) {
    char name[32];
    std::snprintf(name, sizeof name, "%016llx.bin", static_cast<unsigned long long>(hash));
    return app::ExeDir() / "shader_cache" / name;
}

// A cache file's write time is when it was last used: a shader's name is its source's hash, so when the renderer's
// shaders change every name does, and the old files would stay for ever. Each file read is dated now (once a session,
// and only if it is a day old). Every listed shader is read at every start, the vertex programs' too (programs.dat), so
// once all of them have been (the Worker's check) a file unused this long is no current shader's, and Prune removes it
constexpr auto kUnusedFor = std::chrono::hours(24 * 14);
std::mutex g_touch_lock;
std::unordered_set<uint64_t> g_touched;

void Touch(uint64_t hash) {
    {
        std::lock_guard<std::mutex> l(g_touch_lock);
        if (!g_touched.insert(hash).second) return;
    }
#ifndef _WIN32
    std::error_code ec;
    auto now = fs::file_time_type::clock::now();
    auto last = fs::last_write_time(CachePath(hash), ec);
    if (!ec && now - last > std::chrono::hours(24)) fs::last_write_time(CachePath(hash), now, ec);
#else
    HANDLE h = CreateFileW(CachePath(hash).c_str(), FILE_READ_ATTRIBUTES | FILE_WRITE_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    FILETIME now{}, written{};
    GetSystemTimeAsFileTime(&now);
    auto ticks = [](const FILETIME& t) { return (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    constexpr uint64_t kDay = 24ull * 3600 * 10000000;  // FILETIME counts 100 ns
    if (GetFileTime(h, nullptr, nullptr, &written) && ticks(now) - ticks(written) > kDay)
        SetFileTime(h, nullptr, nullptr, &now);
    CloseHandle(h);
#endif
}

// once a session, when a batch is done and every listed shader has been made or read (each read has dated its file):
// the cache files unused for two weeks go (an older renderer's shaders, or the renderer not used for two weeks), and
// .part files a closed game left
void Prune() {
    std::error_code ec;
    fs::path dir = app::ExeDir() / "shader_cache";
    auto now = fs::file_time_type::clock::now();
    std::vector<fs::path> stale;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        std::error_code e2;
        if (!e.is_regular_file(e2)) continue;
        auto written = e.last_write_time(e2);
        if (e2) continue;
        auto age = now - written;
        auto ext = e.path().extension();
        if ((ext == L".bin" && age > kUnusedFor) || (ext == L".part" && age > std::chrono::hours(24)))
            stale.push_back(e.path());
    }
    uint32_t removed = 0;
    uint64_t bytes = 0;
    for (const fs::path& p : stale) {
        std::error_code e2;
        uint64_t size = fs::file_size(p, e2);
        if (fs::remove(p, e2)) {  // a file open right now is not removed
            removed++;
            if (size != uint64_t(-1)) bytes += size;
        }
    }
    if (removed)
        LOGR("shaders: removed %u cache files unused for two weeks (%.1f MB)", removed, double(bytes) / (1 << 20));
}

}  // namespace

uint64_t ShaderHash(const std::string& src, const char* entry, const char* profile, uint64_t& check) {
    // one source can hold several entry points
    uint64_t profile_seed = Hash(profile, std::strlen(profile));
    uint64_t entry_seed = Hash(entry, std::strlen(entry), profile_seed);
    check = Hash(src.data(), src.size(), ~entry_seed);
    return Hash(src.data(), src.size(), entry_seed);
}

bool LoadCached(uint64_t hash, uint64_t check, size_t source_size, ComPtr<ID3DBlob>& code) {
    FILE* f = _wfopen(CachePath(hash).c_str(), L"rb");
    if (!f) return false;
    CacheHeader h{};
    bool ok = std::fread(&h, sizeof h, 1, f) == 1 && h.magic == kCacheMagic && h.check == check &&
              h.source_size == uint32_t(source_size) && h.code_size > 0 && h.code_size < (16u << 20) &&
              SUCCEEDED(D3DCreateBlob(h.code_size, &code)) &&
              std::fread(code->GetBufferPointer(), 1, h.code_size, f) == h.code_size;
    std::fclose(f);
    if (!ok) code.Reset();
    else Touch(hash);
    return ok;
}

void StoreCached(uint64_t hash, uint64_t check, size_t source_size, ID3DBlob* code) {
    static std::once_flag made;
    static std::atomic<bool> logged{false};
    std::error_code ec;
    std::call_once(made, [] {
        std::error_code e;
        fs::create_directories(app::ExeDir() / "shader_cache", e);
    });
    // written under another name first, one per thread: a file half written when the game is closed is never read as
    // a shader
    fs::path path = CachePath(hash), part = path;
    part += L"." + std::to_wstring(GetCurrentThreadId()) + L".part";
    FILE* f = _wfopen(part.c_str(), L"wb");
    if (!f) {
        if (!logged.exchange(true))
            LOGW("shaders: the shader cache cannot be written in %s", path.parent_path().string().c_str());
        return;
    }
    CacheHeader h{kCacheMagic, uint32_t(source_size), check, uint32_t(code->GetBufferSize())};
    bool ok = std::fwrite(&h, sizeof h, 1, f) == 1 &&
              std::fwrite(code->GetBufferPointer(), 1, h.code_size, f) == h.code_size;
    std::fclose(f);
    if (ok) fs::rename(part, path, ec);
    if (!ok || ec) fs::remove(part, ec);
}

// ---- one compile of a shader at a time ----

namespace {
std::mutex g_flight_lock;
std::condition_variable g_flight_done;
std::unordered_set<uint64_t> g_flight;  // shaders being compiled
}  // namespace

bool Claim(uint64_t hash) {
    std::unique_lock<std::mutex> l(g_flight_lock);
    if (g_flight.insert(hash).second) return true;
    g_flight_done.wait(l, [&] { return !g_flight.count(hash); });
    return false;
}

bool TryClaim(uint64_t hash) {
    std::lock_guard<std::mutex> l(g_flight_lock);
    return g_flight.insert(hash).second;
}

void Release(uint64_t hash) {
    {
        std::lock_guard<std::mutex> l(g_flight_lock);
        g_flight.erase(hash);
    }
    g_flight_done.notify_all();
}

namespace {

// a compile takes tens of milliseconds, and a scene's first frame can bring ten new shaders: one compiled before, in an
// earlier run or by the background compiles, is read from the cache
template <typename Compile>
ComPtr<ID3DBlob> Cached(const std::string& src, const std::string& entry, const std::string& profile, Compile compile) {
    uint64_t check = 0;
    uint64_t hash = ShaderHash(src, entry.c_str(), profile.c_str(), check);
    ComPtr<ID3DBlob> code;
    if (LoadCached(hash, check, src.size(), code)) return code;
    // a background compile of this very shader is under way: wait for it rather than compile it a second time
    while (!Claim(hash))
        if (LoadCached(hash, check, src.size(), code)) return code;
    code = compile();
    if (code) StoreCached(hash, check, src.size(), code.Get());
    Release(hash);
    return code;
}

}  // namespace

ComPtr<ID3DBlob> CachedDxbc(const std::string& src, const std::string& entry, const std::string& profile,
                            std::string& errors) {
    return Cached(src, entry, profile, [&]() -> ComPtr<ID3DBlob> {
        ComPtr<ID3DBlob> code, err;
        HRESULT hr = D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, entry.c_str(), profile.c_str(),
                                kCompileFlags, 0, &code, &err);
        if (SUCCEEDED(hr)) return code;
        if (err) errors = static_cast<const char*>(err->GetBufferPointer());
        return nullptr;
    });
}

ComPtr<ID3DBlob> CachedSpirv(const std::string& src, const std::string& entry, const std::string& profile,
                             std::string& errors) {
    return Cached(src, entry, profile, [&] { return CompileSpirv(src, entry, profile, errors); });
}

// ---- the list: shaders.list, a header and a record per shader ----

namespace {

enum : uint8_t { kPixel = 1, kProgram = 2, kFixed = 3 };

struct ListHeader {
    uint32_t magic;  // "XSL1"
    uint32_t pixel_key_size, fixed_key_size, record_size;
};
constexpr uint32_t kListMagic = 0x314C5358;

// what a shader was generated from; a pixel or fixed function key follows it in the file
struct Record {
    uint8_t kind = 0, quad = 0, sprite = 0, pretransformed = 0;
    uint16_t regs = 0;
    uint16_t key_size = 0;
    uint64_t shader = 0;        // its cache name when it was recorded
    uint64_t decode = 0;
    uint64_t program_hash = 0;  // kProgram: of the title's program, which is not in the list
    uint32_t program_tokens = 0;
    uint32_t reserved = 0;
};

struct Job {
    Record r;
    PixelKey pixel;
    FixedKey fixed;
    std::vector<uint32_t> program;
};

std::mutex g_lock;
std::condition_variable g_wake;
std::deque<Job> g_jobs;
std::unordered_set<uint64_t> g_known;  // recipes the list has, by RecipeName (two recipes making one shader are both
                                       // kept, as a pipeline may name either; one generated anew is not added again)
std::unordered_map<uint64_t, std::vector<Record>> g_waiting;  // a program's recipes, until the title loads it
std::unordered_set<uint64_t> g_programs;                       // programs seen this run
std::unordered_map<uint64_t, std::vector<uint32_t>> g_program_code;  // every program's code known: programs.dat, then this run's
bool g_started = false;
int g_busy = 0;
std::atomic<uint32_t> g_compiled{0}, g_cached{0}, g_failed{0}, g_changed{0};
std::chrono::steady_clock::time_point g_began;
// the batch (queued while the workers were idle, until they are again): queued, done, and those not in the cache
uint32_t g_batch_total = 0, g_batch_done = 0;
std::atomic<uint32_t> g_batch_new{0};

fs::path ListPath() { return app::ExeDir() / "shaders.list"; }
fs::path ExtraListDir() { return app::ExeDir() / "shader_lists"; }
fs::path PipelineListDir() { return app::ExeDir() / "pipeline_lists"; }
// the folders other PCs' lists are dropped in: shader lists in shader_lists\, pipeline lists in pipeline_lists\, each
// read from either (told apart by FileMagic), so one dropped in the other folder still counts
std::vector<fs::path> ListDirs() { return {ExtraListDir(), PipelineListDir()}; }
constexpr uint32_t kPipelinesMagic = 0x324C5058;  // pipelines.list's, "XPL2" (its shaders by recipe)

// ---- recipes: a shader by what it is generated from, a name that outlives the generated source ----
// pipelines.list names its shaders by recipe, not by cache name: a runtime generating a shader differently gives it
// a new cache name, but the recipe still says which shader it is. g_current holds each recipe's shader as this
// runtime generates it (its cache name), from the background compiles and from the draws; one map for each Flavour,
// whose cache names differ
std::mutex g_current_lock;
std::unordered_map<uint64_t, uint64_t> g_current[2];
std::atomic<uint32_t> g_resolved{0};  // g_current's entries, so a pipeline waiting for its shaders tries again

// PixelKey's sizes before upstream's variant and cutout were added at its end (December 2026). A recipe whose last
// fields are 0 is named as it was before them, so a list from then still names the same shaders, and pipelines.list too
constexpr uint32_t kPixelKeyBefore = uint32_t(offsetof(PixelKey, variant));  // the lists of 0.9.9 and earlier
constexpr uint32_t kPixelKeyNoCutout = uint32_t(offsetof(PixelKey, cutout));
static_assert(kPixelKeyNoCutout == kPixelKeyBefore + sizeof(uint32_t) &&
                  sizeof(PixelKey) == kPixelKeyNoCutout + sizeof(uint32_t),
              "PixelKey grew again: name the new fields");
// FixedKey's before upstream put screen in the middle of it (December 2026), the same way: a key whose screen is 0 is
// named by the fields it had, without the gap
constexpr size_t kFixedScreen = offsetof(FixedKey, screen);
constexpr uint32_t kFixedKeyBefore = uint32_t(sizeof(FixedKey) - sizeof(uint32_t));
static_assert(offsetof(FixedKey, tex) == kFixedScreen + sizeof(uint32_t) &&
                  sizeof(FixedKey) == offsetof(FixedKey, tex) + sizeof(FixedKey::tex),
              "FixedKey grew again: name the new fields");
using OldFixedKey = std::array<uint8_t, kFixedKeyBefore>;

OldFixedKey WithoutScreen(const FixedKey& key) {
    OldFixedKey old;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&key);
    std::memcpy(old.data(), bytes, kFixedScreen);
    std::memcpy(old.data() + kFixedScreen, bytes + offsetof(FixedKey, tex), sizeof(FixedKey::tex));
    return old;
}

FixedKey WithScreen(const OldFixedKey& old) {
    FixedKey key;
    uint8_t* bytes = reinterpret_cast<uint8_t*>(&key);
    std::memcpy(bytes, old.data(), kFixedScreen);
    std::memcpy(bytes + offsetof(FixedKey, tex), old.data() + kFixedScreen, sizeof(FixedKey::tex));
    return key;
}

uint64_t RecipeName(Record r, const void* key) {
    r.shader = 0;  // the cache name it had is no part of it
    r.reserved = 0;
    if (r.kind == kPixel && r.key_size == sizeof(PixelKey)) {
        const PixelKey& k = *static_cast<const PixelKey*>(key);
        if (!k.cutout) r.key_size = uint16_t(k.variant ? kPixelKeyNoCutout : kPixelKeyBefore);
    }
    OldFixedKey fixed;
    if (r.kind == kFixed && r.key_size == sizeof(FixedKey) && !static_cast<const FixedKey*>(key)->screen) {
        fixed = WithoutScreen(*static_cast<const FixedKey*>(key));
        key = fixed.data();
        r.key_size = kFixedKeyBefore;
    }
    uint64_t h = Hash(&r, sizeof r);
    return r.key_size ? Hash(key, r.key_size, h) : h;
}

void Resolved(Flavour flavour, uint64_t recipe, uint64_t shader) {
    std::lock_guard<std::mutex> l(g_current_lock);
    auto [it, added] = g_current[int(flavour)].try_emplace(recipe, shader);
    if (added || it->second != shader) {
        it->second = shader;
        g_resolved++;
    }
}

// a file's first four bytes: shader lists and pipeline lists told apart by them, whatever folder a copied list went
// into and whatever it was renamed to
uint32_t FileMagic(const fs::path& path) {
    uint32_t magic = 0;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        if (std::fread(&magic, 4, 1, f) != 1) magic = 0;
        std::fclose(f);
    }
    return magic;
}

uint64_t ProgramHash(const std::vector<uint32_t>& program) { return Hash(program.data(), program.size() * 4); }

// ---- shader_cache\programs.dat: the title's vertex programs seen on this PC ----
// The list holds only a program's hash, so a program's shaders could be made only once the title loaded it again, in
// its stage. This PC's own copies are kept with its compiled shaders (never in the list, which a release carries), so
// every listed shader is made at start and a stage loads with its shaders ready. "XSP1", then per program its hash,
// its token count and its tokens
constexpr uint32_t kProgramsMagic = 0x31505358;
fs::path ProgramsPath() { return app::ExeDir() / "shader_cache" / "programs.dat"; }

// a file records are added to, cut back to its last whole one (whole bytes): a record half written when the game was
// closed, or damaged, ends every read there, and the ones added after it would never be read, so each start would add
// them again
void CutBack(const fs::path& path, uint64_t whole) {
    std::error_code ec;
    uint64_t bytes = fs::file_size(path, ec);
    if (ec || bytes <= whole) return;
    fs::resize_file(path, whole, ec);
    std::string name = path.filename().string();
    if (ec) LOGW("shaders: %s is damaged and could not be repaired: %s", name.c_str(), ec.message().c_str());
    else LOGR("shaders: %s was damaged, its last %llu bytes left out", name.c_str(), (unsigned long long)(bytes - whole));
}

// under g_lock
void ReadPrograms() {
    FILE* f = _wfopen(ProgramsPath().c_str(), L"rb");
    if (!f) return;
    uint32_t magic = 0;
    uint64_t whole = 0;  // nothing of a file that is something else
    if (std::fread(&magic, 4, 1, f) == 1 && magic == kProgramsMagic) {
        whole = 4;
        for (;;) {
            uint64_t hash = 0;
            uint32_t tokens = 0;
            if (std::fread(&hash, 8, 1, f) != 1 || std::fread(&tokens, 4, 1, f) != 1 || !tokens || tokens > (1u << 16))
                break;
            std::vector<uint32_t> code(tokens);
            if (std::fread(code.data(), 4, tokens, f) != tokens) break;  // cut short: the rest is lost
            whole += 12 + uint64_t(tokens) * 4;
            if (ProgramHash(code) == hash) g_program_code.emplace(hash, std::move(code));
        }
    }
    std::fclose(f);
    CutBack(ProgramsPath(), whole);
}

// under g_lock
void StoreProgram(uint64_t hash, const std::vector<uint32_t>& code) {
    std::error_code ec;
    fs::create_directories(ProgramsPath().parent_path(), ec);
    FILE* f = _wfopen(ProgramsPath().c_str(), L"ab");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    if (std::ftell(f) == 0) std::fwrite(&kProgramsMagic, 4, 1, f);
    uint32_t tokens = uint32_t(code.size());
    std::fwrite(&hash, 8, 1, f);
    std::fwrite(&tokens, 4, 1, f);
    std::fwrite(code.data(), 4, tokens, f);
    std::fclose(f);
}

void Queue(Job j);  // under g_lock

// under g_lock: the listed programs whose code is known, queued
void QueueKnownPrograms() {
    for (auto it = g_waiting.begin(); it != g_waiting.end();) {
        auto code = g_program_code.find(it->first);
        if (code == g_program_code.end()) {
            ++it;
            continue;
        }
        for (const Record& r : it->second) {
            Job j;
            j.r = r;
            j.program = code->second;
            Queue(std::move(j));
        }
        it = g_waiting.erase(it);
    }
}

void Append(const Record& r, const void* key) {
    FILE* f = _wfopen(ListPath().c_str(), L"ab");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    if (std::ftell(f) == 0) {
        ListHeader h{kListMagic, uint32_t(sizeof(PixelKey)), uint32_t(sizeof(FixedKey)), uint32_t(sizeof(Record))};
        std::fwrite(&h, sizeof h, 1, f);
    }
    std::fwrite(&r, sizeof r, 1, f);
    if (r.key_size) std::fwrite(key, 1, r.key_size, f);
    std::fclose(f);
}

std::atomic<int> g_flavour{int(Flavour::Dxbc)};

// the shader a recipe makes, as the renderer makes it at a draw
std::string Source(const Job& j, const char*& profile) {
    bool spirv = g_flavour.load() == int(Flavour::Spirv);
    profile = j.r.kind == kPixel ? (spirv ? "ps_6_0" : "ps_5_0") : (spirv ? "vs_6_0" : "vs_5_0");
    if (j.r.kind == kPixel) return PixelHlsl(j.pixel);
    std::string src;
    if (j.r.kind == kProgram) {
        src = VertexProgramHlsl(j.program, j.r.regs, j.r.decode);
        if (j.r.sprite) src = SpriteSizeHlsl(std::move(src));
    } else {
        src = FixedVertexHlsl(j.r.regs, j.r.pretransformed != 0, j.r.decode, j.fixed);
        if (j.fixed.light & kFixedSprite) src = SpriteSizeHlsl(std::move(src));
    }
    src = ReversedDepthHlsl(std::move(src));
    return j.r.quad ? QuadHlsl(std::move(src)) : src;
}

void Run(const Job& j) {
    const char* profile = "";
    std::string src = Source(j, profile);
    bool spirv = profile[3] == '6';  // as Source took the flavour, which can change meanwhile
    uint64_t check = 0, hash = ShaderHash(src, "main", profile, check);
    // generated differently by this runtime: still the shader a draw will ask for (the list names Direct3D's)
    if (!spirv && hash != j.r.shader) g_changed++;
    Resolved(spirv ? Flavour::Spirv : Flavour::Dxbc,
             RecipeName(j.r, j.r.kind == kPixel ? static_cast<const void*>(&j.pixel) : &j.fixed), hash);
    ComPtr<ID3DBlob> code, err;
    // in the cache, or the renderer is compiling it right now (it will be in the cache)
    if (LoadCached(hash, check, src.size(), code) || !TryClaim(hash)) {
        g_cached++;
        return;
    }
    if (spirv) {
        std::string errors;
        code = CompileSpirv(src, "main", profile, errors);
    } else if (FAILED(D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, "main", profile, kCompileFlags, 0,
                                 &code, &err))) {
        code.Reset();
    }
    g_batch_new++;  // not in the cache: the notice shows
    if (!code) {
        Release(hash);
        g_failed++;
        return;
    }
    StoreCached(hash, check, src.size(), code.Get());
    Release(hash);
    g_compiled++;
}

void Worker() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_wake.wait(l, [] { return !g_jobs.empty(); });
            j = std::move(g_jobs.front());
            g_jobs.pop_front();
            g_busy++;
        }
        Run(j);
        bool prune = false;
        {
            static bool pruned = false;
            std::lock_guard<std::mutex> l(g_lock);
            g_busy--;
            g_batch_done++;
            if (g_jobs.empty() && !g_busy) {
                // a batch is done: what it came to, once there was something to compile
                if (g_compiled.load()) {
                    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_began).count();
                    LOGR("shaders: %u compiled in the background, %u were in the cache, %u failed, %u generated anew "
                         "(%.1f s since the first)",
                         g_compiled.exchange(0), g_cached.exchange(0), g_failed.load(), g_changed.load(), s);
                }
                // only once every listed shader has been made or read this run: a listed program this PC has not seen
                // (from another PC's list) waits for its stage, and its shaders' files may be old but current
                static bool told = false;
                if (!pruned && !g_waiting.empty() && !told) {
                    told = true;
                    LOGR("shaders: the cache's clean-up waits for %zu listed vertex programs this PC has not loaded yet",
                         g_waiting.size());
                }
                prune = !pruned && g_waiting.empty();
                if (prune) pruned = true;
            }
        }
        if (prune) Prune();
    }
}

// under g_lock
void Queue(Job j) {
    if (g_jobs.empty() && !g_busy) {
        g_began = std::chrono::steady_clock::now();
        g_batch_total = g_batch_done = 0;
        g_batch_new = 0;
    }
    g_batch_total++;
    g_jobs.push_back(std::move(j));
    g_wake.notify_one();
}

// one list's recipes, those not seen yet queued (a program's waiting for it); extra: another PC's list, its new
// recipes added to this one's. False when the file is another version's
// grown: a list from before a key's last new field (kPixelKeyBefore, kPixelKeyNoCutout, kFixedKeyBefore), its keys read
// with that field 0 into grown_jobs, for ReadList to write the list again in this runtime's form
// whole: the bytes up to the last whole recipe, less than the file's when it is cut short or damaged
bool ReadOneList(const fs::path& path, bool extra, uint32_t& pixel, uint32_t& fixed, uint32_t& program,
                 std::vector<std::pair<Record, std::vector<uint8_t>>>* grown_jobs = nullptr, bool* grown = nullptr,
                 uint64_t* whole = nullptr) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return true;
    ListHeader h{};
    bool read = std::fread(&h, sizeof h, 1, f) == 1 && h.magic == kListMagic && h.record_size == sizeof(Record);
    bool old_pixel = h.pixel_key_size == kPixelKeyBefore || h.pixel_key_size == kPixelKeyNoCutout;
    bool old_fixed = h.fixed_key_size == kFixedKeyBefore;
    bool fits = read && (h.pixel_key_size == sizeof(PixelKey) || old_pixel) &&
                (h.fixed_key_size == sizeof(FixedKey) || old_fixed);
    bool old = fits && (old_pixel || old_fixed);
    if (grown) *grown = old;
    std::unordered_set<uint64_t> kept;
    if (whole) *whole = sizeof h;
    while (fits) {
        Job j;
        if (std::fread(&j.r, sizeof j.r, 1, f) != 1) break;
        size_t want = j.r.kind == kPixel ? h.pixel_key_size : j.r.kind == kFixed ? h.fixed_key_size : 0;
        if (j.r.kind < kPixel || j.r.kind > kFixed || j.r.key_size != want) break;  // cut short or damaged: stop here
        void* key = j.r.kind == kPixel ? static_cast<void*>(&j.pixel) : static_cast<void*>(&j.fixed);
        if (j.r.kind == kFixed && old_fixed) {
            OldFixedKey before;
            if (std::fread(before.data(), 1, want, f) != want) break;
            j.fixed = WithScreen(before);
        } else if (want && std::fread(key, 1, want, f) != want) {
            break;
        }
        if (whole) *whole += sizeof j.r + want;
        // an old key's new fields stay 0
        if (want) j.r.key_size = uint16_t(j.r.kind == kPixel ? sizeof(PixelKey) : sizeof(FixedKey));
        // once each: older versions listed a recipe again whenever its shader was generated differently
        if (old && grown_jobs && kept.insert(RecipeName(j.r, key)).second) {
            const uint8_t* bytes = static_cast<const uint8_t*>(key);
            grown_jobs->push_back({j.r, std::vector<uint8_t>(bytes, bytes + j.r.key_size)});
        }
        if (!g_known.insert(RecipeName(j.r, key)).second) continue;
        if (extra) Append(j.r, key);
        if (j.r.kind == kProgram) {
            g_waiting[j.r.program_hash].push_back(j.r);
            program++;
        } else {
            (j.r.kind == kPixel ? pixel : fixed)++;
            Queue(std::move(j));
        }
    }
    std::fclose(f);
    return fits;
}

void ReadList() {
    uint32_t pixel = 0, fixed = 0, program = 0;
    std::vector<std::pair<Record, std::vector<uint8_t>>> grown_jobs;
    bool grown = false;
    uint64_t whole = 0;
    bool fits = ReadOneList(ListPath(), false, pixel, fixed, program, &grown_jobs, &grown, &whole);
    if (fits && !grown) CutBack(ListPath(), whole);
    if (fits && grown) {
        // written again with this runtime's keys, every recipe keeping its name (RecipeName)
        std::error_code ec;
        fs::remove(ListPath(), ec);
        for (const auto& [r, key] : grown_jobs) Append(r, key.data());
        LOGR("shaders: shaders.list from an earlier version, written again with %zu recipes", grown_jobs.size());
    }
    if (!fits) {
        // another runtime's list: its keys no longer mean what they did, a new list starts
        std::error_code ec;
        fs::rename(ListPath(), fs::path(ListPath()) += L".old", ec);
        LOGR("shaders: shaders.list is from another version of the runtime, a new one starts");
        pixel = fixed = program = 0;
    } else {
        LOGR("shaders: shaders.list has %u pixel, %u fixed function and %u vertex program shaders", pixel, fixed,
             program);
    }
    // other PCs' lists: what they have that this one lacks joins it (they stay where they are; read again, they add
    // nothing new)
    std::error_code ec;
    for (const fs::path& dir : ListDirs()) {
        fs::create_directories(dir, ec);
        std::string folder = dir.filename().string();
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec) || entry.path().extension() != L".list") continue;
            if (FileMagic(entry.path()) == kPipelinesMagic) continue;  // another PC's pipelines.list (ListedPipelines)
            uint32_t p = 0, x = 0, v = 0;
            bool ok = ReadOneList(entry.path(), true, p, x, v);
            std::string name = entry.path().filename().string();
            if (!ok) {
                LOGR("shaders: %s\\%s is from another version of the runtime, left out", folder.c_str(), name.c_str());
            } else if (p + x + v) {
                LOGR("shaders: %s\\%s added %u pixel, %u fixed function and %u vertex program shaders", folder.c_str(),
                     name.c_str(), p, x, v);
            }
        }
    }
}

// a newly needed shader into the list; its recipe's name
uint64_t Record_(Record r, const void* key) {
    uint64_t recipe = RecipeName(r, key);
    Resolved(Flavour::Dxbc, recipe, r.shader);  // the list names Direct3D's (ResolveSpirv for Vulkan's)
    std::lock_guard<std::mutex> l(g_lock);
    if (g_started && g_known.insert(recipe).second) Append(r, key);
    return recipe;
}

}  // namespace

void Start(Flavour flavour) {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_started && int(flavour) == g_flavour.load()) return;
    g_flavour = int(flavour);
    if (g_started) {
        // the renderer swapped: the listed shaders again, in its flavour (the programs the title already made wait
        // for their next selection)
        g_known.clear();
        g_waiting.clear();
        ReadList();
        QueueKnownPrograms();
        return;
    }
    g_started = true;
    ReadPrograms();
    ReadList();
    // half the CPU's threads, at most 4: more starve the title's own threads during its first load
    unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
    for (unsigned i = 0; i < n; i++) std::thread(Worker).detach();
    // the programs kept from earlier runs and those the title made before the renderer started
    QueueKnownPrograms();
}

// ---- pipelines.list ----
namespace {
// "XPL2" (kPipelinesMagic), then the renderer's key size; the keys follow, raw
std::mutex g_pipe_lock;
std::unordered_set<uint64_t> g_pipes;  // keys listed, by hash
uint32_t g_pipe_size = 0;              // the key size the list was read for, 0 until it is
std::vector<std::vector<uint8_t>> g_pipe_early;  // made before the list was read: added once it is
std::atomic<uint32_t> g_pipe_total{0}, g_pipe_done{0}, g_pipe_slow{0};
fs::path PipelinesPath() { return app::ExeDir() / "pipelines.list"; }

// one file's keys of size bytes; false for another version's (the key size differs). A list of keys of grown_from
// bytes, the key's size before fields were added at its end, is read with those fields 0 (grown set)
bool ReadPipelines(const fs::path& path, uint32_t size, uint32_t grown_from, std::vector<std::vector<uint8_t>>& keys,
                   bool* grown = nullptr) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return true;
    uint32_t h[2] = {};
    bool read = std::fread(h, sizeof h, 1, f) == 1 && h[0] == kPipelinesMagic;
    bool old = read && grown_from && grown_from < size && h[1] == grown_from;
    bool fits = read && (h[1] == size || old);
    if (grown) *grown = old;
    uint32_t each = old ? grown_from : size;
    std::vector<uint8_t> key(size);
    while (fits && std::fread(key.data(), 1, each, f) == each) keys.push_back(key);
    std::fclose(f);
    return fits;
}

void AppendPipeline(const void* key, uint32_t size) {
    FILE* f = _wfopen(PipelinesPath().c_str(), L"ab");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    if (std::ftell(f) == 0) {
        uint32_t h[2] = {kPipelinesMagic, size};
        std::fwrite(h, sizeof h, 1, f);
    }
    std::fwrite(key, 1, size, f);
    std::fclose(f);
}
}  // namespace

std::vector<std::vector<uint8_t>> ListedPipelines(uint32_t size, uint32_t grown_from) {
    std::lock_guard<std::mutex> l(g_pipe_lock);
    g_pipe_size = size;
    std::vector<std::vector<uint8_t>> keys;
    bool grown = false;
    bool fits = ReadPipelines(PipelinesPath(), size, grown_from, keys, &grown);
    if (fits && grown) {
        // written again at this runtime's key size, the new fields 0
        std::error_code ec;
        fs::remove(PipelinesPath(), ec);
        for (const auto& k : keys) AppendPipeline(k.data(), size);
        LOGR("pipelines: pipelines.list from a smaller key, written again with %zu keys", keys.size());
    }
    if (!fits) {
        std::error_code ec;
        fs::rename(PipelinesPath(), fs::path(PipelinesPath()) += L".old", ec);
        LOGR("pipelines: pipelines.list is from another version of the runtime, a new one starts");
        keys.clear();
    }
    std::error_code ec;
    // a key half written when the game was closed: the list is written again without it, else the keys added after
    // it would be read out of step
    uintmax_t bytes = fs::file_size(PipelinesPath(), ec);
    if (!ec && !keys.empty() && bytes != 8 + uintmax_t(keys.size()) * size) {
        fs::remove(PipelinesPath(), ec);
        for (const auto& k : keys) AppendPipeline(k.data(), size);
    }
    for (const auto& k : keys) g_pipes.insert(Hash(k.data(), k.size()));
    uint32_t own = uint32_t(keys.size());
    // other PCs' lists, in pipeline_lists\ (or shader_lists\ as before): what this one lacks joins it
    for (const fs::path& dir : ListDirs()) {
        fs::create_directories(dir, ec);
        std::string folder = dir.filename().string();
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            auto ext = entry.path().extension();
            if (!entry.is_regular_file(ec) || (ext != L".list" && ext != L".pipelines")) continue;
            if (FileMagic(entry.path()) != kPipelinesMagic) continue;  // a shader list
            std::vector<std::vector<uint8_t>> more;
            std::string name = entry.path().filename().string();
            if (!ReadPipelines(entry.path(), size, grown_from, more)) {
                LOGR("pipelines: %s\\%s is from another version of the runtime, left out", folder.c_str(),
                     name.c_str());
                continue;
            }
            uint32_t added = 0;
            for (auto& k : more) {
                if (!g_pipes.insert(Hash(k.data(), k.size())).second) continue;
                AppendPipeline(k.data(), size);
                keys.push_back(std::move(k));
                added++;
            }
            if (added) LOGR("pipelines: %s\\%s added %u pipelines", folder.c_str(), name.c_str(), added);
        }
    }
    for (auto& k : g_pipe_early)
        if (k.size() == size && g_pipes.insert(Hash(k.data(), k.size())).second) AppendPipeline(k.data(), size);
    g_pipe_early.clear();
    LOGR("pipelines: pipelines.list has %u pipelines", own);
    return keys;
}

void RecordPipeline(const void* key, uint32_t size) {
    std::lock_guard<std::mutex> l(g_pipe_lock);
    if (!g_pipe_size) {
        const uint8_t* b = static_cast<const uint8_t*>(key);
        g_pipe_early.emplace_back(b, b + size);
        return;
    }
    if (size != g_pipe_size) return;
    if (!g_pipes.insert(Hash(key, size)).second) return;
    AppendPipeline(key, size);
}

bool CurrentShader(uint64_t recipe, uint64_t& shader) {
    std::lock_guard<std::mutex> l(g_current_lock);
    const auto& current = g_current[g_flavour.load()];
    auto it = current.find(recipe);
    if (it == current.end()) return false;
    shader = it->second;
    return true;
}

void ResolveSpirv(uint64_t recipe, uint64_t shader) { Resolved(Flavour::Spirv, recipe, shader); }

uint32_t ResolvedCount() { return g_resolved.load(); }

bool LoadCachedCode(uint64_t hash, ComPtr<ID3DBlob>& code) {
    FILE* f = _wfopen(CachePath(hash).c_str(), L"rb");
    if (!f) return false;
    CacheHeader h{};
    bool ok = std::fread(&h, sizeof h, 1, f) == 1 && h.magic == kCacheMagic && h.code_size > 0 &&
              h.code_size < (16u << 20) && SUCCEEDED(D3DCreateBlob(h.code_size, &code)) &&
              std::fread(code->GetBufferPointer(), 1, h.code_size, f) == h.code_size;
    std::fclose(f);
    if (!ok) code.Reset();
    else Touch(hash);
    return ok;
}

bool Idle() {
    std::lock_guard<std::mutex> l(g_lock);
    return g_started && g_jobs.empty() && !g_busy;
}

void PipelineWork(uint32_t count) {
    g_pipe_total += count;
}
void PipelineDone(bool slow) {
    g_pipe_done++;
    if (slow) g_pipe_slow++;
}

bool Progress(uint32_t& done, uint32_t& total) {
    std::lock_guard<std::mutex> l(g_lock);
    uint32_t pdone = g_pipe_done, ptotal = g_pipe_total;
    done = g_batch_done + pdone;
    total = g_batch_total + ptotal;
    bool shaders = g_batch_new.load() && g_batch_done < g_batch_total;
    bool pipelines = g_pipe_slow.load() && pdone < ptotal;
    return shaders || pipelines;
}

void NoteProgram(const std::vector<uint32_t>& program) {
    if (program.empty()) return;
    uint64_t hash = ProgramHash(program);
    std::lock_guard<std::mutex> l(g_lock);
    if (!g_programs.insert(hash).second) return;
    if (g_program_code.emplace(hash, program).second) StoreProgram(hash, program);
    if (g_started) QueueKnownPrograms();
}

uint64_t RecordPixel(uint64_t shader, const PixelKey& key) {
    Record r;
    r.kind = kPixel;
    r.shader = shader;
    r.key_size = uint16_t(sizeof key);
    return Record_(r, &key);
}

uint64_t RecordProgram(uint64_t shader, const std::vector<uint32_t>& program, uint16_t regs, uint64_t decode, bool sprite,
                   bool quad) {
    Record r;
    r.kind = kProgram;
    r.shader = shader;
    r.regs = regs;
    r.decode = decode;
    r.sprite = sprite;
    r.quad = quad;
    r.program_hash = ProgramHash(program);
    r.program_tokens = uint32_t(program.size());
    return Record_(r, nullptr);
}

uint64_t RecordFixed(uint64_t shader, uint16_t regs, bool pretransformed, uint64_t decode, const FixedKey& key, bool quad) {
    Record r;
    r.kind = kFixed;
    r.shader = shader;
    r.regs = regs;
    r.decode = decode;
    r.pretransformed = pretransformed;
    r.quad = quad;
    r.key_size = uint16_t(sizeof key);
    return Record_(r, &key);
}

}  // namespace warm
}  // namespace gpu
