#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace input {
struct Pad;
}

namespace app {

// what the game repo defines once
struct Option {  // a setting in the settings file, flag or value
    const char* key;
    bool* flag;
    uint32_t* value;
};

// what the window that prepares the game's code shows (app/game_code.cpp)
struct ProgressView {
    std::wstring heading, status, left, right;  // the step, the share done and the time left
    float fraction = 0;
    int stage = 0;       // changes with the step
    bool ready = false;  // done: Start, Exit and a box to tick
    std::wstring tick_text;
    bool ticked = false;
};
enum class WindowHit { Drag, Close, Minimise, Start, Exit, Tick };
// a look of the game's own for that window, which is then a borderless layered one of the size it asks for, and for
// the questions it asks
struct WindowStyle {
    void (*size)(uint32_t dpi, int& w, int& h);
    void (*paint)(void* hwnd, const ProgressView& view);  // about 15 times a second
    WindowHit (*hit)(void* hwnd, int x, int y, const ProgressView& view);  // client coordinates
    void (*close)(void* hwnd);                            // the window is gone
    int (*message)(void* owner, const wchar_t* text, uint32_t flags);  // as MessageBoxW, MB_OK or MB_YESNO
};
struct GameInfo {
    const wchar_t* title;        // window and splash
    const wchar_t* short_title;  // message boxes
    const wchar_t* name;         // window classes, crash dumps, handover event
    const char* log;             // log prefix
    const char* settings;        // settings file beside the exe
    const wchar_t* splash;       // .bmp or .png beside the exe
    const wchar_t* missing;      // message when neither the game files nor a disc image are found
    std::vector<std::pair<const char*, const char*>> images;  // xbe file name, executable name
    std::vector<Option> options;
    // the settings file's toml::table, for what options cannot hold
    void (*load)(const void* table);
    void (*save)(void* table);
    void (*init)();                // after the settings load, before the window and boot
    void (*loaded)();              // image in memory, before its entry runs
    void (*window)(void* hwnd);    // the game window is up, before boot
    // window thread, each message after ImGui's; true returns result instead of the host's handling
    bool (*message)(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t* result);
    void (*ui)(double fps);        // each frame inside the ImGui frame, UiLock held
    void (*pad)(int port, input::Pad& pad);  // a polled pad before the game gets it
    void (*rumble)(int port, uint16_t& left, uint16_t& right);
    // xbe file name, SHA-1: other releases the executable runs, each from its own [xbe] named config
    std::vector<std::pair<const char*, const char*>> releases;
    // the game draws a 16:9 picture when the console reports a widescreen TV; false for a 4:3 only game, which
    // kAspectAuto shows 4:3 between bars instead of stretched
    bool draws_widescreen = true;
    // a 4:3 only game whose port widens its 3D itself on a wider display (Hor+, its own hooks, by WidenFactor): the
    // frame is shown in the display's shape and the renderer keeps the title's screen space draws (its HUD, menus
    // and text, made for 640 x 480) 4:3 in the middle, but for passes over the whole screen (fades, screen effects)
    bool widens_3d = false;
    // the rows of 480 each bar of its letterboxed cutscenes covers, when known (gpu/screen_fit.h); 0 for not
    float letterbox_rows = 0;
    // a game whose logic takes a step a frame (it speeds up with the frame rate): its frames are paced at this rate
    // whatever the fps cap, and with Settings::frame_interpolation the renderer draws frames between them up to the
    // cap (gpu/render_thread.cpp); 0 paces by the fps cap
    uint32_t logic_rate = 0;
    float (*frame_aspect)();  // any thread: a wider shape the title draws for, null for the console's
    // render thread: a 3x3 matrix on the shown frame's linear colour, false for none; null for the colour blind setting
    bool (*frame_colour)(float m[9]);
    uint32_t (*language)();  // the console's language, an XC_LANGUAGE id, null for English
    const wchar_t* release = nullptr;  // the game's release this build is made from, named when another is found
    const WindowStyle* windows = nullptr;  // null for the runtime's own plain window
    const wchar_t* hdd = nullptr;          // hard disk folder beside the exe, null for "hdd"
    const wchar_t* saves = nullptr;        // and its drive E, the player's saves (app/saves.h), null for "saves"
    // the refresh rate cap is the rate the title asks Direct3D for, its speed isn't proven above it (logic_rate goes before)
    bool title_frame_rate = false;
};
extern const GameInfo kGame;

}  // namespace app
