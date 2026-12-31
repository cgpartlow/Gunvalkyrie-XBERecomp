// tool_window.h: the windows themselves. The panel is ImGui draw lists as the quick menu's, but there is no renderer
// yet (the game's window opens after these), so they are drawn on the CPU here into a picture with alpha, which
// UpdateLayeredWindow puts on the desktop, as the splash does. What stays the same is drawn once and kept, so a frame
// costs little beside the compilers these windows wait for.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef _WIN32
#include <windowsx.h>
#else
#include "platform/linux/linux_host.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <type_traits>
#include <utility>

#include "app/app.h"
#include "common/tool_window.h"
#include "common/ui_font.h"
#include "core/input.h"
#include "imgui.h"

namespace gv {

namespace {

// a picture, blue green red alpha, the colours already multiplied by the alpha
struct Picture {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};

struct Shown {  // one window's
    Picture still;
    std::string still_key;
};

std::mutex g_lock;  // the drawing below, ImGui's current context and what tool_panel.cpp moves: the upscaler's messages
                    // come from its worker thread while its window goes on painting
ImGuiContext* g_context = nullptr;
std::map<HWND, Shown> g_shown;
std::chrono::steady_clock::time_point g_last;
HWND g_staying = nullptr;  // kToolStay's, on the thread that asked
RECT g_place{};  // where the last panel stood: the next one opens there, wherever it was moved to

// one draw list over a picture: ImGui's triangles, each vertex with a colour and a place in the atlas (letters, soft line
// edges and a white corner, all white with alpha, and the pictures of ui_art.h). T is float for the still part, whose
// many faint layers would band in bytes, and bytes for the rest. Places are in 256ths of a pixel, whole numbers whose products a double holds
// exactly, so no pixel falls between two triangles that share an edge.
template <typename T>
void Raster(const ImDrawList& dl, T* px, int w, int h, const uint8_t* atlas, int aw, int ah) {
    // red green blue alpha there, 0 to 1
    auto sample = [&](float u, float v, float* out) {
        float x = u * float(aw) - 0.5f, y = v * float(ah) - 0.5f;
        int x0 = int(std::floor(x)), y0 = int(std::floor(y));
        float fx = x - float(x0), fy = y - float(y0);
        auto at = [&](int ax, int ay) {
            return atlas + (size_t(std::clamp(ay, 0, ah - 1)) * size_t(aw) + size_t(std::clamp(ax, 0, aw - 1))) * 4;
        };
        const uint8_t *a = at(x0, y0), *b = at(x0 + 1, y0), *c = at(x0, y0 + 1), *d = at(x0 + 1, y0 + 1);
        for (int ch = 0; ch < 4; ch++)
            out[ch] = ((float(a[ch]) * (1 - fx) + float(b[ch]) * fx) * (1 - fy) + (float(c[ch]) * (1 - fx) + float(d[ch]) * fx) * fy) / 255.0f;
    };
    struct At {
        double x, y;
    };
    auto snap = [](ImVec2 p) { return At{std::floor(double(p.x) * 256 + 0.5), std::floor(double(p.y) * 256 + 0.5)}; };
    auto area = [](At a, At b, double x, double y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
    for (const ImDrawCmd& cmd : dl.CmdBuffer) {
        for (unsigned e = 0; e + 2 < cmd.ElemCount; e += 3) {
            const ImDrawVert* v[3];
            for (unsigned k = 0; k < 3; k++) v[k] = &dl.VtxBuffer[int(cmd.VtxOffset + dl.IdxBuffer[int(cmd.IdxOffset + e + k)])];
            At a = snap(v[0]->pos), b = snap(v[1]->pos), c = snap(v[2]->pos);
            double full = area(a, b, c.x, c.y);
            if (full == 0) continue;
            if (full < 0) std::swap(v[1], v[2]), std::swap(b, c), full = -full;
            int x0 = int(std::floor(std::max({0.0, double(cmd.ClipRect.x), std::min({a.x, b.x, c.x}) / 256})));
            int y0 = int(std::floor(std::max({0.0, double(cmd.ClipRect.y), std::min({a.y, b.y, c.y}) / 256})));
            int x1 = int(std::ceil(std::min({double(w), double(cmd.ClipRect.z), std::max({a.x, b.x, c.x}) / 256})));
            int y1 = int(std::ceil(std::min({double(h), double(cmd.ClipRect.w), std::max({a.y, b.y, c.y}) / 256})));
            // a pixel on an edge two triangles share is drawn by one of them
            auto takes = [](At p, At q) { return q.y < p.y || (q.y == p.y && q.x > p.x); };
            bool ta = takes(b, c), tb = takes(c, a), tc = takes(a, b);
            bool flat_uv = v[0]->uv.x == v[1]->uv.x && v[0]->uv.y == v[1]->uv.y && v[0]->uv.x == v[2]->uv.x &&
                           v[0]->uv.y == v[2]->uv.y;
            float texel[4] = {1, 1, 1, 1};
            if (flat_uv) sample(v[0]->uv.x, v[0]->uv.y, texel);
            float col[3][4];
            for (int k = 0; k < 3; k++)
                for (int ch = 0; ch < 4; ch++) col[k][ch] = float((v[k]->col >> (8 * ch)) & 0xFF);
            // letters, lines and glows are one colour all over
            bool one = v[0]->col == v[1]->col && v[0]->col == v[2]->col;
            float solid[4];
            for (int ch = 0; ch < 4; ch++) solid[ch] = float((v[0]->col >> (8 * ch)) & 0xFF);
            if ((one && solid[3] == 0) || texel[3] <= 0) continue;
            double step_a = (b.y - c.y) * 256, step_b = (c.y - a.y) * 256, step_c = (a.y - b.y) * 256, share = 1 / full;
            for (int y = y0; y < y1; y++) {
                double py = y * 256.0 + 128, start = x0 * 256.0 + 128;
                double ea = area(b, c, start, py), eb = area(c, a, start, py), ec = area(a, b, start, py);
                // only the part of the row the triangle can reach: thin ones, as lightning is made of, cross few pixels
                // of the box around them
                double lo = 0, hi = double(x1 - x0);
                for (auto [at, step] : {std::pair{ea, step_a}, std::pair{eb, step_b}, std::pair{ec, step_c}}) {
                    if (step > 0) lo = std::max(lo, -at / step - 1);
                    else if (step < 0) hi = std::min(hi, -at / step + 2);
                    else if (at < 0) hi = -1;
                }
                if (hi <= lo) continue;
                int from = x0 + int(lo), to = std::min(x1, x0 + int(hi) + 1);
                T* out = px + (size_t(y) * size_t(w) + size_t(from)) * 4;
                for (int x = from; x < to; x++, out += 4) {
                    double la = ea + step_a * (x - x0), lb = eb + step_b * (x - x0), lc = ec + step_c * (x - x0);
                    if (la < 0 || lb < 0 || lc < 0 || (la == 0 && !ta) || (lb == 0 && !tb) || (lc == 0 && !tc)) continue;
                    float wa = float(la * share), wb = float(lb * share), wc = float(lc * share);
                    float alpha = (one ? solid[3] : wa * col[0][3] + wb * col[1][3] + wc * col[2][3]) * (1 / 255.0f);
                    if (!flat_uv)
                        sample(wa * v[0]->uv.x + wb * v[1]->uv.x + wc * v[2]->uv.x,
                               wa * v[0]->uv.y + wb * v[1]->uv.y + wc * v[2]->uv.y, texel);
                    alpha *= texel[3];
                    if (alpha <= 0) continue;
                    float keep = 1 - alpha, half = std::is_same_v<T, float> ? 0.0f : 0.5f;
                    for (int ch = 0; ch < 3; ch++) {  // red green blue in, blue green red out
                        float s = (one ? solid[ch] : wa * col[0][ch] + wb * col[1][ch] + wc * col[2][ch]) * texel[ch];
                        out[2 - ch] = T(std::min(255.0f, s * alpha + float(out[2 - ch]) * keep + half));
                    }
                    out[3] = T(std::min(255.0f, 255 * alpha + float(out[3]) * keep + half));
                }
            }
        }
    }
}

// the plate in a window w x h pixels
skin::Box PlateIn(int w, int h, float u) {
    float m = std::floor(u * kToolMargin);
    return {m, m, float(w) - m, float(h) - m};
}

// the panel's picture, drawn under g_lock with a context of its own current
void Draw(Shown& shown, const ToolPanel& panel, int w, int h, float u, Picture& out) {
    ImGuiContext* before = ImGui::GetCurrentContext();
    if (!g_context) {
        g_context = ImGui::CreateContext();
        ImGui::SetCurrentContext(g_context);
        ImGui::GetIO().IniFilename = nullptr;
        LoadUiFont(0, u);
        g_last = std::chrono::steady_clock::now();
    }
    ImGui::SetCurrentContext(g_context);
    ImGuiIO& io = ImGui::GetIO();
    uint8_t* atlas = nullptr;
    int aw = 0, ah = 0;
    io.Fonts->GetTexDataAsRGBA32(&atlas, &aw, &ah);
    auto now = std::chrono::steady_clock::now();
    io.DeltaTime = std::clamp(std::chrono::duration<float>(now - g_last).count(), 0.001f, 0.2f);
    g_last = now;
    io.DisplaySize = ImVec2(float(w), float(h));
    ImGui::NewFrame();
    auto list = [&](void (*draw)(ImDrawList*, const ToolPanel&, const skin::Box&, float)) {
        auto dl = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData());
        dl->_ResetForNewFrame();
        dl->PushTextureID(io.Fonts->TexID);
        dl->PushClipRect(ImVec2(0, 0), io.DisplaySize);
        draw(dl.get(), panel, PlateIn(w, h, u), u);
        return dl;
    };
    std::string key = std::to_string(w) + "x" + std::to_string(h) + (panel.bar ? "bar" : "") + panel.heading + "\n" + panel.text;
    size_t bytes = size_t(w) * size_t(h) * 4;
    if (shown.still_key != key) {
        std::vector<float> soft(bytes, 0.0f);
        Raster(*list(DrawToolStill), soft.data(), w, h, atlas, aw, ah);
        shown.still.px.resize(bytes);
        for (size_t i = 0; i < bytes; i++) shown.still.px[i] = uint8_t(std::min(255.0f, soft[i] + 0.5f));
        shown.still_key = key;
    }
    out.w = w, out.h = h, out.px = shown.still.px;
    Raster(*list(DrawToolLive), out.px.data(), w, h, atlas, aw, ah);
    ImGui::EndFrame();
    ImGui::SetCurrentContext(before);
}

#ifndef _WIN32
POINT g_mouse{-1, -1};  // over the window the panel is in
SDL_Window* Sdl(HWND hwnd) { return static_cast<SDL_Window*>(hwnd); }
bool GetCursorPos(POINT* at) { return *at = g_mouse, true; }
bool ScreenToClient(HWND, POINT*) { return true; }

void PaintPanel(HWND hwnd, const ToolPanel& panel, float u) {
    RECT client;
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    Picture p;
    {
        std::lock_guard<std::mutex> l(g_lock);
        Draw(g_shown[hwnd], panel, client.right, client.bottom, u, p);
    }
    linuxhost::ShowPicture(Sdl(hwnd), p.px.data(), p.w, p.h);
}
#else
void Present(HWND hwnd, const Picture& p) {
    HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(p.w), -LONG(p.h), 1, 32, BI_RGB};
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap && bits) {
        std::memcpy(bits, p.px.data(), p.px.size());
        HGDIOBJ old = SelectObject(memory, bitmap);
        SIZE size{p.w, p.h};
        POINT from{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd, screen, nullptr, &size, memory, &from, 0, &blend, ULW_ALPHA);
        SelectObject(memory, old);
    }
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}

