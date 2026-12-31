// Native Linux build: the recompiled game code built on the player's PC, as app/game_code.cpp does on Windows.
// xbe_recomp translates the player's xbe to C++, clang compiles that and ld.lld links it into <name>.so beside the
// executable, all from the compiler folder, behind a progress window (GameInfo::windows). The executable then loads it
// with dlopen: the library takes the runtime from the executable's exported symbols, and the executable's own calls
// into the game go through host_bridge.cpp (tools/recomp/codegen_emit.cpp WriteBridge). Adapted from CaiusCodes'
// Breakdown and MechAssault ports.
#include <windows.h>

#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "core/input.h"
#include "core/log.h"
#include "cpu/x86_context.h"
#include "image_symbols.h"
#include "kernel/disc.h"
#include "platform/linux/linux_host.h"

namespace dispatch {
bool Load(const std::filesystem::path& library);  // cpu/dispatch.cpp
}

// host_bridge.cpp: the functions the config names, and the library's own once it is loaded
extern const char* const kBridgeNames[];
extern X86Func* g_bridge[];

namespace app {

namespace {

namespace fs = std::filesystem;

constexpr const char* kClangFlags[] = {
    "-target", "x86_64-linux-gnu", "-std=gnu++20", "-O2", "-march=x86-64-v2", "-fno-strict-aliasing", "-fPIC", "-fno-plt",
    "-fno-math-errno", "-DNDEBUG", "-DX86_GAME_CODE", "-nostdinc", "-nostdinc++", "-w"};
constexpr uint64_t kJobMemory = 512ull << 20;  // a compiler's peak on the biggest file is about half of this
constexpr uint64_t kDiskNeeded = 1ull << 30;

enum class Stage { Translating, Compiling, Linking, Ready };

struct Progress {  // written by the build thread, read by the window
    std::atomic<Stage> stage{Stage::Translating};
    std::atomic<uint64_t> bytes_done{0}, bytes_total{0};
    std::atomic<uint32_t> files_done{0}, files_total{0};
    std::atomic<uint32_t> first_wave{1};    // files compiled before the time left is worth showing
    std::atomic<int64_t> compile_start{0};  // steady clock ms
    std::atomic<bool> cancel{false};
    std::atomic<bool> ended{false};
};
Progress g_progress;
std::string g_failure;  // the step that failed, written by the build thread before it ends
bool g_delete_compiler = false;

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::string Name() { return win32compat::Utf8(kGame.name); }
fs::path CompilerDir() { return ExeDir() / "compiler"; }
fs::path WorkDir() { return CompilerDir() / "work"; }
fs::path CodeLibrary() { return ExeDir() / (Name() + ".so"); }
fs::path StampFile() { return ExeDir() / (Name() + "_built.txt"); }  // beside it, so deleting the compiler keeps it
fs::path CompileLog() { return ExeDir() / "logs" / "compile.log"; }

bool Fail(const std::string& what) {
    g_failure = what;
    LOGE("Game code: %s", what.c_str());
    return false;
}

// the config whose [xbe] path is this xbe
fs::path Config() {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(CompilerDir() / "config", ec)) {
        if (e.path().extension() != ".toml") continue;
        try {
            toml::table t = toml::parse_file(e.path().string());
            if (fs::path(t["xbe"]["path"].value_or(std::string())).filename() == IMAGE_XBE) return e.path();
        } catch (const toml::parse_error&) {
        }
    }
    return {};
}

uint32_t PartitionCount() {
    try {
        toml::table t = toml::parse_file(Config().string());
        return uint32_t(t["xbe"]["partitions"].value_or(int64_t(1)));
    } catch (const toml::parse_error&) {
        return 0;
    }
}

// a library serves the executable it was built beside and the xbe it was translated from
std::string Stamp(const GameFiles& game) {
    struct stat st{};
    if (stat("/proc/self/exe", &st)) return {};
    return std::to_string(st.st_size) + " " + std::to_string(st.st_mtim.tv_sec) + " " + Sha1(game.xbe);
}

bool Current(const GameFiles& game) {
    std::error_code ec;
    std::ifstream f(StampFile());
    std::string line;
    return fs::exists(CodeLibrary(), ec) && std::getline(f, line) && line == Stamp(game);
}

// the build's processes, their output in logs/compile.log; they end with this one
class Processes {
public:
    Processes() { log_ = open(CompileLog().c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644); }
    ~Processes() {
        Cancel();
        if (log_ >= 0) close(log_);
    }
    pid_t Start(const std::vector<std::string>& argv, const fs::path& dir) {
        std::vector<char*> args;
        for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
        args.push_back(nullptr);
        std::string folder = dir.string();
        pid_t pid = fork();
        if (pid == 0) {
            // killed with the thread that started it, which outlives the build
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            if (log_ >= 0) dup2(log_, 1), dup2(log_, 2);
            if (chdir(folder.c_str())) _exit(127);
            setpriority(PRIO_PROCESS, 0, 5);
            execv(args[0], args.data());
            _exit(127);
        }
        if (pid > 0) running_.push_back(pid);
        return pid;
    }
    // the next to end, 0 when none does within a quarter second
    pid_t Next(bool& ok) {
        for (int i = 0; i < 25; i++) {
            for (size_t k = 0; k < running_.size(); k++) {
                int status = 0;
                pid_t pid = waitpid(running_[k], &status, WNOHANG);
                if (pid == 0) continue;
                pid = running_[k];
                running_.erase(running_.begin() + long(k));
                ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
                return pid;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return 0;
    }
    bool Finish() {  // the one started; false when it failed or the player stopped the build
        bool ok = false;
        while (!Next(ok))
            if (g_progress.cancel) return Cancel();
        return ok;
    }
    bool Cancel() {
        for (pid_t p : running_) kill(p, SIGKILL);
        for (pid_t p : running_) waitpid(p, nullptr, 0);
        running_.clear();
        return false;
    }

private:
    int log_ = -1;
    std::vector<pid_t> running_;
};

bool Translate(const GameFiles& game, Processes& run) {
    fs::path xbe = WorkDir() / IMAGE_XBE;
    std::ofstream(xbe, std::ios::binary).write(reinterpret_cast<const char*>(game.xbe.data()), std::streamsize(game.xbe.size()));
    if (run.Start({(CompilerDir() / "xbe_recomp").string(), Config().string(), xbe.string(), WorkDir().string(), "--xdk",
                   (CompilerDir() / "xdk").string()}, WorkDir()) <= 0)
        return Fail("xbe_recomp could not be started.");
    return run.Finish() || g_progress.cancel ? !g_progress.cancel : Fail(std::string("Translating ") + IMAGE_XBE + " failed.");
}

struct Job {
    fs::path source, object;
    uint64_t bytes = 0;
};

// what is not compiled yet, or older than what it is made from
std::vector<Job> Jobs(std::vector<std::string>& objects) {
    std::error_code ec;
    fs::file_time_type shared = fs::last_write_time(WorkDir() / "x86_recomp_shared.h", ec);
    shared = std::max(shared, fs::last_write_time(CompilerDir() / "clang", ec));
    for (auto& e : fs::recursive_directory_iterator(CompilerDir() / "include", ec))
        shared = std::max(shared, e.last_write_time(ec));
    std::vector<std::string> names{"x86_func_mapping"};
    uint32_t parts = PartitionCount();
    for (uint32_t i = 0; i < parts; i++) names.push_back("x86_recomp." + std::to_string(i));
    std::vector<Job> jobs;
    for (const std::string& name : names) {
        objects.push_back(name + ".o");
        Job job{WorkDir() / (name + ".cpp"), WorkDir() / (name + ".o")};
        job.bytes = fs::file_size(job.source, ec);
        fs::file_time_type built = fs::last_write_time(job.object, ec);
        if (!ec && built > shared && built > fs::last_write_time(job.source, ec)) continue;
        jobs.push_back(std::move(job));
    }
    return jobs;
}

// as many compilers at once as there are threads, and memory without swapping
size_t Slots() {
    uint64_t free = kJobMemory;
    std::ifstream f("/proc/meminfo");
    for (std::string line; std::getline(f, line);)
        if (line.rfind("MemAvailable:", 0) == 0) free = std::strtoull(line.c_str() + 13, nullptr, 10) * 1024;
    size_t threads = std::max(1u, std::thread::hardware_concurrency());
    return std::clamp<size_t>(std::min(size_t(free / kJobMemory), threads), 1, 32);
}

bool Compile(std::vector<Job>& jobs, Processes& run) {
    std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& b) { return a.bytes > b.bytes; });
    size_t slots = Slots();
    LOGR("Game code: compiling %zu files, %zu at a time", jobs.size(), slots);
    for (const Job& j : jobs) g_progress.bytes_total += j.bytes;
    g_progress.files_total = uint32_t(jobs.size());
    g_progress.first_wave = uint32_t(std::min(slots, jobs.size()));
    g_progress.compile_start = NowMs();
    g_progress.stage = Stage::Compiling;
    fs::path include = CompilerDir() / "include";
    std::map<pid_t, const Job*> running;
    size_t next = 0;
    while (next < jobs.size() || !running.empty()) {
        for (; running.size() < slots && next < jobs.size(); next++) {
            const Job& j = jobs[next];
            std::vector<std::string> argv{(CompilerDir() / "clang").string()};
            argv.insert(argv.end(), std::begin(kClangFlags), std::end(kClangFlags));
            argv.insert(argv.end(), {"-isystem", (include / "freestanding").string(), "-I" + include.string(), "-c",
                                     j.source.filename().string(), "-o", j.object.filename().string() + ".tmp"});
            pid_t pid = run.Start(argv, WorkDir());
            if (pid <= 0) {
                Fail("clang could not be started.");
                return run.Cancel();
            }
            running[pid] = &j;
        }
        bool ok = false;
        pid_t done = run.Next(ok);
        if (g_progress.cancel) return run.Cancel();
        if (!done) continue;
        const Job& j = *running[done];
        running.erase(done);
        // written beside its final name and moved there once whole
        std::error_code ec;
        fs::path temp = j.object;
        temp += ".tmp";
        if (ok) fs::rename(temp, j.object, ec);
        if (!ok || ec) {
            Fail("Compiling " + j.source.filename().string() + " failed.");
            return run.Cancel();
        }
        g_progress.bytes_done += j.bytes;
        g_progress.files_done++;
    }
    return true;
}

// what the library leaves undefined is the executable's, found as it loads. The linker is called without the compiler, which
// would have asked for the index of its frames (--eh-frame-hdr): without one no exception of the game's is caught
bool Link(const GameFiles& game, const std::vector<std::string>& objects, Processes& run) {
    fs::path temp = CodeLibrary();
    temp += ".tmp";
    std::vector<std::string> argv{(CompilerDir() / "ld.lld").string(), "-shared", "-soname", CodeLibrary().filename().string(),
                                  "--dynamic-list=bridge.list", "--eh-frame-hdr", "--hash-style=gnu", "-z", "now", "-z", "noexecstack", "-o",
                                  temp.string()};
    argv.insert(argv.end(), objects.begin(), objects.end());
    if (run.Start(argv, WorkDir()) <= 0) return Fail("ld.lld could not be started.");
    if (!run.Finish()) return g_progress.cancel ? false : Fail("Linking the game's code failed.");
    std::error_code ec;
    fs::rename(temp, CodeLibrary(), ec);
    if (ec) return Fail("Saving the game's code failed.");
    std::ofstream(StampFile()) << Stamp(game) << "\n";
    return true;
}

bool Build(const GameFiles& game) {
    Processes run;
    if (!Translate(game, run)) return false;
    std::vector<std::string> objects;
    std::vector<Job> jobs = Jobs(objects);
    if (!Compile(jobs, run)) return false;
    g_progress.stage = Stage::Linking;
    return Link(game, objects, run);
}

// what stops a build before it starts, for the player to fix; empty when nothing does
std::wstring Blocker() {
    std::error_code ec;
    for (const char* tool : {"clang", "ld.lld", "xbe_recomp"})
        if (!fs::exists(CompilerDir() / tool, ec)) return L"Some files are missing. Please extract the whole download again.";
    if (Config().empty()) return L"Some files are missing. Please extract the whole download again.";
    fs::create_directories(WorkDir(), ec);
    if (ec || access(WorkDir().c_str(), W_OK) || access(ExeDir().c_str(), W_OK))
        return L"Can't write to the game's folder. Try moving the game somewhere else, such as your home folder.";
    struct statvfs disk{};
    if (!statvfs(CompilerDir().c_str(), &disk) && uint64_t(disk.f_bavail) * disk.f_frsize < kDiskNeeded)
        return L"Not enough disk space. Setup needs 1 GB.";
    return {};
}

std::wstring StageText() {
    switch (g_progress.stage.load()) {
        case Stage::Translating: return L"Preparing game code";
        case Stage::Compiling:
            return L"Compiling file " + std::to_wstring(std::min(g_progress.files_done + 1, g_progress.files_total.load())) +
                   L" of " + std::to_wstring(g_progress.files_total);
        case Stage::Linking: return L"Finishing up";
        default: return L"Start now?";
    }
}

std::wstring TimeLeftText() {
    if (g_progress.stage != Stage::Compiling) return {};
    uint64_t done = g_progress.bytes_done;
    if (g_progress.files_done < g_progress.first_wave || !done) return L"Estimating time";
    double left = double(NowMs() - g_progress.compile_start) * double(g_progress.bytes_total - done) / double(done);
    int64_t minutes = int64_t(left / 60000 + 0.5);
    if (minutes < 1) return L"Less than a minute left";
    return L"About " + std::to_wstring(minutes) + (minutes == 1 ? L" minute left" : L" minutes left");
}

float Fraction() {
    switch (g_progress.stage.load()) {
        case Stage::Translating: return 0;
        case Stage::Compiling: {
            uint64_t total = g_progress.bytes_total;
            return total ? 0.97f * float(double(g_progress.bytes_done) / double(total)) : 0;
        }
        case Stage::Linking: return 0.97f;
        default: return 1;
    }
}

uint64_t CompilerBytes() {
    uint64_t bytes = 0;
    std::error_code ec;
    for (auto& e : fs::recursive_directory_iterator(CompilerDir(), ec))
        if (e.is_regular_file(ec)) bytes += e.file_size(ec);
    return bytes;
}

ProgressView View() {
    static uint64_t compiler_bytes = 0;
    ProgressView v;
    v.ready = g_progress.stage == Stage::Ready;
    v.heading = v.ready ? L"The game is ready." : L"Setting up the game (first time only)";
    v.status = StageText();
    v.fraction = Fraction();
    v.stage = int(g_progress.stage.load());
    v.left = std::to_wstring(int(v.fraction * 100)) + L"%";
    v.right = TimeLeftText();
    if (v.ready) {
        if (!compiler_bytes) compiler_bytes = CompilerBytes();
        v.tick_text = L"Delete setup files (saves " + std::to_wstring(compiler_bytes >> 20) + L" MB)" +
                      (input::AnyController() ? L" (X)" : L"");
        v.ticked = g_delete_compiler;
    }
    return v;
}

int Say(const wchar_t* text, unsigned flags) {
    return kGame.windows ? kGame.windows->message(nullptr, text, flags) : MessageBoxW(nullptr, text, kGame.title, flags);
}

// the build on its own thread, the window on this one; false when it failed, the player stopped it, or chose Exit
bool BuildWithWindow(const GameFiles& game) {
    if (std::wstring blocker = Blocker(); !blocker.empty()) {
        Say(blocker.c_str(), MB_ICONERROR);
        return false;
    }
    input::Init();
    bool ok = false, over = false, start = false;
    std::thread worker([&] {
        pthread_setname_np(pthread_self(), "game code");
        ok = Build(game);
        if (ok) g_progress.stage = Stage::Ready;
        g_progress.ended = true;
    });
    SDL_Window* window = nullptr;
    const WindowStyle* style = kGame.windows;
    if (style) {
        int w = 0, h = 0;
        style->size(96, w, h);
        window = linuxhost::OpenPanel(w, h, nullptr);
    }
    if (window) {
        auto choose = [&](bool go) { start = go, over = true; };
        uint16_t held = input::HeldOnAnyController();
        linuxhost::PanelEvents on;
        on.tick = [&] {
            if (g_progress.ended && !ok) over = true;
            uint16_t now = input::HeldOnAnyController(), pressed = now & ~held;
            held = now;
            if (g_progress.stage == Stage::Ready) {
                if (pressed & 0x4000) g_delete_compiler = !g_delete_compiler;  // X, then A and B (core/input.h)
                if (pressed & 0x1000) choose(true);
                else if (pressed & 0x2000) choose(false);
            }
            if (!over) style->paint(window, View());
        };
        on.drag = [&](int x, int y) { return style->hit(window, x, y, View()) == WindowHit::Drag; };
        on.move = [](int, int) {};
        on.click = [&](int x, int y) {
            switch (style->hit(window, x, y, View())) {
                case WindowHit::Close: on.close(); break;
                case WindowHit::Minimise: SDL_MinimizeWindow(window); break;
                case WindowHit::Tick: g_delete_compiler = !g_delete_compiler; break;
                case WindowHit::Start: choose(true); break;
                case WindowHit::Exit: choose(false); break;
                default: break;
            }
        };
        on.key = [&](int vk, bool repeat) {
            if (g_progress.stage != Stage::Ready || repeat) return;
            if (vk == VK_SPACE) g_delete_compiler = !g_delete_compiler;
            else if (vk == VK_RETURN || vk == VK_ESCAPE) choose(vk == VK_RETURN);
        };
        on.close = [&] {
            if (g_progress.stage == Stage::Ready) return choose(false);
            const wchar_t* question = L"Stop setting up? You can continue next time you start the game.";
            if (style->message(window, question, MB_YESNO | MB_ICONQUESTION) == IDYES) g_progress.cancel = true;
        };
        linuxhost::RunPanel(window, on, [&] { return over; });
        style->close(window);
        SDL_DestroyWindow(window);
    } else {
        LOGR("Game code: no window for the progress");
        start = true;
    }
    worker.join();
    if (ok && start && g_delete_compiler) {
        std::error_code ec;
        fs::remove_all(CompilerDir(), ec);
        LOGR("Game code: compiler folder deleted%s", ec ? " in part" : "");
    }
    if (!ok && !g_progress.cancel)
        Say(win32compat::Wide(("Setup failed. " + g_failure + "\n\nFull details are in logs/compile.log.").c_str()).c_str(), MB_ICONERROR);
    return ok && start;
}

// the library, with the runtime's symbols for its undefined ones, and the bridge into it
bool LoadLibrary() {
    void* library = dlopen(CodeLibrary().c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!library) {
        LOGE("Game code: %s", dlerror());
        return false;
    }
    for (size_t i = 0; kBridgeNames[i]; i++) {
        g_bridge[i] = reinterpret_cast<X86Func*>(dlsym(library, kBridgeNames[i]));
        if (g_bridge[i]) continue;
        LOGE("Game code: %s is missing", kBridgeNames[i]);
        return false;
    }
    return dispatch::Load(CodeLibrary());
}

}  // namespace

bool PrepareGameCode(const GameFiles& game) {
    // one build at a time: a second copy of the game started meanwhile waits for it, then finds the library current
    int lock = open((ExeDir() / "logs" / "build.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock >= 0) flock(lock, LOCK_EX);
    bool ready = Current(game);
    if (!ready && linuxhost::HasArg("--build-code")) {  // without a window, for a script
        ready = Blocker().empty() && Build(game);
    } else if (!ready) {
        LOGR("Game code: building %s", CodeLibrary().filename().c_str());
        ready = BuildWithWindow(game);
    }
    if (lock >= 0) close(lock);
    if (!ready) return false;
    if (linuxhost::HasArg("--build-code")) {
        LOGR("Game code: ready");
        logx::Flush();
        std::_Exit(0);
    }
    if (LoadLibrary()) return true;
    std::error_code ec;
    fs::remove(StampFile(), ec);  // built anew on the next start
    Say(L"The game couldn't start. See the logs folder for details.", MB_ICONERROR);
    return false;
}

}  // namespace app
