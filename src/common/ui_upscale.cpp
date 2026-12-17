// The UI upscaler (ui_upscale.h), as the Links 2004 port's: a small window over a worker thread that
// 1. makes sure Real-ESRGAN ncnn-vulkan is in tools\realesrgan\ beside the exe, downloading its official Windows
//    release from GitHub once (asked first; checked against the release's SHA-256) and keeping the exe, its OpenMP
//    runtime, the realesrgan-x4plus-anime model and realesrgan-x4plus's network description; and that the HDcube4
//    Digital model is there (EnsureColourModel), downloaded from its author's GitHub the same way and its weights
//    laid out for ncnn on this PC, the original file kept as it was;
// 2. reads every texture of the game's 2D (ui_textures.h: the sprite packs data\xbox\spr_*.spr and the logos' and
//    title's .txb files) from the game's folder or its mounted disc image, as the game puts them in memory, and names
//    each by the runtime's texture key (texturedumper::ImageKey), the name the texture pack finds it by;
// 3. writes each as two images: its colour, opaque, with the colour of fully transparent pixels filled in from their
//    neighbours (else the upscaler darkens every edge that fades out), and, when it has any transparency, its alpha
//    as a grey image. Real-ESRGAN upscales alpha with plain bicubic, which blurs the letters of the fonts, whose shapes
//    are their alpha; run through the model as a picture of its own, the alpha keeps hard edges;
// 4. upscales the colour 4x with HDcube4Digital-A (Venomalia), trained to restore compressed game textures (the
//    loading screens and briefings are DXT1 and DXT3, whose 4x4 blocks a model trained on clean art enlarges as if
//    they were detail). The alpha of everything but the font goes through realesrgan-x4plus-anime, which keeps the
//    hard edges of masks. The menus' font (spr_common's first texture: plain white letters in 12 x 24 cells, their
//    shapes in 16 levels of alpha, a Mincho's half width letters) would come back from any model with invented bumps:
//    its alpha is enlarged smoothly and its edges drawn again instead (Edges), so its letters keep their own shapes
//    and spacing; and its letters are also drawn again from its typeface, IPAMincho in the fonts folder
//    (menu_typeface.h). Both go into textures\generated\fonts\ and UI FONT picks which is used (SetMenuFont).
//    Without HDcube (declined), the colour goes through the anime model;
// 5. puts colour and alpha back together into textures\generated\ui\<w>x<h>_<key>_ui.png, turns generated textures
//    on, and starts the game again.
// The window is drawn like the one that prepares the game code (app/game_code.cpp): a heading, the step, a bar, the
// share done and the time left; its close button asks, then stops. The tool's own log is tools\realesrgan\upscale.log;
// the game's log gets its summary.
#include "common/ui_upscale.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <objbase.h>
#include <wininet.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/app.h"
#include "common/menu_typeface.h"
#include "common/ui_font.h"
#include "common/ui_textures.h"
#include "common/zip_read.h"
#include "core/log.h"
#include "gpu/texture.h"
#include "gpu/texturedumper.h"
#include "kernel/disc.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "wininet.lib")

