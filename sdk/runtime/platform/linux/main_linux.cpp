// Native Linux build: the host in place of app/main.cpp, app/splash.cpp and app/handover.cpp. An SDL3 window (Wayland
// or X11) that the Vulkan renderer draws into, its events on the main thread, frame pacing, crash logging. The game is
// described by app::kGame, whose window hook gets Win32 messages made of SDL's events.
#include <SDL3/SDL.h>
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include <windows.h>

#include "app/app.h"
#include "app/saves.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/capture.h"
#include "image_symbols.h"
#include "kernel/kernel.h"
#include "platform/linux/linux_host.h"
#include "xdk/sound_capture.h"

namespace dispatch {
uint32_t GuestFunctionAt(const void* pc);  // cpu/dispatch.cpp
}

namespace linuxhost {
namespace {
std::vector<std::string> g_args;
std::mutex g_restart_lock;
std::vector<std::string> g_restart;  // under g_restart_lock: the arguments to start again with once the game has closed
bool g_restarts = false;             // under g_restart_lock
}
const std::vector<std::string>& Args() { return g_args; }

std::filesystem::path Exe() {
    static const std::filesystem::path exe = [] {
        std::error_code ec;
        std::filesystem::path p = std::filesystem::read_symlink("/proc/self/exe", ec);
        return ec ? std::filesystem::path("/proc/self/exe") : p;
    }();
    return exe;
}

void CloseAndRestart(std::vector<std::string> args) {
    {
        std::lock_guard<std::mutex> l(g_restart_lock);
        g_restart = std::move(args);
        g_restarts = true;
    }
    Post(WM_CLOSE);
}

bool InitVideo() {
    if (SDL_WasInit(SDL_INIT_VIDEO)) return true;
    // its own Wayland where the desktop is, X11 in Steam's Game Mode, which has that for games
    if (!std::getenv("SDL_VIDEO_DRIVER") && std::getenv("WAYLAND_DISPLAY") && !std::getenv("GAMESCOPE_WAYLAND_DISPLAY"))
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_SCALE_TO_DISPLAY, "0");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        LOGE("no display: %s", SDL_GetError());
        return false;
    }
    // X11 takes the setup window's picture as it is, Wayland through SDL's renderer alone
    if (!std::strcmp(SDL_GetCurrentVideoDriver(), "x11")) SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    LOGR("Display: SDL through %s", SDL_GetCurrentVideoDriver());
    ListDisplays();
    return true;
}
}  // namespace linuxhost

namespace app {

namespace {

SDL_Window* g_window = nullptr;
Uint32 g_apply_event = 0, g_post_event = 0;
std::string g_monitor;  // the monitor setting the window was last placed by

// the signal, the guest's registers and stack, and the host's, into the log; then the default action, a core dump where
// the system keeps them
void Crash(int sig, siginfo_t* info, void* context) {
    static std::atomic<bool> once{false};
    if (once.exchange(true)) {
        signal(sig, SIG_DFL);
        return;
    }
    const void* pc = nullptr;
#ifdef __x86_64__
    pc = reinterpret_cast<const void*>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP]);
#endif
    char thread[16] = "";
    pthread_getname_np(pthread_self(), thread, sizeof thread);
    LOGE("crash: signal %d at %p on thread %s", sig, pc, thread);
    if (sig == SIGSEGV || sig == SIGBUS)
        LOGE("  access %p, guest %08llX", info->si_addr,
             static_cast<unsigned long long>(uintptr_t(info->si_addr) - uintptr_t(kernel::g_base)));
    if (uint32_t fn = dispatch::GuestFunctionAt(pc)) LOGE("  in guest function %08X", fn);
    if (kernel::Thread* t = kernel::Current(); t && t->ctx) kernel::LogGuestStack(*t->ctx, 256);
    void* frames[48];
    int n = backtrace(frames, 48);
    if (char** names = backtrace_symbols(frames, n)) {
        for (int i = 0; i < n; i++) LOGE("  %s", names[i]);
        std::free(names);
    }
    logx::Flush();
    signal(sig, SIG_DFL);
    raise(sig);  // taken as this returns
}

