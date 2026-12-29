// Native Linux build: what the port does on Windows and not here yet. The updater (update.cpp) would put the Windows
// release in place of this one, and the UI upscaler (ui_upscale.cpp) runs a Windows program; images it made on Windows
// work when copied over, under textures/generated.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "app/app.h"
#include "common/ui_upscale.h"
#include "common/update.h"

namespace gv {

uint32_t g_check_updates = 0;
void UpdateAtStart() {}
std::string ThisVersion() {  // version.txt's, which a release has
    std::ifstream f(app::ExeDir() / "version.txt");
    std::string version;
    return f >> version ? version : "YOUR OWN BUILD";
}

bool UpscaleUiAsked() { return false; }
bool WordsWanted() { return false; }
void RunUiUpscale(bool) { std::abort(); }  // nothing asks for it

bool UpscaledUiBuilt() {
    std::error_code ec;
    return !std::filesystem::is_empty(app::ExeDir() / "textures" / "generated" / "ui", ec) && !ec;
}

namespace {
std::filesystem::path Fonts() { return app::ExeDir() / "textures" / "generated" / "fonts"; }
}

// over the font's image among the upscaled ones, whose name menu_font.txt keeps
bool SetMenuFont(bool typeface) {
    std::string name;
    std::ifstream(Fonts() / "menu_font.txt") >> name;
    if (name.empty() || name.find('/') != std::string::npos) return false;
    std::error_code ec;
    return std::filesystem::copy_file(Fonts() / (typeface ? "menu_font_typeface.png" : "menu_font_original.png"),
                                      app::ExeDir() / "textures" / "generated" / "ui" / name,
                                      std::filesystem::copy_options::overwrite_existing, ec);
}

bool MenuTypefaceBuilt() {
    std::error_code ec;
    return std::filesystem::exists(Fonts() / "menu_font_typeface.png", ec);
}

}  // namespace gv
