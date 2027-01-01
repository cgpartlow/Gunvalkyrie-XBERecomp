// update.h. The files go in place by renames alone, which Windows allows even for the running exe and loaded DLLs:
//   update\new\  the release, unpacked and checked in full before anything is touched
//   update\old\  this version's files as they are replaced, put back if any step fails
//   update\done  written once every file is in place: from then on old\ is rubbish, before it old\ is the truth
// so a crash or a power cut in between leaves a folder the next start can put right (Recover).
// The native Linux build takes that release's own download, a .tar.gz with everything in one folder, the same way; the
// program starts again in this same process.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/fetch.h"
#include "common/tool_window.h"
#include "common/update.h"
#include "common/zip_read.h"
#include "core/input.h"
#include "core/log.h"
#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>

#include "common/linux/tar_read.h"
#include "platform/linux/linux_host.h"
#endif

namespace gv {

uint32_t g_check_updates = 0;

namespace {

namespace fs = std::filesystem;

// the newest release that is neither a draft nor a pre-release
const wchar_t kLatest[] = L"https://api.github.com/repos/cgpartlow/Gunvalkyrie-XBERecomp/releases/latest";
// where its download has to come from
const char kDownloads[] = "https://github.com/cgpartlow/Gunvalkyrie-XBERecomp/releases/download/";
constexpr uint32_t kMostBytes = 1u << 30;
#ifdef _WIN32
const char kExeName[] = "Gunvalkyrie.exe";
bool IsOurs(const std::string& file) {  // of a release's downloads, this build's
    return file.size() > 4 && file.compare(file.size() - 4, 4, ".zip") == 0 && file.find("Gunvalkyrie") != std::string::npos;
}
#else
const char kExeName[] = "Gunvalkyrie";
bool IsOurs(const std::string& file) {
    return file.size() > 7 && file.compare(file.size() - 7, 7, ".tar.gz") == 0 &&
           file.find("Gunvalkyrie") != std::string::npos && file.find("Linux-Native") != std::string::npos;
}
#endif
constexpr auto kStartWait = std::chrono::milliseconds(4000);  // the game does not wait longer than this for GitHub

fs::path Dir() { return app::ExeDir(); }
fs::path WorkDir() { return Dir() / "update"; }

// one process at a time in update\: a copy of the game started while another installs must not tidy it away. Let go when
// the process ends
#ifdef _WIN32
bool OnlyOne(DWORD wait_ms) {
    static HANDLE lock = CreateMutexW(nullptr, FALSE, L"Gunvalkyrie-Update");
    DWORD got = lock ? WaitForSingleObject(lock, wait_ms) : WAIT_FAILED;
    return got == WAIT_OBJECT_0 || got == WAIT_ABANDONED;
}
void LetGo() {
    static HANDLE lock = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, L"Gunvalkyrie-Update");
    if (lock) ReleaseMutex(lock);
}
#else
int LockFile() {
    static const int file = open((Dir() / "logs" / "update.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    return file;
}
bool OnlyOne(DWORD wait_ms) {
    if (LockFile() < 0) return true;  // a folder that can't be written to: Install says so
    for (DWORD waited = 0; flock(LockFile(), LOCK_EX | LOCK_NB); waited += 50) {
        if (waited >= wait_ms) return false;
        Sleep(50);
    }
    return true;
}
void LetGo() {
    if (LockFile() >= 0) flock(LockFile(), LOCK_UN);
}
unsigned long GetLastError() { return (unsigned long)errno; }
#endif

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

// version.txt's, empty for a build of one's own
std::string OwnVersion() {
    static const std::string version = [] {
        std::ifstream f(Dir() / "version.txt");
        std::string line;
        std::getline(f, line);
        return Trim(line);
    }();
    return version;
}

// ---- GitHub's answer ----

// as much of a JSON reader as that takes: values by name, strings with their escapes, everything else skipped
struct Json {
    const std::string& s;
    size_t at = 0;
    bool bad = false;
    int depth = 0;

    char Next() {
        while (at < s.size() && std::isspace(static_cast<unsigned char>(s[at]))) at++;
        return at < s.size() ? s[at] : '\0';
    }
    bool Take(char c) {
        if (Next() != c) return false;
        at++;
        return true;
    }
    std::string String() {
        std::string out;
        if (!Take('"')) {
            bad = true;
            return out;
        }
        while (at < s.size() && s[at] != '"') {
            char c = s[at++];
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at >= s.size()) break;
            c = s[at++];
            if (c == 'u') {  // only names and addresses are read, which are ASCII
                unsigned long code = std::strtoul(s.substr(at, 4).c_str(), nullptr, 16);
                out += code < 0x80 ? char(code) : '?';
                at = std::min(at + 4, s.size());
            } else {
                out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
            }
        }
        if (at >= s.size()) bad = true;
        else at++;
        return out;
    }
    // each member of an object, or element of an array (its name then empty); each() reads the value
    template <typename F>
    void Each(char open, char close, F each) {
        if (!Take(open) || ++depth > 32) {
            bad = true;
            return;
        }
        if (!Take(close)) {
            do {
                std::string name;
                if (open == '{') {
                    name = String();
                    if (!Take(':')) bad = true;
                }
                if (!bad) each(name);
            } while (!bad && Take(','));
            if (!Take(close)) bad = true;
        }
        depth--;
    }
    // a string, number, true, false or null as text; an object or array is skipped
    std::string Value() {
        char c = Next();
        if (c == '"') return String();
        if (c == '{') return Each('{', '}', [&](const std::string&) { Value(); }), std::string();
        if (c == '[') return Each('[', ']', [&](const std::string&) { Value(); }), std::string();
        size_t from = at;
        while (at < s.size() && (std::isalnum(static_cast<unsigned char>(s[at])) || s[at] == '-' || s[at] == '+' || s[at] == '.')) at++;
        if (at == from) bad = true;
        return s.substr(from, at - from);
    }
};

// ---- a check, at start or from the quick menu ----

enum class State { Idle, Checking, Current, Found, Failed };
struct Check {
    std::mutex lock;
    State state = State::Idle;  // under lock
    Release release;            // under lock, once Found
};
// never freed: a check that outlives the wait for it still writes here
Check& TheCheck() {
    static Check* check = new Check;
    return *check;
}
std::atomic<bool> g_never{false};

// true with a newer release in out; ok is false when GitHub could not be asked
bool Ask(Release& out, bool& ok, uint32_t timeout_ms) {
    std::vector<uint8_t> bytes;
    ok = Fetch(kLatest, bytes, g_never, {}, timeout_ms);
    if (!ok) {
        LOGR("update: GitHub could not be asked");
        return false;
    }
    if (!ReadRelease(std::string(bytes.begin(), bytes.end()), out)) {
        LOGW("update: the newest release has no download to update from");
        ok = false;
        return false;
    }
    bool newer = OwnVersion().empty() || CompareVersions(out.version, OwnVersion()) > 0;
    LOGR("update: this is %s, the newest release %s", OwnVersion().empty() ? "a build of one's own" : OwnVersion().c_str(),
         out.version.c_str());
    return newer;
}

std::string Megabytes(uint32_t bytes) { return std::to_string((bytes + (1u << 19)) >> 20) + " MB"; }

// ---- installing ----

struct Job {
    Release release;
    std::mutex lock;
    std::wstring status;   // under lock
    float fraction = 0;    // under lock
    int step = 0;          // under lock
    int64_t start = 0;     // under lock: when the download began, 0 outside it
    std::atomic<bool> cancelled{false};
    std::atomic<bool> placing{false};  // the files are changing places: too late to stop
    bool ok = false;
    std::wstring error;
};

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void Step(Job& job, const std::wstring& status, bool timed = false) {
    std::lock_guard<std::mutex> l(job.lock);
    job.status = status;
    job.fraction = 0;
    job.start = timed ? NowMs() : 0;
    job.step++;
}

void Share(Job& job, double fraction) {
    std::lock_guard<std::mutex> l(job.lock);
    job.fraction = float(std::clamp(fraction, 0.0, 1.0));
}

app::ProgressView View(Job& job) {
    app::ProgressView v;
    std::lock_guard<std::mutex> l(job.lock);
    v.heading = L"Updating to version " + Wide(job.release.version);
    v.status = job.cancelled ? std::wstring(L"Cancelling") : job.status;
    v.fraction = job.fraction;
    v.stage = job.step;
    v.left = std::to_wstring(int(job.fraction * 100)) + L"%";
    int64_t elapsed = job.start ? NowMs() - job.start : 0;
    if (elapsed > 2000 && job.fraction > 0.02f && job.fraction < 1) {
        v.right = TimeLeftText(int64_t(double(elapsed) * (1 - job.fraction) / job.fraction / 1000));
    } else if (job.start && job.fraction < 1) {
        v.right = L"Estimating time";
    }
    return v;
}

// a name in the zip that stays inside the game's folder
bool SafeName(const std::string& name) {
    if (name.empty() || name[0] == '/' || name.find_first_of("\\:*?\"<>|") != std::string::npos) return false;
    for (unsigned char c : name)
        if (c < 0x20 || c > 0x7E) return false;
    for (size_t at = 0; at <= name.size();) {
        size_t end = std::min(name.find('/', at), name.size());
        std::string part = name.substr(at, end - at);
        if (part == "." || part == ".." || (part.empty() && end < name.size())) return false;
        at = end + 1;
    }
    return true;
}

// where a release's file goes. The lists of shaders and pipelines grow as the player plays: the release's stand beside
// them, in the folders whose lists the game adds to its own at start (gpu/shader_warm.h). Its exe takes this one's name
fs::path Place(const std::string& name) {
    if (name == "shaders.list") return fs::path("shader_lists") / "release.list";
    if (name == "pipelines.list") return fs::path("pipeline_lists") / "release.list";
    if (name == kExeName) {
#ifdef _WIN32
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        return fs::path(exe).filename();
#else
        return linuxhost::Exe().filename();
#endif
    }
    return fs::path(name);
}

// what a release's download holds
struct Packed {
    std::string name;
    uint64_t size = 0;
    bool program = false;  // on Linux it needs the right to run
    size_t at = 0;         // for Unpack
};
#ifdef _WIN32
struct Archive {
    std::vector<uint8_t> bytes;
    std::vector<zip::Entry> entries;

    bool Open(std::vector<Packed>& out) {
        if (!zip::List(bytes, entries)) return false;
        for (size_t i = 0; i < entries.size(); i++) out.push_back({entries[i].name, entries[i].size, false, i});
        return true;
    }
    bool Unpack(const Packed& p, std::vector<uint8_t>& to) { return zip::Extract(bytes, entries[p.at], to); }
};
#else
struct Archive {
    std::vector<uint8_t> bytes;

    // without the folder everything is in
    bool Open(std::vector<Packed>& out) {
        std::vector<uint8_t> tar;
        std::vector<tar::Entry> entries;
        if (!tar::Unzip(bytes, tar) || !tar::List(tar, entries)) return false;
        bytes.swap(tar);
        const std::string folder = entries[0].name.substr(0, entries[0].name.find('/') + 1);
        for (const tar::Entry& e : entries) {
            if (folder.empty() || e.name.rfind(folder, 0) != 0) return false;
            if (e.name.size() > folder.size()) out.push_back({e.name.substr(folder.size()), e.size, e.program, e.at});
        }
        return true;
    }
    bool Unpack(const Packed& p, std::vector<uint8_t>& to) {
        to.assign(bytes.begin() + long(p.at), bytes.begin() + long(p.at + p.size));
        return true;
    }
};
#endif

uint64_t RoomLeft() {
#ifdef _WIN32
    ULARGE_INTEGER room{};
    return GetDiskFreeSpaceExW(Dir().c_str(), &room, nullptr, nullptr) ? room.QuadPart : ~0ull;
#else
    std::error_code ec;
    fs::space_info room = fs::space(Dir(), ec);
    return ec ? ~0ull : uint64_t(room.available);
#endif
}

// the player's own, whatever a zip holds
bool Kept(const std::string& name) {
    for (const char* own : {"assets/", "saves/", "hdd/", "textures/", "logs/", "update/", "settings.toml"})
        if (name.rfind(own, 0) == 0) return true;
    return false;
}

bool WriteAll(const fs::path& p, const std::vector<uint8_t>& bytes) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    f.close();
    return bool(f);
}

bool Move(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    // a virus scanner may still be reading a file just written
    for (int tries = 0; tries < 20; tries++) {
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        Sleep(100);
    }
    LOGE("update: %s could not be moved to %s (error %lu)", from.string().c_str(), to.string().c_str(), GetLastError());
    return false;
}

// old\'s files back in their places
bool PutBack() {
    std::error_code ec;
    std::vector<fs::path> files;
    fs::path old = WorkDir() / "old";
    for (auto& e : fs::recursive_directory_iterator(old, ec))
        if (e.is_regular_file(ec)) files.push_back(fs::relative(e.path(), old, ec));
    bool ok = true;
    for (const fs::path& f : files) {
        // this exe cannot be written over while it runs, but it can step aside
        if (fs::exists(Dir() / f, ec)) Move(Dir() / f, WorkDir() / "aside" / f);
        ok &= Move(old / f, Dir() / f);
    }
    return ok;
}

// what an update left behind: finished, its leftovers go; cut short, this version's files come back
void Recover() {
    std::error_code ec;
    if (!fs::exists(WorkDir(), ec)) return;
    if (!OnlyOne(5000)) return;  // the version before is closing, or another copy is installing one now
    struct Release {
        ~Release() { LetGo(); }
    } release;
    if (!fs::exists(WorkDir() / "done", ec) && fs::exists(WorkDir() / "old", ec)) {
        LOGW("update: one was cut short, putting the files back as they were");
        if (!PutBack()) return;  // the rest stays for the next start
    }
    // the version before may still be closing; what cannot go now goes at the next start. done goes last
    for (int tries = 0; tries < 20; tries++) {
        for (const char* part : {"new", "old", "aside"}) fs::remove_all(WorkDir() / part, ec);
        if (!fs::exists(WorkDir() / "old", ec) && !fs::exists(WorkDir() / "aside", ec)) {
            fs::remove_all(WorkDir(), ec);
            return;
        }
        Sleep(100);
    }
}

// the download, the checks and the unpacking, then the files in place; error says what went wrong
bool Install(Job& job) {
    const Release& r = job.release;
    std::error_code ec;
    // one before was cut short and its files could not all be put back (Recover): the only copies are here
    if (!fs::exists(WorkDir() / "done", ec) && fs::exists(WorkDir() / "old", ec) && !PutBack()) {
        job.error = L"Couldn't replace the game's files. Close any other copies of the game and try again.";
        return false;
    }
    fs::remove_all(WorkDir(), ec);
    if (!WriteAll(WorkDir() / "new" / "test", {1})) {
        job.error = L"Can't write to the game's folder. Try moving the game somewhere else, such as Documents.";
        return false;
    }
    fs::remove(WorkDir() / "new" / "test", ec);

    Step(job, L"Downloading", true);
    Archive archive;
    std::vector<uint8_t>& zip = archive.bytes;
    zip.reserve(r.bytes);
    if (!Fetch(Wide(r.url).c_str(), zip, job.cancelled, [&](size_t got) { Share(job, double(got) / r.bytes); })) {
        job.error = L"The download failed. Check your internet connection.";
        return false;
    }
    Step(job, L"Checking download");
    std::string sha = Sha256(zip);
    if (zip.size() != r.bytes || sha != r.sha256) {
        LOGE("update: the download is not the release: %u bytes, sha256 %s, wanted %u, %s", unsigned(zip.size()), sha.c_str(),
             unsigned(r.bytes), r.sha256.c_str());
        job.error = L"The download was damaged. Please try again later.";
        return false;
    }

    std::vector<Packed> entries;
    bool exe = false;
    uint64_t total = 0, done = 0;
    if (!archive.Open(entries)) {
        entries.clear();
    } else {
        for (const Packed& e : entries) {
            if (!SafeName(e.name)) {
                LOGE("update: the download has a file this does not unpack: %s", e.name.c_str());
                entries.clear();
                break;
            }
            exe |= e.name == kExeName;
            total += e.size;
        }
    }
    if (entries.empty() || !exe) {
        job.error = L"Couldn't install the update. You can download it from GitHub instead.";
        return false;
    }
    if (RoomLeft() < total + (64ull << 20)) {
        job.error = L"Not enough disk space. The update needs " +
                    Wide(std::to_string((total >> 20) + 64)) + L" MB.";
        return false;
    }
    Step(job, L"Unpacking");
    std::vector<fs::path> files;
    for (const Packed& e : entries) {
        if (job.cancelled) return false;
        if (e.name.back() == '/' || Kept(e.name) || e.name == "version.txt") continue;
        std::vector<uint8_t> bytes;
        fs::path to = Place(e.name);
        if (!archive.Unpack(e, bytes) || !WriteAll(WorkDir() / "new" / to, bytes)) {
            LOGE("update: %s was not unpacked", e.name.c_str());
            job.error = L"Couldn't install the update. You can download it from GitHub instead.";
            return false;
        }
#ifndef _WIN32
        if (e.program) fs::permissions(WorkDir() / "new" / to, fs::perms(0755), ec);
#endif
        files.push_back(to);
        Share(job, double(done += e.size) / double(std::max<uint64_t>(total, 1)));
    }
    // the version it was offered as, so that it is never offered to itself
    std::string text = r.version + "\n";
    if (!WriteAll(WorkDir() / "new" / "version.txt", std::vector<uint8_t>(text.begin(), text.end()))) return false;
    files.push_back("version.txt");
    if (job.cancelled) return false;

    job.placing = true;
    Step(job, L"Installing");
    fs::path self = Place(kExeName);  // last: until then the exe that starts is one that can put things right
    std::stable_partition(files.begin(), files.end(), [&](const fs::path& f) { return f != self; });
    std::vector<fs::path> added;
    size_t placed = 0;
    for (const fs::path& f : files) {
        bool had = fs::exists(Dir() / f, ec);
        if (had && !Move(Dir() / f, WorkDir() / "old" / f)) break;
        if (!had) added.push_back(f);
        if (!Move(WorkDir() / "new" / f, Dir() / f)) break;
        Share(job, double(++placed) / double(files.size()));
    }
    if (placed != files.size() || !WriteAll(WorkDir() / "done", {'1'})) {
        PutBack();
        for (const fs::path& f : added) fs::remove(Dir() / f, ec);
        job.error = L"Couldn't replace the game's files. Close any other copies of the game and try again.";
        return false;
    }
    LOGR("update: %u files of version %s in place", unsigned(files.size()), r.version.c_str());
    Step(job, L"Done! Starting the game");
    Share(job, 1);
    return true;
}

#ifndef _WIN32
// never comes back from a start that works
bool StartGame(const char* argument) {
    linuxhost::Restart({argument});
    return false;
}
[[noreturn]] void ExitProcess(int code) {
    logx::Flush();
    std::_Exit(code);
}
#else
bool StartGame(const wchar_t* arguments) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    // the running exe's own name, not where it was moved to
    std::wstring path = (Dir() / fs::path(exe).filename()).wstring(), command = L"\"" + path + L"\"" + arguments;
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, Dir().c_str(), &si, &pi)) {
        LOGE("update: the game did not start again (error %lu)", GetLastError());
        return false;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}
