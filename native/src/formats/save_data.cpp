#include "formats/save_data.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace saveio {
namespace fs = std::filesystem;

namespace {
constexpr size_t kHeaderSize = 16;
constexpr size_t kZeroPayload = 0x21E28;  // payload size of the reference SYS.00 (all reads stay inside it)
constexpr int kMaxCarHops = 256;          // guard on the owned-car list walk (the reference save never walks it)

bool read_file(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);  // read-only
    if (!f) return false;
    f.seekg(0, std::ios::end);
    const std::streamoff n = f.tellg();
    if (n < 0) return false;
    f.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(n));
    return out.empty() || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), n));
}

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

std::string find_save_path(const std::string& memcard, const std::string& game_dir) {
    std::vector<std::string> roots;
    if (!memcard.empty()) {
        roots.push_back(memcard);
    } else {
        if (!game_dir.empty()) {
            std::error_code ec;
            const fs::path g = fs::absolute(game_dir, ec);
            roots.push_back((g / "mc0").string());
            roots.push_back((g.parent_path() / "build" / "native_ref" / "save_snapshot" / "mc0").string());
        }
    }
    for (const std::string& root : roots) {
        const fs::path p = fs::path(root) / kSysName / kSysName;
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) return p.string();
    }
    return {};
}
}  // namespace

uint16_t crc16_ccitt(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 0x8000u) ? static_cast<uint16_t>((crc << 1) ^ 0x1021u) : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

SaveData SaveData::zeroed() {
    SaveData s;
    s.sys.assign(kZeroPayload, 0);
    return s;
}

uint32_t SaveData::u32(size_t o) const { return o + 4 <= sys.size() ? le32(&sys[o]) : 0; }
int32_t SaveData::s32(size_t o) const { return static_cast<int32_t>(u32(o)); }
int16_t SaveData::s16(size_t o) const {
    return o + 2 <= sys.size() ? static_cast<int16_t>(sys[o] | (sys[o + 1] << 8)) : 0;
}
uint8_t SaveData::u8(size_t o) const { return o < sys.size() ? sys[o] : 0; }
void SaveData::set_u8(size_t o, uint8_t v) {
    if (o < sys.size()) sys[o] = v;
}
void SaveData::set_s32(size_t o, int32_t v) {
    if (o + 4 > sys.size()) return;
    const uint32_t u = static_cast<uint32_t>(v);
    for (int i = 0; i < 4; ++i) sys[o + i] = static_cast<uint8_t>(u >> (8 * i));
}
void SaveData::set_car_byte(size_t o, uint8_t v) {
    if (!usable() || o >= 0xD8) return;
    const size_t base = car_record_offset();
    if (base + o < sys.size()) sys[base + o] = v;
}

bool SaveData::eight_icons() const { return u32(0x04) != 0 || (u32(0xCD4) & 4u) != 0; }

// kaido_save.car_record_offset: index -1 = the "current" record at 0x3880; otherwise walk the owned-car list.
size_t SaveData::car_record_offset() const {
    const int32_t idx = s32(0x387C);
    if (idx == -1) return 0x3880;
    int node = s16(0xE40);
    for (int32_t i = 0; i < idx && i < kMaxCarHops; ++i) {
        if (node < 0) break;
        node = s16(0xD74 + 4 * static_cast<size_t>(node));
    }
    if (node < 0) return 0xE48;
    return 0xE48 + 0xD8 * static_cast<size_t>(s16(0xD76 + 4 * static_cast<size_t>(node)));
}

void SaveData::select_car(int index) {
    if (sys.size() < 0x3880) return;
    for (int i = 0; i < 4; ++i) sys[0x387C + i] = static_cast<uint8_t>(static_cast<uint32_t>(index) >> (8 * i));
}

void SaveData::reorder_cars(const std::vector<int>& from) {
    if (sys.size() < 0x3880 || from.size() != static_cast<size_t>(owned_cars())) return;
    std::vector<size_t> at;       // of the record numbers, in the order of the list
    std::vector<int16_t> record;
    for (int node = s16(0xE40); node >= 0 && at.size() < from.size(); node = s16(0xD74 + 4 * static_cast<size_t>(node))) {
        at.push_back(0xD76 + 4 * static_cast<size_t>(node));
        record.push_back(s16(at.back()));
    }
    if (at.size() != from.size()) return;
    const int current = current_index();
    for (size_t i = 0; i < at.size(); ++i) {
        const int16_t r = record[static_cast<size_t>(from[i])];
        sys[at[i]] = static_cast<uint8_t>(r);
        sys[at[i] + 1] = static_cast<uint8_t>(r >> 8);
        if (from[i] == current) select_car(static_cast<int>(i));
    }
}

