#include "common/linux/tar_read.h"

#include <algorithm>
#include <cstring>

#include "common/zip_read.h"

namespace gv::tar {

bool Unzip(const std::vector<uint8_t>& gz, std::vector<uint8_t>& tar) {
    tar.clear();
    if (gz.size() < 18 || gz[0] != 0x1F || gz[1] != 0x8B || gz[2] != 8) return false;
    size_t at = 10;
    const int flags = gz[3];
    auto skip_text = [&] {
        while (at < gz.size() && gz[at]) at++;
        at++;
    };
    if (flags & 4) at += 2 + size_t(gz[10] | gz[11] << 8);
    if (flags & 8) skip_text();
    if (flags & 16) skip_text();
    if (flags & 2) at += 2;
    if (at + 8 >= gz.size()) return false;
    const uint8_t* end = &gz[gz.size() - 4];  // the size unpacked
    const uint32_t size = uint32_t(end[0]) | uint32_t(end[1]) << 8 | uint32_t(end[2]) << 16 | uint32_t(end[3]) << 24;
    tar.reserve(std::min<size_t>(size, 2ull << 30) + 512);
    return zip::Inflate(&gz[at], gz.size() - 8 - at, tar) && uint32_t(tar.size()) == size;
}

bool List(const std::vector<uint8_t>& tar, std::vector<Entry>& out) {
    out.clear();
    auto text = [](const uint8_t* p, size_t most) {
        return std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), most));
    };
    auto octal = [](const uint8_t* p, size_t most, uint64_t& v) {
        v = 0;
        size_t i = 0;
        while (i < most && p[i] == ' ') i++;
        size_t from = i;
        for (; i < most && p[i] >= '0' && p[i] <= '7'; i++) v = v * 8 + uint64_t(p[i] - '0');
        return i > from;
    };
    for (size_t at = 0; at + 512 <= tar.size();) {
        const uint8_t* h = &tar[at];
        if (std::all_of(h, h + 512, [](uint8_t b) { return b == 0; })) return !out.empty();
        uint64_t size = 0, mode = 0, check = 0, sum = 0;
        if (!octal(h + 124, 12, size) || !octal(h + 100, 8, mode) || !octal(h + 148, 8, check)) return false;
        for (size_t i = 0; i < 512; i++) sum += i >= 148 && i < 156 ? ' ' : h[i];
        if (sum != check) return false;
        at += 512;
        if (size > tar.size() - at) return false;
        Entry e;
        e.name = text(h, 100);
        if (!std::memcmp(h + 257, "ustar\0", 6) && h[345]) e.name = text(h + 345, 155) + "/" + e.name;
        e.at = at;
        e.size = size_t(size);
        e.program = (mode & 0100) != 0;
        if (h[156] == '5') {
            if (e.name.empty() || e.name.back() != '/') e.name += '/';
        } else if (h[156] != '0' && h[156] != 0) {
            return false;
        }
        out.push_back(std::move(e));
        at += (size_t(size) + 511) / 512 * 512;
    }
    return false;  // it ends with an empty block
}

}  // namespace gv::tar
