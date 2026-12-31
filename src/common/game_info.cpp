#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>

#include "app/app.h"
#include "common/tool_window.h"
#include "common/pc_controls.h"
#include "common/quick_menu.h"
#include "common/ui_art.h"
#include "common/ui_font.h"
#include "common/ui_skin.h"
#include "common/ui_upscale.h"
#include "common/update.h"
#include "gpu/shader_warm.h"
#include "imgui.h"

namespace gv {
extern bool g_fps_counter;        // quick_settings.cpp: DISPLAY > FPS COUNTER
extern bool g_invert_right_y;     // quick_settings.cpp: CONTROLS > INVERT RIGHT STICK Y
extern bool g_hud_edges;          // quick_settings.cpp: DISPLAY > HUD
extern bool g_modern_controls;    // quick_settings.cpp: CONTROLS > MODERN CONTROLS
extern uint32_t g_look_sensitivity;  // quick_settings.cpp: CONTROLS > LOOK SENSITIVITY
extern bool g_left_strafe;        // quick_settings.cpp: CONTROLS > LEFT STICK
extern bool g_keys_strafe;        // quick_settings.cpp: CONTROLS > A AND D
extern bool g_adx_lock;           // adx_lock.cpp
extern bool g_late_stop_faded_only;  // sound_fades.cpp
extern bool g_smooth_ripples;     // water.cpp, quick_settings.cpp: DEBUG > WATER RIPPLES
extern bool g_skip_logos;         // logos.cpp, quick_settings.cpp: DISPLAY > SKIP LOGOS
extern bool g_slide_stops;        // wipe.cpp
extern uint32_t g_mouse_sensitivity;  // controls.cpp, quick_settings.cpp: CONTROLS > MOUSE SENSITIVITY
extern bool g_invert_mouse_y;         // controls.cpp, quick_settings.cpp: CONTROLS > INVERT MOUSE Y
extern uint32_t g_hide_cursor;    // quick_settings.cpp: DISPLAY > MOUSE CURSOR (kCursorAutoHide, Hidden, Shown)
void DrawFpsCounter(double fps);  // quick_settings.cpp
void DrawCaptureNotice();          // quick_settings.cpp: debug mode's F3 note
bool TitleUp();                    // src/game/title.cpp: the title or its menu is up
long FramesSinceHud();             // src/game/hud.cpp: game frames since a HUD part last drew

namespace {

// DISPLAY > MOUSE CURSOR: hidden once the mouse has been still this long, or always, while the quick menu is closed
constexpr double kCursorIdleSeconds = 2.0;
constexpr uint32_t kCursorAutoHide = 0, kCursorHidden = 1;
// posted to the game window when the cursor is hidden or shown: the window thread sets it at once, as only the
// window's own thread can (ImGui's backend sets it on the render thread too, where SetCursor does nothing, and the
// window thread's WM_SETCURSOR comes only when the mouse moves)
constexpr UINT kCursorRefresh = WM_APP + 0x20;
std::atomic<bool> g_cursor_hidden{false};

// inside the ImGui frame, after the quick menu: hidden is ImGuiMouseCursor_None, which ImGui's WM_SETCURSOR handling
// gives the window from then on, and the window is told to apply it now when it changes. While the mouse looks
// (pc_controls.h MouseCaptured: held in the window's middle) it is hidden whatever the setting says
void UpdateCursor() {
    static double moved_at = 0;
    ImGuiIO& io = ImGui::GetIO();
    double now = ImGui::GetTime();
    bool clicked = false;
    for (bool down : io.MouseDown) clicked |= down;
    if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0 || clicked || io.MouseWheel != 0) moved_at = now;
    bool hide = MouseCaptured() ||
                (!QuickMenuOpen() && (g_hide_cursor == kCursorHidden ||
                                      (g_hide_cursor == kCursorAutoHide && now - moved_at > kCursorIdleSeconds)));
    if (hide) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    if (hide != g_cursor_hidden.exchange(hide)) PostMessageW(static_cast<HWND>(app::Window()), kCursorRefresh, 0, 0);
}

}  // namespace

// While shaders the cache lacks compile in the background (gpu/shader_warm.h, from shaders.list and shader_lists\),
// from boot until the first stage starts (its HUD draws) and on the title and its menu at any time after:
// "COMPILING SHADERS 42%" top left, as the FPS counter is written, under it when it is on. The batch's count
// includes the listed shaders already in the cache, which go by fast
void DrawShaderNotice() {
    static bool played = false;  // a stage's HUD has drawn since the game started
    if (!played && FramesSinceHud() <= 3) played = true;
    uint32_t done = 0, total = 0;
    if ((played && !TitleUp()) || !gpu::warm::Progress(done, total) || !total) return;
    float s = std::max(17.0f, ImGui::GetIO().DisplaySize.y / 40.0f);
    skin::TextHud(ImGui::GetForegroundDrawList(), s, s * 0.7f, s * (g_fps_counter ? 2.2f : 0.95f),
                  "COMPILING SHADERS " + std::to_string(std::min(99u, done * 100 / total)) + "%");
}

