#pragma once
// Native Linux build: what the window's thread (the main one, which SDL keeps its windows and events to) shares with
// the others, and the pieces of the host that have no counterpart on Windows
#include <SDL3/SDL.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "app/app.h"

namespace linuxhost {

// the game window as the main thread last saw it; any thread reads it
struct WindowView {
    std::atomic<void*> window{nullptr};  // SDL_Window
    std::atomic<int> width{0}, height{0};    // in pixels
    std::atomic<int> desktop_w{0}, desktop_h{0};  // its display's, in pixels
    std::atomic<uint32_t> refresh{0};        // its display's, in hertz
    std::atomic<uint32_t> display{0};        // SDL_DisplayID
    std::atomic<bool> focused{false}, minimized{false}, shown{false};
    std::atomic<bool> had_focus{false};      // at any time so far
    std::atomic<float> density{1};           // pixels to a window coordinate
    std::atomic<float> mouse_x{-1}, mouse_y{-1};  // in the window, in pixels; negative outside
    // the display shows HDR for this window: its peak and SDR white in nits
    std::atomic<bool> hdr{false};
    std::atomic<float> hdr_peak{1000}, hdr_paper{203};
};
WindowView& View();
void Refresh();  // main thread: the window's state into View()

// the monitors and their modes, as the main thread listed them; any thread
struct Display {
    SDL_DisplayID id = 0;
    app::Monitor monitor;
    std::vector<app::Mode> modes;
};
std::vector<Display> Displays();
void ListDisplays();  // main thread, when they change

void Post(uint32_t msg);  // any thread: a Win32 message to the window (WM_CLOSE, or one of the game's own)
void Relative(bool on);   // any thread: the mouse held by the window, its movement alone reported (WM_INPUT)

// WM_INPUT's lparam holds the mouse's movement
inline intptr_t MotionParam(int dx, int dy) { return intptr_t((uint64_t(uint32_t(dx)) << 32) | uint32_t(dy)); }
inline void Motion(intptr_t lp, int& dx, int& dy) {
    dx = int(int32_t(uint64_t(lp) >> 32));
    dy = int(int32_t(uint32_t(uint64_t(lp))));
}

// ImGui's window side, in place of its Win32 one: the frame's size and time (render thread, UiLock held)
void UiNewFrame();

int VirtualKey(SDL_Scancode key);  // Win32's code for a key, 0 for one it is not asked about
void PadEvent(const SDL_Event& e);  // a controller plugged in or out, to core/input.cpp

// the small windows before the game's: a picture with alpha, no border, moved by whatever is not a button. Main thread
SDL_Window* OpenPanel(int w, int h, SDL_Window* over);
void ShowPicture(SDL_Window* window, const uint8_t* bgra, int w, int h);  // colours multiplied by their alpha
struct PanelEvents {
    std::function<void()> tick;               // about 15 times a second
    std::function<bool(int x, int y)> drag;   // moves the window from there; in pixels
    std::function<void(int x, int y)> click, move;
    std::function<void(int vk, bool repeat)> key;
    std::function<void()> close;
};
void RunPanel(SDL_Window* window, const PanelEvents& events, const std::function<bool()>& done);

const std::vector<std::string>& Args();  // the command line's, without the program
bool HasArg(const char* name);
std::string ArgAfter(const char* name);  // the one after it, empty without
// the program again from the start with these arguments; returns only when that fails
void Restart(std::vector<std::string> args);
void CloseAndRestart(std::vector<std::string> args);  // any thread: closes the game first
std::filesystem::path Exe();  // as it was at the start, though an update has since put another in its place
bool InitVideo();  // main thread: SDL's windows, once; false without a display

std::string OsName();
}  // namespace linuxhost
