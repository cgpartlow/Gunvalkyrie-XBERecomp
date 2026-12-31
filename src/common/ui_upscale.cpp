// The UI upscaler (ui_upscale.h), as the Links 2004 port's: a small window over a worker thread that
// 1. makes sure Real-ESRGAN ncnn-vulkan is in tools\realesrgan\ beside the exe, downloading its official Windows
//    or Linux release from GitHub once (asked first; checked against the release's SHA-256) and keeping the exe, its OpenMP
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
// 5. puts colour and alpha back together, draws the words in the pictures again from their typeface, Eden Mills Bold
//    in the fonts folder (ui_words.h), into textures\generated\ui\<w>x<h>_<key>_ui.png, turns generated textures on,
//    and starts the game again.
// Images built before the words were drawn, or by an older version of them, get them at the game's next start
// (WordsWanted): step 2 and the words alone, over the images there are. So does the SEGA logo's its black (OverBlack).
// The window is the one that prepares the game code (tool_window.h, app/game_code.cpp): a heading, the step, a bar,
// the share done and the time left in the quick menu's look; its close button asks, then stops. The tool's own log is tools\realesrgan\upscale.log;
// the game's log gets its summary.
#include "common/ui_upscale.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef _WIN32
#include <objbase.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "platform/linux/linux_host.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/app.h"
#include "common/fetch.h"
#include "common/menu_typeface.h"
#include "common/tool_window.h"
#include "common/ui_font.h"
#include "common/ui_textures.h"
#include "common/ui_words.h"
#include "common/zip_read.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/texture.h"
#include "gpu/texturedumper.h"
#include "kernel/disc.h"


namespace gv {

namespace {

namespace fs = std::filesystem;

// Real-ESRGAN v0.2.5.0's ncnn-vulkan build (MIT), as published on its GitHub release page
#ifdef _WIN32
const wchar_t kReleaseUrl[] =
    L"https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip";
const char kReleaseSha256[] = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
constexpr uint32_t kReleaseBytes = 45474481;
const char kToolName[] = "realesrgan-ncnn-vulkan.exe";
#else
const wchar_t kReleaseUrl[] =
    L"https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-ubuntu.zip";
const char kReleaseSha256[] = "e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96";
constexpr uint32_t kReleaseBytes = 46931474;
const char kToolName[] = "realesrgan-ncnn-vulkan";
#endif
const char kAnimeModel[] = "realesrgan-x4plus-anime";
constexpr uint32_t kScale = 4;
// the files kept from the release: the exe, its OpenMP runtime, the anime model's two files and the network of
// realesrgan-x4plus, which HDcube4Digital shares
const char* const kKeep[] = {kToolName, "models/realesrgan-x4plus-anime.param", "models/realesrgan-x4plus-anime.bin",
                             "models/realesrgan-x4plus.param",
#ifdef _WIN32
                             "vcomp140.dll", "README_windows.md"};
#else
                             "README_ubuntu.md"};
#endif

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
// a new set is put together here, the folders laid out as in textures\generated\, and takes the old one's place whole
// (SwapIn). Beside the tool, not in textures\generated\, whose folders the texture pack all reads
fs::path NewDir() { return WorkDir() / "new"; }
fs::path NewOutDir() { return NewDir() / "ui"; }
fs::path NewFontDir() { return NewDir() / "fonts"; }
// the menu font's typeface in the fonts folder: IPAMincho (IPA Font License v1.0), the free Mincho made to MS
// Mincho's metrics, whose half width letters the game's are
const char kMenuTypeface[] = "ipam.ttf";
// the typeface of the words in the pictures (ui_words.h), the quick menu's too, and the file beside the menu font's that
// keeps which kWordsVersion the images' were drawn by, then their kPicturesVersion
const char kWordsTypeface[] = "Eden Mills Bd.otf";
const char kWordsDone[] = "words.txt";
// raised when an image already built has to be changed at the next start: 1 the SEGA logo (OverBlack)
constexpr int kPicturesVersion = 1;
// on the command line of a game started again once its words were drawn: not again in this run, whatever came of it
// (words.txt may not have been written: a folder that is read only, a full disk)
#ifdef _WIN32
const wchar_t kWordsTried[] = L"--words-tried";
#else
const char kWordsTried[] = "--words-tried";
void CoInitializeEx(void*, int) {}  // its images are read and written without Windows' codecs
void CoUninitialize() {}
constexpr int COINIT_MULTITHREADED = 0;
#endif

// ---- the window and what the worker tells it ----

#ifdef _WIN32
constexpr UINT kFinished = WM_APP + 1;
#endif

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Ui {
    HWND window = nullptr;
    std::mutex lock;
    std::wstring status;     // under lock: the step
    int step = 0;            // under lock: counts them
    int permille = 0;        // under lock: the bar
    int step_from = 0;       // under lock: the bar where the step began
    int64_t step_start = 0;  // under lock: when it began
    std::atomic<bool> cancelled{false};
#ifdef _WIN32
    std::atomic<HANDLE> child{nullptr};  // the upscaler while it runs, ended by a stop
#else
    std::atomic<pid_t> child{0};
#endif
    bool words = false;                  // only the words are drawn, over images that are there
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
    g.step++;
    g.permille = g.step_from = std::clamp(permille, 0, 1000);
    g.step_start = NowMs();
}

void Progress(int permille) {
    std::lock_guard<std::mutex> l(g.lock);
    g.permille = std::clamp(permille, 0, 1000);
}

// a question or a message over the window, from the worker
int Ask(const wchar_t* text, UINT flags) { return ToolMessage(g.window, text, flags); }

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
        if (std::strncmp(f, "README", 6) && !fs::exists(ToolDir() / f, ec)) return false;
    return true;
}