#endif

// behind the progress window; starts the new version and ends this one, or says why not and returns
void Update(const Release& release) {
    Job job;
    job.release = release;
    input::Init();
    if (!OnlyOne(0)) {
        ToolMessage(nullptr, L"An update is already being installed.", MB_OK);
        return;
    }
    RunToolJob([&] { return View(job); }, [&] { job.ok = Install(job); },
               [&](void* window) {
                   if (job.placing || job.cancelled) return;
                   if (ToolMessage(window, L"Cancel the update?", MB_YESNO | MB_ICONQUESTION) == IDYES &&
                       !job.placing)
                       job.cancelled = true;
               });
    std::error_code ec;
    if (job.ok) {
        logx::Flush();
#ifdef _WIN32
        if (!StartGame(L" --updated"))
#else
        if (!StartGame("--updated"))
#endif
            ToolMessage(nullptr, L"Update installed. Please start the game again.", MB_OK);
        ExitProcess(0);
    }
    LOGR("update: %s", job.cancelled ? "stopped" : "not installed");
    // unless a file of this version is still in old\, for the next start to put back
    bool waiting = false;
    for (auto& e : fs::recursive_directory_iterator(WorkDir() / "old", ec)) waiting |= e.is_regular_file(ec);
    if (!waiting) fs::remove_all(WorkDir(), ec);
    LetGo();
    if (!job.cancelled) {
        std::wstring text = job.error.empty() ? std::wstring(L"The update failed.") : job.error;
        ToolMessage(nullptr, (text + L"\n\nThe game will start without updating.").c_str(), MB_OK | MB_ICONWARNING);
    }
}