void PaintPanel(HWND hwnd, const ToolPanel& panel, float u) {
    RECT client;
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0 || IsIconic(hwnd)) return;
    Picture p;
    if (!IsWindowEnabled(hwnd)) {  // a question stands in its place meanwhile (ToolMessage): one panel at a time
        p.w = client.right, p.h = client.bottom;
        p.px.assign(size_t(p.w) * size_t(p.h) * 4, 0);
    } else {
        std::lock_guard<std::mutex> l(g_lock);
        GetWindowRect(hwnd, &g_place);
        Draw(g_shown[hwnd], panel, client.right, client.bottom, u, p);
    }
    Present(hwnd, p);
}
#endif

void Forget(HWND hwnd) {
    std::lock_guard<std::mutex> l(g_lock);
    g_shown.erase(hwnd);
    if (!g_shown.empty() || !g_context) return;
    // the game's own context comes next, with fonts of its own
    ImGuiContext* before = ImGui::GetCurrentContext();
    ImGui::DestroyContext(g_context);
    ImGui::SetCurrentContext(before);
    g_context = nullptr;
}

#ifndef _WIN32
std::string Utf8(const std::wstring& s) { return win32compat::Utf8(s.c_str()); }
#else
std::string Utf8(const std::wstring& s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(std::max(0, n)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}
#endif

float UnitFor(uint32_t dpi) { return 7.2f * float(dpi ? dpi : 96) / 96.0f; }
float UnitOf(HWND hwnd) {  // from the window's own size, as it was made for its monitor
    RECT client;
    GetClientRect(hwnd, &client);
    return float(client.right) / kToolWidth;
}

// ---- the progress windows (app::WindowStyle) ----

ToolPanel PanelOf(const app::ProgressView& v) {
    ToolPanel p;
    p.heading = Utf8(v.heading);
    p.status = Utf8(v.status);
    p.left = Utf8(v.left);
    p.right = Utf8(v.right);
    p.fraction = v.fraction;
    p.stage = v.stage;
    if (v.ready) {
        p.buttons = {"START (A)", "EXIT (B)"};
        p.tick_text = Utf8(v.tick_text);
        p.ticked = v.ticked;
    }
    return p;
}

void ProgressSize(uint32_t dpi, int& w, int& h) {
    float u = UnitFor(dpi);
    w = int(kToolWidth * u + 0.5f);
    h = int(kToolHeight * u + 0.5f);
}

app::WindowHit HitProgress(void* window, int x, int y, const app::ProgressView& v) {
    HWND hwnd = static_cast<HWND>(window);
    RECT client;
    GetClientRect(hwnd, &client);
    float u = UnitOf(hwnd);
    ToolPlaces at = ToolLayout(PanelOf(v), PlateIn(client.right, client.bottom, u), u);
    float fx = float(x), fy = float(y);
    if (at.close.Has(fx, fy)) return app::WindowHit::Close;
    if (at.minimise.Has(fx, fy)) return app::WindowHit::Minimise;
    if (at.tick.Has(fx, fy)) return app::WindowHit::Tick;
    if (at.buttons.size() == 2 && at.buttons[0].Has(fx, fy)) return app::WindowHit::Start;
    if (at.buttons.size() == 2 && at.buttons[1].Has(fx, fy)) return app::WindowHit::Exit;
    return app::WindowHit::Drag;
}

void PaintProgress(void* window, const app::ProgressView& v) {
    HWND hwnd = static_cast<HWND>(window);
    ToolPanel p = PanelOf(v);
    POINT at;
    if (v.ready && GetCursorPos(&at) && ScreenToClient(hwnd, &at) &&
        HitProgress(window, at.x, at.y, v) == app::WindowHit::Exit)
        p.lit = 1;
    PaintPanel(hwnd, p, UnitOf(hwnd));
}

void CloseProgress(void* window) { Forget(static_cast<HWND>(window)); }

#ifdef _WIN32  // the rest of the window's own; Linux's are at the end
// where the last panel stood, or the screen before there was one
RECT LastPlace() {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_place.right > g_place.left) return g_place;
    return {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
}

// the next window is up: the question it follows can go
void Replace() {
    HWND old = std::exchange(g_staying, nullptr);
    if (!old) return;
    DestroyWindow(old);
    Forget(old);
}

// ---- the questions and messages ----

struct Message {
    ToolPanel panel;
    float u = 7.2f;
    bool question = false, done = false;
    int answer = 0;
    uint16_t held = 0xFFFF;  // the controller's buttons down at the last look: what is held as it opens is not a press
};

int ButtonAt(HWND hwnd, const Message& m, LPARAM lp) {
    RECT client;
    GetClientRect(hwnd, &client);
    ToolPlaces at = ToolLayout(m.panel, PlateIn(client.right, client.bottom, m.u), m.u);
    for (size_t i = 0; i < at.buttons.size(); i++)
        if (at.buttons[i].Has(float(GET_X_LPARAM(lp)), float(GET_Y_LPARAM(lp)))) return int(i);
    return -1;
}

LRESULT CALLBACK MessageProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Message* m = reinterpret_cast<Message*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!m) return DefWindowProcW(hwnd, msg, wp, lp);
    auto press = [&](int button) {
        m->answer = m->question ? (button == 0 ? IDYES : IDNO) : IDOK;
        m->done = true;
    };
    switch (msg) {
        case WM_TIMER: {
            PaintPanel(hwnd, m->panel, m->u);
            // a controller's A presses the lit button, B is NO (0x1000 and 0x2000, core/input.h)
            uint16_t now = input::HeldOnAnyController(), pressed = now & ~m->held;
            m->held = now;
            if (pressed & 0x1000) press(m->panel.lit);
            else if (pressed & 0x2000) press(1);
            return 0;
        }
        case WM_NCHITTEST: {
            POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &at);
            return ButtonAt(hwnd, *m, MAKELPARAM(at.x, at.y)) >= 0 ? HTCLIENT : HTCAPTION;
        }
        case WM_MOUSEMOVE:
            if (int b = ButtonAt(hwnd, *m, lp); b >= 0) m->panel.lit = b;
            return 0;
        case WM_LBUTTONUP:
            if (int b = ButtonAt(hwnd, *m, lp); b >= 0) press(b);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_TAB || wp == VK_UP || wp == VK_DOWN) {
                if (m->question) m->panel.lit ^= 1;
            } else if (wp == VK_RETURN || wp == VK_SPACE) {
                if (!(lp & (1 << 30))) press(m->panel.lit);  // a new press, not the one that opened this, still held
            } else if (wp == VK_ESCAPE) {
                press(1);
            } else if (m->question && (wp == 'Y' || wp == 'N')) {
                press(wp == 'Y' ? 0 : 1);
            }
            return 0;
        case WM_CLOSE:
            press(1);
            return 0;
        case WM_DESTROY:  // its owner went (the work it asked about ended meanwhile) and took it along
            m->done = true;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
