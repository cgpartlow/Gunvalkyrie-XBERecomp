#include "app/saves.h"

#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

#include "core/log.h"

namespace fs = std::filesystem;

namespace app {

namespace {

struct Moved {
    int moved = 0;
    int kept = 0;    // saves has one of its own
    int failed = 0;
};

// drive E has a save: a folder in UDATA\<title>
bool HasSaves(const fs::path& e) {
    std::error_code ec;
    for (fs::directory_iterator title(e / "UDATA", ec), end; !ec && title != end; title.increment(ec)) {
        std::error_code in;
        for (fs::directory_iterator save(title->path(), in); !in && save != end; save.increment(in))
            if (save->is_directory(in)) return true;
    }
    return false;
}

bool SameFile(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    if (!fa || !fb) return false;
    using It = std::istreambuf_iterator<char>;
    return std::vector<char>(It(fa), It()) == std::vector<char>(It(fb), It());
}

// with the files' times, which the game shows
bool Copy(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (fs::is_directory(from, ec)) {
        if (!fs::create_directories(to, ec) && ec) return false;
        fs::directory_iterator it(from, ec), end;
        for (; !ec && it != end; it.increment(ec))
            if (!Copy(it->path(), to / it->path().filename())) return false;
        return !ec;
    }
    if (ec || !fs::copy_file(from, to, ec)) return false;
    fs::last_write_time(to, fs::last_write_time(from, ec), ec);
    return true;
}

// to is not there. A folder linked to another drive can't be renamed across: copied there whole, and left as it is here
bool Move(const fs::path& from, const fs::path& to, const fs::path& part) {
    std::error_code ec;
    // a virus scanner or a cloud drive may be reading a file
    for (int tries = 0; tries < 20; tries++) {
        fs::rename(from, to, ec);
        if (!ec) return true;
        if (ec == std::errc::cross_device_link) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    const std::string why = ec.message();
    fs::remove_all(part, ec);
    if (Copy(from, part)) {
        fs::rename(part, to, ec);
        if (!ec) return true;
    }
    std::error_code tidy;
    fs::remove_all(part, tidy);
    LOGE("saves: %s could not be moved to %s: %s", from.string().c_str(), to.string().c_str(), why.c_str());
    return false;
}

// depth 0: UDATA and TDATA, 1: titles, 2: a title's saves, each moved whole or not at all
void Merge(const fs::path& from, const fs::path& to, const fs::path& part, int depth, Moved& n) {
    std::error_code ec;
    std::vector<fs::path> names;
    for (fs::directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) names.push_back(it->path().filename());
    for (const fs::path& name : names) {
        const fs::path a = from / name, b = to / name;
        if (!fs::exists(b, ec) && !ec) {
            Move(a, b, part) ? n.moved++ : n.failed++;
        } else if (fs::is_directory(a, ec) && fs::is_directory(b, ec)) {
            if (depth < 2) Merge(a, b, part, depth + 1, n);
            else if (!fs::remove(a, ec)) n.kept++;  // an empty one goes
        } else if (SameFile(a, b)) {
            fs::remove(a, ec);
        } else {
            n.kept++;
        }
    }
    fs::remove(from, ec);  // only when nothing is left in it
}

}  // namespace

fs::path SavesDir(const fs::path& hdd, const fs::path& saves) {
    std::error_code ec;
    const fs::path old = hdd / "E";
    if (!fs::is_directory(old, ec)) return saves;
    if (fs::is_symlink(old, ec)) return old;  // the player's own link to where they want them

    fs::path part = saves;
    part += ".part";
    Moved n;
    if (!fs::exists(saves, ec)) Move(old, saves, part) ? n.moved++ : n.failed++;
    else Merge(old, saves, part, 0, n);
    if (n.moved) LOGR("saves: moved from %s to %s", old.string().c_str(), saves.string().c_str());
    if (n.kept) LOGR("saves: %d left in %s, as %s has its own", n.kept, old.string().c_str(), saves.string().c_str());
    // better the old folder this time than a game without its saves
    if (n.failed && HasSaves(old) && !HasSaves(saves)) return old;
    return saves;
}

}  // namespace app