void AskFirst() {
    input::Init();
    int answer = ToolMessage(nullptr,
                             L"Check for updates when the game starts?\n\n"
                             L"This connects to GitHub. You'll always be asked before anything is downloaded.\n\n"
                             L"You can change this in the quick menu (F1).",
                             MB_YESNO | MB_ICONQUESTION);
    g_check_updates = answer == IDYES ? 1 : 2;
    LOGR("update: checking at start turned %s", g_check_updates == 1 ? "on" : "off");
    app::Save();
}

}  // namespace

int CompareVersions(const std::string& a, const std::string& b) {
    // numbers against numbers, however long; then what follows them, where nothing (the finished version) is newest
    struct Parts {
        std::vector<unsigned long> numbers;
        std::string rest;
    };
    auto split = [](const std::string& s) {
        Parts p;
        size_t at = s.find_first_of("0123456789");
        if (at == std::string::npos) return p;
        while (at < s.size() && std::isdigit(static_cast<unsigned char>(s[at]))) {
            char* end = nullptr;
            p.numbers.push_back(std::strtoul(s.c_str() + at, &end, 10));
            at = size_t(end - s.c_str());
            if (at + 1 < s.size() && s[at] == '.' && std::isdigit(static_cast<unsigned char>(s[at + 1]))) at++;
            else break;
        }
        for (; at < s.size(); at++)
            if (std::isalnum(static_cast<unsigned char>(s[at]))) p.rest += char(std::tolower(static_cast<unsigned char>(s[at])));
        return p;
    };
    Parts x = split(a), y = split(b);
    size_t n = std::max(x.numbers.size(), y.numbers.size());
    x.numbers.resize(n), y.numbers.resize(n);
    if (x.numbers != y.numbers) return x.numbers > y.numbers ? 1 : -1;
    if (x.rest == y.rest) return 0;
    if (x.rest.empty() || y.rest.empty()) return x.rest.empty() ? 1 : -1;
    // beta10 after beta9: the words, then the numbers after them
    size_t dx = std::min(x.rest.find_first_of("0123456789"), x.rest.size()), dy = std::min(y.rest.find_first_of("0123456789"), y.rest.size());
    std::string wx = x.rest.substr(0, dx), wy = y.rest.substr(0, dy);
    if (wx != wy) return wx > wy ? 1 : -1;
    unsigned long nx = std::strtoul(x.rest.c_str() + dx, nullptr, 10), ny = std::strtoul(y.rest.c_str() + dy, nullptr, 10);
    return nx == ny ? 0 : nx > ny ? 1 : -1;
}

