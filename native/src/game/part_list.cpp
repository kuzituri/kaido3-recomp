#include "game/part_list.h"

#include <cstring>

#include "formats/car_db.h"
#include "formats/car_setup.h"
#include "formats/toc.h"

namespace game {
namespace {

constexpr uint32_t kTableVa = 0x3DEB00;   // u16 first id, u8 n[4]
constexpr size_t kRowBytes = 6, kWheelBytes = 0x2C, kWheelBrand = 0x28;
constexpr size_t kOwnedCounts = 0x4650, kOwnedBits = 0x4960;   // of the system save

// Some categories share the numbers of another one (muffler, LSD, tyres); these stand for them.
constexpr bool stands_alone(int cat) { return cat != 0 && cat != PartList::kMuffler && cat != PartList::kLsd && !(cat >= 25 && cat <= 28); }

}  // namespace

bool PartList::load(const IFileSource& game, std::string& err) {
    std::vector<uint8_t> raw(rows_.size() * kRowBytes), wheels;
    if (!cardb::elf_read(game, kTableVa, raw.data(), raw.size(), err)) return false;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const uint8_t* p = &raw[i * kRowBytes];
        rows_[i].first = p[0] | p[1] << 8;
        for (size_t k = 0; k < 4; ++k) rows_[i].n[k] = p[2 + k] == 0 ? 1 : p[2 + k];
    }
    BuildToc toc;
    if (!toc.load(game, err) || !toc.read_entry(game, carsetup::kWheelListToc, wheels, err)) return false;
    brand_.clear();
    maker_.clear();
    int cur_maker = -1;
    uint8_t prev_prefix[2] = {};
    for (size_t at = 0; at + kWheelBytes <= wheels.size(); at += kWheelBytes) {
        int32_t b;
        std::memcpy(&b, &wheels[at + kWheelBrand], sizeof b);
        brand_.push_back(b);
        if (cur_maker < 0 || wheels[at] != prev_prefix[0] || wheels[at + 1] != prev_prefix[1]) {
            ++cur_maker;
            prev_prefix[0] = wheels[at];
            prev_prefix[1] = wheels[at + 1];
        }
        maker_.push_back(cur_maker);
    }
    return true;
}

Part PartList::part(int id) const {
    Part p;
    p.id = id;
    for (int c = 0; c < static_cast<int>(rows_.size()); ++c) {
        const Row& r = rows_[static_cast<size_t>(c)];
        if (!stands_alone(c) || id < r.first || id >= r.first + r.size()) continue;
        const int k = id - r.first;
        p.cat = c;
        p.a = k / (r.n[1] * r.n[2] * r.n[3]) % r.n[0];
        p.type = k / (r.n[2] * r.n[3]) % r.n[1];
        p.maker = k / r.n[3] % r.n[2];
        p.level = k % r.n[3];
        break;
    }
    return p;
}

int PartList::id_of(int cat, int a, int type, int maker, int level) const {
    const Row& r = rows_[static_cast<size_t>(cat)];
    return r.first + level + (r.n[0] == 1 ? 0 : a * r.n[1] * r.n[2] * r.n[3]) + (r.n[1] == 1 ? 0 : type * r.n[2] * r.n[3]) +
           (r.n[2] == 1 ? 0 : maker * r.n[3]);
}

bool PartList::installed(const uint8_t* r, const Part& p) const {
    const int c = p.cat;
    const auto is = [&](int a, int type, int maker, int level) { return id_of(c, a, type, maker, level) == p.id; };
    if (c >= kEngineA && c <= kEngineC) return is(0, r[0x0A], r[0x0C + 2 * (c - 1)], r[0x0B + 2 * (c - 1)]);
    if (c >= kIntercooler && c <= kAirCleaner) return is(0, 0, r[0x14 + 2 * (c - 6)], r[0x13 + 2 * (c - 6)]);
    if (c >= kMuffler && c <= 11) return id_of(kMuffler, r[0x1A], r[0x19], 0, r[0x1B]) == p.id;
    if (c >= kLsd && c <= 19) return id_of(kLsd, 0, r[0x22], 0, r[0x23]) == p.id;
    if (c == kTyre) return is(0, r[0x29], 0, r[0x2A]) || is(0, r[0x2D], 0, r[0x2E]);
    if (c == kWheel) return is(0, 0, 0, r[0x2B]) || is(0, 0, 0, r[0x2F]);
    static constexpr struct { int cat; uint8_t at; } kPlain[] = {{5, 0x12}, {12, 0x1E}, {13, 0x1F}, {14, 0x20}, {15, 0x21}, {20, 0x24}, {21, 0x25}, {22, 0x27}, {23, 0x28},
        {29, 0x31}, {30, 0x32}, {31, 0x33}, {32, 0x34}, {33, 0x35}, {34, 0x37}, {35, 0x38}, {36, 0x39}, {37, 0x3D}, {38, 0x3F}};
    for (const auto& q : kPlain)
        if (q.cat == c) return is(0, 0, 0, r[q.at]);
    return false;
}

