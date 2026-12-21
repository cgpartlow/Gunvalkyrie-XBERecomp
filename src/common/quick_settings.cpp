// The quick menu's pages (quick_menu.h): the runtime's display, graphics and sound settings, each applied at once.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "audio/audio.h"
#include "audio/capture.h"
#include "common/pc_controls.h"
#include "common/quick_menu.h"
#include "common/ui_upscale.h"
#include "gpu/backend.h"
#include "imgui.h"

namespace gv {

bool g_fps_counter = false;  // settings file: fps_counter
bool g_invert_right_y = false;  // settings file: invert_right_stick_y (quick_menu.cpp QuickPad)
bool g_hud_edges = true;        // settings file: hud_wide (src/game/hud.cpp)
bool g_modern_controls = false; // settings file: modern_controls (src/game/controls.cpp)
uint32_t g_look_sensitivity = 100;  // settings file: look_sensitivity, percent (src/game/controls.cpp)
bool g_ui_typeface = true;          // settings file: ui_typeface (ui_upscale.h)
bool g_left_strafe = true;          // settings file: left_stick_strafe (src/game/controls.cpp)
uint32_t g_hide_cursor = 0;         // settings file: hide_cursor, 0 auto hide, 1 always hidden, 2 always shown (game_info.cpp)

// src/game/levels.cpp: the stages, and the one the hub's next area is swapped for (0 off). Not saved: each run starts
// with it off
struct Stage {
    int id;
    const char* name;
};
extern const Stage kStages[];
extern const int kStageCount;
extern int g_debug_stage;

extern bool g_skip_logos;  // src/game/logos.cpp: settings file skip_logos
extern uint32_t g_mouse_sensitivity;    // src/game/controls.cpp: settings file mouse_sensitivity
extern bool g_invert_mouse_y;           // src/game/controls.cpp: settings file invert_mouse_y
extern std::atomic<bool> g_mouse_aim;   // src/game/controls.cpp

namespace {

std::string OnOff(bool b) { return b ? "ON" : "OFF"; }

// the next of a list of choices from the current one, wrapping; a value not in the list starts from the first
template <typename T>
T Cycle(const std::vector<T>& list, const T& now, int dir) {
    auto it = std::find(list.begin(), list.end(), now);
    int n = int(list.size()), i = it == list.end() ? (dir > 0 ? -1 : 0) : int(it - list.begin());
    return list[size_t((i + dir + n) % n)];
}

// ---- DISPLAY ----

std::string Aspect() {
    switch (app::Get().aspect) {
        case app::kAspect4x3: return "4:3";
        case app::kAspect16x9: return "WIDESCREEN";
        default: return app::Widescreen() ? "AUTO (WIDESCREEN)" : "AUTO (4:3)";
    }
}

// a display wider than 16:9: filled, the 3D wider again, or 16:9 between bars
std::string Ultrawide() { return app::Get().ultrawide ? "FILL" : "16:9"; }
void StepUltrawide(int) { app::Get().ultrawide = !app::Get().ultrawide; }
// letterboxed cutscenes on the wide frame: zoomed to fill it, as wide as on the console between thinner bands, or as
// drawn between tall bands
std::string CutsceneZoom() {
    switch (app::Get().cutscene_zoom) {
        case app::kCutsceneOff: return "OFF";
        case app::kCutsceneFit: return "FIT WIDTH";
        default: return "FILL SCREEN";
    }
}
// the HUD on a wide display: its sides at the frame's sides, or all of it 4:3 in the middle
std::string HudLayout() { return g_hud_edges ? "WIDE" : "4:3"; }
// the boot's SEGA, Smilebit and CRI logos ended at once (from the next start)
std::string SkipLogos() { return OnOff(g_skip_logos); }
void StepSkipLogos(int) { g_skip_logos = !g_skip_logos; }
void StepHudLayout(int) { g_hud_edges = !g_hud_edges; }

void StepCutsceneZoom(int dir) {
    app::Get().cutscene_zoom =
        Cycle<uint32_t>({app::kCutsceneFill, app::kCutsceneFit, app::kCutsceneOff}, app::Get().cutscene_zoom, dir);
}
void StepAspect(int dir) {
    app::Get().aspect = Cycle<uint32_t>({app::kAspectAuto, app::kAspect4x3, app::kAspect16x9}, app::Get().aspect, dir);
}

std::string Display() {
    switch (app::Get().display_mode) {
        case app::DisplayMode::Fullscreen: return "FULLSCREEN";
        case app::DisplayMode::Windowed: return "WINDOWED";
        default: return "BORDERLESS";
    }
}
void StepDisplay(int dir) {
    using M = app::DisplayMode;
    app::Get().display_mode = Cycle<M>({M::Fullscreen, M::Borderless, M::Windowed}, app::Get().display_mode, dir);
    app::ApplyDisplay();
}

// the game window's monitor's modes, 640x480 and up, each size once, smallest first; {0, 0} is the desktop's
std::vector<std::pair<uint32_t, uint32_t>> Resolutions() {
    std::vector<std::pair<uint32_t, uint32_t>> out{{0, 0}};
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromWindow(static_cast<HWND>(app::Window()), MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoW(mon, &mi)) return out;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    std::vector<std::pair<uint32_t, uint32_t>> modes;
    for (DWORD i = 0; EnumDisplaySettingsW(mi.szDevice, i, &dm); i++)
        if (dm.dmPelsWidth >= 640 && dm.dmPelsHeight >= 480) modes.push_back({dm.dmPelsWidth, dm.dmPelsHeight});
    std::sort(modes.begin(), modes.end());
    modes.erase(std::unique(modes.begin(), modes.end()), modes.end());
    out.insert(out.end(), modes.begin(), modes.end());
    return out;
}
std::string Resolution() {
    const app::Settings& s = app::Get();
    if (!s.width || !s.height) {
        app::Mode d = app::Desktop();
        return "DESKTOP (" + std::to_string(d.width) + "x" + std::to_string(d.height) + ")";
    }
    return std::to_string(s.width) + "x" + std::to_string(s.height);
}
void StepResolution(int dir) {
    app::Settings& s = app::Get();
    std::pair<uint32_t, uint32_t> now{s.width, s.height};
    if (!s.width || !s.height) now = {0, 0};
    auto next = Cycle(Resolutions(), now, dir);
    s.width = next.first;
    s.height = next.second;
    app::ApplyDisplay();
}

std::string FrameRate() {
    uint32_t cap = app::Get().fps_cap;
    if (cap == 0) return "UNLIMITED";
    if (cap == app::kFpsCapRefresh) return "MONITOR'S REFRESH RATE";
    return std::to_string(cap);
}
void StepFrameRate(int dir) {
    app::Get().fps_cap = Cycle<uint32_t>({30, 60, app::kFpsCapRefresh, 75, 90, 100, 120, 144, 165, 240, 0}, app::Get().fps_cap, dir);
}

// the game's logic runs at 60 (GameInfo::logic_rate): frames up to the cap are drawn between its frames
std::string FrameInterpolation() { return OnOff(app::Get().frame_interpolation); }
void StepFrameInterpolation(int) { app::Get().frame_interpolation = !app::Get().frame_interpolation; }

std::string Vsync() { return OnOff(app::Get().vsync); }
void StepVsync(int) { app::Get().vsync = !app::Get().vsync; }

// HDR10 on a display with Windows HDR on (Settings::hdr_output); the renderer falls back to SDR elsewhere
std::string HdrOutput() { return OnOff(app::Get().hdr_output); }
void StepHdrOutput(int) { app::Get().hdr_output = !app::Get().hdr_output; }

// the renderer, swapped while the game runs (gpu/render_thread.cpp); Direct3D 11 is only a fallback for a PC
// without Direct3D 12, so the menu steps between 12 and Vulkan. Vulkan is upstream's with this port's renderer
// features brought to it, MSAA not yet: for testing
std::string RendererName() {
    switch (app::Get().renderer) {
        case app::Renderer::D3D11: return "DIRECT3D 11";
        case app::Renderer::Vulkan: return "VULKAN (TESTING)";
        default: return "DIRECT3D 12";
    }
}
void StepRenderer(int) {
    app::Get().renderer = app::Get().renderer == app::Renderer::Vulkan ? app::Renderer::D3D12 : app::Renderer::Vulkan;
}

std::string FpsCounter() { return OnOff(g_fps_counter); }
void StepFpsCounter(int) { g_fps_counter = !g_fps_counter; }

// the mouse cursor over the game: hidden once the mouse is still, always hidden, or always shown; shown while the
// quick menu is open either way (game_info.cpp UpdateCursor)
std::string MouseCursor() {
    switch (g_hide_cursor) {
        case 1: return "HIDDEN";
        case 2: return "SHOWN";
        default: return "AUTO HIDE";
    }
}
void StepMouseCursor(int dir) { g_hide_cursor = Cycle<uint32_t>({0, 1, 2}, g_hide_cursor, dir); }

// ---- DEBUG ----

std::string StageSelect() {
    for (int i = 0; i < kStageCount; i++)
        if (kStages[i].id == g_debug_stage) return kStages[i].name;
    return "OFF";
}
void StepStageSelect(int dir) {
    int at = -1;  // OFF
    for (int i = 0; i < kStageCount; i++)
        if (kStages[i].id == g_debug_stage) at = i;
    at += dir > 0 ? 1 : -1;
    if (at < -1) at = kStageCount - 1;
    if (at >= kStageCount) at = -1;
    g_debug_stage = at < 0 ? 0 : kStages[at].id;
}
std::string StageHow() { return g_debug_stage ? "HUB: NEXT STAGE, ANY AREA" : "PICK A STAGE ABOVE"; }
void StepNothing(int) {}

// ---- CONTROLS ----

// the right stick's up and down swapped for the game (the camera and aim), on every controller
std::string InvertRightY() { return OnOff(g_invert_right_y); }
void StepInvertRightY(int) { g_invert_right_y = !g_invert_right_y; }

// the view and sight held where the right stick leaves them (src/game/controls.cpp)
std::string ModernControls() { return OnOff(g_modern_controls); }
void StepModernControls(int) { g_modern_controls = !g_modern_controls; }

// with modern controls, the left stick moves across (strafe) or turns as on the console (src/game/controls.cpp)
std::string LeftStick() { return g_left_strafe ? "STRAFE" : "TURN"; }
void StepLeftStick(int) { g_left_strafe = !g_left_strafe; }

// how fast modern controls move the view: 25% to 300% in steps of 25, not wrapping round
std::string LookSensitivity() { return std::to_string(g_look_sensitivity) + "%"; }
void StepLookSensitivity(int dir) {
    int v = int(g_look_sensitivity) + (dir > 0 ? 25 : -25);
    g_look_sensitivity = uint32_t(std::clamp(v - v % 25, 25, 300));
}

// the keyboard and mouse as controller 1 (pc_controls.h)
std::string KeyboardMouse() { return OnOff(g_keyboard_mouse); }
void StepKeyboardMouse(int) {
    g_keyboard_mouse = !g_keyboard_mouse;
    if (!g_keyboard_mouse) g_mouse_aim = false;
}

// how far the view turns for the mouse's movement: 0.005 degrees a count at 1, to 0.2 at 40; 10 (0.05) at first
std::string MouseSensitivity() { return std::to_string(g_mouse_sensitivity); }
void StepMouseSensitivity(int dir) {
    g_mouse_sensitivity = uint32_t(std::clamp(int(g_mouse_sensitivity) + (dir > 0 ? 1 : -1), 1, 40));
}

// the mouse up looks up (OFF), or down
std::string InvertMouseY() { return OnOff(g_invert_mouse_y); }
void StepInvertMouseY(int) { g_invert_mouse_y = !g_invert_mouse_y; }

// ---- GRAPHICS ----

std::string RenderScale() { return std::to_string(app::Get().render_percent) + "%"; }
void StepRenderScale(int dir) {
    app::Get().render_percent = Cycle<uint32_t>({50, 75, 100, 125, 150, 175, 200}, app::Get().render_percent, dir);
}

std::string TextureFilter() {
    uint32_t a = app::Get().aniso;
    return a ? std::to_string(a) + "x ANISOTROPIC" : "AS THE GAME ASKS";
}
void StepTextureFilter(int dir) { app::Get().aniso = Cycle<uint32_t>({0, 2, 4, 8, 16}, app::Get().aniso, dir); }

// the HUD, menus and text as the game filters them (point, sharp texels) or bilinear (smooth, the original art kept)
std::string UiFilter() { return app::Get().ui_bilinear ? "BILINEAR" : "ORIGINAL"; }
void StepUiFilter(int) { app::Get().ui_bilinear = !app::Get().ui_bilinear; }

// over the finished frame (gpu/aa.h), as the Links 2004 port's
std::string AntiAliasing() {
    static const char* const kNames[] = {"OFF", "FXAA", "SMAA"};
    return kNames[app::Get().anti_aliasing % 3];
}
void StepAntiAliasing(int dir) { app::Get().anti_aliasing = Cycle<uint32_t>({0, 1, 2}, app::Get().anti_aliasing, dir); }

// the screen's 3D drawn with this many samples a pixel (D3D12Backend::EnsureMs)
std::string Msaa() { return app::Get().msaa > 1 ? std::to_string(app::Get().msaa) + "x" : "OFF"; }
void StepMsaa(int dir) { app::Get().msaa = Cycle<uint32_t>({1, 2, 4, 8}, app::Get().msaa, dir); }

std::string CustomTextures() { return OnOff(app::Get().custom_textures); }
void StepCustomTextures(int) { app::Get().custom_textures = !app::Get().custom_textures; }

std::string DumpTextures() { return OnOff(app::Get().dump_textures); }
void StepDumpTextures(int) { app::Get().dump_textures = !app::Get().dump_textures; }

std::string DumpFormat() { return app::Get().texture_dump_format ? "DDS" : "PNG"; }
void StepDumpFormat(int) { app::Get().texture_dump_format ^= 1; }

// ---- SOUND ----

std::string AudioOutput() {
    switch (app::Get().audio_output) {
        case audio::kOutputStereo: return "STEREO";
        case audio::kOutputSurround: return "5.1 SURROUND";
        case audio::kOutputMono: return "MONO";
        default: return audio::IsSurround() ? "AUTO (5.1 SURROUND)" : "AUTO (STEREO)";
    }
}
void StepAudioOutput(int dir) {
    app::Get().audio_output = Cycle<uint32_t>({audio::kOutputAuto, audio::kOutputStereo, audio::kOutputSurround, audio::kOutputMono},
                                              app::Get().audio_output, dir);
    audio::SetOutputMode(app::Get().audio_output);
}
// 3D voices' fade with distance: the XDK library's curve with the game's rolloff factors, or min / distance as in 0.9.5
std::string Distance() { return app::Get().console_distance ? "CONSOLE" : "SIMPLE"; }
void StepDistance(int) { app::Get().console_distance = !app::Get().console_distance; }
// mono 3D voices placed by the console's own HRTF filters (sdk/runtime/audio/hrtf.h), or by the delay between the ears
// alone as in 0.9.5
std::string Audio3d() { return app::Get().console_hrtf ? "CONSOLE HRTF" : "SIMPLE"; }
void StepAudio3d(int) { app::Get().console_hrtf = !app::Get().console_hrtf; }
// the reverb's settings from the game's own DirectSound library (sdk/runtime/xdk/dsound.cpp LibraryReverb), or worked
// out by the port as in 0.9.5; taken at the next room change (a stage's start)
std::string Reverb() { return app::Get().console_reverb ? "CONSOLE" : "SIMPLE"; }
void StepReverb(int) { app::Get().console_reverb = !app::Get().console_reverb; }
// voice levels in the voice processor's 1/64 dB steps, glided over its 32-sample frame (sdk/runtime/xdk/dsound.cpp
// RegisterLevel), or exact and ramped across each mixing block as in 0.9.5
std::string VoiceLevels() { return app::Get().console_voice ? "CONSOLE" : "SIMPLE"; }
void StepVoiceLevels(int) { app::Get().console_voice = !app::Get().console_voice; }
// on 5.1 the sub channel low-passed at 120 Hz, as the console's Dolby Digital output carried it
// (sdk/runtime/audio/xaudio2.cpp), or full range as in 0.9.5
std::string SubLowpass() { return app::Get().sub_lowpass ? "CONSOLE (120 HZ)" : "FULL RANGE"; }
void StepSubLowpass(int) { app::Get().sub_lowpass = !app::Get().sub_lowpass; }
// the mix recorded into capture\ beside the exe (sdk/runtime/audio/capture.h), for setting beside a recording of the
// console's
std::string AudioCapture() { return audio::capture::On() ? "RECORDING" : "OFF"; }
void StepAudioCapture(int) { audio::capture::Toggle(); }

// the menus, HUD and font upscaled 4x on this PC (ui_upscale.cpp): on and off once built, and building them
std::string UpscaledUi() { return UpscaledUiBuilt() ? OnOff(app::Get().generated_textures) : "NOT BUILT"; }
void StepUpscaledUi(int) {
    if (UpscaledUiBuilt()) app::Get().generated_textures = !app::Get().generated_textures;
}
std::string BuildUi() { return UpscaledUiBuilt() ? "BUILD AGAIN" : "BUILD"; }
// the menu font's letters from its typeface or its own (SetMenuFont), once built
std::string UiFont() {
    if (!UpscaledUiBuilt()) return "NOT BUILT";
    if (!MenuTypefaceBuilt()) return "ORIGINAL (NO TYPEFACE)";
    return g_ui_typeface ? "TYPEFACE" : "ORIGINAL";
}
void StepUiFont(int) {
    g_ui_typeface = !g_ui_typeface;
    SetMenuFont(g_ui_typeface);
}
void RunBuildUi() {
    if (!StartUiUpscale()) LOGE("quick menu: the UI upscaler did not start");
}

}  // namespace

const std::vector<QuickPage>& QuickPages() {
    static const std::vector<QuickPage> pages = {
        {"DISPLAY",
         {{"ASPECT RATIO", Aspect, StepAspect},
          {"ULTRAWIDE", Ultrawide, StepUltrawide},
          {"HUD", HudLayout, StepHudLayout},
          {"CUTSCENE ZOOM", CutsceneZoom, StepCutsceneZoom},
          {"DISPLAY", Display, StepDisplay},
          {"RESOLUTION", Resolution, StepResolution},
          {"FRAME RATE CAP", FrameRate, StepFrameRate},
          {"FRAME INTERPOLATION", FrameInterpolation, StepFrameInterpolation},
          {"V-SYNC", Vsync, StepVsync},
          {"HDR OUTPUT", HdrOutput, StepHdrOutput},
          {"FPS COUNTER", FpsCounter, StepFpsCounter},
          {"MOUSE CURSOR", MouseCursor, StepMouseCursor},
          {"SKIP LOGOS", SkipLogos, StepSkipLogos}}},
        {"GRAPHICS",
         {{"RENDERER", RendererName, StepRenderer},
          {"RENDER SCALE", RenderScale, StepRenderScale},
          {"TEXTURE FILTER", TextureFilter, StepTextureFilter},
          {"UI FILTER", UiFilter, StepUiFilter},
          {"ANTI-ALIASING", AntiAliasing, StepAntiAliasing},
          {"MSAA", Msaa, StepMsaa},
          {"UPSCALED UI", UpscaledUi, StepUpscaledUi},
          {"UI FONT", UiFont, StepUiFont},
          {"BUILD UPSCALED UI", BuildUi, StepNothing,
           "Close the game and upscale its menus, HUD and font on this PC? It starts again when it is done.", RunBuildUi},
          {"REPLACEMENT TEXTURES", CustomTextures, StepCustomTextures},
          {"DUMP TEXTURES", DumpTextures, StepDumpTextures},
          {"DUMP FORMAT", DumpFormat, StepDumpFormat}}},
        {"SOUND", {{"AUDIO OUTPUT", AudioOutput, StepAudioOutput}}},
        {"CONTROLS",
         {{"MODERN CONTROLS", ModernControls, StepModernControls},
          {"LEFT STICK", LeftStick, StepLeftStick},
          {"LOOK SENSITIVITY", LookSensitivity, StepLookSensitivity},
          {"INVERT RIGHT STICK Y", InvertRightY, StepInvertRightY},
          {"KEYBOARD AND MOUSE", KeyboardMouse, StepKeyboardMouse},
          {"MOUSE SENSITIVITY", MouseSensitivity, StepMouseSensitivity},
          {"INVERT MOUSE Y", InvertMouseY, StepInvertMouseY}}},
        {"KEYS", {}, PageKind::Keys},
        {"BUTTONS", {}, PageKind::Buttons},
        {"DEBUG",
         {{"STAGE SELECT", StageSelect, StepStageSelect},
          {"TO PLAY IT", StageHow, StepNothing},
          {"AUDIO CAPTURE", AudioCapture, StepAudioCapture},
          // the sound's accuracy work, each against what 0.9.5 did: CONSOLE is the game as the console plays it
          {"3D DISTANCE", Distance, StepDistance},
          {"3D AUDIO", Audio3d, StepAudio3d},
          {"REVERB", Reverb, StepReverb},
          {"VOICE LEVELS", VoiceLevels, StepVoiceLevels},
          {"5.1 SUB", SubLowpass, StepSubLowpass}}},
    };
    return pages;
}

// the FPS counter, top left, in ImGui's default font
void DrawFpsCounter(double fps) {
    if (!g_fps_counter) return;
    char text[32];
    std::snprintf(text, sizeof text, "%.0f FPS", fps);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float s = std::max(16.0f, ImGui::GetIO().DisplaySize.y / 45.0f);
    ImVec2 at(s * 0.6f, s * 0.5f);
    dl->AddText(nullptr, s, ImVec2(at.x + 2, at.y + 2), IM_COL32(0, 0, 0, 200), text);
    dl->AddText(nullptr, s, at, IM_COL32(255, 255, 96, 255), text);
}

// Debug mode (run_debug.bat sets XBE_CAPTURE_DIR), at the top right:
// - a clock, minutes and seconds since the game started: the log's own clock (its lines start with the seconds), so a
//   time read off the screen finds its place in logs\gunvalkyrie.log
// - F3 captures the frame on screen, the renderer's draws, shaders, render targets and textures, into
//   capture\<time> beside the exe; F4 marks a moment, a numbered line in the log. Both are logged with the clock's time.
// - F5 turns automatic captures on and off: while on, pressing fire, boost or dash (QuickPad, as the game gets them)
//   captures three frames a fifth of a second apart, for a glitch too quick to press F3 for
// Drawn by ImGui after the game's frame, so none of it is in a capture.
std::atomic<bool> g_auto_capture{false};      // F5's automatic captures are on
std::atomic<bool> g_auto_capture_hit{false};  // QuickPad: fire, boost or dash was pressed with them on
namespace {

// 754.5 seconds as "12:34.5", an hour or more as "1:02:34.5"
void ClockText(double t, char* out, size_t n) {
    int tenths = int(t * 10);
    int h = tenths / 36000, m = tenths / 600 % 60, sec = tenths / 10 % 60, d = tenths % 10;
    if (h) std::snprintf(out, n, "%d:%02d:%02d.%d", h, m, sec, d);
    else std::snprintf(out, n, "%02d:%02d.%d", m, sec, d);
}

void ShadowText(ImDrawList* dl, float size, float right, float y, ImU32 colour, const char* text) {
    ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, 1e9f, 0, text);
    ImVec2 at(right - extent.x, y);
    dl->AddText(nullptr, size, ImVec2(at.x + 2, at.y + 2), IM_COL32(0, 0, 0, 200), text);
    dl->AddText(nullptr, size, at, colour, text);
}

}  // namespace