namespace gv {

namespace {

namespace fs = std::filesystem;

// Real-ESRGAN v0.2.5.0's ncnn-vulkan build for Windows (MIT), as published on its GitHub release page
const wchar_t kReleaseUrl[] =
    L"https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip";
const char kReleaseSha256[] = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
constexpr uint32_t kReleaseBytes = 45474481;
const char kAnimeModel[] = "realesrgan-x4plus-anime";
constexpr uint32_t kScale = 4;
// the files kept from the release: the exe, its OpenMP runtime, the anime model's two files and the network of
// realesrgan-x4plus, which HDcube4Digital shares
const char* const kKeep[] = {"realesrgan-ncnn-vulkan.exe", "vcomp140.dll", "models/realesrgan-x4plus-anime.param",
                             "models/realesrgan-x4plus-anime.bin", "models/realesrgan-x4plus.param",
                             "README_windows.md"};

// HDcube4Digital-A by Venomalia (github.com/Venomalia/HDcube, its own licence: use and redistribution of the original
// file allowed, the upscaled images free of any claim), pinned to the commit it was checked at. Its .pth is a
// PyTorch zip of 702 float tensors, ESRGAN's RRDBNet with 23 blocks at 4x, the network realesrgan-x4plus.param
// describes: conv j's weights are archive/data/(2j), its bias archive/data/(2j + 1), in that file's layer order.
const wchar_t kHdcubeUrl[] = L"https://github.com/Venomalia/HDcube/raw/3c54c279db572a22c80f341aeedf6639c39ad238/"
                             L"v4Digital/4xHDcubeDigital-A.pth";
const wchar_t kHdcubeLicenseUrl[] =
    L"https://github.com/Venomalia/HDcube/raw/3c54c279db572a22c80f341aeedf6639c39ad238/LICENSE";
const char kHdcubeSha256[] = "f3a0279812ffca9995bbce77a994231dc0144963e59b1e324b84f569e246142e";
constexpr uint32_t kHdcubeBytes = 67020037;
constexpr int kHdcubeConvs = 351;
// the converted model's name in models\ (realesrgan-ncnn-vulkan takes any name in a folder called models)
const char kHdcubeModel[] = "hdcube4digital-a";

// Edges: the alpha enlarged with a bicubic (Catmull-Rom), smoothed by a Gaussian of this many output pixels
// to calm the 16 levels and the compression, then steepened around half: an edge about a pixel wide, where the
// letters' outlines are
constexpr float kEdgeBlur = 2.0f;
constexpr float kEdgeSteep = 5.0f;

constexpr int kBleedPasses = 64;  // how far the colour of an edge is carried into the transparent pixels around it

fs::path ToolDir() { return app::ExeDir() / "tools" / "realesrgan"; }
fs::path WorkDir() { return ToolDir() / "work"; }
fs::path OutDir() { return app::ExeDir() / "textures" / "generated" / "ui"; }
// the menu font both ways (UI FONT): no key in their names, so the texture pack leaves them; SetMenuFont copies one
// over the font's image in OutDir, whose name menu_font.txt keeps
fs::path FontDir() { return app::ExeDir() / "textures" / "generated" / "fonts"; }
const char kFontOriginal[] = "menu_font_original.png", kFontTypeface[] = "menu_font_typeface.png";
const char kFontName[] = "menu_font.txt";
// the menu font's typeface in the fonts folder: IPAMincho (IPA Font License v1.0), the free Mincho made to MS
// Mincho's metrics, whose half width letters the game's are
const char kMenuTypeface[] = "ipam.ttf";


// ---- the window and what the worker tells it ----

constexpr UINT kFinished = WM_APP + 1;

// the window's colours, as the game code and soundtrack windows have them
constexpr COLORREF kBackground = RGB(10, 11, 10);
constexpr COLORREF kText = RGB(227, 232, 219);
constexpr COLORREF kDim = RGB(145, 153, 138);
constexpr COLORREF kBarEmpty = RGB(28, 33, 26);
constexpr COLORREF kBarFull = RGB(145, 158, 130);

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Ui {
    HWND window = nullptr;
    HFONT font = nullptr;
    std::mutex lock;
    std::wstring status;     // under lock: the step
    int permille = 0;        // under lock: the bar
    int step_from = 0;       // under lock: the bar where the step began
    int64_t step_start = 0;  // under lock: when it began
    std::atomic<bool> cancelled{false};
    std::atomic<HANDLE> child{nullptr};  // the upscaler while it runs, ended by a stop
    FILE* log = nullptr;
};
Ui g;

void Log(const char* fmt, ...) {
    char line[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    LOGR("ui upscale: %s", line);
    if (g.log) {
        std::fprintf(g.log, "%s\n", line);
        std::fflush(g.log);
    }
}

// a new step and where the bar is at its start; the window repaints on its timer
void Status(const std::wstring& text, int permille) {
    std::lock_guard<std::mutex> l(g.lock);
    g.status = text;
    g.permille = g.step_from = std::clamp(permille, 0, 1000);
    g.step_start = NowMs();
}

void Progress(int permille) {
    std::lock_guard<std::mutex> l(g.lock);
    g.permille = std::clamp(permille, 0, 1000);
}

// a question or a message over the window, from the worker
int Ask(const wchar_t* text, UINT flags) { return MessageBoxW(g.window, text, app::kGame.title, flags); }

std::wstring Widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

bool ReadHostFile(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool WriteHostFile(const fs::path& p, const std::vector<uint8_t>& bytes) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    return bool(f);
}

// ---- 1. the upscaler ----

bool ToolReady() {
    std::error_code ec;
    for (const char* f : kKeep)
        if (std::strcmp(f, "README_windows.md") && !fs::exists(ToolDir() / f, ec)) return false;
    return true;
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

// a file into memory, through the system's proxy settings; GitHub redirects to its file host, which WinINet
// follows. bytes, when known, moves the bar
bool Download(const wchar_t* address, uint32_t bytes, std::vector<uint8_t>& out) {
    HINTERNET net = InternetOpenW(L"Gunvalkyrie-XBERecomp", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!net) return false;
    HINTERNET url = InternetOpenUrlW(net, address, nullptr, 0,
                                     INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
    bool ok = url != nullptr;
    out.clear();
    if (bytes) out.reserve(bytes);
    uint8_t chunk[65536];
    DWORD got = 0;
    while (ok && !g.cancelled) {
        if (!InternetReadFile(url, chunk, sizeof chunk, &got)) ok = false;
        else if (got == 0) break;
        else {
            out.insert(out.end(), chunk, chunk + got);
            if (bytes) Progress(int(uint64_t(out.size()) * 1000 / bytes));
        }
    }
    if (url) InternetCloseHandle(url);
    InternetCloseHandle(net);
    return ok && !g.cancelled;
}

bool EnsureTool() {
    if (ToolReady()) return true;
    Status(L"Real-ESRGAN is not here yet", 0);
    int answer = Ask(L"Upscaling the UI uses Real-ESRGAN (ncnn-vulkan build, MIT license, by Xintao Wang), which is not "
                     L"installed yet, or is missing a file this version needs.\n\nDownload it from its official GitHub "
                     L"release (45 MB) into tools\\realesrgan beside the game?",
                     MB_ICONQUESTION | MB_YESNO);
    if (answer != IDYES) {
        Log("the upscaler was not downloaded");
        return false;
    }
    Status(L"Downloading Real-ESRGAN (45 MB)", 0);
    std::vector<uint8_t> zip;
    if (!Download(kReleaseUrl, kReleaseBytes, zip)) {
        if (!g.cancelled) {
            Log("the download failed (%u bytes)", unsigned(zip.size()));
            Ask(L"Real-ESRGAN could not be downloaded. Check the internet connection and try again.", MB_ICONERROR);
        }
        return false;
    }
    std::string sha = Sha256(zip);
    if (sha != kReleaseSha256) {
        Log("the download is not the release (%u bytes, sha256 %s)", unsigned(zip.size()), sha.c_str());
        Ask(L"The downloaded file is not the Real-ESRGAN release it should be, so it was not used.", MB_ICONERROR);
        return false;
    }
    Status(L"Unpacking Real-ESRGAN", 1000);
    std::vector<zip::Entry> entries;
    if (!zip::List(zip, entries)) return false;
    int kept = 0;
    for (const zip::Entry& e : entries)
        for (const char* want : kKeep)
            if (e.name == want) {
                std::vector<uint8_t> bytes;
                if (zip::Extract(zip, e, bytes) && WriteHostFile(ToolDir() / e.name, bytes)) kept++;
            }
    Log("Real-ESRGAN downloaded, sha256 %s, %d files kept in %s", sha.c_str(), kept, ToolDir().string().c_str());
    return ToolReady();
}

fs::path ModelFile(const char* model, const char* ext) { return ToolDir() / "models" / (std::string(model) + ext); }

// the Convolution layers of an ncnn network description in order: each one's output channels (0=) and weight count
// (6=)
std::vector<std::pair<uint32_t, uint32_t>> Convolutions(const std::string& param) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    size_t at = 0;
    while (at < param.size()) {
        size_t end = param.find('\n', at);
        if (end == std::string::npos) end = param.size();
        std::string line = param.substr(at, end - at);
        at = end + 1;
        if (line.compare(0, 11, "Convolution") != 0) continue;
        uint32_t outputs = 0, weights = 0;
        size_t p = 0;
        while ((p = line.find(' ', p)) != std::string::npos) {
            p++;
            if (line.compare(p, 2, "0=") == 0) outputs = uint32_t(std::strtoul(line.c_str() + p + 2, nullptr, 10));
            if (line.compare(p, 2, "6=") == 0) weights = uint32_t(std::strtoul(line.c_str() + p + 2, nullptr, 10));
        }
        out.push_back({outputs, weights});
    }
    return out;
}

// HDcube's .pth as an ncnn model: realesrgan-x4plus's network, and a .bin of each convolution's weights then bias,
// the weights after a zero tag (raw 32 bit floats, ncnn's ModelBin), exactly the tensors' bytes
bool ConvertHdcube(const std::vector<uint8_t>& pth) {
    std::vector<uint8_t> param_bytes;
    if (!ReadHostFile(ModelFile("realesrgan-x4plus", ".param"), param_bytes)) return false;
    std::string param(param_bytes.begin(), param_bytes.end());
    auto convs = Convolutions(param);
    std::vector<zip::Entry> entries;
    if (int(convs.size()) != kHdcubeConvs || !zip::List(pth, entries) || entries.empty()) {
        Log("HDcube: %u convolutions in realesrgan-x4plus.param, or its file is no zip", unsigned(convs.size()));
        return false;
    }
    std::string data = entries[0].name.substr(0, entries[0].name.find('/')) + "/data/";
    auto tensor = [&](int n, std::vector<uint8_t>& out) {
        std::string name = data + std::to_string(n);
        for (const zip::Entry& e : entries)
            if (e.name == name) return zip::Extract(pth, e, out);
        return false;
    };
    std::vector<uint8_t> bin;
    bin.reserve(pth.size());
    for (int j = 0; j < kHdcubeConvs; j++) {
        std::vector<uint8_t> weight, bias;
        if (!tensor(2 * j, weight) || !tensor(2 * j + 1, bias) || weight.size() != size_t(convs[j].second) * 4 ||
            bias.size() != size_t(convs[j].first) * 4) {
            Log("HDcube: layer %d is not the shape realesrgan-x4plus has (%u and %u bytes)", j, unsigned(weight.size()),
                unsigned(bias.size()));
            return false;
        }
        bin.insert(bin.end(), 4, 0);
        bin.insert(bin.end(), weight.begin(), weight.end());
        bin.insert(bin.end(), bias.begin(), bias.end());
    }
    return WriteHostFile(ModelFile(kHdcubeModel, ".bin"), bin) &&
           WriteHostFile(ModelFile(kHdcubeModel, ".param"), param_bytes);
}

// true when the colour can go through HDcube; false leaves it to the anime model
bool EnsureColourModel() {
    std::error_code ec;
    if (fs::exists(ModelFile(kHdcubeModel, ".param"), ec) && fs::exists(ModelFile(kHdcubeModel, ".bin"), ec))
        return true;
    Status(L"HDcube is not here yet", 0);
    int answer = Ask(L"The menu art upscales best with HDcube4Digital (by Venomalia, free to use under its author's "
                     L"licence), a model trained to restore compressed game textures. Without it, the art goes "
                     L"through Real-ESRGAN's anime model, which smears it.\n\nDownload it from its author's GitHub "
                     L"(64 MB) into tools\\realesrgan beside the game?",
                     MB_ICONQUESTION | MB_YESNO);
    if (answer != IDYES) {
        Log("HDcube was not downloaded: the colour goes through %s", kAnimeModel);
        return false;
    }
    Status(L"Downloading HDcube4Digital (64 MB)", 0);
    std::vector<uint8_t> pth;
    if (!Download(kHdcubeUrl, kHdcubeBytes, pth)) {
        if (!g.cancelled) {
            Log("the HDcube download failed (%u bytes)", unsigned(pth.size()));
            Ask(L"HDcube could not be downloaded, so the art goes through the anime model this time.", MB_ICONWARNING);
        }
        return false;
    }
    std::string sha = Sha256(pth);
    if (sha != kHdcubeSha256) {
        Log("the HDcube download is not the model (%u bytes, sha256 %s)", unsigned(pth.size()), sha.c_str());
        Ask(L"The downloaded file is not the HDcube model it should be, so it was not used.", MB_ICONWARNING);
        return false;
    }
    Status(L"Preparing HDcube4Digital", 1000);
    if (!ConvertHdcube(pth)) {
        Ask(L"HDcube could not be prepared, so the art goes through the anime model this time.", MB_ICONWARNING);
        return false;
    }
    // its licence, which asks to go with every copy
    std::vector<uint8_t> licence;
    if (Download(kHdcubeLicenseUrl, 0, licence) && !licence.empty())
        WriteHostFile(ToolDir() / "models" / "HDcube_LICENSE.txt", licence);
    Log("HDcube4Digital-A downloaded, sha256 %s, prepared as models\\%s", sha.c_str(), kHdcubeModel);
    return true;
}

// ---- 2. the game's textures ----

struct Texture {
    std::string source;  // file and number, for the log
    uint64_t key = 0;
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> bgra;
    bool alpha = false;  // any pixel less than opaque
    bool font = false;   // the menus' font: its alpha is the letters
};

// the data\xbox folder's files, from the game's folder or its disc image
bool ListData(const fs::path& game_dir, std::vector<std::string>& names) {
    names.clear();
    if (const kernel::Disc* disc = kernel::MountedDisc()) {
        const kernel::Disc::Entry* dir = disc->Find("data\\xbox");
        if (!dir || !dir->dir) return false;
        for (const kernel::Disc::Entry& e : dir->children)
            if (!e.dir) names.push_back(e.name);
        return true;
    }
    std::error_code ec;
    for (auto& e : fs::directory_iterator(game_dir / "data" / "xbox", ec))
        if (e.is_regular_file(ec)) names.push_back(e.path().filename().string());
    return !ec && !names.empty();
}

bool ReadTextures(std::vector<Texture>& out) {
    Status(L"Reading the game's menus and HUD", 0);
    app::GameFiles game;
    if (!app::FindGame(game)) return false;
    std::vector<std::string> names;
    if (!ListData(game.dir, names)) return false;
    std::vector<std::string> files = UiFiles(names);
    std::vector<UiTexture> textures;
    std::vector<std::string> problems;
    ReadUiTextures(
        files,
        [&](const std::string& name, std::vector<uint8_t>& bytes) {
            if (const kernel::Disc* disc = kernel::MountedDisc()) return disc->Load("data\\xbox\\" + name, bytes);
            return ReadHostFile(game.dir / "data" / "xbox" / name, bytes);
        },
        textures, problems);
    for (const std::string& p : problems) Log("%s", p.c_str());
    for (UiTexture& u : textures) {
        if (g.cancelled) return false;
        Texture t;
        t.source = u.source;
        t.font = u.font;
        t.key = gpu::texturedumper::ImageKey(u.desc, u.guest.data(), nullptr);
        if (!t.key || !gpu::texturedumper::DecodeBgra(u.desc, u.guest.data(), nullptr, t.bgra)) {
            Log("%s: format %02X %ux%u is not one packs replace", u.source.c_str(), u.desc.format, u.desc.width,
                u.desc.height);
            continue;
        }
        t.width = u.desc.width;
        t.height = u.desc.height;
        for (size_t i = 3; i < t.bgra.size() && !t.alpha; i += 4) t.alpha = t.bgra[i] != 0xFF;
        // the same image in two files (a loading screen in two packs) once
        bool again = false;
        for (const Texture& o : out) again = again || o.key == t.key;
        if (!again) out.push_back(std::move(t));
    }
    Log("%u files with 2D, %u textures", unsigned(files.size()), unsigned(out.size()));
    return !out.empty();
}

// ---- 3. colour and alpha apart ----

// the colour of fully transparent pixels from their nearest visible ones, a ring at a time; what no ring reaches
// takes the average visible colour
void Bleed(std::vector<uint8_t>& bgra, uint32_t w, uint32_t h) {
    std::vector<uint8_t> known(size_t(w) * h);
    uint64_t sum[3] = {};
    uint64_t seen = 0;
    for (size_t i = 0; i < known.size(); i++) {
        known[i] = bgra[i * 4 + 3] != 0;
        if (!known[i]) continue;
        for (int c = 0; c < 3; c++) sum[c] += bgra[i * 4 + c];
        seen++;
    }
    for (int pass = 0; pass < kBleedPasses; pass++) {
        std::vector<uint8_t> next = known;
        bool grew = false;
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) {
                size_t i = size_t(y) * w + x;
                if (known[i]) continue;
                uint32_t acc[3] = {}, n = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = int(x) + dx, ny = int(y) + dy;
                        if (nx < 0 || ny < 0 || nx >= int(w) || ny >= int(h)) continue;
                        size_t j = size_t(ny) * w + size_t(nx);
                        if (!known[j]) continue;
                        for (int c = 0; c < 3; c++) acc[c] += bgra[j * 4 + c];
                        n++;
                    }
                if (!n) continue;
                for (int c = 0; c < 3; c++) bgra[i * 4 + c] = uint8_t(acc[c] / n);
                next[i] = 1;
                grew = true;
            }
        known.swap(next);
        if (!grew) break;
    }
    for (size_t i = 0; i < known.size(); i++)
        if (!known[i])
            for (int c = 0; c < 3; c++) bgra[i * 4 + c] = uint8_t(seen ? sum[c] / seen : 0);
}

std::string KeyName(uint64_t key) {
    char name[24];
    std::snprintf(name, sizeof name, "%016llx", static_cast<unsigned long long>(key));
    return name;
}

bool WriteInputs(const std::vector<Texture>& textures) {
    std::error_code ec;
    fs::remove_all(WorkDir(), ec);
    fs::create_directories(WorkDir() / "colour", ec);
    fs::create_directories(WorkDir() / "alpha", ec);
    int done = 0;
    for (const Texture& t : textures) {
        if (g.cancelled) return false;
        std::vector<uint8_t> colour = t.bgra;
        if (t.alpha) Bleed(colour, t.width, t.height);
        std::vector<uint8_t> alpha(colour.size());
        for (size_t i = 0; i < colour.size(); i += 4) {
            uint8_t a = t.bgra[i + 3];
            alpha[i] = alpha[i + 1] = alpha[i + 2] = a;
            alpha[i + 3] = 0xFF;
            colour[i + 3] = 0xFF;
        }
        std::string name = KeyName(t.key) + ".png";
        if (!gpu::texturedumper::WritePngFile(WorkDir() / "colour" / name, t.width, t.height, colour)) return false;
        if (t.alpha && !t.font &&
            !gpu::texturedumper::WritePngFile(WorkDir() / "alpha" / name, t.width, t.height, alpha))
            return false;
        Progress(++done * 1000 / int(textures.size()));
    }
    return true;
}

// ---- 4. the upscaler, on a folder at a time ----

size_t CountPng(const fs::path& dir) {
    size_t n = 0;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec))
        if (e.path().extension() == ".png") n++;
    return n;
}