// bytes moves the bar
bool Download(const wchar_t* address, uint32_t bytes, std::vector<uint8_t>& out) {
    if (bytes) out.reserve(bytes);
    return Fetch(address, out, g.cancelled, [bytes](size_t got) {
        if (bytes) Progress(int(uint64_t(got) * 1000 / bytes));
    });
}

bool EnsureTool() {
    if (ToolReady()) return true;
    Status(L"Downloading Real-ESRGAN", 0);
    int answer = Ask(L"Upscaling needs a free tool called Real-ESRGAN.\n\nDownload it now? (45 MB)",
                     MB_ICONQUESTION | MB_YESNO);
    if (answer != IDYES) {
        Log("the upscaler was not downloaded");
        return false;
    }
    Status(L"Downloading Real-ESRGAN", 0);
    std::vector<uint8_t> zip;
    if (!Download(kReleaseUrl, kReleaseBytes, zip)) {
        if (!g.cancelled) {
            Log("the download failed (%u bytes)", unsigned(zip.size()));
            Ask(L"Couldn't download Real-ESRGAN. Check your internet connection.", MB_ICONERROR);
        }
        return false;
    }
    std::string sha = Sha256(zip);
    if (sha != kReleaseSha256) {
        Log("the download is not the release (%u bytes, sha256 %s)", unsigned(zip.size()), sha.c_str());
        Ask(L"The download was damaged. Please try again later.", MB_ICONERROR);
        return false;
    }
    Status(L"Downloading Real-ESRGAN", 1000);
    std::vector<zip::Entry> entries;
    if (!zip::List(zip, entries)) return false;
    int kept = 0;
    for (const zip::Entry& e : entries)
        for (const char* want : kKeep)
            if (e.name == want) {
                std::vector<uint8_t> bytes;
                if (zip::Extract(zip, e, bytes) && WriteHostFile(ToolDir() / e.name, bytes)) kept++;
            }
#ifndef _WIN32
    std::error_code ec;
    fs::permissions(ToolDir() / kToolName, fs::perms(0755), ec);
#endif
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
    Status(L"Downloading HDcube", 0);
    int answer = Ask(L"The HDcube model gives better results on game textures.\n\nDownload it now? (64 MB)",
                     MB_ICONQUESTION | MB_YESNO);
    if (answer != IDYES) {
        Log("HDcube was not downloaded: the colour goes through %s", kAnimeModel);
        return false;
    }
    Status(L"Downloading HDcube", 0);
    std::vector<uint8_t> pth;
    if (!Download(kHdcubeUrl, kHdcubeBytes, pth)) {
        if (!g.cancelled) {
            Log("the HDcube download failed (%u bytes)", unsigned(pth.size()));
            Ask(L"Couldn't set up HDcube. The standard model will be used instead.", MB_ICONWARNING);
        }
        return false;
    }
    std::string sha = Sha256(pth);
    if (sha != kHdcubeSha256) {
        Log("the HDcube download is not the model (%u bytes, sha256 %s)", unsigned(pth.size()), sha.c_str());
        Ask(L"Couldn't set up HDcube. The standard model will be used instead.", MB_ICONWARNING);
        return false;
    }
    Status(L"Downloading HDcube", 1000);
    if (!ConvertHdcube(pth)) {
        Ask(L"Couldn't set up HDcube. The standard model will be used instead.", MB_ICONWARNING);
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
    bool solid = false;  // drawn without blending: its transparent pixels show, as black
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

bool ReadTextures(std::vector<Texture>& out) {  // those an image of a built set is changed for alone when g.words
    Status(L"Reading textures", 0);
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
        if (g.words && !HasWords(u.source) && !u.solid) continue;
        Texture t;
        t.source = u.source;
        t.font = u.font;
        t.solid = u.solid;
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

// a texture's image in OutDir, the name the texture pack finds it by
std::string ImageName(const Texture& t) {
    return std::to_string(t.width) + "x" + std::to_string(t.height) + "_" + KeyName(t.key) + "_ui.png";
}

// the work for every texture, on up to four threads (an image is up to 64 MB); the bar goes with them. can_stop: a
// cancel leaves the rest
void Each(const std::vector<Texture>& textures, bool can_stop, const std::function<void(const Texture&)>& work) {
    std::atomic<size_t> next{0}, done{0};
    auto run = [&] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (size_t i = next++; i < textures.size() && !(can_stop && g.cancelled); i = next++) {
            work(textures[i]);
            Progress(int(++done * 1000 / textures.size()));
        }
        CoUninitialize();
    };
    std::vector<std::thread> more;
    for (unsigned n = std::min(std::thread::hardware_concurrency(), 4u); n > 1; n--) more.emplace_back(run);
    run();
    for (std::thread& t : more) t.join();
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

// the tool over a folder of images, waiting called every quarter of a second; false when it did not start
#ifdef _WIN32
bool RunTool(const fs::path& in, const fs::path& out, const std::string& model, const fs::path& log_path,
             const std::function<void()>& waiting, unsigned long& code) {
    std::wstring command = L"\"" + (ToolDir() / kToolName).wstring() + L"\" -i \"" + in.wstring() +
                           L"\" -o \"" + out.wstring() + L"\" -n " + std::wstring(model.begin(), model.end()) + L" -s " +
                           std::to_wstring(kScale) + L" -f png -m models";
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
    while (WaitForSingleObject(pi.hProcess, 250) == WAIT_TIMEOUT) waiting();
    GetExitCodeProcess(pi.hProcess, &code);
    g.child = nullptr;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}
void StopTool() {
    if (HANDLE child = g.child.load()) TerminateProcess(child, 1);
}
#else
bool RunTool(const fs::path& in, const fs::path& out, const std::string& model, const fs::path& log_path,
             const std::function<void()>& waiting, unsigned long& code) {
    const std::string tool = (ToolDir() / kToolName).string(), dir = ToolDir().string(), from = in.string(), to = out.string(),
                      scale = std::to_string(kScale), log_name = log_path.string();
    const char* const argv[] = {tool.c_str(), "-i", from.c_str(), "-o", to.c_str(), "-n", model.c_str(), "-s", scale.c_str(),
                                "-f", "png", "-m", "models", nullptr};
    const pid_t child = fork();
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);  // it ends with the thread that started it, which waits for it
        int log = open(log_name.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (log >= 0) dup2(log, 1), dup2(log, 2);
        if (chdir(dir.c_str())) _exit(127);
        execv(tool.c_str(), const_cast<char* const*>(argv));
        _exit(127);
    }
    if (child < 0) {
        Log("realesrgan-ncnn-vulkan did not start (%s)", std::strerror(errno));
        return false;
    }
    g.child = child;
    if (g.cancelled) kill(child, SIGKILL);
    int status = 0;
    while (waitpid(child, &status, WNOHANG) == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        waiting();
    }
    g.child = 0;
    code = WIFEXITED(status) ? (unsigned long)WEXITSTATUS(status) : 128ul + (unsigned long)WTERMSIG(status);
    return true;
}
void StopTool() {
    if (pid_t child = g.child.load()) kill(child, SIGKILL);
}
#endif

bool Upscale(const char* set, const char* model, const std::wstring& label, int from, int to) {
    fs::path in = WorkDir() / set, out = WorkDir() / (std::string(set) + "_x4");
    size_t count = CountPng(in);
    if (!count) return true;
    std::error_code ec;
    fs::create_directories(out, ec);
    Status(label, from);
    fs::path log_path = ToolDir() / (std::string("realesrgan_") + set + ".log");
    unsigned long code = 1;
    auto waiting = [&] { Progress(from + int(uint64_t(to - from) * std::min(CountPng(out), count) / count)); };
    if (!RunTool(in, out, model, log_path, waiting, code)) return false;
    size_t made = CountPng(out);
    Log("%s: %u of %u images upscaled with %s, exit code %lu (its output: %s)", set, unsigned(made), unsigned(count),
        model, code, log_path.string().c_str());
    // every image, or none of them is used: it ended early otherwise (out of memory, a driver reset). Its exit code
    // is only logged: a driver can fail as the tool closes, with its work done, and Combine reads each image whole
    return !g.cancelled && made >= count;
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

// the menu font of fonts (FontDir) put in place among the images of ui (OutDir), as SetMenuFont
bool PutMenuFont(const fs::path& fonts, const fs::path& ui, bool typeface) {
    std::ifstream in(fonts / kFontName);
    std::string name;
    std::error_code ec;
    if (!std::getline(in, name) || name.empty()) return false;
    fs::path from = fonts / (typeface ? kFontTypeface : kFontOriginal);
    if (typeface && !fs::exists(from, ec)) from = fonts / kFontOriginal;
    if (!fs::exists(from, ec)) return false;
    fs::copy_file(from, ui / name, fs::copy_options::overwrite_existing, ec);
    if (ec) LOGW("upscaled UI: the menu font could not be put in place: %s", ec.message().c_str());
    return !ec;
}

// a font's image both ways: its own letters with their edges rebuilt, and drawn again from the typeface when the fonts
// folder has it; SetMenuFont puts the one UI FONT picks in place. colour: the upscaled one, its alpha to come
bool CombineFont(const Texture& t, std::vector<uint8_t>& colour, uint32_t w, uint32_t h) {
    std::vector<float> a(size_t(t.width) * t.height);
    for (size_t i = 0; i < a.size(); i++) a[i] = t.bgra[i * 4 + 3] / 255.0f;
    std::vector<float> edges = Edges(a, t.width, t.height);
    for (size_t i = 0; i < edges.size(); i++) colour[i * 4 + 3] = uint8_t(edges[i] * 255.0f + 0.5f);
    gpu::texturedumper::WritePngFile(NewFontDir() / kFontOriginal, w, h, colour);
    fs::path face = FontsDir().empty() ? fs::path() : FontsDir() / kMenuTypeface;
    std::vector<uint8_t> ttf;
    std::vector<float> drawn;
    std::string line;
    if (face.empty() || !ReadHostFile(face, ttf)) {
        Log("%s: %s is not in the fonts folder, the menu font keeps its own letters", t.source.c_str(), kMenuTypeface);
    } else if (DrawMenuTypeface(a, edges, t.width, t.height, kScale, ttf, drawn, line) > 0) {
        Log("%s: %s", t.source.c_str(), line.c_str());
        std::vector<uint8_t> typed = colour;
        for (size_t i = 0; i < drawn.size(); i++) typed[i * 4 + 3] = uint8_t(drawn[i] * 255.0f + 0.5f);
        gpu::texturedumper::WritePngFile(NewFontDir() / kFontTypeface, w, h, typed);
    } else {
        Log("%s: %s (%s)", t.source.c_str(), line.c_str(), face.string().c_str());
    }
    std::ofstream(NewFontDir() / kFontName) << ImageName(t);
    return PutMenuFont(NewFontDir(), NewOutDir(), g_ui_typeface);
}

// the typeface of the words in the pictures; false when the fonts folder does not have it
bool ReadWordsTypeface(std::vector<uint8_t>& ttf) {
    return !FontsDir().empty() && ReadHostFile(FontsDir() / kWordsTypeface, ttf);
}

// a picture's words drawn into its image; false when it has none, or none that could be
bool PutWords(const Texture& t, const std::vector<uint8_t>& ttf, std::vector<uint8_t>& image) {
    if (ttf.empty() || !HasWords(t.source)) return false;
    std::string line;
    int drawn = DrawWords(t.source, t.bgra, t.width, t.height, kScale, ttf, image, line);
    Log("%s: %s", t.source.c_str(), line.c_str());
    return drawn > 0;
}

// a picture drawn without blending, over the black its transparent pixels stand for: the game shows their colour, which
// Bleed filled in from the letters'
void OverBlack(std::vector<uint8_t>& image) {
    for (size_t i = 0; i + 3 < image.size(); i += 4)
        for (int c = 0; c < 3; c++) image[i + c] = uint8_t((image[i + c] * uint32_t(image[i + 3]) + 127) / 255);
}

// what a set's images have had done, 0 for never (a set from before pictures has the first number alone)
struct Done {
    int words = 0, pictures = 0;
};

Done ReadDone(const fs::path& fonts) {
    Done d;
    std::ifstream(fonts / kWordsDone) >> d.words >> d.pictures;
    return d;
}

void WriteDone(const fs::path& fonts, Done d) {
    std::error_code ec;
    fs::create_directories(fonts, ec);
    std::ofstream(fonts / kWordsDone) << d.words << ' ' << d.pictures;
}

// a new folder in an old one's place, the old one kept at aside until then and put back when the new one can't be
// (a file of it open in a viewer)
bool SwapFolder(const fs::path& made, const fs::path& place, const fs::path& aside) {
    std::error_code ec, back;
    fs::remove_all(aside, ec);
    fs::create_directories(place.parent_path(), ec);
    bool old = fs::exists(place, ec);
    if (old) {
        fs::rename(place, aside, ec);
        if (ec) {
            Log("%s could not be replaced: %s", place.string().c_str(), ec.message().c_str());
            return false;
        }
    }
    fs::rename(made, place, ec);
    if (!ec) return true;
    Log("%s could not be put in place: %s", place.string().c_str(), ec.message().c_str());
    if (old) fs::rename(aside, place, back);
    return false;
}

// the new set in the old one's place: both folders, or neither. The old one goes with the work folder
bool SwapIn() {
    std::error_code ec;
    fs::path old_ui = WorkDir() / "old_ui", old_fonts = WorkDir() / "old_fonts";
    if (!SwapFolder(NewOutDir(), OutDir(), old_ui)) return false;
    if (SwapFolder(NewFontDir(), FontDir(), old_fonts)) return true;
    fs::rename(OutDir(), NewOutDir(), ec);
    if (!ec && fs::exists(old_ui, ec)) fs::rename(old_ui, OutDir(), ec);
    return false;
}

// a new set in NewDir(); how many of the images it has
int Combine(const std::vector<Texture>& textures) {
    std::error_code ec;
    fs::remove_all(NewDir(), ec);
    fs::create_directories(NewOutDir(), ec);
    fs::create_directories(NewFontDir(), ec);  // without a font in it when there is none, as the set is
    std::vector<uint8_t> ttf;
    if (!ReadWordsTypeface(ttf))
        Log("%s is not in the fonts folder, the words in the pictures stay as upscaled", kWordsTypeface);
    std::atomic<int> written{0};
    Each(textures, true, [&](const Texture& t) {
        std::string name = KeyName(t.key) + ".png";
        uint32_t w = 0, h = 0, aw = 0, ah = 0;
        std::vector<uint8_t> colour, alpha;
        if (!gpu::texturedumper::ReadPngFile(WorkDir() / "colour_x4" / name, w, h, colour)) {
            Log("%s (%s) was not upscaled", name.c_str(), t.source.c_str());
            return;
        }
        if (w != t.width * kScale || h != t.height * kScale) {
            Log("%s (%s): its colour came back %ux%u", name.c_str(), t.source.c_str(), w, h);
            return;
        }
        if (t.alpha && t.font) {
            if (CombineFont(t, colour, w, h)) written++;
            return;
        }
        if (t.alpha) {
            if (!gpu::texturedumper::ReadPngFile(WorkDir() / "alpha_x4" / name, aw, ah, alpha) || aw != w || ah != h) {
                Log("%s (%s): its alpha was not upscaled", name.c_str(), t.source.c_str());
                return;
            }
            // the model's grey, its channels averaged
            for (size_t i = 0; i < colour.size(); i += 4)
                colour[i + 3] = uint8_t((uint32_t(alpha[i]) + alpha[i + 1] + alpha[i + 2] + 1) / 3);
        } else {
            for (size_t i = 3; i < colour.size(); i += 4) colour[i] = 0xFF;
        }
        PutWords(t, ttf, colour);
        if (t.solid) OverBlack(colour);
        if (gpu::texturedumper::WritePngFile(NewOutDir() / ImageName(t), w, h, colour)) written++;
        else Log("%s (%s) could not be saved", ImageName(t).c_str(), t.source.c_str());
    });
    WriteDone(NewFontDir(), {ttf.empty() ? 0 : kWordsVersion, kPicturesVersion});
    return written;
}

// ---- the run ----

enum class Outcome { Done, Cancelled, Failed };

// the words alone, over images built without them or by an older version of them, and the pictures drawn without
// blending. Tried once: whatever comes of it the game starts, and does not ask for it again
Outcome WorkWords() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<uint8_t> ttf;
    std::vector<Texture> textures;
    const Done before = ReadDone(FontDir());
    const bool face = ReadWordsTypeface(ttf);
    if (before.words >= kWordsVersion) ttf.clear();  // they are drawn already
    bool read = ReadTextures(textures);
    WriteDone(FontDir(), {face ? kWordsVersion : before.words, kPicturesVersion});
    if (!read) return g.cancelled ? Outcome::Cancelled : Outcome::Failed;
    Status(L"Drawing the letters", 0);
    std::atomic<int> written{0};
    Each(textures, true, [&](const Texture& t) {
        const bool black = t.solid && before.pictures < kPicturesVersion;
        if (!black && (ttf.empty() || !HasWords(t.source))) return;
        fs::path file = OutDir() / ImageName(t);
        uint32_t w = 0, h = 0;
        std::vector<uint8_t> image;
        if (!gpu::texturedumper::ReadPngFile(file, w, h, image) || w != t.width * kScale || h != t.height * kScale) {
            Log("%s: %s is not there at %ux", t.source.c_str(), file.filename().string().c_str(), kScale);
            return;
        }
        bool changed = PutWords(t, ttf, image);
        if (black) OverBlack(image);
        if ((changed || black) && gpu::texturedumper::WritePngFile(file, w, h, image)) written++;
    });
    Log("%d of %u images drawn again", written.load(), unsigned(textures.size()));
    return g.cancelled ? Outcome::Cancelled : written ? Outcome::Done : Outcome::Failed;
}

Outcome Work() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (!EnsureTool()) return g.cancelled ? Outcome::Cancelled : Outcome::Failed;
    const char* colour_model = EnsureColourModel() ? kHdcubeModel : kAnimeModel;
    if (g.cancelled) return Outcome::Cancelled;
    std::vector<Texture> textures;
    if (!ReadTextures(textures)) {
        Ask(L"Couldn't read the game's textures.", MB_ICONERROR);
        return Outcome::Failed;
    }
    size_t with_alpha = size_t(std::count_if(textures.begin(), textures.end(), [](const Texture& t) { return t.alpha; }));
    size_t fonts = size_t(std::count_if(textures.begin(), textures.end(), [](const Texture& t) { return t.alpha && t.font; }));
    Log("%u textures, %u with transparency, %u of them fonts", unsigned(textures.size()), unsigned(with_alpha),
        unsigned(fonts));
    with_alpha -= fonts;  // the model's share: a font's alpha is drawn again in Combine
    Status(L"Reading textures", 0);
    if (!WriteInputs(textures)) return g.cancelled ? Outcome::Cancelled : Outcome::Failed;
    // HDcube is the slower model: the colour is most of the time
    if (!Upscale("colour", colour_model, L"Upscaling textures", 0, with_alpha ? 800 : 1000) ||
        !Upscale("alpha", kAnimeModel, L"Upscaling transparency", 800, 1000)) {
        if (g.cancelled) return Outcome::Cancelled;
        Ask(L"Upscaling failed. It needs a graphics card that supports Vulkan.",
            MB_ICONERROR);
        return Outcome::Failed;
    }
    Status(L"Saving textures", 0);
    int written = Combine(textures);
    // whole, or the set there was stays as it was
    bool swapped = !g.cancelled && written == int(textures.size()) && SwapIn();
    std::error_code ec;
    // not when the old set is still in it: it could not be put back either
    if (swapped || !fs::exists(WorkDir() / "old_ui", ec)) fs::remove_all(WorkDir(), ec);
    Log("%d of %u upscaled textures saved%s%s", written, unsigned(textures.size()), swapped ? " in " : ", not used",
        swapped ? OutDir().string().c_str() : "");
    if (!swapped) {
        if (g.cancelled) return Outcome::Cancelled;
        Ask(L"The upscaled textures couldn't be saved. Any you already had are unchanged.", MB_ICONERROR);
        return Outcome::Failed;
    }
    app::Get().generated_textures = true;
    app::Save();
    Status(L"Done! Starting the game", 1000);
    return Outcome::Done;
}

// ---- the window ----

// to the end of the bar at the rate the step has moved it, once it has moved enough to tell
std::wstring TimeLeft(int permille, int from, int64_t start) {
    int64_t elapsed = NowMs() - start;
    if (permille >= 1000) return L"";
    if (permille - from < 20 || elapsed < 2000) return L"Estimating time";
    return TimeLeftText(elapsed * (1000 - permille) / (permille - from) / 1000);
}

// what the window shows now (tool_window.h)
app::ProgressView View() {
    app::ProgressView v;
    std::lock_guard<std::mutex> l(g.lock);
    v.heading = L"Upscaling the UI";
    v.status = g.cancelled ? std::wstring(L"Cancelling") : g.status;
    v.stage = g.step;
    v.fraction = float(g.permille) / 1000.0f;
    v.left = std::to_wstring(g.permille / 10) + L"%";
    v.right = TimeLeft(g.permille, g.step_from, g.step_start);
    return v;
}

// asked to stop, from the window: the worker sees it, ends the upscaler and finishes; the game starts as it was
void AskToStop(void* window) {
    const wchar_t* question = L"Cancel upscaling? You can start it again from the quick menu (F1).";
    if (g.cancelled || ToolMessage(window, question, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    g.cancelled = true;
    StopTool();
}

#ifdef _WIN32
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_TIMER:
            kToolWindows.paint(hwnd, View());
            return 0;
        case WM_NCHITTEST: {  // without a title bar the window is moved by its panel
            POINT at{short(LOWORD(lp)), short(HIWORD(lp))};
            ScreenToClient(hwnd, &at);
            return kToolWindows.hit(hwnd, at.x, at.y, View()) == app::WindowHit::Drag ? HTCAPTION : HTCLIENT;
        }
        case WM_LBUTTONUP: {
            app::WindowHit hit = kToolWindows.hit(hwnd, short(LOWORD(lp)), short(HIWORD(lp)), View());
            if (hit == app::WindowHit::Close) PostMessageW(hwnd, WM_CLOSE, 0, 0);
            if (hit == app::WindowHit::Minimise) ShowWindow(hwnd, SW_MINIMIZE);
            return 0;
        }
        case kFinished:
            DestroyWindow(hwnd);
            return 0;
        case WM_CLOSE:
            AskToStop(hwnd);
            return 0;
        case WM_DESTROY:
            kToolWindows.close(hwnd);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// centred on the primary monitor, sized for its DPI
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
    int w = 0, h = 0;
    kToolWindows.size(dpi, w, h);
    g.window = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, wc.lpszClassName, app::kGame.title,
                               WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, (GetSystemMetrics(SM_CXSCREEN) - w) / 2,
                               (GetSystemMetrics(SM_CYSCREEN) - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    kToolWindows.paint(g.window, View());
    SetTimer(g.window, 1, 66, nullptr);  // as often as the sparks change
    ShowWindow(g.window, SW_SHOW);
    SetForegroundWindow(g.window);
}

void StartGame() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    // the words are drawn on the way into the game: it goes on as it was started
    std::wstring command = g.words ? std::wstring(GetCommandLineW()) + L" " + kWordsTried
                                   : L"\"" + std::wstring(exe) + L"\"";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, app::ExeDir().c_str(), &si, &pi)) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}