void DumpThreads() {
    // still set from the last F3: the title presents nothing, so no frame will take its state
    if (gpu::g_capture.exchange(true)) kernel::WriteState(gpu::CaptureFolder("hang_"));
    for (auto& t : kernel::Threads()) {
        if (!t->ctx) continue;
        LOGR("thread %X", t->id);
        kernel::LogGuestStack(*t->ctx, 32);
    }
}

// main thread: the window's monitor, size and full screen state from the settings
void ApplyNow() {
    std::string monitor;
    Settings s;
    {
        std::lock_guard lock(UiLock());
        s = Get();
    }
    SDL_DisplayID display = 0;
    if (s.monitor != g_monitor) {
        g_monitor = s.monitor;
        display = SDL_DisplayID(uintptr_t(FindMonitor(s.monitor)));
    }
    if (s.display_mode == DisplayMode::Windowed) {
        SDL_SetWindowFullscreen(g_window, false);
        SDL_SyncWindow(g_window);
        Mode out = Output();
        float density = linuxhost::View().density;
        int w = int(float(out.width) / density), h = int(float(out.height) / density);
        SDL_Rect room{};
        SDL_DisplayID on = display ? display : SDL_GetDisplayForWindow(g_window);
        // the desktop's size does not fit on it in a window
        if (SDL_GetDisplayUsableBounds(on, &room) && (w >= room.w || h >= room.h)) {
            float k = std::min(float(room.w) / float(w), float(room.h) / float(h)) * 0.9f;
            w = int(float(w) * k), h = int(float(h) * k);
        }
        SDL_SetWindowSize(g_window, w, h);
        int at = SDL_WINDOWPOS_CENTERED_DISPLAY(on);
        SDL_SetWindowPosition(g_window, at, at);
    } else {
        if (display) {
            SDL_SetWindowFullscreen(g_window, false);
            int at = SDL_WINDOWPOS_CENTERED_DISPLAY(display);
            SDL_SetWindowPosition(g_window, at, at);
            SDL_SyncWindow(g_window);
        }
        // a mode of its own for FULLSCREEN with a resolution, which the desktop may refuse (Wayland scales it), else the
        // desktop's
        SDL_DisplayMode mode{};
        bool own = false;
        SDL_DisplayID on = SDL_GetDisplayForWindow(g_window);
        Mode desktop = Desktop();
        if (s.display_mode == DisplayMode::Fullscreen && s.width && s.height &&
            (s.width != desktop.width || s.height != desktop.height))
            own = SDL_GetClosestFullscreenDisplayMode(on, int(s.width), int(s.height), 0, true, &mode);
        SDL_SetWindowFullscreenMode(g_window, own ? &mode : nullptr);
        SDL_SetWindowFullscreen(g_window, true);
    }
    SDL_SyncWindow(g_window);
    linuxhost::Refresh();
}