#endif

}  // namespace

std::wstring TimeLeftText(int64_t seconds) {
    int64_t minutes = (seconds + 30) / 60;
    if (minutes < 1) return L"Less than a minute left";
    return L"About " + std::to_wstring(minutes) + (minutes == 1 ? L" minute left" : L" minutes left");
}

const app::WindowStyle kToolWindows = {ProgressSize, PaintProgress, HitProgress, CloseProgress, ToolMessage};

#ifdef _WIN32
int ToolMessage(void* owner_window, const wchar_t* text, uint32_t flags) {
    HWND owner = static_cast<HWND>(owner_window);
    HINSTANCE inst = GetModuleHandleW(nullptr);
    std::wstring class_name = std::wstring(app::kGame.name) + L"Message";
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = MessageProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    wc.lpszClassName = class_name.c_str();
    RegisterClassExW(&wc);  // fails harmlessly when it is there already

    Message m;
    m.question = (flags & MB_TYPEMASK) == MB_YESNO;
    m.answer = m.question ? IDNO : IDOK;
    m.panel.bar = false;
    m.panel.buttons = m.question ? std::vector<std::string>{"YES", "NO"} : std::vector<std::string>{"OK"};
    m.u = UnitFor(owner ? GetDpiForWindow(owner) : GetDpiForSystem());
    m.panel.text = Utf8(text);
    int w = int(kToolWidth * m.u + 0.5f), h = int(kToolHeight * m.u + 0.5f);
    // over the middle of its owner, or where the last one was, and all of it on that monitor
    RECT over = LastPlace();
    if (owner && !IsIconic(owner)) GetWindowRect(owner, &over);
    int x = (over.left + over.right - w) / 2, y = (over.top + over.bottom - h) / 2;
    MONITORINFO monitor{sizeof monitor};
    if (GetMonitorInfoW(MonitorFromRect(&over, MONITOR_DEFAULTTONEAREST), &monitor)) {
        x = std::max<int>(monitor.rcWork.left, std::min<int>(x, monitor.rcWork.right - w));
        y = std::max<int>(monitor.rcWork.top, std::min<int>(y, monitor.rcWork.bottom - h));
    }
    HWND hwnd = CreateWindowExW(WS_EX_LAYERED | (owner ? 0 : WS_EX_APPWINDOW), class_name.c_str(), app::kGame.title,
                                WS_POPUP | WS_SYSMENU, x, y, w, h, owner, nullptr, inst, nullptr);
    if (!hwnd) return MessageBoxW(owner, text, app::kGame.title, flags & ~kToolStay);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(&m));
    if (owner) EnableWindow(owner, FALSE);
    PaintPanel(hwnd, m.panel, m.u);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    if (!owner) Replace();
    if (owner) SendMessageW(owner, WM_TIMER, 1, 0);  // it paints itself away now, not at its next tick
    if (flags & MB_ICONMASK) MessageBeep(flags & MB_ICONMASK);
    SetTimer(hwnd, 1, 66, nullptr);
    MSG msg;
    while (!m.done) {
        BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got <= 0) {  // the program is closing: the loop outside needs to see it too
            if (got == 0) PostQuitMessage(int(msg.wParam));
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(hwnd, 1);
    if (owner) {  // before this one goes, or another program's window comes to the front
        EnableWindow(owner, TRUE);
        SendMessageW(owner, WM_TIMER, 1, 0);
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    if ((flags & kToolStay) && !owner && m.answer == IDYES && IsWindow(hwnd)) {
        g_staying = hwnd;
        return m.answer;
    }
    DestroyWindow(hwnd);
    if (owner) SetForegroundWindow(owner);
    Forget(hwnd);
    return m.answer;
}

namespace {
constexpr UINT kJobDone = WM_APP + 1;
struct Running {
    const std::function<app::ProgressView()>* view;
    const std::function<void(void*)>* close;
};

LRESULT CALLBACK JobProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Running* job = reinterpret_cast<Running*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!job) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
        case WM_TIMER:
            PaintProgress(hwnd, (*job->view)());
            return 0;
        case WM_NCHITTEST: {
            POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd, &at);
            return HitProgress(hwnd, at.x, at.y, (*job->view)()) == app::WindowHit::Drag ? HTCAPTION : HTCLIENT;
        }
        case WM_LBUTTONUP: {
            app::WindowHit hit = HitProgress(hwnd, GET_X_LPARAM(lp), GET_Y_LPARAM(lp), (*job->view)());
            if (hit == app::WindowHit::Close) PostMessageW(hwnd, WM_CLOSE, 0, 0);
            if (hit == app::WindowHit::Minimise) ShowWindow(hwnd, SW_MINIMIZE);
            return 0;
        }
        case WM_CLOSE:
            (*job->close)(hwnd);
            return 0;
        case kJobDone:
            DestroyWindow(hwnd);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
}  // namespace

