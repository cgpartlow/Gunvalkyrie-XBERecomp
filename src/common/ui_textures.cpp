// GunValkyrie's 2D textures from its files (ui_textures.h).
#include "common/ui_textures.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace gv {

namespace {

// the .txb files the game draws in 2D (the SEGA, Smilebit and CRI logos, the title's), found in the harness by matching
// the keys of the textures of its screen space draws against every TXRB texture's (the rest are the levels'; adx640pb
// is adx640nb's other version)
const char* const kUiTxb[] = {
    "segalogo.txb", "smilebit.txb", "adx640nb.txb", "adx640pb.txb", "armer_title.txb",
};

// the format word
constexpr uint32_t kCompressed = 0x100;
constexpr uint32_t kMipmapped = 0x400;
constexpr uint32_t kSwizzled = 0x10000;
// the others the loader reads (other compressions, bump maps, linear textures, the texture's own format): textures
// with these are left as they are
constexpr uint32_t kOther = 0x200 | 0x4000 | 0x8000 | 0x20000 | 0x40000 | 0x80000 | 0x100000 | 0x200000;

uint32_t Le32(const std::vector<uint8_t>& b, size_t at) {
    uint32_t v;
    std::memcpy(&v, &b[at], 4);
    return v;
}

std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

// the Xbox format the game makes a texture in (0x14F4F0), 0 for one this does not read
uint32_t XboxFormat(uint32_t word) {
    uint32_t f = word & 0x3F;
    if (word & kCompressed) return f == 4 || f == 6 ? 0x0E : 0x0C;  // DXT3, DXT1
    switch (f) {
        case 1: return 0x03;  // X1R5G5B5
        case 2: return 0x05;  // R5G6B5
        case 3: return 0x02;  // A1R5G5B5
        case 4: return 0x04;  // A4R4G4B4
        case 5: return 0x07;  // X8R8G8B8
        case 6: return 0x06;  // A8R8G8B8
        default: return 0;
    }
}

// a texture's bytes in the file, all its levels (0x12B290): 0 for a format the loader gives no size
uint32_t DataSize(uint32_t size, uint32_t word, uint32_t levels) {
    uint32_t f = word & 0x3F;
    if (f > 6) return 0;
    uint32_t pixel = f == 5 || f == 6 ? 4 : 2;
    bool half = f != 4 && f != 6;  // compressed: DXT1, half a byte a texel
    uint32_t n = size * size;
    if (word & kCompressed) {
        uint32_t level = half ? n / 2 : n, total = level;
        if (word & kMipmapped)
            for (uint32_t k = 1; k < levels; k++) {
                level >>= 2;
                if (level < 4) break;
                total += level;
            }
        return total;
    }
    uint32_t level = n * pixel, total = level;
    if ((word & kMipmapped) && levels > 1)
        for (uint32_t k = 1; k < levels; k++) {
            level >>= 2;
            total += level;
        }
    return total;
}

// Morton order, x's bits lowest (the runtime's for square textures)
uint32_t Spread(uint32_t v) {
    uint32_t r = 0;
    for (uint32_t bit = 0; v; bit++, v >>= 1) r |= (v & 1) << (bit * 2);
    return r;
}

void Swizzle(const uint8_t* rows, uint32_t size, uint32_t pixel, std::vector<uint8_t>& out) {
    out.assign(size_t(size) * size * pixel, 0);
    std::vector<uint32_t> sx(size), sy(size);
    for (uint32_t i = 0; i < size; i++) {
        sx[i] = Spread(i);
        sy[i] = Spread(i) << 1;
    }
    for (uint32_t y = 0; y < size; y++)
        for (uint32_t x = 0; x < size; x++)
            std::memcpy(&out[size_t(sx[x] | sy[y]) * pixel], rows + (size_t(y) * size + x) * pixel, pixel);
}

void ReadTxrb(const std::string& name, const std::vector<uint8_t>& b, size_t at, std::vector<UiTexture>& out,
              std::vector<std::string>& log) {
    if (at + 16 > b.size() || std::memcmp(&b[at], "TXRB", 4) != 0) {
        log.push_back(name + ": no TXRB");
        return;
    }
    uint32_t count = Le32(b, at + 4);
    at += 16;
    for (uint32_t i = 0; i < count; i++) {
        if (at + 16 > b.size()) {
            log.push_back(name + ": ends early");
            return;
        }
        uint32_t size = Le32(b, at + 4), word = Le32(b, at + 8), levels = Le32(b, at + 12);
        uint32_t bytes = DataSize(size, word, levels);
        size_t data = at + 16;
        at = data + bytes;
        if (!bytes || at > b.size()) {
            log.push_back(name + ": texture " + std::to_string(i) + " has a format this does not read");
            return;  // the next one's place is not known
        }
        uint32_t format = XboxFormat(word);
        if (size < 4 || (size & (size - 1)) || !format || (word & kOther)) continue;
        UiTexture t;
        t.source = name + " " + std::to_string(i);
        t.desc.format = format;
        t.desc.width = t.desc.height = size;
        t.desc.levels = (word & kMipmapped) ? std::max<uint32_t>(levels, 1) : 1;
        t.desc.linear = false;
        uint32_t level0 = gpu::LevelSize(t.desc, 0);
        if (level0 > bytes) continue;
        const gpu::FormatInfo& fi = gpu::Format(format);
        if (fi.compressed || (word & kSwizzled)) t.guest.assign(b.begin() + long(data), b.begin() + long(data + level0));
        else Swizzle(&b[data], size, fi.bits / 8, t.guest);
        t.font = Lower(name) == "spr_common.spr" && i == 0;
        // DXT1's transparent black, for black. The other pictures that have it are blended
        t.solid = Lower(name) == "segalogo.txb";
        out.push_back(std::move(t));
    }
}

}  // namespace

std::vector<std::string> UiFiles(const std::vector<std::string>& names) {
    std::vector<std::string> out;
    for (const std::string& n : names) {
        std::string l = Lower(n);
        bool ui = l.size() > 8 && l.compare(0, 4, "spr_") == 0 && l.compare(l.size() - 4, 4, ".spr") == 0;
        for (const char* t : kUiTxb) ui = ui || l == t;
        if (ui) out.push_back(n);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void ReadUiTextures(const std::vector<std::string>& files, const ReadDataFile& read, std::vector<UiTexture>& out,
                    std::vector<std::string>& log) {
    for (const std::string& name : files) {
        std::vector<uint8_t> b;
        if (!read(name, b) || b.size() < 16) {
            log.push_back(name + ": not read");
            continue;
        }
        size_t at = 0;
        if (std::memcmp(b.data(), "SPR", 4) == 0) at = Le32(b, 8);  // a sprite pack: its TXRB's offset
        ReadTxrb(name, b, at, out, log);
    }
}

}  // namespace gv