void SaveData::set_options(int music15, int effects15, bool vibration) {
    if (sys.size() < 0x21D70) return;
    sys[0x21D6C] = static_cast<uint8_t>(music15);
    sys[0x21D6D] = static_cast<uint8_t>(effects15);
    for (size_t i = 0; i < 4; ++i) sys[0x21D64 + i] = i == 0 && vibration ? 1 : 0;
}

const uint8_t* SaveData::car_record() const {
    const size_t o = car_record_offset();
    return usable() && o + 0xD8 <= sys.size() ? &sys[o] : nullptr;
}

int16_t SaveData::car_model() const { return s16(car_record_offset() + 8); }

int8_t SaveData::car_s8(size_t off) const { return static_cast<int8_t>(u8(car_record_offset() + off)); }

int16_t SaveData::car_s16(size_t off) const { return s16(car_record_offset() + off); }

uint8_t SaveData::car_u8(size_t off) const { return u8(car_record_offset() + off); }

HeaderStrip SaveData::header_strip() const {
    HeaderStrip h;
    const int32_t d = days();
    const int32_t n = (d > 1 ? d : 1) - 1;
    h.days = d < 999 ? d : 999;
    h.month = (n / 28) % 12 + 1;
    h.week = (n / 7) % 4 + 1;
    h.weekday = n % 7;
    return h;
}

bool save_exists(const std::string& memcard, const std::string& game_dir) {
    return !find_save_path(memcard, game_dir).empty();
}

bool load_save(const std::string& memcard, const std::string& game_dir, SaveData& out, std::string& err) {
    const std::string found = find_save_path(memcard, game_dir);
    if (found.empty()) {
        err = std::string("save ") + kSysName + " not found";
        return false;
    }
    std::vector<uint8_t> raw;
    if (!read_file(found, raw)) {
        err = "cannot read " + found;
        return false;
    }
    if (raw.size() < kHeaderSize) {
        err = "save too short: " + found;
        return false;
    }
    SaveData s;
    for (int i = 0; i < 4; ++i) s.header[i] = le32(&raw[4 * i]);
    const size_t size = s.header[2];
    if (raw.size() != kHeaderSize + size) {
        err = "unexpected save size " + std::to_string(raw.size()) + " (header payload " + std::to_string(size) + ")";
        return false;
    }
    s.path = found;
    s.sys.assign(raw.begin() + kHeaderSize, raw.end());
    out = std::move(s);
    return true;
}

ReloadResult reload_save(const std::string& memcard, const std::string& game_dir, SaveData& out, std::string& err) {
    const std::string found = find_save_path(memcard, game_dir);
    if (found.empty()) {
        err = std::string("save ") + kSysName + " not found";
        return ReloadResult::kNoFile;
    }
    std::vector<uint8_t> raw;
    if (!read_file(found, raw)) {
        err = "cannot read " + found;
        return ReloadResult::kBadData;
    }
    if (raw.size() < kHeaderSize) {
        err = "save too short: " + found;
        return ReloadResult::kBadData;
    }
    SaveData s;
    for (int i = 0; i < 4; ++i) s.header[i] = le32(&raw[4 * i]);
    const size_t size = s.header[2];
    if (raw.size() != kHeaderSize + size) {
        err = "unexpected save size " + std::to_string(raw.size()) + " (header payload " + std::to_string(size) + ")";
        return ReloadResult::kBadData;
    }
    // FUN_0033CE40: CRC16 (poly 0x1021, init 0xFFFF, MSB first) over the payload must match header word 3 low 16 bits.
    const uint16_t got = crc16_ccitt(raw.data() + kHeaderSize, size);
    const uint16_t expected = static_cast<uint16_t>(s.header[3] & 0xFFFFu);
    if (got != expected) {
        err = "save CRC mismatch";
        return ReloadResult::kBadData;
    }
    s.path = found;
    s.sys.assign(raw.begin() + kHeaderSize, raw.end());
    s.generation = out.generation + 1;
    out = std::move(s);
    return ReloadResult::kOk;
}

}  // namespace saveio