bool ReadRelease(const std::string& text, Release& out) {
    out = {};
    Json json{text};
    bool skip = false;
    json.Each('{', '}', [&](const std::string& name) {
        if (name == "tag_name") {
            std::string tag = json.Value();
            size_t digit = tag.find_first_of("0123456789");
            if (digit != std::string::npos) out.version = tag.substr(digit);
        } else if (name == "draft" || name == "prerelease") {
            skip |= json.Value() == "true";
        } else if (name == "assets" && json.Next() == '[') {
            json.Each('[', ']', [&](const std::string&) {
                std::string file, url, digest, size;
                json.Each('{', '}', [&](const std::string& key) {
                    std::string value = json.Value();
                    if (key == "name") file = value;
                    else if (key == "browser_download_url") url = value;
                    else if (key == "digest") digest = value;
                    else if (key == "size") size = value;
                });
                unsigned long long bytes = std::strtoull(size.c_str(), nullptr, 10);
                if (!IsOurs(file) || !out.url.empty() || url.rfind(kDownloads, 0) != 0 || digest.rfind("sha256:", 0) != 0 ||
                    digest.size() != 7 + 64 || !bytes || bytes > kMostBytes)
                    return;
                out.url = url, out.sha256 = digest.substr(7), out.bytes = uint32_t(bytes);
            });
        } else {
            json.Value();
        }
    });
    for (char c : out.version)  // it goes into a file and on screen
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.' && c != '-' && c != '_') return false;
    return !json.bad && !skip && !out.version.empty() && out.version.size() < 40 && !out.url.empty();
}

