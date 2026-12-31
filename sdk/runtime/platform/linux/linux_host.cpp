// Native Linux build: linux_host.h, and the monitors of app.h
#include "platform/linux/linux_host.h"

#include <imgui.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <utility>
#include <mutex>

#include <windows.h>

#include "core/input.h"
#include "core/log.h"

namespace linuxhost {

namespace {
std::string Title() { return win32compat::Utf8(app::kGame.title); }

std::mutex g_displays_lock;
std::vector<Display> g_displays;

app::Mode Pixels(const SDL_DisplayMode& m) {
    float d = m.pixel_density > 0 ? m.pixel_density : 1;
    return {uint32_t(float(m.w) * d + 0.5f), uint32_t(float(m.h) * d + 0.5f)};
}
}  // namespace

WindowView& View() {
    static WindowView v;
    return v;
}

void Refresh() {
    WindowView& v = View();
    SDL_Window* w = static_cast<SDL_Window*>(v.window.load());
    if (!w) return;
    int pw = 0, ph = 0;
    if (SDL_GetWindowSizeInPixels(w, &pw, &ph)) v.width = pw, v.height = ph;
    SDL_WindowFlags flags = SDL_GetWindowFlags(w);
    v.focused = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (v.focused) v.had_focus = true;
    v.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
    v.shown = (flags & SDL_WINDOW_HIDDEN) == 0;
    float density = SDL_GetWindowPixelDensity(w);
    v.density = density > 0 ? density : 1;
    SDL_DisplayID d = SDL_GetDisplayForWindow(w);
    if (!d) d = SDL_GetPrimaryDisplay();
    v.display = d;
    if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(d)) {
        app::Mode px = Pixels(*m);
        v.desktop_w = int(px.width), v.desktop_h = int(px.height);
    }
    const SDL_DisplayMode* now = SDL_GetCurrentDisplayMode(d);
    v.refresh = now && now->refresh_rate > 1 ? uint32_t(now->refresh_rate + 0.5f) : 0;
    // SDL counts SDR white in scRGB's units of 80 nits, and the headroom from there
    SDL_PropertiesID p = SDL_GetWindowProperties(w);
    bool hdr = SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false);
    float white = SDL_GetFloatProperty(p, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 1.0f) * 80;
    float room = SDL_GetFloatProperty(p, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1.0f);
    if (hdr && white > 0) v.hdr_paper = white;
    if (hdr && white > 0 && room > 1) v.hdr_peak = std::min(white * room, 10000.0f);
    v.hdr = hdr;
}

std::vector<Display> Displays() {
    std::lock_guard l(g_displays_lock);
    return g_displays;
}

void ListDisplays() {
    std::vector<Display> list;
    int n = 0;
    SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    if (SDL_DisplayID* ids = SDL_GetDisplays(&n)) {
        for (int i = 0; i < n; i++) {
            const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(ids[i]);
            if (!desktop) continue;
            Display d;
            d.id = ids[i];
            const char* name = SDL_GetDisplayName(ids[i]);
            d.monitor = {name ? name : "display " + std::to_string(i + 1), i + 1, Pixels(*desktop), ids[i] == primary};
            // two of the same monitor: told apart by their place in the list
            for (const Display& o : list)
                if (o.monitor.device == d.monitor.device) d.monitor.device += " #" + std::to_string(i + 1);
            int count = 0;
            if (SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(ids[i], &count)) {
                for (int m = 0; m < count; m++) d.modes.push_back(Pixels(*modes[m]));
                SDL_free(modes);
            }
            list.push_back(std::move(d));
        }
        SDL_free(ids);
    }
    std::lock_guard l(g_displays_lock);
    g_displays = std::move(list);
}

void Relative(bool on) {
    static std::atomic<bool> now{false};
    if (now.exchange(on) == on) return;
    SDL_RunOnMainThread(
        [](void* p) {
            if (SDL_Window* w = static_cast<SDL_Window*>(View().window.load())) SDL_SetWindowRelativeMouseMode(w, p != nullptr);
        },
        reinterpret_cast<void*>(uintptr_t(on)), false);
}

void UiNewFrame() {
    static auto last = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(View().width), float(View().height));
    io.DeltaTime = std::max(std::chrono::duration<float>(now - last).count(), 0.0001f);
    last = now;
}

int VirtualKey(SDL_Scancode k) {
    if (k >= SDL_SCANCODE_A && k <= SDL_SCANCODE_Z) return 'A' + (k - SDL_SCANCODE_A);
    if (k >= SDL_SCANCODE_1 && k <= SDL_SCANCODE_9) return '1' + (k - SDL_SCANCODE_1);
    if (k >= SDL_SCANCODE_F1 && k <= SDL_SCANCODE_F12) return VK_F1 + (k - SDL_SCANCODE_F1);
    switch (k) {
        case SDL_SCANCODE_0: return '0';
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: return VK_RETURN;
        case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
        case SDL_SCANCODE_BACKSPACE: return VK_BACK;
        case SDL_SCANCODE_TAB: return VK_TAB;
        case SDL_SCANCODE_SPACE: return VK_SPACE;
        case SDL_SCANCODE_DELETE: return VK_DELETE;
        case SDL_SCANCODE_LEFT: return VK_LEFT;
        case SDL_SCANCODE_UP: return VK_UP;
        case SDL_SCANCODE_RIGHT: return VK_RIGHT;
        case SDL_SCANCODE_DOWN: return VK_DOWN;
        default: return 0;
    }
}

