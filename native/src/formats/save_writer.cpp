#include "formats/save_writer.h"

#include <chrono>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <vector>

#include "formats/car_db.h"
#include "formats/toc.h"

namespace saveio {

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

constexpr size_t kPayload = 0x21E28, kHeader = 16, kIconSys = 964;

bool read_all(const fs::path& p, Bytes& out) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) return false;
    const std::streamoff n = f.tellg();
    if (n < 0) return false;
    f.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(n));
    return out.empty() || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), n));
}

bool write_all(const fs::path& p, const Bytes& d) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
    f.flush();
    return static_cast<bool>(f);
}

void put32(Bytes& d, size_t o, uint32_t v) {
    for (size_t i = 0; i < 4; ++i) d[o + i] = static_cast<uint8_t>(v >> (8 * i));
}

uint32_t get32(const Bytes& d, size_t o) {
    return uint32_t(d[o]) | (uint32_t(d[o + 1]) << 8) | (uint32_t(d[o + 2]) << 16) | (uint32_t(d[o + 3]) << 24);
}

bool load_icon(const IFileSource& game, Bytes& out, std::string& err) {   // TOC entry 0
    BuildToc toc;
    return toc.load(game, err) && toc.read_entry(game, 0, out, err);
}

// FUN_0033E840: icon.sys from constants of the executable. type: 0 system save, 1 replay of a race; tail = the rest of its title.
bool build_icon_sys(const IFileSource& game, uint32_t type, const std::string& tail, Bytes& out, std::string& err) {
    out.assign(kIconSys, 0);
    uint8_t w[4];
    std::memcpy(out.data(), "PS2D", 4);
    if (!cardb::elf_read(game, 0x3C78A4 + 8 * type, w, 2, err)) return false;
    out[6] = w[0];
    out[7] = w[1];
    put32(out, 0x0C, 0x60);
    if (!cardb::elf_read(game, 0x3C7800, &out[0x10], 0x40, err) || !cardb::elf_read(game, 0x3C7840, &out[0x50], 0x30, err) ||
        !cardb::elf_read(game, 0x3C7870, &out[0x80], 0x30, err) || !cardb::elf_read(game, 0x3C77F0, &out[0xB0], 0x10, err) ||
        !cardb::elf_read(game, 0x3C78A0 + 8 * type, w, 4, err)) {
        return false;
    }
    const uint32_t title = uint32_t(w[0]) | (uint32_t(w[1]) << 8) | (uint32_t(w[2]) << 16) | (uint32_t(w[3]) << 24);
    size_t n = 0;
    for (; n < 0x40; ++n) {
        uint8_t c = 0;
        if (!cardb::elf_read(game, title + static_cast<uint32_t>(n), &c, 1, err)) return false;
        if (c == 0) break;
        out[0xC0 + n] = c;
    }
    for (size_t i = 0; i < tail.size() && n < 0x40; ++i, ++n) out[0xC0 + n] = static_cast<uint8_t>(tail[i]);
    for (size_t o : {0x104, 0x144, 0x184}) std::memcpy(&out[o], "icon.00", 7);
    return true;
}

std::string time_name() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tm);
    return buf;
}

// Copies every file of the save folder and compares the copies. False: do not touch the save.
bool back_up(const fs::path& root, const std::string& name, std::string& where, std::string& err) {
    const fs::path from = root / name;
    std::error_code ec;
    const fs::path base = root.parent_path() / "mc0_backup";
    fs::path to;
    const std::string stamp = time_name();
    for (int i = 0; i < 100; ++i) {
        to = base / (i == 0 ? stamp : stamp + "-" + std::to_string(i));
        if (!fs::exists(to, ec)) break;
        to.clear();
    }
    if (to.empty() || !fs::create_directories(to / name, ec)) {
        err = "cannot make the backup folder";
        return false;
    }
    size_t n = 0;
    fs::directory_iterator it(from, ec);
    if (ec) {
        err = "cannot read the save folder";
        return false;
    }
    for (const fs::directory_entry& e : it) {
        if (!e.is_regular_file(ec)) continue;
        const fs::path dst = to / name / e.path().filename();
        Bytes a, b;
        if (!read_all(e.path(), a) || !write_all(dst, a) || !read_all(dst, b) || a != b) {
            err = "the backup of " + e.path().filename().string() + " failed";
            return false;
        }
        ++n;
    }
    if (n == 0) {
        err = "nothing to back up";
        return false;
    }
    where = to.string();
    return true;
}

}  // namespace