bool Upscale(const char* set, const char* model, const std::wstring& label, size_t count, int from, int to) {
    if (!count) return true;
    fs::path in = WorkDir() / set, out = WorkDir() / (std::string(set) + "_x4");
    std::error_code ec;
    fs::create_directories(out, ec);
    Status(label, from);
    std::wstring command = L"\"" + (ToolDir() / "realesrgan-ncnn-vulkan.exe").wstring() + L"\" -i \"" + in.wstring() +
                           L"\" -o \"" + out.wstring() + L"\" -n " + Widen(model) + L" -s " +
                           std::to_wstring(kScale) + L" -f png -m models";
    fs::path log_path = ToolDir() / (std::string("realesrgan_") + set + ".log");
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE log = CreateFileW(log_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = log;
    si.hStdInput = nullptr;
    PROCESS_INFORMATION pi{};
    BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                  ToolDir().c_str(), &si, &pi);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!started) {
        Log("realesrgan-ncnn-vulkan did not start (error %lu)", GetLastError());
        return false;
    }
    g.child = pi.hProcess;
    while (WaitForSingleObject(pi.hProcess, 250) == WAIT_TIMEOUT)
        Progress(from + int(uint64_t(to - from) * std::min(CountPng(out), count) / count));
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    g.child = nullptr;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    size_t made = CountPng(out);
    Log("%s: %u of %u images upscaled with %s, exit code %lu (its output: %s)", set, unsigned(made), unsigned(count),
        model, code, log_path.string().c_str());
    return !g.cancelled && made > 0;
}