ImGuiKey UiKey(SDL_Scancode k) {
    if (k >= SDL_SCANCODE_A && k <= SDL_SCANCODE_Z) return ImGuiKey(ImGuiKey_A + (k - SDL_SCANCODE_A));
    if (k >= SDL_SCANCODE_1 && k <= SDL_SCANCODE_9) return ImGuiKey(ImGuiKey_1 + (k - SDL_SCANCODE_1));
    if (k >= SDL_SCANCODE_F1 && k <= SDL_SCANCODE_F12) return ImGuiKey(ImGuiKey_F1 + (k - SDL_SCANCODE_F1));
    if (k >= SDL_SCANCODE_KP_1 && k <= SDL_SCANCODE_KP_9) return ImGuiKey(ImGuiKey_Keypad1 + (k - SDL_SCANCODE_KP_1));
    switch (k) {
        case SDL_SCANCODE_0: return ImGuiKey_0;
        case SDL_SCANCODE_KP_0: return ImGuiKey_Keypad0;
        case SDL_SCANCODE_RETURN: return ImGuiKey_Enter;
        case SDL_SCANCODE_KP_ENTER: return ImGuiKey_KeypadEnter;
        case SDL_SCANCODE_ESCAPE: return ImGuiKey_Escape;
        case SDL_SCANCODE_BACKSPACE: return ImGuiKey_Backspace;
        case SDL_SCANCODE_TAB: return ImGuiKey_Tab;
        case SDL_SCANCODE_SPACE: return ImGuiKey_Space;
        case SDL_SCANCODE_INSERT: return ImGuiKey_Insert;
        case SDL_SCANCODE_DELETE: return ImGuiKey_Delete;
        case SDL_SCANCODE_HOME: return ImGuiKey_Home;
        case SDL_SCANCODE_END: return ImGuiKey_End;
        case SDL_SCANCODE_PAGEUP: return ImGuiKey_PageUp;
        case SDL_SCANCODE_PAGEDOWN: return ImGuiKey_PageDown;
        case SDL_SCANCODE_LEFT: return ImGuiKey_LeftArrow;
        case SDL_SCANCODE_RIGHT: return ImGuiKey_RightArrow;
        case SDL_SCANCODE_UP: return ImGuiKey_UpArrow;
        case SDL_SCANCODE_DOWN: return ImGuiKey_DownArrow;
        case SDL_SCANCODE_LSHIFT: return ImGuiKey_LeftShift;
        case SDL_SCANCODE_RSHIFT: return ImGuiKey_RightShift;
        case SDL_SCANCODE_LCTRL: return ImGuiKey_LeftCtrl;
        case SDL_SCANCODE_RCTRL: return ImGuiKey_RightCtrl;
        case SDL_SCANCODE_LALT: return ImGuiKey_LeftAlt;
        case SDL_SCANCODE_RALT: return ImGuiKey_RightAlt;
        default: return ImGuiKey_None;
    }
}

// ImGui's part of an event, in place of its Win32 backend's; in pixels, as the renderer draws
void ToUi(const SDL_Event& e) {
    std::lock_guard lock(UiLock());
    if (!ImGui::GetCurrentContext()) return;
    ImGuiIO& io = ImGui::GetIO();
    float d = linuxhost::View().density;
    switch (e.type) {
        case SDL_EVENT_MOUSE_MOTION: io.AddMousePosEvent(e.motion.x * d, e.motion.y * d); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); break;
        case SDL_EVENT_MOUSE_WHEEL: io.AddMouseWheelEvent(-e.wheel.x, e.wheel.y); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1
                    : e.button.button == SDL_BUTTON_MIDDLE ? 2 : e.button.button == SDL_BUTTON_X1 ? 3 : 4;
            io.AddMouseButtonEvent(b, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
            break;
        }
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            io.AddKeyEvent(ImGuiMod_Ctrl, (e.key.mod & SDL_KMOD_CTRL) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (e.key.mod & SDL_KMOD_SHIFT) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (e.key.mod & SDL_KMOD_ALT) != 0);
            if (ImGuiKey k = UiKey(e.key.scancode); k != ImGuiKey_None) io.AddKeyEvent(k, e.type == SDL_EVENT_KEY_DOWN);
            break;
        }
        case SDL_EVENT_WINDOW_FOCUS_GAINED: io.AddFocusEvent(true); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: io.AddFocusEvent(false); break;
        default: break;
    }
}

// a message to the game's window hook; true when it took it
bool ToGame(uint32_t msg, uintptr_t wp = 0, intptr_t lp = 0) {
    intptr_t result = 0;
    return kGame.message && kGame.message(g_window, msg, wp, lp, &result);
}

void KeyDown(const SDL_KeyboardEvent& k) {
    if (k.repeat) return;
    if (k.scancode == SDL_SCANCODE_F4 && (k.mod & SDL_KMOD_ALT)) {
        linuxhost::Post(WM_CLOSE);
    } else if (k.scancode == SDL_SCANCODE_F3) {
        DumpThreads();
    } else if (k.scancode == SDL_SCANCODE_F4 && dsound::g_toggle_capture) {
        dsound::g_toggle_capture();
        if (dsound::g_capture) kernel::WriteState(dsound::g_capture.Folder());
    }
}