void RunToolJob(const std::function<app::ProgressView()>& view, const std::function<void()>& work,
                const std::function<void(void* window)>& close) {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    std::wstring class_name = std::wstring(app::kGame.name) + L"Job";
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = JobProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
    wc.lpszClassName = class_name.c_str();
    RegisterClassExW(&wc);
    int w = 0, h = 0;
    ProgressSize(GetDpiForSystem(), w, h);
    RECT over = LastPlace();
    HWND hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_APPWINDOW, class_name.c_str(), app::kGame.title,
                                WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, (over.left + over.right - w) / 2,
                                (over.top + over.bottom - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return work();  // unseen, but done
    Running job{&view, &close};
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, LONG_PTR(&job));
    PaintProgress(hwnd, view());
    SetTimer(hwnd, 1, 66, nullptr);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    Replace();
    std::thread worker([&] {
        work();
        PostMessageW(hwnd, kJobDone, 0, 0);
    });
    MSG msg;
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    worker.join();
    Forget(hwnd);
}

#else
// Native Linux build: the same panels in SDL's windows (platform/linux/linux_host.h RunPanel), on the main thread. A
// job's own questions wait for that thread to ask them (RunToolJob)
namespace {
struct Asked {
    const wchar_t* text;
    uint32_t flags;
    int answer = 0;
    bool done = false;
};
std::mutex g_asked_lock;
std::condition_variable g_answered;
Asked* g_asked = nullptr;   // under g_asked_lock: the job's question, until it is answered
bool g_job_window = false;  // under g_asked_lock: a job's window is there to ask it

void AnswerJob(SDL_Window* window) {
    Asked* asked;
    {
        std::lock_guard<std::mutex> l(g_asked_lock);
        asked = std::exchange(g_asked, nullptr);
    }
    if (!asked) return;
    int answer = ToolMessage(window, asked->text, asked->flags);
    std::lock_guard<std::mutex> l(g_asked_lock);
    asked->answer = answer;
    asked->done = true;
    g_answered.notify_all();
}
}  // namespace