std::string save_root(const std::string& memcard, bool memcard_write, const std::string& game_dir) {
    std::error_code ec;
    fs::path p;
    if (!memcard_write) return {};
    if (!memcard.empty()) {
        p = fs::absolute(memcard, ec);
    } else if (!game_dir.empty()) {
        p = fs::absolute(game_dir, ec) / "mc0";
    }
    if (ec || p.empty()) return {};
    p = p.lexically_normal();
    if (!p.has_filename()) p = p.parent_path();   // a trailing slash
    const fs::path real = fs::weakly_canonical(p, ec);
    for (const fs::path& part : ec ? p : real) {
        if (part == "save_snapshot") return {};
    }
    return p.string();
}

SlotState inspect_slot(const std::string& root, const IFileSource& game) {   // FUN_0033ED50
    std::error_code ec;
    const fs::path dir = fs::path(root) / kSysName;
    if (!fs::exists(dir, ec)) return SlotState::kNew;
    Bytes data, icon;
    std::string err;
    if (!load_icon(game, icon, err)) return SlotState::kBroken;
    if (fs::file_size(dir / "icon.sys", ec) != kIconSys || ec) return SlotState::kBroken;
    if (fs::file_size(dir / "icon.00", ec) != icon.size() || ec) return SlotState::kBroken;
    if (!read_all(dir / kSysName, data) || data.size() != kHeader + kPayload) return SlotState::kBroken;
    if (get32(data, 8) != kPayload || get32(data, 0) != 0 || get32(data, 4) != 0xFFFFu) return SlotState::kBroken;
    return SlotState::kValid;
}

bool write_save(const std::string& root, const IFileSource& game, SaveData& save, std::string& backup, std::string& err) {
    backup.clear();
    if (root.empty()) {
        err = "no folder to save to (a folder given with --memcard is read-only without --memcard-write)";
        return false;
    }
    // Only a whole `sys` that came from a save file: a zeroed buffer lacks the start values of the game.
    if (save.sys.size() != kPayload || !save.usable() || save.path.empty()) {
        err = "the game in memory did not come from a save file";
        return false;
    }
    Bytes data(kHeader + kPayload);
    std::memcpy(&data[kHeader], save.sys.data(), kPayload);
    const uint32_t head[4] = {0, 0xFFFFu, static_cast<uint32_t>(kPayload), crc16_ccitt(save.sys.data(), kPayload)};
    for (size_t i = 0; i < 4; ++i) put32(data, 4 * i, head[i]);
    if (!write_folder(root, kSysName, game, 0, "", data, backup, err)) return false;
    for (int i = 0; i < 4; ++i) save.header[i] = head[i];
    save.path = (fs::path(root) / kSysName / kSysName).string();
    return true;
}

bool read_file(const std::string& path, std::vector<uint8_t>& out) { return read_all(path, out); }

bool write_folder(const std::string& root, const std::string& name, const IFileSource& game, uint32_t icon_type, const std::string& title_tail,
                  const std::vector<uint8_t>& data, std::string& backup, std::string& err) {
    backup.clear();
    if (root.empty()) {
        err = "no folder to save to";
        return false;
    }
    Bytes icon, icon_sys;
    if (!load_icon(game, icon, err) || !build_icon_sys(game, icon_type, title_tail, icon_sys, err)) return false;

    std::error_code ec;
    const fs::path base(root), dir = base / name;
    if (fs::exists(dir, ec)) {
        if (!back_up(base, name, backup, err)) return false;
    } else if (ec || (!fs::create_directories(dir, ec) || ec)) {
        err = "cannot make the save folder";
        return false;
    }

    const struct { const char* name; const Bytes* bytes; } files[3] = {{name.c_str(), &data}, {"icon.00", &icon}, {"icon.sys", &icon_sys}};
    const auto tmp = [&dir](const char* file) { return dir / (std::string(file) + ".new"); };
    bool ok = true;
    for (const auto& f : files) {
        Bytes back;
        if (!write_all(tmp(f.name), *f.bytes) || !read_all(tmp(f.name), back) || back != *f.bytes) {
            err = std::string("cannot write ") + f.name;
            ok = false;
            break;
        }
    }
    if (ok) {
        for (const auto& f : files) {
            fs::rename(tmp(f.name), dir / f.name, ec);   // replaces the old file in one step
            if (ec) {
                err = std::string("cannot replace ") + f.name + ": " + ec.message();
                ok = false;
                break;
            }
        }
    }
    if (!ok) {
        for (const auto& f : files) fs::remove(tmp(f.name), ec);
        return false;
    }
    return true;
}

}  // namespace saveio
