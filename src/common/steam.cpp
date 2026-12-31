// steam.h. shortcuts.vdf is binary: a field is a type, a name and a value, both names and texts ending in a zero; type 0
// is a group of fields, ended by an 8
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef _WIN32
#include <objbase.h>
#pragma comment(lib, "advapi32.lib")
#else
#include "platform/linux/linux_host.h"
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>

#include "app/app.h"
#include "common/steam.h"
#include "core/log.h"
#include "gpu/texturedumper.h"

namespace gv {

namespace {

namespace fs = std::filesystem;

const char kName[] = "Gunvalkyrie";

std::string Utf8(const fs::path& p) {
    auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

bool ReadAll(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool WriteAll(const fs::path& p, const std::vector<uint8_t>& bytes) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    f.close();
    return bool(f);
}

bool Same(const fs::path& a, const fs::path& b) {
    std::vector<uint8_t> x, y;
    return ReadAll(a, x) && ReadAll(b, y) && x == y;
}

bool SameText(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
               return std::tolower(x) == std::tolower(y);
           });
}

// ---- where Steam is ----

#ifdef _WIN32
bool OnWine() {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    return nt && GetProcAddress(nt, "wine_get_version");
}
fs::path Exe() {
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), DWORD(name.size())));
    return fs::path(name);
}
std::vector<fs::path> SteamFolders() {
    std::vector<fs::path> out;
    const struct {
        HKEY root;
        const wchar_t *key, *value;
    } places[] = {{HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"},
                  {HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"}};
    for (const auto& p : places) {
        wchar_t text[1024] = L"";
        DWORD size = sizeof text - sizeof(wchar_t);
        if (RegGetValueW(p.root, p.key, p.value, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS && text[0])
            out.push_back(fs::path(text).make_preferred());
    }
    return out;
}
#else
bool OnWine() { return false; }
fs::path Exe() { return linuxhost::Exe(); }
std::vector<fs::path> SteamFolders() {
    const char* home = std::getenv("HOME");
    if (!home) return {};
    return {fs::path(home) / ".local/share/Steam", fs::path(home) / ".steam/steam", fs::path(home) / ".steam/root"};
}
#endif

// the config folder of the account that used Steam last; empty when there is none
fs::path AccountFolder() {
    std::error_code ec;
    for (const fs::path& steam : SteamFolders()) {
        fs::path best;
        fs::file_time_type when = fs::file_time_type::min();
        for (auto& e : fs::directory_iterator(steam / "userdata", ec)) {
            const std::string name = Utf8(e.path().filename());
            if (name == "0" || name.find_first_not_of("0123456789") != std::string::npos) continue;
            const fs::path config = e.path() / "config";
            if (!fs::is_directory(config, ec)) continue;
            // Steam writes it for whoever is signed in
            fs::file_time_type t = fs::last_write_time(config / "localconfig.vdf", ec);
            if (ec) t = fs::file_time_type::min();
            if (best.empty() || t > when) best = config, when = t;
        }
        if (!best.empty()) return best;
    }
    return {};
}

// the number Steam knows a game put there by us as: CRC-32 with the high bit set, as non-Steam games' numbers have it
uint32_t Number(const char* id) {
    uint32_t c = 0xFFFFFFFFu;
    for (char ch : std::string("xbe-recomp-") + id) {
        c ^= uint8_t(ch);
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
    }
    return ~c | 0x80000000u;
}
const uint32_t kLauncherNumber = Number("gunvalkyrie");  // what the Proton launcher's entry has
#ifdef _WIN32
const uint32_t kNumber = kLauncherNumber;
#else
const uint32_t kNumber = Number("gunvalkyrie-native");  // both can be there
#endif

// ---- the list ----

struct Entry {
    std::vector<uint8_t> body;  // after its place in the list, its end included
    uint32_t number = 0, played = 0;
    std::string name, exe, options;
    std::vector<uint8_t> tags;
};

struct Reader {
    const std::vector<uint8_t>& b;
    size_t at = 0;
    bool bad = false;

    uint8_t Byte() {
        if (at < b.size()) return b[at++];
        bad = true;
        return 0;
    }
    std::string Text() {
        size_t end = at;
        while (end < b.size() && b[end]) end++;
        if (end >= b.size()) {
            bad = true;
            return {};
        }
        std::string s(b.begin() + long(at), b.begin() + long(end));
        at = end + 1;
        return s;
    }
    void Skip(int type, int depth) {
        size_t n = 0;
        if (type == 0) {
            for (;;) {
                int t = Byte();
                if (depth > 15) bad = true;
                if (bad || t == 8) return;
                Text();
                if (!bad) Skip(t, depth + 1);
            }
        }
        if (type == 1) return void(Text());
        if (type == 2 || type == 3 || type == 4 || type == 6) n = 4;
        else if (type == 7 || type == 10) n = 8;
        if (!n || at + n > b.size()) bad = true;
        else at += n;
    }
};

bool ReadList(const std::vector<uint8_t>& bytes, std::vector<Entry>& out) {
    out.clear();
    Reader r{bytes};
    if (r.Byte() != 0 || !SameText(r.Text(), "shortcuts")) return false;
    while (!r.bad) {
        int t = r.Byte();
        if (t == 8) return !r.bad;
        if (t != 0) return false;
        r.Text();  // its place, counted again as it is written
        Entry e;
        const size_t from = r.at;
        while (!r.bad) {
            int type = r.Byte();
            if (type == 8) break;
            const std::string key = r.Text();
            const size_t value = r.at;
            r.Skip(type, 1);
            if (r.bad) return false;
            uint32_t number = 0;
            if (type == 2) std::memcpy(&number, &bytes[value], 4);
            const std::string text = type == 1 ? std::string(reinterpret_cast<const char*>(&bytes[value])) : std::string();
            if (SameText(key, "appid")) e.number = number;
            else if (SameText(key, "LastPlayTime")) e.played = number;
            else if (SameText(key, "AppName")) e.name = text;
            else if (SameText(key, "Exe")) e.exe = text;
            else if (SameText(key, "LaunchOptions")) e.options = text;
            else if (SameText(key, "tags") && type == 0) e.tags.assign(bytes.begin() + long(value), bytes.begin() + long(r.at));
        }
        if (r.bad) return false;
        e.body.assign(bytes.begin() + long(from), bytes.begin() + long(r.at));
        out.push_back(std::move(e));
    }
    return false;
}

struct Writer {
    std::vector<uint8_t> b;
    void Key(uint8_t type, const std::string& key) {
        b.push_back(type);
        b.insert(b.end(), key.begin(), key.end());
        b.push_back(0);
    }
    void Text(const char* key, const std::string& value) {
        Key(1, key);
        b.insert(b.end(), value.begin(), value.end());
        b.push_back(0);
    }
    void Number(const char* key, uint32_t v) {
        Key(2, key);
        for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i)));
    }
};

std::vector<uint8_t> WriteList(const std::vector<Entry>& list) {
    Writer w;
    w.Key(0, "shortcuts");
    for (size_t i = 0; i < list.size(); i++) {
        w.Key(0, std::to_string(i));
        w.b.insert(w.b.end(), list[i].body.begin(), list[i].body.end());
    }
    w.b.insert(w.b.end(), {8, 8});
    return w.b;
}

// this copy's entry: the one put there by us, or one the player added that starts this program
Entry* Ours(std::vector<Entry>& list) {
    const std::string exe = Utf8(Exe());
    auto starts_this = [&](const Entry& e) {
        std::string path = e.exe;
        if (!path.empty() && path[0] == '"') path = path.substr(1, path.find('"', 1) - 1);
#ifdef _WIN32
        std::replace(path.begin(), path.end(), '/', '\\');
        return SameText(path, exe);
#else
        return path == exe;
#endif
    };
    for (Entry& e : list)
        if (e.number == kNumber) return &e;
    for (Entry& e : list)
        if (e.number && starts_this(e)) return &e;
    return nullptr;
}

// the list as it is; an account without one has none yet. False when it can't be read as what it should be
bool Load(const fs::path& config, std::vector<uint8_t>& bytes, std::vector<Entry>& list) {
    std::error_code ec;
    const fs::path path = config / "shortcuts.vdf";
    bytes.clear();
    list.clear();
    if (!fs::exists(path, ec)) return true;
    if (ReadAll(path, bytes) && (bytes.empty() || ReadList(bytes, list))) return true;
    LOGE("steam: %s is not as expected and is left alone", Utf8(path).c_str());
    return false;
}

bool Save(const fs::path& config, const std::vector<uint8_t>& before, const std::vector<Entry>& list) {
    const fs::path path = config / "shortcuts.vdf";
    fs::path backup = path, part = path;
    backup += ".bak";
    part += ".new";
    std::error_code ec;
    bool ok = (before.empty() || WriteAll(backup, before)) && WriteAll(part, WriteList(list));
    if (ok) {
        fs::rename(part, path, ec);
        ok = !ec;
    }
    if (!ok) LOGE("steam: %s could not be written", Utf8(path).c_str());
    return ok;
}

// ---- the pictures ----

fs::path KeptFolder() { return app::ExeDir() / "steam_art"; }

// the picture there is for a kind, whatever put it there; empty for none
fs::path Picture(const fs::path& config, uint32_t number, const std::string& kind) {
    std::error_code ec;
    for (const char* ext : {".png", ".jpg", ".jpeg", ".webp", ".ico"}) {
        fs::path p = config / "grid" / (std::to_string(number) + kind + ext);
        if (fs::exists(p, ec)) return p;
    }
    return {};
}

bool PutThereByUs(const fs::path& picture) { return Same(picture, KeptFolder() / picture.filename()); }

bool PutPicture(const fs::path& config, uint32_t number, const SteamPicture& p) {
    std::error_code ec;
    fs::path there = Picture(config, number, p.kind);
    if (!there.empty() && !PutThereByUs(there)) return true;  // the player's own
    const fs::path name = std::to_string(number) + p.kind + ".png";
    fs::create_directories(config / "grid", ec);
    fs::create_directories(KeptFolder(), ec);
    if (!gpu::texturedumper::WritePngFile(KeptFolder() / name, p.width, p.height, p.bgra)) return false;
    std::vector<uint8_t> png;
    return ReadAll(KeptFolder() / name, png) && WriteAll(config / "grid" / name, png);
}

// ---- the work, and what the dialog shows of it ----

enum class Place { NotLooked, NoSteam, Launcher, Out, In };
struct Shared {
    std::mutex lock;
    Place place = Place::NotLooked;  // under lock
    std::string said;                // under lock: what came of the last work, until the dialog opens again
    std::string doing;               // under lock: what is being done, empty for nothing
};
// never freed: work that outlives the game's window still writes here
Shared& Now() {
    static Shared* s = new Shared;
    return *s;
}

void Look() {
    Place place = Place::NoSteam;
    if (OnWine()) {
        place = Place::Launcher;
    } else if (fs::path config = AccountFolder(); !config.empty()) {
        std::vector<uint8_t> bytes;
        std::vector<Entry> list;
        place = Load(config, bytes, list) && Ours(list) ? Place::In : Place::Out;
    }
    std::lock_guard<std::mutex> l(Now().lock);
    Now().place = place;
}

const char kListFailed[] = "Couldn't change Steam's list of games.\n\nThe details are in the logs folder.";

std::string Add() {
    const fs::path config = AccountFolder();
    if (config.empty()) return "Steam wasn't found.";
    std::vector<uint8_t> before;
    std::vector<Entry> list;
    if (!Load(config, before, list)) return kListFailed;
    Entry* there = Ours(list);
    const uint32_t number = there ? there->number : kNumber;

    std::vector<SteamPicture> pictures;
    bool art = MakeSteamPictures(pictures);
    for (const SteamPicture& p : pictures) art &= PutPicture(config, number, p);

    // the player's launch options, its collections and the name it has stay
    Entry e = there ? *there : Entry{};
    if (e.name.empty()) {
        bool both = false;
        for (const Entry& o : list) both |= o.number == kLauncherNumber && number != kLauncherNumber;
        e.name = both ? std::string(kName) + " (Native)" : kName;
    }
    Writer w;
    w.Number("appid", number);
    w.Text("AppName", e.name);
    w.Text("Exe", "\"" + Utf8(Exe()) + "\"");
    w.Text("StartDir", "\"" + Utf8(app::ExeDir()) + "\"");
    w.Text("icon", Utf8(Picture(config, number, "_icon")));
    w.Text("ShortcutPath", "");
    w.Text("LaunchOptions", e.options);
    w.Number("IsHidden", 0);
    w.Number("AllowDesktopConfig", 1);
    w.Number("AllowOverlay", 1);
    w.Number("OpenVR", 0);
    w.Number("Devkit", 0);
    w.Text("DevkitGameID", "");
    w.Number("DevkitOverrideAppID", 0);
    w.Number("LastPlayTime", e.played);
    w.Text("FlatpakAppID", "");
    w.Key(0, "tags");
    if (e.tags.empty()) w.b.push_back(8);
    else w.b.insert(w.b.end(), e.tags.begin(), e.tags.end());
    w.b.push_back(8);
    e.body = std::move(w.b);
    const bool was = there != nullptr;
    if (there) *there = std::move(e);
    else list.push_back(std::move(e));
    if (!Save(config, before, list)) return kListFailed;
    LOGR("steam: %s as %u, %s", was ? "brought up to date" : "added", number, art ? "with its artwork" : "without all of its artwork");
    if (!art) return "Added to Steam, but not all of the artwork could be made.\n\nRestart Steam to see the game.";
    return was ? "Updated in Steam.\n\nRestart Steam to see the change." : "Added to Steam.\n\nRestart Steam to see the game in your library.";
}

std::string Remove() {
    const fs::path config = AccountFolder();
    std::vector<uint8_t> before;
    std::vector<Entry> list;
    if (config.empty()) return "Steam wasn't found.";
    if (!Load(config, before, list)) return kListFailed;
    if (Entry* there = Ours(list)) {
        const uint32_t number = there->number;
        list.erase(list.begin() + (there - list.data()));
        if (!Save(config, before, list)) return kListFailed;
        std::error_code ec;
        for (const char* kind : {"p", "", "_hero", "_logo", "_icon"}) {
            fs::path p = Picture(config, number, kind);
            if (!p.empty() && PutThereByUs(p)) fs::remove(p, ec);
            fs::remove(KeptFolder() / (std::to_string(number) + kind + ".png"), ec);
        }
        fs::remove(KeptFolder(), ec);  // only once it is empty
        LOGR("steam: removed %u", number);
    }
    return "Removed from Steam.\n\nRestart Steam to see it go.";
}

void Start(const char* doing, std::string (*work)()) {
    {
        std::lock_guard<std::mutex> l(Now().lock);
        if (!Now().doing.empty()) return;
        Now().doing = doing;
        Now().said.clear();
    }
    std::thread([work] {
#ifdef _WIN32
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // for its pictures' codecs
#endif
        std::string said = work();
        Look();
#ifdef _WIN32
        CoUninitialize();
#endif
        std::lock_guard<std::mutex> l(Now().lock);
        Now().said = said;
        Now().doing.clear();
    }).detach();
}

// ---- the dialog ----

void Opened() {
    {
        std::lock_guard<std::mutex> l(Now().lock);
        if (!Now().doing.empty()) return;
        Now().said.clear();
    }
    Look();
}

std::string Text() {
    std::lock_guard<std::mutex> l(Now().lock);
    if (!Now().doing.empty()) return Now().doing;
    if (!Now().said.empty()) return Now().said;
    switch (Now().place) {
        case Place::In:
            return "Gunvalkyrie is in your Steam library.\n\nUpdate it if you have moved the game, or to make its artwork again.";
        case Place::Out:
            return "Add Gunvalkyrie to your Steam library?\n\nIts artwork is made from your own copy of the game.";
        case Place::Launcher:
            return "Use the launcher to add the game to Steam.\n\nOpen it and choose its STEAM tab.";
        default:
            return "Steam wasn't found.\n\nInstall it, sign in once, then try again.";
    }
}

std::vector<std::string> Buttons() {
    std::lock_guard<std::mutex> l(Now().lock);
    if (!Now().doing.empty()) return {};
    if (Now().said.empty()) {
        if (Now().place == Place::Out) return {"ADD", "CLOSE"};
        if (Now().place == Place::In) return {"UPDATE", "REMOVE", "CLOSE"};
    }
    return {"CLOSE"};
}

bool Press(const std::string& button) {
    if (button == "ADD") Start("Adding Gunvalkyrie to Steam.\n\nMaking its artwork.", Add);
    else if (button == "UPDATE") Start("Updating Gunvalkyrie in Steam.\n\nMaking its artwork.", Add);
    else if (button == "REMOVE") Start("Removing Gunvalkyrie from Steam.", Remove);
    else return false;
    return true;
}

}  // namespace

const QuickDialog kSteamDialog = {Opened, Text, Buttons, Press};

std::string SteamState() {
    bool looked;
    {
        std::lock_guard<std::mutex> l(Now().lock);
        looked = Now().place != Place::NotLooked;
    }
    if (!looked) Look();
    std::lock_guard<std::mutex> l(Now().lock);
    switch (Now().place) {
        case Place::In: return "IN YOUR LIBRARY";
        case Place::Out: return "ADD";
        case Place::Launcher: return "IN THE LAUNCHER";
        default: return "NOT FOUND";
    }
}

}  // namespace gv