std::string ThisVersion() { return OwnVersion().empty() ? "YOUR OWN BUILD" : OwnVersion(); }

std::string UpdateState() {
    Check& c = TheCheck();
    std::lock_guard<std::mutex> l(c.lock);
    switch (c.state) {
        case State::Checking: return "CHECKING";
        case State::Current: return "UP TO DATE";
        case State::Found: return c.release.version + (OwnVersion().empty() ? " IS THE NEWEST" : " IS OUT");
        case State::Failed: return "COULD NOT CHECK";
        default: return "START";
    }
}

void CheckForUpdate() {
    Check& c = TheCheck();
    {
        std::lock_guard<std::mutex> l(c.lock);
        if (c.state == State::Checking) return;
        c.state = State::Checking;
    }
    std::thread([&c] {
        Release found;
        bool ok = false, newer = Ask(found, ok, 15000);
        std::lock_guard<std::mutex> l(c.lock);
        c.release = found;
        c.state = !ok ? State::Failed : newer ? State::Found : State::Current;
    }).detach();
}

bool UpdateAvailable() {
    if (OwnVersion().empty()) return false;
    Check& c = TheCheck();
    std::lock_guard<std::mutex> l(c.lock);
    return c.state == State::Found;
}

std::string NewVersion() {
    Check& c = TheCheck();
    std::lock_guard<std::mutex> l(c.lock);
    return c.release.version;
}