// ---- 5. back together ----

// one axis of a Catmull-Rom (bicubic, a = -0.5) enlargement by kScale, pixel centres lined up as an image scaler does
std::vector<float> Enlarge(const std::vector<float>& in, uint32_t w, uint32_t h, bool across) {
    uint32_t ow = across ? w * kScale : w, oh = across ? h : h * kScale;
    uint32_t n = across ? w : h;
    std::vector<float> out(size_t(ow) * oh);
    auto weight = [](float x) {
        x = std::fabs(x);
        if (x < 1) return (1.5f * x - 2.5f) * x * x + 1;
        if (x < 2) return ((-0.5f * x + 2.5f) * x - 4) * x + 2;
        return 0.0f;
    };
    for (uint32_t o = 0; o < (across ? ow : oh); o++) {
        float src = (float(o) + 0.5f) / float(kScale) - 0.5f;
        int base = int(std::floor(src));
        float wsum = 0, wt[4];
        int at[4];
        for (int k = 0; k < 4; k++) {
            at[k] = std::clamp(base - 1 + k, 0, int(n) - 1);
            wt[k] = weight(src - float(base - 1 + k));
            wsum += wt[k];
        }
        for (uint32_t i = 0; i < (across ? oh : ow); i++) {
            float v = 0;
            for (int k = 0; k < 4; k++)
                v += wt[k] * (across ? in[size_t(i) * w + size_t(at[k])] : in[size_t(at[k]) * w + i]);
            (across ? out[size_t(i) * ow + o] : out[size_t(o) * ow + i]) = v / wsum;
        }
    }
    return out;
}

