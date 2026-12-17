#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>

namespace kernel {

// A file of the host, behind a guest file handle. On Windows a Win32 handle: C streams stop at 512 open at once, and
// a title may keep more of its files open than that (GunValkyrie leaves about a thousand of its cache files open
// after a few levels, which the console allows). Elsewhere a descriptor. Reads and writes go straight to the file at
// an offset, so every handle on one file sees the others' writes at once, as on the console. Opened to be shared for
// reading, writing and deleting, so a title can rename or delete a file another of its handles still has open.
class HostFile {
public:
    enum class Mode {
        Read,       // an existing file, read only
        ReadWrite,  // an existing file
        Create,     // created, or emptied when it exists
    };
    // null when the file cannot be opened
    static std::unique_ptr<HostFile> Open(const std::filesystem::path& path, Mode mode);
    ~HostFile();
    HostFile(const HostFile&) = delete;
    HostFile& operator=(const HostFile&) = delete;

    // bytes moved, short at the end of the file or on an error
    size_t ReadAt(uint64_t pos, void* buf, size_t n);
    size_t WriteAt(uint64_t pos, const void* buf, size_t n);
    uint64_t Size();
    bool Resize(uint64_t size);
    bool writable() const { return writable_; }

private:
    HostFile() = default;
#ifdef _WIN32
    void* handle_ = nullptr;
#else
    int fd_ = -1;
#endif
    bool writable_ = false;
};

}  // namespace kernel
