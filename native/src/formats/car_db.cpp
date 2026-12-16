#include "formats/car_db.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "formats/toc.h"

namespace cardb {
namespace {

constexpr uint32_t kElfLoadBase = 0x100000;   // kaido_model.py: file offset = 0x80 + vaddr - 0x100000
constexpr uint64_t kElfLoadFileOff = 0x80;
constexpr uint32_t kPtLoad = 1;

// CAR_TBL of kaido_model.py: row (by model id parity, or row 2 for ids >= 0x17C) -> TOC offsets from the base.
// Entry 0 = shared, entries 1..5 = LOD0..LOD4.
constexpr uint32_t kCarTbl[3][6] = {{10, 1, 3, 5, 7, 9}, {10, 0, 2, 4, 6, 8}, {5, 0, 1, 2, 3, 4}};

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

// File offset of a virtual address through the ELF32 PT_LOAD segments (read-only).
bool elf_file_offset(const IFileSource& game, uint32_t vaddr, uint64_t& off, std::string& err) {
    uint64_t size = 0;
    if (!game.size(kElfName, size) || size < 0x34) {
        err = std::string(kElfName) + " not found or too short";
        return false;
    }
    uint8_t eh[0x34];
    if (!game.read(kElfName, 0, eh, sizeof eh)) {
        err = std::string("cannot read ") + kElfName;
        return false;
    }
    if (std::memcmp(eh, "\x7f" "ELF", 4) != 0 || eh[4] != 1) {
        err = std::string(kElfName) + " is not a 32-bit ELF";
        return false;
    }
    const uint32_t phoff = le32(eh + 0x1C);
    const uint16_t phentsize = le16(eh + 0x2A);
    const uint16_t phnum = le16(eh + 0x2C);
    if (phentsize < 0x20) {
        err = "bad ELF program header size";
        return false;
    }
    for (uint16_t i = 0; i < phnum; ++i) {
        uint8_t ph[0x20];
        const uint64_t at = uint64_t(phoff) + uint64_t(i) * phentsize;
        if (at + sizeof ph > size || !game.read(kElfName, at, ph, sizeof ph)) {
            err = "ELF program header past the end of the file";
            return false;
        }
        if (le32(ph) != kPtLoad) continue;
        const uint32_t p_offset = le32(ph + 4), p_vaddr = le32(ph + 8), p_filesz = le32(ph + 16);
        if (vaddr >= p_vaddr && uint64_t(vaddr) - p_vaddr < p_filesz) {
            off = uint64_t(p_offset) + (vaddr - p_vaddr);
            return true;
        }
    }
    err = "address not in any PT_LOAD segment of " + std::string(kElfName);
    return false;
}

bool read_car_db(const IFileSource& game, uint32_t car_id, size_t need_end, std::vector<uint8_t>& db, size_t& base, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    if (!toc.read_entry(game, kCarDbToc, db, err)) return false;
    base = static_cast<size_t>(car_id) * kCarDbRecBytes;
    if (base + need_end > db.size()) {
        err = "car id " + std::to_string(car_id) + " out of range in car DB";
        return false;
    }
    return true;
}

}  // namespace

bool elf_read(const IFileSource& game, uint32_t va, uint8_t* out, size_t n, std::string& err) {
    uint64_t off = 0;
    if (!elf_file_offset(game, va, off, err)) return false;
    if (!game.read(kElfName, off, out, n)) {
        err = "ELF read past the end of " + std::string(kElfName);
        return false;
    }
    return true;
}

bool model_id_of_car(const IFileSource& game, uint32_t car_id, uint32_t flag, uint16_t& model_id, std::string& err) {
    uint64_t base_off = 0;
    if (!elf_file_offset(game, kCarModelTable, base_off, err)) return false;
    // kaido_model.py uses this fixed mapping; the PT_LOAD lookup must agree with it.
    if (base_off != kElfLoadFileOff + kCarModelTable - kElfLoadBase) {
        err = "PT_LOAD mapping of the car table differs from kaido_model.py";
        return false;
    }
    uint8_t v[2];
    const uint64_t off = base_off + 4ull * car_id + 2ull * flag;
    if (!game.read(kElfName, off, v, sizeof v)) {
        err = "car table entry past the end of " + std::string(kElfName);
        return false;
    }
    model_id = le16(v);
    return true;
}

bool maker_id_of_car(const IFileSource& game, uint32_t car_id, uint8_t& maker_id, std::string& err) {
    std::vector<uint8_t> db;
    size_t base = 0;
    if (!read_car_db(game, car_id, kCarDbMakerOff + 1, db, base, err)) return false;
    maker_id = db[base + kCarDbMakerOff];
    return true;
}

bool dimensions_of_car(const IFileSource& game, uint32_t car_id, uint32_t& length_mm, uint32_t& height_mm, std::string& err) {
    std::vector<uint8_t> db;
    size_t base = 0;
    const size_t need_end = std::max(kCarDbLengthOff, kCarDbHeightOff) + 4;
    if (!read_car_db(game, car_id, need_end, db, base, err)) return false;
    length_mm = le32(db.data() + base + kCarDbLengthOff);
    height_mm = le32(db.data() + base + kCarDbHeightOff);
    return true;
}

CarTocIds toc_ids_of_model(uint32_t model_id) {
    CarTocIds out;
    out.model_id = model_id;
    uint32_t base;
    const uint32_t* row;
    if (model_id < 0x17C) {
        base = (model_id >> 1) * 11 + 0x2A;
        row = kCarTbl[model_id & 1];
    } else {
        base = (model_id - 0x17C) * 6 + 0x82A + 0x2A;
        row = kCarTbl[2];
    }
    out.shared = base + row[0];
    for (int k = 0; k < 5; ++k) out.lod[k] = base + row[k + 1];
    return out;
}

uint32_t room_toc(uint32_t env_id) { return kRoomTocBase + env_id; }

}  // namespace cardb