// a separable Gaussian of sigma pixels, edges clamped
void Blur(std::vector<float>& img, uint32_t w, uint32_t h, float sigma) {
    int radius = int(std::ceil(sigma * 3));
    std::vector<float> k(size_t(radius) * 2 + 1);
    float sum = 0;
    for (int i = -radius; i <= radius; i++) sum += k[size_t(i + radius)] = std::exp(-0.5f * float(i * i) / (sigma * sigma));
    for (float& v : k) v /= sum;
    std::vector<float> tmp(img.size());
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            float v = 0;
            for (int i = -radius; i <= radius; i++)
                v += k[size_t(i + radius)] * img[size_t(y) * w + size_t(std::clamp(int(x) + i, 0, int(w) - 1))];
            tmp[size_t(y) * w + x] = v;
        }
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            float v = 0;
            for (int i = -radius; i <= radius; i++)
                v += k[size_t(i + radius)] * tmp[size_t(std::clamp(int(y) + i, 0, int(h) - 1)) * w + x];
            img[size_t(y) * w + x] = v;
        }
}

// a coverage map at kScale: enlarged smoothly, calmed, its edges drawn sharp again
std::vector<float> Edges(const std::vector<float>& a, uint32_t w, uint32_t h) {
    std::vector<float> up = Enlarge(Enlarge(a, w, h, true), w * kScale, h, false);
    Blur(up, w * kScale, h * kScale, kEdgeBlur);
    for (float& v : up) v = std::clamp((v - 0.5f) * kEdgeSteep + 0.5f, 0.0f, 1.0f);
    return up;
}

