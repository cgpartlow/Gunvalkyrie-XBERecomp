// ui_font.h: the port's windows' fonts, from the fonts folder, or Windows' own
#include "common/ui_font.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <string>
#include <system_error>
#include <vector>

#include "app/app.h"
#include "common/ui_art.h"
#include "core/log.h"
#include "imgui.h"

namespace gv {

namespace fs = std::filesystem;

namespace {
// The letters are made at a ladder of sizes and drawn from the nearest made larger: the atlas has no smaller copies, and
// letters shrunk far blur. Up to the largest drawn: the sign over the quick menu, a question's few words alone.
constexpr float kSizes[] = {14, 18, 23, 29, 38, 50, 66, 88, 116};
std::vector<ImFont*> g_fonts;  // smallest first

// one file at every size up to the largest, its letters set apart by that share of their size; false when it is not there
bool Add(const fs::path& path, float spacing, float largest) {
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) return false;
    ImFontConfig config;
    config.OversampleH = 2;
    std::u8string utf8 = path.u8string();
    for (float size : kSizes) {
        config.GlyphExtraSpacing.x = size * spacing;
        ImFont* f = ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()), size, &config);
        if (f) g_fonts.push_back(f);
        if (size >= largest) break;
    }
    return !g_fonts.empty();
}

#ifdef _WIN32
// Segoe UI (bold), else Arial bold, from the Windows fonts folder
bool AddWindowsFont(float largest) {
    wchar_t dir[MAX_PATH] = {};
    if (!GetWindowsDirectoryW(dir, MAX_PATH)) return false;
    for (const wchar_t* name : {L"\\Fonts\\segoeuib.ttf", L"\\Fonts\\segoeui.ttf", L"\\Fonts\\arialbd.ttf"})
        if (Add(fs::path(std::wstring(dir) + name), 0, largest)) return true;
    return false;
}
#else
bool AddWindowsFont(float) { return false; }
#endif
}  // namespace

ImFont* UiFont(float size) {
    for (ImFont* f : g_fonts)
        if (f->FontSize >= size * 0.97f) return f;
    return g_fonts.empty() ? nullptr : g_fonts.back();
}

fs::path FontsDir() {
    fs::path dir = app::ExeDir();
    std::error_code ec;
    for (int i = 0; i < 6 && !dir.empty(); i++) {
        if (fs::is_directory(dir / "fonts", ec)) return dir / "fonts";
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return {};
}

void LoadUiFont(float menu, float panel) {
    g_fonts.clear();  // another context's (tool_window.cpp), gone with it
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();  // the first is the default, debug mode's clock's
    fs::path dir = FontsDir();
    float largest = std::max(menu * 4.3f, panel * 4.7f);
    if (dir.empty() || !Add(dir / "Eden Mills Bd.otf", 0.035f, largest)) {  // the game sets its labels a little wide too
        LOGW("quick menu: the fonts folder's Eden Mills Bd.otf was not found, Windows' font instead");
        AddWindowsFont(largest);
    }
    art::Place(menu, panel);
}

}  // namespace gv