void DrawCaptureNotice() {
    static const bool debug = std::getenv("XBE_CAPTURE_DIR") != nullptr;
    static double noted_at = -100;  // ImGui's time of the last F3 or F4
    static char note[64];
    static int marks = 0;
    if (!debug) return;
    double now = ImGui::GetTime();
    char clock[32];
    ClockText(logx::Seconds(), clock, sizeof clock);
    bool alt = ImGui::GetIO().KeyAlt;  // Alt + F4 closes the window
    constexpr int kBurst = 3;             // captures for each press, with automatic captures on
    constexpr double kBurstGap = 0.2;     // seconds between them
    static int burst_left = 0, burst_done = 0;
    static double burst_next = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_F3, false)) {
        LOGR("debug: F3, frame captured at %s", clock);
        std::snprintf(note, sizeof note, "CAPTURED AT %s", clock);
        noted_at = now;
    } else if (!alt && ImGui::IsKeyPressed(ImGuiKey_F4, false)) {
        marks++;
        LOGR("debug: F4, mark %d at %s", marks, clock);
        std::snprintf(note, sizeof note, "MARK %d AT %s", marks, clock);
        noted_at = now;
    } else if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        bool on = !g_auto_capture;
        g_auto_capture = on;
        g_auto_capture_hit = false;
        burst_left = 0;
        LOGR("debug: F5, automatic captures %s at %s", on ? "on" : "off", clock);
        std::snprintf(note, sizeof note, "AUTO CAPTURE %s AT %s", on ? "ON" : "OFF", clock);
        noted_at = now;
    }
    // fire, boost or dash pressed: three captures, the first at once
    if (g_auto_capture_hit.exchange(false) && g_auto_capture && burst_left == 0) {
        burst_left = kBurst;
        burst_done = 0;
        burst_next = now;
    }
    if (burst_left > 0 && now >= burst_next && !gpu::g_capture) {
        gpu::g_capture = true;
        burst_left--;
        burst_done++;
        burst_next = now + kBurstGap;
        LOGR("debug: automatic capture %d of %d at %s", burst_done, kBurst, clock);
        std::snprintf(note, sizeof note, "AUTO CAPTURE %d/%d AT %s", burst_done, kBurst, clock);
        noted_at = now;
    }
    float s = std::max(16.0f, ImGui::GetIO().DisplaySize.y / 45.0f);
    float right = ImGui::GetIO().DisplaySize.x - s * 0.6f;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    bool noting = now - noted_at < 3.0;
    bool armed = g_auto_capture;
    ShadowText(dl, s, right, s * 0.5f,
               noting ? IM_COL32(96, 255, 96, 255) : armed ? IM_COL32(255, 176, 64, 255) : IM_COL32(255, 255, 255, 140),
               noting  ? note
               : armed ? "AUTO CAPTURE ON: FIRE, BOOST OR DASH  F5: OFF"
                       : "DEBUG MODE  F3: CAPTURE  F4: MARK  F5: AUTO CAPTURE");
    ShadowText(dl, s * 1.4f, right, s * 1.7f, IM_COL32(255, 255, 255, 230), clock);
}

}  // namespace gv