int ToolMessage(void* owner, const wchar_t* text, uint32_t flags) {
    if (!SDL_IsMainThread()) {
        std::unique_lock<std::mutex> l(g_asked_lock);
        if (g_job_window) {
            Asked asked{text, flags};
            g_asked = &asked;
            g_answered.wait(l, [&] { return asked.done; });
            return asked.answer;
        }
    }
    bool question = (flags & 0xF) == MB_YESNO, done = false;
    int answer = question ? IDNO : IDOK;
    ToolPanel panel;
    panel.bar = false;
    panel.buttons = question ? std::vector<std::string>{"YES", "NO"} : std::vector<std::string>{"OK"};
    panel.text = Utf8(text);
    int w = 0, h = 0;
    ProgressSize(96, w, h);
    SDL_Window* window = SDL_IsMainThread() ? linuxhost::OpenPanel(w, h, Sdl(owner)) : nullptr;
    if (!window) return MessageBoxW(nullptr, text, app::kGame.title, flags & ~kToolStay);
    if (owner) SDL_HideWindow(Sdl(owner));  // one panel at a time
    float u = UnitOf(window);
    auto press = [&](int button) {
        answer = question ? (button == 0 ? IDYES : IDNO) : IDOK;
        done = true;
    };
    auto button_at = [&](int x, int y) {
        RECT client;
        GetClientRect(window, &client);
        ToolPlaces at = ToolLayout(panel, PlateIn(client.right, client.bottom, u), u);
        for (size_t i = 0; i < at.buttons.size(); i++)
            if (at.buttons[i].Has(float(x), float(y))) return int(i);
        return -1;
    };
    uint16_t held = 0xFFFF;  // what is held as it opens is not a press
    linuxhost::PanelEvents on;
    on.tick = [&] {
        PaintPanel(window, panel, u);
        uint16_t now = input::HeldOnAnyController(), pressed = now & ~held;
        held = now;
        if (pressed & 0x1000) press(panel.lit);
        else if (pressed & 0x2000) press(1);
    };
    on.drag = [&](int x, int y) { return button_at(x, y) < 0; };
    on.move = [&](int x, int y) {
        if (int b = button_at(x, y); b >= 0) panel.lit = b;
    };
    on.click = [&](int x, int y) {
        if (int b = button_at(x, y); b >= 0) press(b);
    };
    on.key = [&](int vk, bool repeat) {
        if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_TAB || vk == VK_UP || vk == VK_DOWN) {
            if (question) panel.lit ^= 1;
        } else if (vk == VK_RETURN || vk == VK_SPACE) {
            if (!repeat) press(panel.lit);
        } else if (vk == VK_ESCAPE) {
            press(1);
        } else if (question && (vk == 'Y' || vk == 'N')) {
            press(vk == 'Y' ? 0 : 1);
        }
    };
    on.close = [&] { press(1); };
    linuxhost::RunPanel(window, on, [&] { return done; });
    Forget(window);
    SDL_DestroyWindow(window);
    if (owner) {
        SDL_ShowWindow(Sdl(owner));
        SDL_RaiseWindow(Sdl(owner));
    }
    return answer;
}

