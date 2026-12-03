#include "vfs/iso_source.h"

#include <cstring>

namespace {

constexpr uint64_t kSector = 2048;
constexpr uint64_t kPvdOffset = 16 * kSector;

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

char upper(char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 32) : c; }

// Splits "A/B\C" into upper-case components, dropping empty and "." parts.
bool split_path(const std::string& path, std::vector<std::string>& parts) {
    parts.clear();
    std::string cur;
    auto flush = [&]() {
        if (!cur.empty() && cur != ".") {
            if (cur == "..") return false;
            parts.push_back(cur);
        }
        cur.clear();
        return true;
    };
    for (char c : path) {
        if (c == '/' || c == '\\') {
            if (!flush()) return false;
        } else {
            cur.push_back(upper(c));
        }
    }
    return flush();
}

// Parses the directory record at p. Returns the record name (version suffix removed).
bool parse_record(const uint8_t* p, uint32_t& lba, uint64_t& size, bool& dir, std::string& name) {
    uint8_t nlen = p[32];
    if (33 + nlen > p[0]) return false;
    lba = le32(p + 2);
    size = le32(p + 10);
    dir = (p[25] & 0x02) != 0;
    name.assign(reinterpret_cast<const char*>(p + 33), nlen);
    if (!dir) {
        size_t semi = name.find(';');
        if (semi != std::string::npos) name.resize(semi);
    }
    for (char& c : name) c = upper(c);
    return true;
}

}  // namespace

bool IsoSource::open(const std::string& image_path, std::string& err) {
    image_path_ = image_path;
    file_.open(image_path, std::ios::binary);
    if (!file_) {
        err = "cannot open " + image_path;
        return false;
    }
    uint8_t pvd[kSector];
    if (!read_bytes(kPvdOffset, pvd, kSector)) {
        err = "image too short for an ISO9660 volume descriptor";
        return false;
    }
    if (pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) {
        err = "no ISO9660 primary volume descriptor at sector 16 (2048-byte sectors expected)";
        return false;
    }
    uint32_t lba = 0;
    uint64_t size = 0;
    bool dir = false;
    std::string name;
    if (!parse_record(pvd + 156, lba, size, dir, name) || !dir) {
        err = "bad root directory record";
        return false;
    }
    root_ = Entry{lba, size, true};
    return true;
}

bool IsoSource::read_bytes(uint64_t pos, void* dst, uint64_t len) const {
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(pos));
    if (!file_) return false;
    file_.read(static_cast<char*>(dst), static_cast<std::streamsize>(len));
    return static_cast<uint64_t>(file_.gcount()) == len;
}

bool IsoSource::read_directory(const Entry& dir, std::vector<uint8_t>& data) const {
    data.resize(dir.size);
    if (dir.size == 0) return true;
    return read_bytes(static_cast<uint64_t>(dir.lba) * kSector, data.data(), dir.size);
}

bool IsoSource::lookup(const std::string& path, Entry& out) const {
    std::vector<std::string> parts;
    if (!split_path(path, parts)) return false;

    std::string key;
    for (const auto& p : parts) key += "/" + p;
    if (key.empty()) {
        out = root_;
        return true;
    }

    std::lock_guard<std::mutex> lock(mu_);
    auto hit = cache_.find(key);
    if (hit != cache_.end()) {
        out = hit->second;
        return true;
    }

    Entry cur = root_;
    std::vector<uint8_t> data;
    for (const auto& want : parts) {
        if (!cur.dir || !read_directory(cur, data)) return false;
        bool found = false;
        size_t off = 0;
        while (off < data.size()) {
            uint8_t len = data[off];
            if (len == 0) {
                // Records do not span sectors: skip to the next sector boundary.
                off = static_cast<size_t>((off / kSector + 1) * kSector);
                continue;
            }
            if (off + len > data.size()) break;
            uint32_t lba = 0;
            uint64_t size = 0;
            bool dir = false;
            std::string name;
            if (parse_record(data.data() + off, lba, size, dir, name) && name == want) {
                // Skip "." (0x00) and ".." (0x01) records: their names are not printable.
                cur = Entry{lba, size, dir};
                found = true;
                break;
            }
            off += len;
        }
        if (!found) return false;
    }
    cache_[key] = cur;
    out = cur;
    return true;
}

bool IsoSource::exists(const std::string& path) const {
    Entry e;
    return lookup(path, e) && !e.dir;
}

bool IsoSource::size(const std::string& path, uint64_t& out) const {
    Entry e;
    if (!lookup(path, e) || e.dir) return false;
    out = e.size;
    return true;
}

bool IsoSource::read(const std::string& path, uint64_t offset, void* dst, uint64_t len) const {
    Entry e;
    if (!lookup(path, e) || e.dir) return false;
    if (offset > e.size || len > e.size - offset) return false;
    std::lock_guard<std::mutex> lock(mu_);
    return read_bytes(static_cast<uint64_t>(e.lba) * kSector + offset, dst, len);
}