bool HasArgument(const wchar_t* name) { return std::wcsstr(GetCommandLineW(), name) != nullptr; }
#else
// in this same process
void StartGame() {
    std::vector<std::string> args;
    if (g.words) {
        args = linuxhost::Args();
        args.push_back(kWordsTried);
    }
    linuxhost::Restart(args);
}
bool HasArgument(const char* name) { return linuxhost::HasArg(name); }
[[noreturn]] void ExitProcess(int code) { std::_Exit(code); }
#endif

}  // namespace

bool SetMenuFont(bool typeface) { return PutMenuFont(FontDir(), OutDir(), typeface); }

bool MenuTypefaceBuilt() {
    std::error_code ec;
    return fs::exists(FontDir() / kFontTypeface, ec);
}

bool WordsWanted() {
    std::error_code ec;
    if (HasArgument(kWordsTried)) return false;
    if (!app::Get().generated_textures || !UpscaledUiBuilt()) return false;  // off: when it is on again
    const Done done = ReadDone(FontDir());
    if (done.pictures < kPicturesVersion) return true;
    return done.words < kWordsVersion && !FontsDir().empty() && fs::exists(FontsDir() / kWordsTypeface, ec);
}

#ifdef _WIN32
bool UpscaleUiAsked() { return HasArgument(L"--upscale-ui"); }
#else
bool UpscaleUiAsked() { return HasArgument("--upscale-ui"); }
#endif