void PadEvent(const SDL_Event& e) {
    if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED)
        input::DeviceEvent(e.gdevice.which, e.type == SDL_EVENT_GAMEPAD_ADDED);
}

SDL_Window* OpenPanel(int w, int h, SDL_Window* over) {
    // the sizes are pixels, a window's are its display's units
    float scale = 1;
    SDL_DisplayID d = over ? SDL_GetDisplayForWindow(over) : SDL_GetPrimaryDisplay();
    if (const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(d)) scale = m->pixel_density > 0 ? m->pixel_density : 1;
    SDL_Window* window = SDL_CreateWindow(Title().c_str(), int(float(w) / scale + 0.5f), int(float(h) / scale + 0.5f),
                                          SDL_WINDOW_BORDERLESS | SDL_WINDOW_TRANSPARENT | SDL_WINDOW_HIDDEN |
                                              SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!window) return nullptr;
    int x = SDL_WINDOWPOS_CENTERED_DISPLAY(d), y = x;
    if (over) SDL_GetWindowPosition(over, &x, &y);
    SDL_SetWindowPosition(window, x, y);
    return window;
}

void ShowPicture(SDL_Window* window, const uint8_t* bgra, int w, int h) {
    SDL_Surface* to = SDL_GetWindowSurface(window);
    SDL_Surface* from = to ? SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ARGB8888, const_cast<uint8_t*>(bgra), w * 4) : nullptr;
    if (!from) {
        static bool once = false;
        if (!std::exchange(once, true)) LOGE("the setup window can't be drawn: %s", SDL_GetError());
        return;
    }
    SDL_SetSurfaceBlendMode(from, SDL_BLENDMODE_NONE);
    if (to->w == w && to->h == h) SDL_BlitSurface(from, nullptr, to, nullptr);
    else SDL_BlitSurfaceScaled(from, nullptr, to, nullptr, SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(from);
    SDL_UpdateWindowSurface(window);
}

void RunPanel(SDL_Window* window, const PanelEvents& on, const std::function<bool()>& done) {
    SDL_WindowID id = SDL_GetWindowID(window);
    auto pixels = [&](float v) { return int(v * SDL_GetWindowPixelDensity(window)); };
    SDL_SetWindowHitTest(
        window,
        [](SDL_Window* w, const SDL_Point* at, void* p) {
            float s = SDL_GetWindowPixelDensity(w);
            bool drag = static_cast<const PanelEvents*>(p)->drag(int(float(at->x) * s), int(float(at->y) * s));
            return drag ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
        },
        const_cast<PanelEvents*>(&on));
    on.tick();
    SDL_ShowWindow(window);
    SDL_RaiseWindow(window);
    uint64_t next = SDL_GetTicks();
    while (!done()) {
        uint64_t now = SDL_GetTicks();
        if (now >= next) {
            next = now + 66;
            on.tick();
            continue;
        }
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, int(next - now))) continue;
        PadEvent(e);
        if (e.type == SDL_EVENT_QUIT) on.close();
        else if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == id) on.close();
        else if (e.type == SDL_EVENT_MOUSE_MOTION && e.motion.windowID == id) on.move(pixels(e.motion.x), pixels(e.motion.y));
        else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.windowID == id && e.button.button == SDL_BUTTON_LEFT)
            on.click(pixels(e.button.x), pixels(e.button.y));
        else if (e.type == SDL_EVENT_KEY_DOWN && e.key.windowID == id) {
            if (int vk = VirtualKey(e.key.scancode)) on.key(vk, e.key.repeat);
        }
    }
    SDL_SetWindowHitTest(window, nullptr, nullptr);
}

std::string ArgAfter(const char* name) {
    const std::vector<std::string>& a = Args();
    for (size_t i = 0; i + 1 < a.size(); i++)
        if (a[i] == name) return a[i + 1];
    return {};
}

bool HasArg(const char* name) {
    const std::vector<std::string>& a = Args();
    return std::find(a.begin(), a.end(), name) != a.end();
}

void Restart(std::vector<std::string> args) {
    logx::Flush();
    std::error_code ec;
    std::string self = std::filesystem::read_symlink("/proc/self/exe", ec).string();
    if (self.empty()) self = "/proc/self/exe";
    args.insert(args.begin(), self);
    std::vector<char*> argv;
    for (std::string& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    execv(self.c_str(), argv.data());
    LOGE("the game could not start itself again (%s)", std::strerror(errno));
    logx::Flush();
}

}  // namespace linuxhost

namespace app {

Mode Desktop() {
    linuxhost::WindowView& v = linuxhost::View();
    if (v.desktop_w > 0 && v.desktop_h > 0) return {uint32_t(v.desktop_w), uint32_t(v.desktop_h)};
    for (const linuxhost::Display& d : linuxhost::Displays())
        if (d.monitor.primary) return d.monitor.desktop;
    return {1920, 1080};
}

std::vector<Monitor> Monitors() {
    std::vector<Monitor> list;
    for (const linuxhost::Display& d : linuxhost::Displays()) list.push_back(d.monitor);
    if (list.empty()) list.push_back({"", 1, Desktop(), true});
    return list;
}

// SDL's display
void* FindMonitor(const std::string& device) {
    void* primary = nullptr;
    for (const linuxhost::Display& d : linuxhost::Displays()) {
        void* id = reinterpret_cast<void*>(uintptr_t(d.id));
        if (!device.empty() && d.monitor.device == device) return id;
        if (d.monitor.primary) primary = id;
    }
    return primary;
}

uint32_t RefreshRate() { return linuxhost::View().refresh; }

}  // namespace app
