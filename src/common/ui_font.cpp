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

#include <string>
#include <system_error>

#include "app/app.h"
#include "core/log.h"
#include "imgui.h"

namespace gv {

namespace fs = std::filesystem;

namespace {
ImFont* g_font = nullptr;
ImFont* g_bold = nullptr;
ImFont* g_text = nullptr;

constexpr float kSize = 64.0f;  // drawn at any size from this

ImFont* Add(const fs::path& path) {
    std::error_code ec;
    if (path.empty() || !fs::exists(path, ec)) return nullptr;
    ImFontConfig config;
    config.OversampleH = 2;
    std::u8string utf8 = path.u8string();
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(reinterpret_cast<const char*>(utf8.c_str()), kSize, &config);
}

#ifdef _WIN32
// Segoe UI (bold), else Arial bold, from the Windows fonts folder
ImFont* AddWindowsFont() {
    wchar_t dir[MAX_PATH] = {};
    if (!GetWindowsDirectoryW(dir, MAX_PATH)) return nullptr;
    for (const wchar_t* name : {L"\\Fonts\\segoeuib.ttf", L"\\Fonts\\segoeui.ttf", L"\\Fonts\\arialbd.ttf"})
        if (ImFont* f = Add(fs::path(std::wstring(dir) + name))) return f;
    return nullptr;
}
#else
ImFont* AddWindowsFont() { return nullptr; }
#endif
}  // namespace

ImFont* UiFont() { return g_font; }
ImFont* UiBoldFont() { return g_bold ? g_bold : g_font; }
ImFont* UiTextFont() { return g_text ? g_text : g_font; }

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

void LoadUiFont() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();  // the first is the default, the FPS counter's
    fs::path dir = FontsDir();
    if (!dir.empty()) {
        g_font = Add(dir / "okolaksRegular.ttf");
        g_bold = Add(dir / "okolaksBold.ttf");
        g_text = Add(dir / "ipam.ttf");
    }
    if (!g_font) {
        LOGW("quick menu: the fonts folder's okolaksRegular.ttf was not found, Windows' font instead");
        g_font = AddWindowsFont();
        g_bold = nullptr;
    }
}

}  // namespace gv