bool UpscaledUiBuilt() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(OutDir(), ec))
        if (e.path().extension() == ".png") return true;
    return false;
}

#ifndef _WIN32
bool StartUiUpscale() {
    LOGR("ui upscale: the game closes and starts again as the tool");
    linuxhost::CloseAndRestart({"--upscale-ui", "--relaunched"});
    return true;
}
#else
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
#endif

void RunUiUpscale(bool words) {
    std::error_code ec;
    g.words = words;
    fs::create_directories(ToolDir(), ec);
    g.log = _wfopen((ToolDir() / (words ? "words.log" : "upscale.log")).c_str(), L"w");
    if (words) Log("drawing the words of the images in %s", OutDir().string().c_str());
    else Log("upscaling the UI %ux into %s", kScale, OutDir().string().c_str());
    input::Init();  // the questions take a controller
    Outcome outcome = Outcome::Failed;
#ifndef _WIN32
    RunToolJob(View, [&outcome] { outcome = g.words ? WorkWords() : Work(); }, AskToStop);
#else
    MakeWindow();
    std::thread worker([&outcome] {
        outcome = g.words ? WorkWords() : Work();
        PostMessageW(g.window, kFinished, 0, 0);
    });
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    worker.join();
#endif
    Log("%s", outcome == Outcome::Done ? "done" : outcome == Outcome::Cancelled ? "cancelled" : "failed");
    if (g.log) std::fclose(g.log);
    logx::Flush();
    StartGame();
    ExitProcess(0);
}

}  // namespace gv
