// Native Linux build: the log's opening lines, as app/system_info.cpp writes them on Windows
#include <cpuid.h>
#include <gnu/libc-version.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string>
#include <thread>

#include "app/app.h"
#include "core/log.h"
#include "image_symbols.h"

namespace app {

namespace {

std::string OsVersion() {
    std::string name = "Linux";
    std::ifstream f("/etc/os-release");
    for (std::string line; std::getline(f, line);) {
        if (line.rfind("PRETTY_NAME=", 0)) continue;
        name = line.substr(12);
        if (name.size() > 1 && name[0] == '"') name = name.substr(1, name.size() - 2);
    }
    utsname u{};
    if (!uname(&u)) name += std::string(" (kernel ") + u.release + ", glibc " + gnu_get_libc_version() + ")";
    return name;
}

std::string CpuName() {
    unsigned r[4] = {};
    if (__get_cpuid_max(0x80000000, nullptr) < 0x80000004) return "unknown";
    char brand[49] = {};
    for (unsigned i = 0; i < 3; i++) {
        __cpuid(0x80000002 + i, r[0], r[1], r[2], r[3]);
        std::memcpy(brand + i * 16, r, 16);
    }
    std::string s = brand;
    s.erase(0, s.find_first_not_of(' '));
    s.erase(s.find_last_not_of(' ') + 1);
    return s;
}

const char* Env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "-";
}

}  // namespace

void LogSystem() {
    std::time_t now = std::time(nullptr);
    char date[32] = {};
    std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    LOGR("%ls (%s), %s, native Linux build", kGame.title, IMAGE_XBE, date);
    LOGR("Path: %s", ExeDir().c_str());
    LOGR("OS: %s", OsVersion().c_str());
    LOGR("Session: %s, desktop %s%s", Env("XDG_SESSION_TYPE"), Env("XDG_CURRENT_DESKTOP"),
         std::getenv("GAMESCOPE_WAYLAND_DISPLAY") ? ", gamescope" : "");
    LOGR("CPU: %s (%u threads)", CpuName().c_str(), std::thread::hardware_concurrency());
    struct sysinfo mem{};
    if (!sysinfo(&mem)) LOGR("RAM: %.1f GB", double(mem.totalram) * mem.mem_unit / 1073741824.0);
    for (const Monitor& m : Monitors())
        LOGR("Monitor %d: %s, %ux%u%s", m.number, m.device.c_str(), m.desktop.width, m.desktop.height, m.primary ? " (primary)" : "");
    LogSettings();
}

}  // namespace app