int Combine(const std::vector<Texture>& textures) {
    std::error_code ec;
    fs::create_directories(OutDir(), ec);
    for (auto& e : fs::directory_iterator(OutDir(), ec))
        if (e.path().extension() == ".png") fs::remove(e.path(), ec);
    fs::remove_all(FontDir(), ec);
    int written = 0, done = 0;
    for (const Texture& t : textures) {
        Progress(++done * 1000 / int(textures.size()));
        std::string name = KeyName(t.key) + ".png";
        uint32_t w = 0, h = 0, aw = 0, ah = 0;
        std::vector<uint8_t> colour, alpha;
        if (!gpu::texturedumper::ReadPngFile(WorkDir() / "colour_x4" / name, w, h, colour)) {
            Log("%s (%s) was not upscaled", name.c_str(), t.source.c_str());
            continue;
        }
        if (t.alpha && t.font) {
            if (w != t.width * kScale || h != t.height * kScale) {
                Log("%s (%s): its colour came back %ux%u", name.c_str(), t.source.c_str(), w, h);
                continue;
            }
            char file[64];
            std::snprintf(file, sizeof file, "%ux%u_%s_ui.png", t.width, t.height, KeyName(t.key).c_str());
            // its own letters with their edges rebuilt, and drawn again from the typeface when the fonts folder has it;
            // SetMenuFont puts the one UI FONT picks in place
            std::vector<float> a(size_t(t.width) * t.height);
            for (size_t i = 0; i < a.size(); i++) a[i] = t.bgra[i * 4 + 3] / 255.0f;
            std::vector<float> edges = Edges(a, t.width, t.height);
            fs::create_directories(FontDir(), ec);
            for (size_t i = 0; i < edges.size(); i++) colour[i * 4 + 3] = uint8_t(edges[i] * 255.0f + 0.5f);
            gpu::texturedumper::WritePngFile(FontDir() / kFontOriginal, w, h, colour);
            fs::path face = FontsDir().empty() ? fs::path() : FontsDir() / kMenuTypeface;
            std::vector<uint8_t> ttf;
            std::vector<float> drawn;
            std::string line;
            if (face.empty() || !ReadHostFile(face, ttf)) {
                Log("%s: %s is not in the fonts folder, the menu font keeps its own letters", t.source.c_str(),
                    kMenuTypeface);
            } else if (DrawMenuTypeface(a, edges, t.width, t.height, kScale, ttf, drawn, line) > 0) {
                Log("%s: %s", t.source.c_str(), line.c_str());
                std::vector<uint8_t> typed = colour;
                for (size_t i = 0; i < drawn.size(); i++) typed[i * 4 + 3] = uint8_t(drawn[i] * 255.0f + 0.5f);
                gpu::texturedumper::WritePngFile(FontDir() / kFontTypeface, w, h, typed);
            } else {
                Log("%s: %s (%s)", t.source.c_str(), line.c_str(), face.string().c_str());
            }
            std::ofstream(FontDir() / kFontName) << file;
            if (SetMenuFont(g_ui_typeface)) written++;
            continue;
        } else if (t.alpha) {
            if (!gpu::texturedumper::ReadPngFile(WorkDir() / "alpha_x4" / name, aw, ah, alpha) || aw != w || ah != h) {
                Log("%s (%s): its alpha was not upscaled", name.c_str(), t.source.c_str());
                continue;
            }
            // the model's grey, its channels averaged
            for (size_t i = 0; i < colour.size(); i += 4)
                colour[i + 3] = uint8_t((uint32_t(alpha[i]) + alpha[i + 1] + alpha[i + 2] + 1) / 3);
        } else {
            for (size_t i = 3; i < colour.size(); i += 4) colour[i] = 0xFF;
        }
        char file[64];
        std::snprintf(file, sizeof file, "%ux%u_%s_ui.png", t.width, t.height, KeyName(t.key).c_str());
        if (gpu::texturedumper::WritePngFile(OutDir() / file, w, h, colour)) written++;
    }
    return written;
}

