// Pause on focus loss: the title's thread waits while the window is in the background or minimized, its sound and
// clocks stopped with it
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "app/app.h"
#include "audio/audio.h"
#include "kernel/kernel.h"
#ifndef _WIN32
#include "platform/linux/linux_host.h"
#endif

namespace xnet {
bool InSession();  // xdk/xnet.cpp
}  // namespace xnet

namespace app {

namespace {

constexpr DWORD kPollMs = 20;

bool ShouldPause() {
    // the other consoles in a network game would time out
    if (!Get().pause_on_focus_loss || xnet::InSession()) return false;
    // a window still hidden is opened by this same thread
    HWND hwnd = static_cast<HWND>(Window());
#ifndef _WIN32
    // Wayland gives a window the focus only once something is drawn in it, so not before it had it
    const linuxhost::WindowView& v = linuxhost::View();
    return hwnd && v.shown && v.had_focus && !v.focused;
#else
    if (!hwnd || !IsWindowVisible(hwnd)) return false;
    return GetForegroundWindow() != hwnd || IsIconic(hwnd);
#endif
}

}  // namespace

void WaitForFocus() {
    if (!ShouldPause()) return;
    audio::SetPaused(true);
    kernel::HoldGuestTime(true);
    while (ShouldPause()) Sleep(kPollMs);
    kernel::HoldGuestTime(false);
    audio::SetPaused(false);
}

}  // namespace app
