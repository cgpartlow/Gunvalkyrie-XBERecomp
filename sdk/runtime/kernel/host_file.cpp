#include "kernel/host_file.h"

#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace kernel {

#ifdef _WIN32

std::unique_ptr<HostFile> HostFile::Open(const std::filesystem::path& path, Mode mode) {
    DWORD access = GENERIC_READ | (mode == Mode::Read ? 0 : GENERIC_WRITE);
    DWORD disposition = mode == Mode::Create ? CREATE_ALWAYS : OPEN_EXISTING;
    HANDLE h = ::CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    std::unique_ptr<HostFile> f(new HostFile);
    f->handle_ = h;
    f->writable_ = mode != Mode::Read;
    return f;
}

HostFile::~HostFile() {
    if (handle_) ::CloseHandle(HANDLE(handle_));
}

size_t HostFile::ReadAt(uint64_t pos, void* buf, size_t n) {
    size_t done = 0;
    while (done < n) {
        OVERLAPPED o{};
        uint64_t at = pos + done;
        o.Offset = DWORD(at);
        o.OffsetHigh = DWORD(at >> 32);
        DWORD want = DWORD(std::min<size_t>(n - done, 1u << 30)), got = 0;
        if (!::ReadFile(HANDLE(handle_), static_cast<char*>(buf) + done, want, &got, &o) || !got) break;
        done += got;
    }
    return done;
}

size_t HostFile::WriteAt(uint64_t pos, const void* buf, size_t n) {
    size_t done = 0;
    while (done < n) {
        OVERLAPPED o{};
        uint64_t at = pos + done;
        o.Offset = DWORD(at);
        o.OffsetHigh = DWORD(at >> 32);
        DWORD want = DWORD(std::min<size_t>(n - done, 1u << 30)), put = 0;
        if (!::WriteFile(HANDLE(handle_), static_cast<const char*>(buf) + done, want, &put, &o) || !put) break;
        done += put;
    }
    return done;
}

uint64_t HostFile::Size() {
    LARGE_INTEGER s{};
    return ::GetFileSizeEx(HANDLE(handle_), &s) ? uint64_t(s.QuadPart) : 0;
}

bool HostFile::Resize(uint64_t size) {
    FILE_END_OF_FILE_INFO e{};
    e.EndOfFile.QuadPart = LONGLONG(size);
    return ::SetFileInformationByHandle(HANDLE(handle_), FileEndOfFileInfo, &e, sizeof e) != 0;
}

#else

std::unique_ptr<HostFile> HostFile::Open(const std::filesystem::path& path, Mode mode) {
    int flags = mode == Mode::Read ? O_RDONLY : O_RDWR;
    if (mode == Mode::Create) flags |= O_CREAT | O_TRUNC;
    int fd = ::open(path.c_str(), flags | O_CLOEXEC, 0644);
    if (fd < 0) return nullptr;
    std::unique_ptr<HostFile> f(new HostFile);
    f->fd_ = fd;
    f->writable_ = mode != Mode::Read;
    return f;
}

HostFile::~HostFile() {
    if (fd_ >= 0) ::close(fd_);
}

size_t HostFile::ReadAt(uint64_t pos, void* buf, size_t n) {
    size_t done = 0;
    while (done < n) {
        ssize_t got = ::pread(fd_, static_cast<char*>(buf) + done, n - done, off_t(pos + done));
        if (got <= 0) break;
        done += size_t(got);
    }
    return done;
}

size_t HostFile::WriteAt(uint64_t pos, const void* buf, size_t n) {
    size_t done = 0;
    while (done < n) {
        ssize_t put = ::pwrite(fd_, static_cast<const char*>(buf) + done, n - done, off_t(pos + done));
        if (put <= 0) break;
        done += size_t(put);
    }
    return done;
}

uint64_t HostFile::Size() {
    struct stat st{};
    return ::fstat(fd_, &st) == 0 ? uint64_t(st.st_size) : 0;
}

bool HostFile::Resize(uint64_t size) { return ::ftruncate(fd_, off_t(size)) == 0; }

#endif

}  // namespace kernel