// ---- the run ----

enum class Outcome { Done, Cancelled, Failed };

Outcome Work() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (!EnsureTool()) return g.cancelled ? Outcome::Cancelled : Outcome::Failed;
    const char* colour_model = EnsureColourModel() ? kHdcubeModel : kAnimeModel;
    if (g.cancelled) return Outcome::Cancelled;
    std::vector<Texture> textures;
    if (!ReadTextures(textures)) {
        Ask(L"The game's 2D textures (data\\xbox\\spr_*.spr) could not be read.", MB_ICONERROR);
        return Outcome::Failed;
    }
    size_t with_alpha = size_t(std::count_if(textures.begin(), textures.end(), [](const Texture& t) { return t.alpha; }));
    size_t fonts = size_t(std::count_if(textures.begin(), textures.end(), [](const Texture& t) { return t.alpha && t.font; }));
    Log("%u textures, %u with transparency, %u of them fonts", unsigned(textures.size()), unsigned(with_alpha),
        unsigned(fonts));
    with_alpha -= fonts;  // the model's share: a font's alpha is drawn again in Combine
    Status(L"Preparing " + std::to_wstring(textures.size()) + L" textures", 0);
    if (!WriteInputs(textures)) return g.cancelled ? Outcome::Cancelled : Outcome::Failed;
    // HDcube is the slower model: the colour is most of the time
    if (!Upscale("colour", colour_model, L"Upscaling colour (" + std::to_wstring(textures.size()) + L" textures)",
                 textures.size(), 0, with_alpha ? 800 : 1000) ||
        !Upscale("alpha", kAnimeModel, L"Upscaling transparency (" + std::to_wstring(with_alpha) + L" textures)",
                 with_alpha, 800, 1000)) {
        if (g.cancelled) return Outcome::Cancelled;
        Ask(L"Real-ESRGAN did not finish. It needs a GPU with Vulkan; its output is in tools\\realesrgan.",
            MB_ICONERROR);
        return Outcome::Failed;
    }
    Status(L"Saving the upscaled textures", 0);
    int written = Combine(textures);
    std::error_code ec;
    fs::remove_all(WorkDir(), ec);
    Log("%d of %u upscaled textures saved in %s", written, unsigned(textures.size()), OutDir().string().c_str());
    if (!written) return Outcome::Failed;
    app::Get().generated_textures = true;
    app::Save();
    Status(L"Done: " + std::to_wstring(written) + L" textures. Starting the game", 1000);
    return Outcome::Done;
}

// ---- the window ----