// false ends the game
bool Handle(const SDL_Event& e) {
    ToUi(e);
    linuxhost::PadEvent(e);
    if (e.type == g_apply_event) {
        ApplyNow();
        return true;
    }
    if (e.type == g_post_event) return uint32_t(e.user.code) != WM_CLOSE && (ToGame(uint32_t(e.user.code)), true);
    if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) linuxhost::Refresh();
    if (e.type >= SDL_EVENT_DISPLAY_FIRST && e.type <= SDL_EVENT_DISPLAY_LAST) {
        linuxhost::ListDisplays();
        linuxhost::Refresh();
    }
    linuxhost::WindowView& view = linuxhost::View();
    float d = view.density;
    switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return false;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: ToGame(WM_ACTIVATE, WA_ACTIVE); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: ToGame(WM_ACTIVATE, WA_INACTIVE); break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: view.mouse_x = view.mouse_y = -1; break;
        case SDL_EVENT_KEY_DOWN: KeyDown(e.key); break;
        case SDL_EVENT_MOUSE_MOTION: {
            view.mouse_x = e.motion.x * d, view.mouse_y = e.motion.y * d;
            // whole counts, what is left over kept for the next
            static float x = 0, y = 0;
            x += e.motion.xrel, y += e.motion.yrel;
            int dx = int(x), dy = int(y);
            x -= float(dx), y -= float(dy);
            if (dx || dy) ToGame(WM_INPUT, 0, linuxhost::MotionParam(dx, dy));
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (e.button.button == SDL_BUTTON_LEFT) ToGame(WM_LBUTTONDOWN);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (int part = int(e.wheel.y * WHEEL_DELTA)) ToGame(WM_MOUSEWHEEL, uintptr_t(uint16_t(int16_t(part))) << 16);
            break;
        default: break;
    }
    return true;
}

}  // namespace

std::filesystem::path ExeDir() {
    static const std::filesystem::path dir = [] {
        std::filesystem::path p = linuxhost::Exe();
        return p.parent_path() == "/proc/self" ? std::filesystem::current_path() : p.parent_path();
    }();
    return dir;
}

int Instance() {
    static const int n = std::clamp(std::atoi(linuxhost::ArgAfter("--instance").c_str()), 0, 8);
    return n;
}

void* Window() { return g_window; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

void ApplyDisplay() {
    SDL_Event e{};
    e.type = g_apply_event;
    SDL_PushEvent(&e);
}

// the window shows from the start: no splash, and a relaunch is this same process again
bool OpenSplash() { return false; }
void SplashFirstFrame() {}
void CloseSplash() {}
void OpenGameWindow(bool) {}
bool StartHandover() { return false; }
bool HandingOver() { return false; }
void FinishHandover() {}

uint32_t OutputRate() {
    uint32_t cap = Get().fps_cap;
    if (cap == kFpsCapRefresh || cap == 0) {
        uint32_t refresh = RefreshRate();
        return refresh ? refresh : (cap ? 60 : 240);
    }
    return cap;
}

static std::atomic<uint32_t> g_title_rate{0};

uint32_t TitleRate() { return kGame.title_frame_rate ? g_title_rate.load() : 0; }

void Pace(uint32_t title_rate) {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    g_title_rate = title_rate;
    uint32_t cap = Get().fps_cap;
    if (cap == kFpsCapRefresh) cap = TitleRate() ? TitleRate() : RefreshRate();
    if (kGame.logic_rate) cap = kGame.logic_rate;
    auto now = clock::now();
    if (!cap) {
        next = now;
        return;
    }
    auto period = std::chrono::nanoseconds(1000000000ull / cap);
    next += period;
    if (next < now - period) next = now;
    // a sleep wakes within a tenth of a millisecond here
    constexpr auto kSpin = std::chrono::microseconds(200);
    if (next - now > kSpin) std::this_thread::sleep_until(next - kSpin);
    while (clock::now() < next) std::this_thread::yield();
}

}  // namespace app

