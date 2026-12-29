// Native Linux build: the part of Win32 the runtime and the game's hooks use, on SDL3 and POSIX. The COM basics
// (HRESULT, GUID, IUnknown, ComPtr) are DirectX-Headers' own for Linux. HWND stands for the game's SDL_Window.
// Adapted from CaiusCodes' Breakdown and MechAssault ports (THIRD_PARTY.txt).
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
// DirectX-Headers has these two as int
#define HWND XbeStubHwnd
#define HDC XbeStubHdc
#define _RECT tagRECT  // its name on Windows, which other headers declare
#include <wsl/winadapter.h>
#undef HWND
#undef HDC
#undef _RECT
typedef void* HWND;
typedef void* HDC;

#include "wide_files.h"

#include <dlfcn.h>
#include <strings.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <string>
#include <thread>

typedef void* HINSTANCE;
typedef void* HMODULE;
typedef void* HCURSOR;
typedef void* HICON;
typedef void* HMONITOR;
typedef void* FARPROC;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef short SHORT;
#ifndef CALLBACK
#define CALLBACK
#endif

#define LOWORD(v) ((WORD)((uintptr_t)(v) & 0xFFFF))
#define HIWORD(v) ((WORD)(((uintptr_t)(v) >> 16) & 0xFFFF))
#define MAKELPARAM(l, h) ((LPARAM)(DWORD)(((WORD)(l)) | ((DWORD)((WORD)(h))) << 16))
#define GET_WHEEL_DELTA_WPARAM(wp) ((short)HIWORD(wp))
#define WHEEL_DELTA 120
#define MAKEINTRESOURCEW(i) ((const wchar_t*)(uintptr_t)(uint16_t)(i))
enum { THREAD_PRIORITY_LOWEST = -2, THREAD_PRIORITY_BELOW_NORMAL = -1, THREAD_PRIORITY_NORMAL = 0,
       THREAD_PRIORITY_ABOVE_NORMAL = 1, THREAD_PRIORITY_HIGHEST = 2 };
struct SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};

// window messages the game's hooks name (GameInfo::message gets the ones the Linux host makes from SDL events)
enum : uint32_t {
    WM_DESTROY = 0x0002, WM_MOVE = 0x0003, WM_SIZE = 0x0005, WM_ACTIVATE = 0x0006, WM_SETFOCUS = 0x0007,
    WM_KILLFOCUS = 0x0008, WM_CLOSE = 0x0010, WM_SETCURSOR = 0x0020, WM_NCLBUTTONDOWN = 0x00A1,
    WM_NCRBUTTONDOWN = 0x00A4, WM_INPUT = 0x00FF, WM_KEYDOWN = 0x0100, WM_KEYUP = 0x0101, WM_CHAR = 0x0102,
    WM_SYSKEYDOWN = 0x0104, WM_SYSKEYUP = 0x0105, WM_MOUSEMOVE = 0x0200, WM_LBUTTONDOWN = 0x0201,
    WM_LBUTTONUP = 0x0202, WM_LBUTTONDBLCLK = 0x0203, WM_RBUTTONDOWN = 0x0204, WM_RBUTTONUP = 0x0205, WM_MBUTTONDOWN = 0x0207,
    WM_MBUTTONUP = 0x0208, WM_MOUSEWHEEL = 0x020A, WM_XBUTTONDOWN = 0x020B, WM_XBUTTONUP = 0x020C,
    WM_ENTERSIZEMOVE = 0x0231, WM_EXITSIZEMOVE = 0x0232, WM_APP = 0x8000,
};
enum { WA_INACTIVE = 0, WA_ACTIVE = 1, HTCLIENT = 1 };
// virtual keys
enum : int {
    VK_LBUTTON = 0x01, VK_RBUTTON = 0x02, VK_CANCEL = 0x03, VK_MBUTTON = 0x04, VK_XBUTTON1 = 0x05, VK_XBUTTON2 = 0x06, VK_BACK = 0x08,
    VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12, VK_PAUSE = 0x13,
    VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_PRIOR = 0x21, VK_NEXT = 0x22, VK_END = 0x23,
    VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27, VK_DOWN = 0x28, VK_INSERT = 0x2D, VK_DELETE = 0x2E,
    VK_SNAPSHOT = 0x2C, VK_LWIN = 0x5B, VK_RWIN = 0x5C, VK_APPS = 0x5D, VK_NUMLOCK = 0x90, VK_SCROLL = 0x91, VK_F24 = 0x87, VK_NUMPAD0 = 0x60, VK_NUMPAD1 = 0x61, VK_NUMPAD2 = 0x62, VK_NUMPAD3 = 0x63,
    VK_NUMPAD4 = 0x64, VK_NUMPAD5 = 0x65, VK_NUMPAD6 = 0x66, VK_NUMPAD7 = 0x67, VK_NUMPAD8 = 0x68, VK_NUMPAD9 = 0x69, VK_MULTIPLY = 0x6A, VK_ADD = 0x6B, VK_SUBTRACT = 0x6D,
    VK_DECIMAL = 0x6E, VK_DIVIDE = 0x6F, VK_F1 = 0x70, VK_F2 = 0x71, VK_F3 = 0x72, VK_F4 = 0x73, VK_F5 = 0x74,
    VK_F6 = 0x75, VK_F7 = 0x76, VK_F8 = 0x77, VK_F9 = 0x78, VK_F10 = 0x79, VK_F11 = 0x7A, VK_F12 = 0x7B,
    VK_LSHIFT = 0xA0, VK_RSHIFT = 0xA1, VK_LCONTROL = 0xA2, VK_RCONTROL = 0xA3, VK_LMENU = 0xA4, VK_RMENU = 0xA5,
    VK_OEM_1 = 0xBA, VK_OEM_PLUS = 0xBB, VK_OEM_COMMA = 0xBC, VK_OEM_MINUS = 0xBD, VK_OEM_PERIOD = 0xBE,
    VK_OEM_2 = 0xBF, VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD, VK_OEM_7 = 0xDE,
};