// each frame inside ImGui's: the FPS counter and the shader notice, then the quick menu over them, then the mouse
// cursor shown or hidden
void Ui(double fps) {
    DrawFpsCounter(fps);
    DrawShaderNotice();
    DrawCaptureNotice();
    DrawQuickMenu();
    UpdateCursor();
}

// window thread, each message after ImGui's: the raw mouse and the wheel (pc_controls.h, never taken), then the cursor
// hidden or shown at once, while it is over the client area
bool Message(void* window, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result) {
    if (ControlsMessage(window, msg, wp, lp, result)) return true;
    if (msg != kCursorRefresh) return false;
#ifndef _WIN32
    SetCursor(g_cursor_hidden ? nullptr : LoadCursorW(nullptr, nullptr));  // the game window's alone
#else
    HWND hwnd = static_cast<HWND>(window);
    POINT at;
    RECT client;
    if (GetCursorPos(&at) && WindowFromPoint(at) == hwnd && ScreenToClient(hwnd, &at) && GetClientRect(hwnd, &client) &&
        PtInRect(&client, at))
        SetCursor(g_cursor_hidden ? nullptr : LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));  // IDC_ARROW
#endif
    *result = 0;
    return true;
}

// the game window is up: the quick menu's font and pictures before the renderer takes the atlas, and the mouse's raw input
void Window(void* hwnd) {
    // for the whole of the monitor it is on: quick_menu.cpp's u there
#ifndef _WIN32
    app::Mode desktop = app::Desktop();
    int w = int(desktop.width), h = int(desktop.height);
#else
    MONITORINFO monitor{sizeof monitor};
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    if (GetMonitorInfoW(MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTOPRIMARY), &monitor))
        w = monitor.rcMonitor.right - monitor.rcMonitor.left, h = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
#endif
    float u = std::min(float(h), float(w) / 1.5f) / 100;
    LoadUiFont(u, u * kQuestionSize);
    ControlsWindow(hwnd);
}

// started with --upscale-ui (quick menu GRAPHICS > BUILD UPSCALED UI): this run is the UI upscaler, which starts the
// game again when it is done and never returns. Else the port's own updates (update.h), before the game's files; then,
// once, the words of an upscaled UI that was built without them
void Init() {
    if (UpscaleUiAsked()) RunUiUpscale();
    art::Read();
    UpdateAtStart();
    if (WordsWanted()) RunUiUpscale(true);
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
    .missing = L"Put your disc image (.iso) or game files in the assets folder, or choose Browse to find them.",
    .images = {{"default.xbe", "Gunvalkyrie"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"fps_counter", &gv::g_fps_counter, nullptr},
                {"invert_right_stick_y", &gv::g_invert_right_y, nullptr},
                {"hud_wide", &gv::g_hud_edges, nullptr},
                {"modern_controls", &gv::g_modern_controls, nullptr},
                {"left_stick_strafe", &gv::g_left_strafe, nullptr},
                {"keyboard_strafe", &gv::g_keys_strafe, nullptr},
                {"ui_typeface", &gv::g_ui_typeface, nullptr},
                {"skip_logos", &gv::g_skip_logos, nullptr},
                {"slide_stops", &gv::g_slide_stops, nullptr},
                {"adx_lock", &gv::g_adx_lock, nullptr},
                {"late_stop_faded_only", &gv::g_late_stop_faded_only, nullptr},
                {"smooth_ripples", &gv::g_smooth_ripples, nullptr},
                {"invert_mouse_y", &gv::g_invert_mouse_y, nullptr},
                {"hide_cursor", nullptr, &gv::g_hide_cursor},
                {"check_updates", nullptr, &gv::g_check_updates},
                {"look_sensitivity", nullptr, &gv::g_look_sensitivity},
                {"mouse_sensitivity", nullptr, &gv::g_mouse_sensitivity}},  // game settings kept in the settings file
    .load = gv::LoadControls,                // keyboard_mouse, [keys] and [buttons] (pc_controls.h)
    .save = gv::SaveControls,                // written back
    .init = gv::Init,                        // after the settings load: --upscale-ui runs the UI upscaler instead; updates
    .loaded = nullptr,                       // image in memory, before its entry point runs
    .window = gv::Window,                    // the game window is up: the quick menu's font, the raw mouse
    .message = gv::Message,                  // window messages after ImGui's: the raw mouse, the wheel, the cursor
    .ui = gv::Ui,                            // ImGui drawing each frame: the FPS counter and the quick menu (F1)
    .pad = gv::QuickPad,                     // a polled pad: BACK + START opens the quick menu, which holds the game's input
    .rumble = nullptr,                       // changes a rumble before it is set
    .releases = {},                          // other releases of the xbe the executable runs
    .draws_widescreen = false,               // the game only draws 4:3
    .widens_3d = true,                       // its 3D widened on a wider display, the HUD 4:3 in the middle (game/widescreen.cpp)
    .letterbox_rows = 84,                    // its cutscenes' bars; a wipe's are 120 or 42 deep on their way
    .logic_rate = 60,                        // a step a frame: paced at 60, frames between drawn by the renderer
    .release = L"North American (NTSC-U)",
    .windows = &gv::kToolWindows,            // the first start's window and its questions in the quick menu's look
};
