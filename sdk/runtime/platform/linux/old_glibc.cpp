// Lets a build made on a new distribution start on older ones (glibc 2.35 and libstdc++ 12 on: Ubuntu 22.04, Debian 12).
// The linker binds to the newest version of each C library function the build machine has, and an older library then
// refuses the whole executable. These few are the ones that got a new version or name after 2.35; each is defined here,
// hidden, on the version every distribution has. release_linux.sh checks that no newer one has come in.
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

#if defined(__GLIBC__)

#define OLD_GLIBC extern "C" __attribute__((visibility("hidden"), used))

// C23's strtol and scanf family differs in reading "0b101" alone, which nothing here is written for. The old names are
// given to the assembler, as the headers turn them into the new ones
extern "C" {
long old_strtol(const char*, char**, int) __asm__("strtol");
unsigned long old_strtoul(const char*, char**, int) __asm__("strtoul");
long long old_strtoll(const char*, char**, int) __asm__("strtoll");
unsigned long long old_strtoull(const char*, char**, int) __asm__("strtoull");
long old_wcstol(const wchar_t*, wchar_t**, int) __asm__("wcstol");
unsigned long long old_wcstoull(const wchar_t*, wchar_t**, int) __asm__("wcstoull");
int old_vsscanf(const char*, const char*, va_list) __asm__("__isoc99_vsscanf");
int old_vfscanf(FILE*, const char*, va_list) __asm__("__isoc99_vfscanf");
int old_getentropy(void*, size_t) __asm__("getentropy");
double old_fmod(double, double);
float old_fmodf(float, float);
}
// 2.38's do not set errno, which nothing here reads
__asm__(".symver old_fmod, fmod@GLIBC_2.2.5");
__asm__(".symver old_fmodf, fmodf@GLIBC_2.2.5");

OLD_GLIBC long __isoc23_strtol(const char* s, char** end, int base) { return old_strtol(s, end, base); }
OLD_GLIBC unsigned long __isoc23_strtoul(const char* s, char** end, int base) { return old_strtoul(s, end, base); }
OLD_GLIBC long long __isoc23_strtoll(const char* s, char** end, int base) { return old_strtoll(s, end, base); }
OLD_GLIBC unsigned long long __isoc23_strtoull(const char* s, char** end, int base) { return old_strtoull(s, end, base); }
OLD_GLIBC long __isoc23_wcstol(const wchar_t* s, wchar_t** end, int base) { return old_wcstol(s, end, base); }
OLD_GLIBC unsigned long long __isoc23_wcstoull(const wchar_t* s, wchar_t** end, int base) {
    return old_wcstoull(s, end, base);
}
OLD_GLIBC int __isoc23_vsscanf(const char* s, const char* format, va_list args) { return old_vsscanf(s, format, args); }
OLD_GLIBC int __isoc23_sscanf(const char* s, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int n = old_vsscanf(s, format, args);
    va_end(args);
    return n;
}
OLD_GLIBC int __isoc23_fscanf(FILE* f, const char* format, ...) {
    va_list args;
    va_start(args, format);
    int n = old_vfscanf(f, format, args);
    va_end(args);
    return n;
}
OLD_GLIBC double fmod(double x, double y) noexcept { return old_fmod(x, y); }
OLD_GLIBC float fmodf(float x, float y) noexcept { return old_fmodf(x, y); }

// what a libstdc++ linked in makes std::random_device of
OLD_GLIBC uint32_t arc4random() noexcept {
    uint32_t v = 0;
    old_getentropy(&v, sizeof v);
    return v;
}

// libstdc++ 13 keeps this part of std::string's replace in its library: compiled from its header instead
#if defined(_GLIBCXX_RELEASE) && _GLIBCXX_RELEASE >= 13
template void std::string::_M_replace_cold(char*, size_t, const char*, size_t, size_t);
template void std::wstring::_M_replace_cold(wchar_t*, size_t, const wchar_t*, size_t, size_t);
#endif

#endif