namespace linuxhost {
void Post(uint32_t msg) {
    SDL_Event e{};
    e.type = app::g_post_event ? app::g_post_event : Uint32(SDL_EVENT_QUIT);
    e.user.code = Sint32(msg);
    SDL_PushEvent(&e);
}
}  // namespace linuxhost

namespace {
int Fail(const wchar_t* text) {
    MessageBoxW(nullptr, text, app::kGame.short_title, MB_ICONERROR);
    logx::Flush();
    return 1;
}
}  // namespace

int main(int argc, char** argv) {
    linuxhost::g_args.assign(argv + 1, argv + argc);
    // a stack of its own, so a guest thread that overran its one is still logged
    static char stack[256 << 10];
    stack_t alternate{stack, 0, sizeof stack};
    sigaltstack(&alternate, nullptr);
    struct sigaction action{};
    action.sa_sigaction = app::Crash;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) sigaction(sig, &action, nullptr);

    const std::string name = win32compat::Utf8(app::kGame.name);
    SDL_SetAppMetadata(name.c_str(), nullptr, name.c_str());
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

    bool relaunched = linuxhost::HasArg("--relaunched");
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    logx::Init((app::ExeDir() / "logs").string(), log, relaunched);
    app::Load();
    // the questions and windows before the game's want a display too
    if (!linuxhost::InitVideo()) return 1;
    if (app::kGame.init) app::kGame.init();
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else app::LogSystem();

    app::GameFiles game;
    if (!app::FindGame(game)) return 1;
    if (!app::PrepareGameCode(game)) return 1;

    app::g_apply_event = SDL_RegisterEvents(2);
    app::g_post_event = app::g_apply_event + 1;
    app::g_monitor = app::Get().monitor;
    std::string title = win32compat::Utf8(app::kGame.title);
    if (app::Instance()) title += " [" + std::to_string(app::Instance()) + "]";
    SDL_PropertiesID props = SDL_CreateProperties();
    int at = SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_DisplayID(uintptr_t(app::FindMonitor(app::g_monitor))));
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, title.c_str());
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, at);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, at);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 1280);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 720);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
                          SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    app::g_window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (!app::g_window) {
        LOGE("no window: %s", SDL_GetError());
        return Fail(L"The game window couldn't be opened. Make sure your graphics driver supports Vulkan.");
    }
    linuxhost::View().window = app::g_window;
    linuxhost::Refresh();
    app::ApplyNow();
    SDL_ShowWindow(app::g_window);
    SDL_SyncWindow(app::g_window);
    linuxhost::Refresh();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendPlatformName = "sdl3";

    input::Init();
    if (app::kGame.window) app::kGame.window(app::g_window);
    std::string hdd = app::kGame.hdd ? win32compat::Utf8(app::kGame.hdd) : "hdd";
    std::string saves = app::kGame.saves ? win32compat::Utf8(app::kGame.saves) : "saves";
    if (app::Instance() > 1) {
        hdd += std::to_string(app::Instance());
        saves += std::to_string(app::Instance());
    }
    const std::filesystem::path disk = app::ExeDir() / hdd;
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), disk.string(),
                      app::SavesDir(disk, app::ExeDir() / saves).string()))
        return Fail(L"The game couldn't start. See the logs folder for details.");

    for (bool running = true; running;) {
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 500)) {
            logx::Flush();
            continue;
        }
        do running = app::Handle(e);
        while (running && SDL_PollEvent(&e));
    }
    if (dsound::g_capture) dsound::g_toggle_capture();
    linuxhost::Relative(false);
    logx::Flush();
    {
        std::lock_guard<std::mutex> l(linuxhost::g_restart_lock);
        if (linuxhost::g_restarts) linuxhost::Restart(linuxhost::g_restart);
    }
    kernel::Shutdown(0);
}