// message boxes
enum : unsigned {
    MB_OK = 0, MB_OKCANCEL = 1, MB_YESNOCANCEL = 3, MB_YESNO = 4, MB_ICONERROR = 0x10, MB_ICONQUESTION = 0x20,
    MB_ICONWARNING = 0x30, MB_ICONINFORMATION = 0x40, MB_DEFBUTTON2 = 0x100, MB_TOPMOST = 0x40000,
};
enum { IDOK = 1, IDCANCEL = 2, IDYES = 6, IDNO = 7 };
enum { CP_UTF8 = 65001 };

namespace win32compat {
std::wstring Wide(const char* s);
int MessageBox(void* window, const std::string& text, const std::string& caption, unsigned flags);
bool KeyDown(int vk);  // any thread: the keyboard and mouse as the window thread last saw them
void Post(void* window, unsigned msg);
void ShowCursor(bool show);  // the window's thread
void* Focused();  // any thread: the game window while it has the keyboard, else null
void ClientSize(void* window, int& w, int& h);  // in pixels; the game window's from any thread
}  // namespace win32compat

inline void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
inline ULONGLONG GetTickCount64() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return ULONGLONG(t.tv_sec) * 1000 + ULONGLONG(t.tv_nsec) / 1000000;
}
inline SHORT GetAsyncKeyState(int vk) { return win32compat::KeyDown(vk) ? SHORT(0x8000) : SHORT(0); }
inline int MessageBoxW(HWND w, const wchar_t* text, const wchar_t* caption, unsigned flags) {
    return win32compat::MessageBox(w, win32compat::Utf8(text), win32compat::Utf8(caption), flags);
}
inline BOOL PostMessageW(HWND w, UINT msg, WPARAM, LPARAM) {
    win32compat::Post(w, msg);
    return TRUE;
}
inline HWND GetForegroundWindow() { return win32compat::Focused(); }
inline BOOL GetClientRect(HWND w, RECT* r) {
    int pw = 0, ph = 0;
    if (w) win32compat::ClientSize(w, pw, ph);
    *r = {0, 0, pw, ph};
    return w != nullptr;
}
// the cursor over the game window: an arrow, or none
inline HCURSOR LoadCursorW(void*, const wchar_t*) { return reinterpret_cast<HCURSOR>(1); }
inline HCURSOR SetCursor(HCURSOR c) { return win32compat::ShowCursor(c != nullptr), nullptr; }
inline HANDLE GetCurrentThread() { return nullptr; }
inline DWORD GetCurrentThreadId() { return DWORD(gettid()); }
// a thread's priority as its nice value, which Linux keeps for each: below normal is nicer
inline BOOL SetThreadPriority(HANDLE, int priority) {
    return setpriority(PRIO_PROCESS, id_t(gettid()), -5 * priority) == 0;
}
inline void GetLocalTime(SYSTEMTIME* st) {
    timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    tm t;
    localtime_r(&ts.tv_sec, &t);
    *st = {WORD(t.tm_year + 1900), WORD(t.tm_mon + 1), WORD(t.tm_wday), WORD(t.tm_mday), WORD(t.tm_hour),
           WORD(t.tm_min), WORD(t.tm_sec), WORD(ts.tv_nsec / 1000000)};
}
// a path's c_str() is narrow here
inline int _wcsicmp(const char* path, const wchar_t* to) { return strcasecmp(path, win32compat::Utf8(to).c_str()); }
enum : DWORD { MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_WRITE_THROUGH = 8 };
inline BOOL MoveFileExW(const char* from, const char* to, DWORD) { return std::rename(from, to) == 0; }
inline BOOL DeleteFileW(const char* path) { return unlink(path) == 0; }