void PartList::fit(uint8_t* r, const Part& p) const {
    if (!r) return;
    const int c = p.cat;
    if (c >= kEngineA && c <= kEngineC) {
        r[0x0A] = static_cast<uint8_t>(p.type);
        r[0x19] = static_cast<uint8_t>(p.type);
        r[0x0B + 2 * (c - 1)] = static_cast<uint8_t>(p.level);
        r[0x0C + 2 * (c - 1)] = static_cast<uint8_t>(p.maker);
    } else if (c == kTurboKit) {
        r[0x12] = static_cast<uint8_t>(p.level);
    } else if (c >= kIntercooler && c <= kAirCleaner) {
        r[0x13 + 2 * (c - 6)] = static_cast<uint8_t>(p.level);
        r[0x14 + 2 * (c - 6)] = static_cast<uint8_t>(p.maker);
    } else if (c >= kMuffler && c <= 11) {
        r[0x19] = static_cast<uint8_t>(p.type);
        r[0x1A] = static_cast<uint8_t>(c == 10 ? 0 : c == 11 ? 1 : p.a);
        r[0x1B] = static_cast<uint8_t>(p.level);
    } else if (c >= kLsd && c <= 19) {
        r[0x22] = static_cast<uint8_t>(p.type);
        r[0x23] = static_cast<uint8_t>(p.level);
    } else if (c >= kTyre && c <= 28) {
        r[0x29] = static_cast<uint8_t>(p.type);
        r[0x2A] = static_cast<uint8_t>(p.level);
        r[0x2D] = static_cast<uint8_t>(p.type);
        r[0x2E] = static_cast<uint8_t>(p.level);
    } else if (c == kWheel) {
        r[0x2B] = static_cast<uint8_t>(p.level);
        r[0x2F] = static_cast<uint8_t>(p.level);
    } else {
        static constexpr struct { int cat; uint8_t at; } kPlain[] = {
            {12, 0x1E}, {13, 0x1F}, {14, 0x20}, {15, 0x21},
            {20, 0x24}, {21, 0x25}, {22, 0x27}, {23, 0x28},
            {29, 0x31}, {30, 0x32}, {31, 0x33}, {32, 0x34}, {33, 0x35},
            {34, 0x37}, {35, 0x38}, {36, 0x39}, {37, 0x3D}, {38, 0x3F},
        };
        for (const auto& q : kPlain) {
            if (q.cat == c) {
                r[q.at] = static_cast<uint8_t>(p.level);
                return;
            }
        }
    }
}

std::vector<PartList::Spare> PartList::spares(const saveio::SaveData& s, const uint8_t* record) const {
    std::vector<Spare> out;
    for (int id = 0; id < kParts; ++id) {
        const size_t u = static_cast<size_t>(id);
        if ((s.u32(kOwnedBits + u / 32 * 4) >> (u % 32) & 1) == 0) continue;
        Spare e;
        e.part = part(id);
        if (e.part.level == 0 || e.part.cat == 0 || e.part.cat == kEcu || e.part.cat == 0x23 || e.part.cat == 0x26) continue;
        e.count = s.u8(kOwnedCounts + u);
        e.installed = record != nullptr && installed(record, e.part);
        out.push_back(e);
    }
    return out;
}

int PartList::wheel_number(int id) const {
    int n = 0;
    for (int i = 1; i <= id; ++i) n += wheel_brand(i) == wheel_brand(id);
    return n;
}

}  // namespace game