void RunToolJob(const std::function<app::ProgressView()>& view, const std::function<void()>& work,
                const std::function<void(void* window)>& close) {
    int w = 0, h = 0;
    ProgressSize(96, w, h);
    SDL_Window* window = linuxhost::OpenPanel(w, h, nullptr);
    if (!window) return work();  // unseen, but done
    std::atomic<bool> done{false};
    {
        std::lock_guard<std::mutex> l(g_asked_lock);
        g_job_window = true;
    }
    std::thread worker([&] {
        work();
        done = true;
    });
    linuxhost::PanelEvents on;
    on.tick = [&] {
        PaintProgress(window, view());
        AnswerJob(window);
    };
    on.drag = [&](int x, int y) { return HitProgress(window, x, y, view()) == app::WindowHit::Drag; };
    on.move = [](int x, int y) { g_mouse = {x, y}; };
    on.click = [&](int x, int y) {
        app::WindowHit hit = HitProgress(window, x, y, view());
        if (hit == app::WindowHit::Close) close(window);
        if (hit == app::WindowHit::Minimise) SDL_MinimizeWindow(window);
    };
    on.key = [](int, bool) {};
    on.close = [&] { close(window); };
    linuxhost::RunPanel(window, on, [&] { return done.load(); });
    worker.join();
    {
        std::lock_guard<std::mutex> l(g_asked_lock);
        g_job_window = false;
    }
    CloseProgress(window);
    SDL_DestroyWindow(window);
}
#endif

}  // namespace gv