void InstallUpdate() {
    if (!UpdateAvailable()) return;
    LOGR("update: the game closes to install %s", NewVersion().c_str());
    logx::Flush();
    // --relaunched: its log carries on the game's
#ifdef _WIN32
    if (StartGame(L" --update --relaunched")) PostMessageW(static_cast<HWND>(app::Window()), WM_CLOSE, 0, 0);
#else
    linuxhost::CloseAndRestart({"--update", "--relaunched"});
#endif
}

void UpdateAtStart() {
    if (app::Instance() > 1) return;  // a second copy leaves the first one's files alone
    Recover();
    if (OwnVersion().empty()) return;
#ifdef _WIN32
    const bool asked = std::wcsstr(GetCommandLineW(), L"--update ") != nullptr, plain = __argc <= 1;
#else
    const bool asked = linuxhost::HasArg("--update"), plain = linuxhost::Args().empty();
#endif
    if (asked) {  // the quick menu's INSTALL, already agreed to
        Release found;
        bool ok = false;
        if (Ask(found, ok, 15000)) return Update(found);
        ToolMessage(nullptr, ok ? L"You have the latest version." : L"Couldn't connect to GitHub.", MB_OK);
        return;
    }
    if (!plain) return;  // started again by itself, or with a file to open
    if (g_check_updates == 0) AskFirst();
    if (g_check_updates != 1) return;
    CheckForUpdate();
    auto until = std::chrono::steady_clock::now() + kStartWait;
    while (UpdateState() == "CHECKING" && std::chrono::steady_clock::now() < until) Sleep(20);
    if (!UpdateAvailable()) return;  // one that answers later shows in the quick menu
    Release found;
    {
        std::lock_guard<std::mutex> l(TheCheck().lock);
        found = TheCheck().release;
    }
    input::Init();
    std::wstring text = L"Version " + Wide(found.version) + L" is available. You have " + Wide(OwnVersion()) +
                        L".\n\nUpdate now? (" + Wide(Megabytes(found.bytes)) + L")\nYour saves and settings will be kept.";
    if (ToolMessage(nullptr, text.c_str(), MB_YESNO | MB_ICONQUESTION | kToolStay) == IDYES) Update(found);
    else LOGR("update: %s was not wanted now", found.version.c_str());
}

}  // namespace gv