void FillBox(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

void DrawLine(HDC dc, RECT r, const std::wstring& text, COLORREF c, UINT align) {
    SetTextColor(dc, c);
    DrawTextW(dc, text.c_str(), int(text.size()), &r, align | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

// to the end of the bar at the rate the step has moved it, once it has moved enough to tell
std::wstring TimeLeft(int permille, int from, int64_t start) {
    int64_t elapsed = NowMs() - start;
    if (permille - from < 20 || permille >= 1000 || elapsed < 2000) return L"";
    int64_t left = elapsed * (1000 - permille) / (permille - from) / 1000;
    if (left < 60) return L"about " + std::to_wstring(std::max<int64_t>(left, 1)) + L" s left";
    return L"about " + std::to_wstring((left + 30) / 60) + L" min left";
}

void Paint(HDC dc, const RECT& client, int unit) {
    RECT heading{client.left + unit, client.top + unit, client.right - unit, client.top + unit * 3};
    RECT stage = heading;
    OffsetRect(&stage, 0, unit * 2);
    RECT bar{stage.left, stage.bottom + unit / 2, stage.right, stage.bottom + unit / 2 + unit};
    RECT bottom{bar.left, bar.bottom + unit / 2, bar.right, bar.bottom + unit / 2 + unit * 2};
    std::wstring status;
    int permille, from;
    int64_t start;
    {
        std::lock_guard<std::mutex> l(g.lock);
        status = g.status;
        permille = g.permille;
        from = g.step_from;
        start = g.step_start;
    }
    FillBox(dc, client, kBackground);
    SetBkMode(dc, TRANSPARENT);
    DrawLine(dc, heading, L"Upscaling the game's menus, HUD and fonts for this PC.", kText, DT_LEFT);
    DrawLine(dc, stage, g.cancelled ? std::wstring(L"Stopping; the game starts as it was.") : status, kDim, DT_LEFT);
    FillBox(dc, bar, kBarEmpty);
    RECT filled = bar;
    filled.right = bar.left + LONG(int64_t(bar.right - bar.left) * permille / 1000);
    FillBox(dc, filled, kBarFull);
    DrawLine(dc, bottom, std::to_wstring(permille / 10) + L"%", kDim, DT_LEFT);
    DrawLine(dc, bottom, TimeLeft(permille, from, start), kDim, DT_RIGHT);
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {  // painted off screen, then copied, so the bar does not flicker
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client;
            GetClientRect(hwnd, &client);
            HDC memory = CreateCompatibleDC(dc);
            HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
            HGDIOBJ old_bitmap = SelectObject(memory, bitmap);
            HGDIOBJ old_font = SelectObject(memory, g.font);
            Paint(memory, client, MulDiv(10, GetDpiForWindow(hwnd), 96));
            BitBlt(dc, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
            SelectObject(memory, old_font);
            SelectObject(memory, old_bitmap);
            DeleteObject(bitmap);
            DeleteDC(memory);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_TIMER:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case kFinished:
            DestroyWindow(hwnd);
            return 0;
        case WM_CLOSE: {  // the worker sees it, ends the upscaler and finishes; the game starts as it was
            const wchar_t* question = L"Stop upscaling the UI? The game starts again without the new textures, and "
                                      L"you can build them later from the quick menu (F1).";
            if (!g.cancelled && MessageBoxW(hwnd, question, app::kGame.title, MB_YESNO | MB_ICONQUESTION) == IDYES) {
                g.cancelled = true;
                if (HANDLE child = g.child.load()) TerminateProcess(child, 1);
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// centred on the primary monitor, sized for its DPI, in the message font
void MakeWindow() {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    std::wstring class_name = std::wstring(app::kGame.name) + L"UiUpscale";
    wc.lpszClassName = class_name.c_str();
    RegisterClassExW(&wc);
    UINT dpi = GetDpiForSystem();
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, MulDiv(560, int(dpi), 96), MulDiv(130, int(dpi), 96)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = r.right - r.left, h = r.bottom - r.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2, y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    g.window = CreateWindowExW(0, wc.lpszClassName, app::kGame.title, style, x, y, w, h, nullptr, nullptr, inst, nullptr);
    NONCLIENTMETRICSW metrics{sizeof metrics};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, dpi);
    g.font = CreateFontIndirectW(&metrics.lfMessageFont);
    SetTimer(g.window, 1, 100, nullptr);
    ShowWindow(g.window, SW_SHOW);
    SetForegroundWindow(g.window);
}

void StartGame() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\"";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, app::ExeDir().c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

}  // namespace

bool SetMenuFont(bool typeface) {
    std::ifstream in(FontDir() / kFontName);
    std::string name;
    std::error_code ec;
    if (!std::getline(in, name) || name.empty()) return false;
    fs::path from = FontDir() / (typeface ? kFontTypeface : kFontOriginal);
    if (typeface && !fs::exists(from, ec)) from = FontDir() / kFontOriginal;
    if (!fs::exists(from, ec)) return false;
    fs::copy_file(from, OutDir() / name, fs::copy_options::overwrite_existing, ec);
    if (ec) LOGW("upscaled UI: the menu font could not be put in place: %s", ec.message().c_str());
    return !ec;
}

bool MenuTypefaceBuilt() {
    std::error_code ec;
    return fs::exists(FontDir() / kFontTypeface, ec);
}

bool UpscaleUiAsked() { return std::wcsstr(GetCommandLineW(), L"--upscale-ui") != nullptr; }

bool UpscaledUiBuilt() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(OutDir(), ec))
        if (e.path().extension() == ".png") return true;
    return false;
}

bool StartUiUpscale() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    // --relaunched: its log carries on the game's
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --upscale-ui --relaunched";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, app::ExeDir().c_str(), &si, &pi)) {
        LOGE("ui upscale: the tool did not start (error %lu)", GetLastError());
        return false;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    LOGR("ui upscale: the tool started, the game closes");
    PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0);
    return true;
}

void RunUiUpscale() {
    std::error_code ec;
    fs::create_directories(ToolDir(), ec);
    g.log = _wfopen((ToolDir() / "upscale.log").c_str(), L"w");
    Log("upscaling the UI %ux into %s", kScale, OutDir().string().c_str());
    MakeWindow();
    Outcome outcome = Outcome::Failed;
    std::thread worker([&outcome] {
        outcome = Work();
        PostMessageW(g.window, kFinished, 0, 0);
    });
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    worker.join();
    if (g.font) DeleteObject(g.font);
    Log("%s", outcome == Outcome::Done ? "done" : outcome == Outcome::Cancelled ? "cancelled" : "failed");
    if (g.log) std::fclose(g.log);
    logx::Flush();
    StartGame();
    ExitProcess(0);
}

}  // namespace gv
