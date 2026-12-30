#pragma once
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "app/game_info.h"

// the host side: window, settings
namespace app {

enum class DisplayMode : uint32_t { Fullscreen, Borderless, Windowed };
inline constexpr uint32_t kFpsCapRefresh = 1;  // fps_cap: the monitor's refresh rate
// aspect: as the game and the output suit (a widescreen TV on a 3:2 or wider output, for a game that draws 16:9),
// always a 4:3 TV (the frame between bars), or always a widescreen TV (a 4:3 game's frame stretched to 16:9)
inline constexpr uint32_t kAspectAuto = 0, kAspect4x3 = 1, kAspect16x9 = 2;
// Settings::cutscene_zoom, for a title that widens its 3D (gpu/screen_fit.h)
inline constexpr uint32_t kCutsceneOff = 0, kCutsceneFit = 1, kCutsceneFill = 2;

// what draws the frame
enum class Renderer : uint32_t { D3D11, D3D12, Vulkan };
inline const char* RendererName(Renderer r) {
    if (r == Renderer::D3D11) return "Direct3D 11";
    return r == Renderer::Vulkan ? "Vulkan" : "Direct3D 12";
}
Renderer DefaultRenderer();  // Vulkan on Wine and Proton, Direct3D 12 where it runs, else Direct3D 11

struct Settings {
    std::string monitor;  // a Monitor::device, empty for the primary
    DisplayMode display_mode = DisplayMode::Borderless;
    uint32_t width = 0, height = 0;  // 0 is the desktop mode
    uint32_t render_percent = 100;   // of the output height
    // 0 unlimited, kFpsCapRefresh the monitor's refresh rate
    uint32_t fps_cap = kGame.title_frame_rate ? kFpsCapRefresh : 60;
    uint32_t colour_blind = 0;       // 0 off, 1 protanopia, 2 deuteranopia, 3 tritanopia
    bool vsync = true;
    bool hdr_output = true;          // HDR10 on a display with Windows HDR on
    uint32_t msaa = 0;               // samples a pixel: 2, 4 or 8, 0 off
    uint32_t aniso = 0;              // 0 as the game asks
    Renderer renderer = DefaultRenderer();  // one that fails to start, or loses the GPU, gives way to the others
    uint32_t anti_aliasing = 0;      // over the finished frame: 0 off, 1 FXAA, 2 SMAA (gpu/aa.h)
    bool custom_textures = true;     // images in textures\replacement\ beside the exe replace the game's
    bool generated_textures = true;  // and those in textures\generated\, packs the game's own tools made on this PC
    bool native_texel_passes = true;  // a small target the title works out texel for texel from its own textures (its
                                      // ripples) kept at the console's size, else scaled with the rest
    bool precreate_pipelines = true;  // pipelines.list's pipelines made in the background at start (gpu/shader_warm.h),
                                      // else each when a draw first needs it, as before
    bool local_time = true;          // the console's clock set to this PC's time zone, as its owner would have it: titles
                                     // show local times (saves), else UTC, as before
    bool ui_bilinear = false;        // screen space draws (HUD, menus, text) read their textures filtered, not as the title asks
    bool dump_textures = false;      // each texture once into textures\dumps\ beside the exe
    uint32_t texture_dump_format = 0;  // 0 PNG, 1 DDS
    bool async_shaders = true;         // draws wait for new shaders and pipelines off the render thread
    bool pause_on_focus_loss = true;   // the game and its sound stop while the window is in the background
    uint32_t audio_output = 0;         // audio::kOutputAuto, Stereo, Surround or Mono
    bool console_distance = true;      // 3D voices fade with distance by the XDK library's curve and rolloff factors
                                       // (xdk/dsound.cpp DistanceLevel: XDK 4134's own curve), else the later libraries' curve
    bool console_reverb = true;        // the reverb's parameters from the title's own library conversion when its
                                       // config names it (xdk/dsound.cpp LibraryReverb), else worked out on the host
    bool sub_lowpass = true;           // on 5.1 the sub low-passed at 120 Hz as the console's Dolby Digital carried it
                                       // (audio/sub_filter.h), else full range
    bool console_voice = true;         // voice levels in the voice processor's 1/64 dB steps (xdk/dsound.cpp
                                       // SlotGain), else exact
    bool console_hrtf = true;          // mono 3D voices through the title's own HRTF filters (xdk/hrtf.h) and, for
                                       // XDK 4134, the azimuth alone; else both ears unfiltered
    uint32_t aspect = 0;               // kAspectAuto, kAspect4x3 or kAspect16x9: the TV the console reports (Widescreen)
    bool ultrawide = true;             // an output wider than 16:9 is filled (DisplayAspect), else 16:9 between bars
    bool frame_interpolation = true;  // GameInfo::logic_rate: frames drawn between the game's, up to the fps cap
    bool skip_unseen_pass = true;     // with it, the GPU leaves out each frame's first time through, never shown, when
                                      // nothing of it was read back (Direct3D 12). In the file as draw_unseen_pass,
                                      // the other way round
    uint32_t cutscene_zoom = kCutsceneFit;  // letterboxed cutscenes on a wide frame: zoomed to the console's width
                                            // between thinner bands (fit), to fill it, or as drawn (off)
    std::string join_ip;                   // co-op: a host past the LAN the system link search also asks
    std::string game_path;  // UTF-8: where the game is when not in assets (a folder or a disc image), chosen when
                            // FindGame found none (game_files.cpp)
};

Settings& Get();
void Load();
void Save();
void LogSettings();  // every setting, as the settings file has them
void LogSystem();    // the machine and the settings, at a run's start
void ApplyDisplay();  // any thread
struct Mode {
    uint32_t width, height;
};
Mode Desktop();
Mode Output();
Mode CachedOutput();  // Output, cheap enough to ask every frame
struct Monitor {
    std::string device;  // \\.\DISPLAY1
    int number;          // Windows' own number for it
    Mode desktop;
    bool primary;
};
std::vector<Monitor> Monitors();               // the connected ones in number order, never empty
void* FindMonitor(const std::string& device);  // HMONITOR, the primary for empty or an unplugged one
float RenderScale(uint32_t guest_height);
// the console reports a widescreen TV and the frame is shown 16:9, else 4:3 as on a 4:3 TV: by Settings::aspect, and
// on kAspectAuto when the output is 3:2 or wider and GameInfo::draws_widescreen
bool Widescreen();
// the shape the frame is shown in: 4:3, or on a widescreen output 16:9, or the output's own shape when it is wider
// and Settings::ultrawide is on
float DisplayAspect();
// GameInfo::widens_3d: how many times wider than 4:3 the title's 3D is drawn (DisplayAspect over 4:3), 1 at 4:3 or
// for any other title. Its screen space draws are kept 4:3 in the middle of the frame by the renderer.
float WidenFactor();
// any thread: the shape the frame is shown at, GameInfo::frame_aspect, else the console's 16:9 or 4:3
float FrameAspect();

std::filesystem::path ExeDir();
// the game (game_files.cpp): in assets, else at Settings::game_path, else where the player shows it (then kept in
// game_path); its folder and this executable's xbe, from the extracted files or a disc image (.iso), which it mounts
// as D:; false when the player gave up
struct GameFiles {
    std::filesystem::path dir;
    std::vector<uint8_t> xbe;
};
bool FindGame(GameFiles& game);
std::string Sha1(const std::vector<uint8_t>& data);  // lower case hex
// the recompiled code, <exe>.dll, built from the game in assets when missing or out of date (game_code.cpp) and
// loaded; false after telling the player why the game cannot start, or when they chose not to start it yet
bool PrepareGameCode(const GameFiles& game);
int Instance();  // --instance N on the command line, 0 without: a second copy on this PC for system link tests
void* Window();  // HWND
// boot splash: GameInfo::splash .bmp or .png beside the exe, up before the game window
bool OpenSplash();        // window thread, at launch; false without one, and the game window opens at once
void SplashFirstFrame();  // the game's first Swap: waits out the splash's minimum, then opens the game window
void CloseSplash();       // window thread
void OpenGameWindow(bool apply = true);  // any thread but the window thread's; returns once the window is up
// relaunched: the previous instance keeps its window up until this one has shown its first frames (handover.cpp)
bool StartHandover();   // window thread, at launch; true: the game window starts hidden
bool HandingOver();
void FinishHandover();  // any thread but the window thread's: opens the game window, lets the old instance go

// held around ImGui: the window thread's messages and the renderer's frame
std::recursive_mutex& UiLock();

// sleeps out the rest of the frame: for GameInfo::logic_rate, else the fps cap; the rate the title asks Direct3D for, 0
// when not known
void Pace(uint32_t title_rate = 0);
uint32_t TitleRate();  // that rate, 0 without GameInfo::title_frame_rate
// the game window's monitor's refresh rate, 0 when unreadable; any thread
uint32_t RefreshRate();
// the frames a second to show: the fps cap, the monitor's refresh rate for kFpsCapRefresh or no cap
uint32_t OutputRate();
void WaitForFocus();  // the title's thread, before a present: pause_on_focus_loss

}  // namespace app
