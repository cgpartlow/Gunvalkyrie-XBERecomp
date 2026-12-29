// The game in its folder, assets unless the config's [xbe] path names another: its files, or a disc image (.iso) with
// this executable's xbe on it, else where the settings' game_path says, else where the player shows it (a file
// dialog, then kept in game_path). The xbe must be the one this executable was recompiled from; another release's would run
// its own data under this code.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _WIN32
#include <shobjidl.h>
#else
#include "platform/linux/dialogs_linux.h"
#endif

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <string_view>

#include "app/app.h"
#include "core/log.h"
#include "image_symbols.h"
#include "kernel/crypto.h"
#include "kernel/disc.h"

extern const char kImageSha1[];  // the xbe recompiled into this executable, written by CMake

namespace app {

namespace {

namespace fs = std::filesystem;

// the game folder beside the exe or in any folder above it (the build output)
fs::path FindAssets() {
    auto dir = ExeDir();
    std::error_code ec;
    for (int i = 0; i < 6; i++) {
        if (fs::is_directory(dir / IMAGE_ASSETS, ec)) return dir / IMAGE_ASSETS;
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return {};
}

// the xbe this executable was recompiled from, or another release of it with its own config
bool Runs(const std::string& sha) {
    if (sha == kImageSha1) return true;
    for (auto& [xbe, release] : kGame.releases)
        if (std::string_view(xbe) == IMAGE_XBE && sha == release) return true;
    return false;
}

bool ReadHostFile(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

bool IsIso(const fs::path& path) {
    std::wstring ext = path.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return ext == L".iso";
}

fs::path FromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string ToUtf8(const fs::path& p) {
    std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

// The search of one place: a folder (the extracted files, then its disc images, by name) or a disc image. The first
// copy with this executable's xbe wins; the first other release is kept to offer if no place has this one
struct Search {
    GameFiles& game;
    GameFiles other;
    std::unique_ptr<kernel::Disc> other_disc;
    fs::path other_name;

    bool Consider(const fs::path& dir, const fs::path& name, std::vector<uint8_t> xbe,
                  std::unique_ptr<kernel::Disc> disc) {
        std::string sha = Sha1(xbe);
        bool match = Runs(sha);
        LOGR("Game: %s in %s, sha1 %s%s", IMAGE_XBE, name.string().c_str(), sha.c_str(), match ? "" : ", another release");
        if (match) {
            game = {dir, std::move(xbe)};
            kernel::MountDisc(std::move(disc));
            return true;
        }
        if (other_name.empty()) {
            other = {dir, std::move(xbe)};
            other_disc = std::move(disc);
            other_name = name;
        }
        return false;
    }

    bool Iso(const fs::path& iso) {
        auto disc = std::make_unique<kernel::Disc>();
        std::string error;
        std::vector<uint8_t> xbe;
        if (!disc->Open(iso, error)) {
            LOGW("game: %s: %s", iso.string().c_str(), error.c_str());
            return false;
        }
        if (!disc->Load(IMAGE_XBE, xbe)) {
            LOGW("game: %s has no %s", iso.string().c_str(), IMAGE_XBE);
            return false;
        }
        return Consider(iso.parent_path(), iso, std::move(xbe), std::move(disc));
    }

    bool Place(const fs::path& place) {
        std::error_code ec;
        if (place.empty()) return false;
        if (fs::is_regular_file(place, ec)) {
            if (IsIso(place)) return Iso(place);
            return Place(place.parent_path());  // the xbe, or any file, in the game's folder
        }
        if (!fs::is_directory(place, ec)) return false;
        std::vector<uint8_t> xbe;
        if (ReadHostFile(place / IMAGE_XBE, xbe) && Consider(place, place, std::move(xbe), nullptr)) return true;
        std::vector<fs::path> isos;
        for (auto& e : fs::directory_iterator(place, ec))
            if (IsIso(e.path()) && e.is_regular_file(ec)) isos.push_back(e.path());
        std::sort(isos.begin(), isos.end());
        for (const fs::path& iso : isos)
            if (Iso(iso)) return true;
        return false;
    }

    // no copy of this xbe anywhere: the other release, if the player will chance it
    bool Other() {
        if (other_name.empty()) return false;
        LOGW("game: %s is another release of the game", other_name.string().c_str());
        std::wstring text = L"This is a different version of the game and will probably crash.\n\n";
        if (kGame.release) text += L"You need the " + std::wstring(kGame.release) + L" version.\n\n";
        text += L"Start it anyway?";
        if (MessageBoxW(nullptr, text.c_str(), kGame.short_title, MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES)
            return false;
        game = std::move(other);
        kernel::MountDisc(std::move(other_disc));
        return true;
    }
};

#ifdef _WIN32
// The message box's Yes, No and Cancel named for the question (a CBT hook on the box's creation, as MessageBoxW
// takes no button names)
const wchar_t* g_button_names[3];
HHOOK g_box_hook;
LRESULT CALLBACK NameButtons(int code, WPARAM wp, LPARAM lp) {
    if (code == HCBT_ACTIVATE) {
        HWND box = reinterpret_cast<HWND>(wp);
        SetDlgItemTextW(box, IDYES, g_button_names[0]);
        SetDlgItemTextW(box, IDNO, g_button_names[1]);
        SetDlgItemTextW(box, IDCANCEL, g_button_names[2]);
        UnhookWindowsHookEx(g_box_hook);
        g_box_hook = nullptr;
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}
int AskWithButtons(const std::wstring& text, const wchar_t* yes, const wchar_t* no, const wchar_t* cancel) {
    g_button_names[0] = yes;
    g_button_names[1] = no;
    g_button_names[2] = cancel;
    g_box_hook = SetWindowsHookExW(WH_CBT, NameButtons, nullptr, GetCurrentThreadId());
    int answer = MessageBoxW(nullptr, text.c_str(), kGame.short_title, MB_ICONWARNING | MB_YESNOCANCEL);
    if (g_box_hook) UnhookWindowsHookEx(g_box_hook);
    g_box_hook = nullptr;
    return answer;
}

// the Windows file dialog for the game's disc image or its xbe (in the folder of its extracted files); empty when
// cancelled
fs::path BrowseForGame() {
    fs::path chosen;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        std::wstring xbe = fs::path(IMAGE_XBE).wstring();
        std::wstring both = L"*.iso;" + xbe;
        std::wstring name = std::wstring(kGame.short_title) + L" (disc image or " + xbe + L")";
        COMDLG_FILTERSPEC types[] = {{name.c_str(), both.c_str()}, {L"All files", L"*.*"}};
        dialog->SetFileTypes(2, types);
        std::wstring title = L"Choose your " + std::wstring(kGame.short_title) + L" .iso or " + xbe;
        dialog->SetTitle(title.c_str());
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->Show(nullptr)) && SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                chosen = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
        dialog->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return chosen;
}
#else
int AskWithButtons(const std::wstring& text, const wchar_t*, const wchar_t*, const wchar_t*) {
    return linuxhost::AskForGame(win32compat::Utf8(text.c_str()));  // Browse, Try Again, Exit
}
fs::path BrowseForGame() { return linuxhost::BrowseForGame(IMAGE_XBE); }
#endif

}  // namespace

std::string Sha1(const std::vector<uint8_t>& data) {
    alignas(8) uint8_t ctx[128];
    uint8_t digest[20];
    crypto::ShaInit(ctx);
    crypto::ShaUpdate(ctx, data.data(), data.size());
    crypto::ShaFinal(ctx, digest);
    std::string hex;
    for (uint8_t b : digest) {
        hex += "0123456789abcdef"[b >> 4];
        hex += "0123456789abcdef"[b & 15];
    }
    return hex;
}

bool FindGame(GameFiles& game) {
    Search search{game};
    if (search.Place(FindAssets())) return true;
    Settings& s = Get();
    if (!s.game_path.empty()) {
        if (search.Place(FromUtf8(s.game_path))) return true;
        LOGW("game: none at game_path %s", s.game_path.c_str());
    }
    if (!search.other_name.empty()) return search.Other();

    // none anywhere: assets, made if it is not there, to put the game in, or where it is
    fs::path assets = FindAssets();
    std::error_code ec;
    if (assets.empty()) {
        assets = ExeDir() / "assets";
        fs::create_directories(assets, ec);
    }
    for (;;) {
        std::wstring text = L"Couldn't find " + std::wstring(kGame.short_title) + L".\n\n" + kGame.missing + L"\n\n" + assets.wstring();
        int answer = AskWithButtons(text, L"&Browse...", L"&Try Again", L"E&xit");
        if (answer == IDNO) {
            if (search.Place(FindAssets().empty() ? assets : FindAssets())) return true;
            if (!search.other_name.empty()) return search.Other();
            continue;
        }
        if (answer != IDYES) return false;
        fs::path chosen = BrowseForGame();
        if (chosen.empty()) continue;
        fs::path place = IsIso(chosen) || fs::is_directory(chosen, ec) ? chosen : chosen.parent_path();
        if (search.Place(place)) {
            s.game_path = ToUtf8(place);
            Save();
            LOGR("Game: game_path set to %s", s.game_path.c_str());
            return true;
        }
        if (!search.other_name.empty()) {
            if (!search.Other()) return false;
            s.game_path = ToUtf8(place);
            Save();
            return true;
        }
        LOGW("game: none at %s", place.string().c_str());
        std::wstring none = L"The game wasn't found there. Choose an .iso or " + fs::path(IMAGE_XBE).wstring() + L".";
        MessageBoxW(nullptr, none.c_str(), kGame.short_title, MB_ICONERROR);
    }
}

}  // namespace app
