#include "app/app.h"
#include "common/quick_menu.h"
#include "common/ui_font.h"
#include "common/ui_upscale.h"

namespace gv {
extern bool g_fps_counter;        // quick_settings.cpp: DISPLAY > FPS COUNTER
extern bool g_invert_right_y;     // quick_settings.cpp: CONTROLS > INVERT RIGHT STICK Y
extern bool g_hud_edges;          // quick_settings.cpp: DISPLAY > HUD
extern bool g_modern_controls;    // quick_settings.cpp: CONTROLS > MODERN CONTROLS
extern uint32_t g_look_sensitivity;  // quick_settings.cpp: CONTROLS > LOOK SENSITIVITY
extern bool g_left_strafe;        // quick_settings.cpp: CONTROLS > LEFT STICK
extern bool g_skip_logos;         // logos.cpp, quick_settings.cpp: DISPLAY > SKIP LOGOS
void DrawFpsCounter(double fps);  // quick_settings.cpp
void DrawCaptureNotice();          // quick_settings.cpp: debug mode's F3 note

// each frame inside ImGui's: the FPS counter, then the quick menu over it
void Ui(double fps) {
    DrawFpsCounter(fps);
    DrawCaptureNotice();
    DrawQuickMenu();
}

// the game window is up: the quick menu's font before the renderer builds the font atlas
void Window(void*) { LoadUiFont(); }

// started with --upscale-ui (quick menu GRAPHICS > BUILD UPSCALED UI): this run is the UI upscaler, which starts the
// game again when it is done and never returns
void Init() {
    if (UpscaleUiAsked()) RunUiUpscale();
}
}  // namespace gv

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Gunvalkyrie",                 // window and splash
    .short_title = L"Gunvalkyrie",           // message boxes
    .name = L"Gunvalkyrie",                  // window classes, crash dumps, handover event
    .log = "gunvalkyrie",                    // log file prefix
    .settings = "settings.toml",             // settings file beside the exe
    .splash = L"splash",                     // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its data and Media "
               L"folders beside it.",
    .images = {{"default.xbe", "Gunvalkyrie"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"fps_counter", &gv::g_fps_counter, nullptr},
                {"invert_right_stick_y", &gv::g_invert_right_y, nullptr},
                {"hud_wide", &gv::g_hud_edges, nullptr},
                {"modern_controls", &gv::g_modern_controls, nullptr},
                {"left_stick_strafe", &gv::g_left_strafe, nullptr},
                {"ui_typeface", &gv::g_ui_typeface, nullptr},
                {"skip_logos", &gv::g_skip_logos, nullptr},
                {"look_sensitivity", nullptr, &gv::g_look_sensitivity}},  // game settings kept in the settings file
    .load = nullptr,                         // reads more from the settings file's toml::table
    .save = nullptr,                         // writes more into it
    .init = gv::Init,                        // after the settings load: --upscale-ui runs the UI upscaler instead
    .loaded = nullptr,                       // image in memory, before its entry point runs
    .window = gv::Window,                    // the game window is up: the quick menu's font
    .message = nullptr,                      // window messages first; true takes one
    .ui = gv::Ui,                            // ImGui drawing each frame: the FPS counter and the quick menu (F1)
    .pad = gv::QuickPad,                     // a polled pad: BACK + START opens the quick menu, which holds the game's input
    .rumble = nullptr,                       // changes a rumble before it is set
    .releases = {},                          // other releases of the xbe the executable runs
    .draws_widescreen = false,               // the game only draws 4:3
    .widens_3d = true,                       // its 3D widened on a wider display, the HUD 4:3 in the middle (game/widescreen.cpp)
    .logic_rate = 60,                        // a step a frame: paced at 60, frames between drawn by the renderer
};
