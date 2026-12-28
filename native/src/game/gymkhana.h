#pragma once
// GYMKHANA event tables (TOC 3103 TA, 3104 CA, 19239 gates), sponsor bonus (TOC 3126),
// gate-crossing rules, and table-3 award logic.
// Spec: native/docs/scenes/gymkhana.md.
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "formats/save_data.h"
#include "game/category.h"
#include "vfs/file_source.h"

namespace game {

struct GymkhanaTaRecord {
    std::array<uint32_t, 5> targets{};  // +0x00: target times (60 Hz frames)
    std::array<uint32_t, 5> prizes{};   // +0x14: CP prizes (units of 1,000)
    uint32_t c_exp = 0;                 // +0x28: class points (0 in all records)
};

struct GymkhanaCaRecord {
    uint32_t limit_frames = 0;          // +0x00: time limit (60 Hz frames)
    std::array<uint32_t, 5> targets{};  // +0x04: target points
    std::array<uint32_t, 5> prizes{};   // +0x18: CP prizes (units of 1,000)
    uint32_t c_exp = 0;                 // +0x2C: class points (0 in all records)
};

struct GymkhanaGate {
    int16_t a = 0;
    int16_t b = 0;
};

struct GymkhanaLevel {
    uint32_t cone_mask = 0x1FFu;
    std::vector<GymkhanaGate> gates;
};

struct SponsorRecord {
    int32_t values[6] = {};             // +0x08: per slot class (0..5)
    int16_t id = -1;                    // +0x24: sponsor id
};

// FUN_00253C90: course group 0..4 for GO PASS course 0..10.
inline int gymkhana_course_group(int course) {
    if (course <= 1) return 0;
    if (course <= 4) return 1;
    if (course <= 7) return 2;
    if (course <= 9) return 3;
    return 4;
}

class GymkhanaTable {
public:
    static constexpr uint32_t kTocTa = 3103;
    static constexpr uint32_t kTocCa = 3104;
    static constexpr uint32_t kTocGates = 19239;
    static constexpr uint32_t kTocSponsor = 3126;
    static constexpr int kLevels = 10;
    static constexpr int kGroups = 5;
    static constexpr int kRecords = kLevels * kGroups;
    static constexpr int kSponsors = 40;
    static constexpr size_t kTaBytes = 0x2C;
    static constexpr size_t kCaBytes = 0x30;
    static constexpr size_t kSponsorBytes = 0x28;

    bool load(const IFileSource& game, std::string& err);
    bool loaded() const { return loaded_; }

    const GymkhanaTaRecord& ta(int level, int course) const;
    const GymkhanaCaRecord& ca(int level, int course) const;
    const GymkhanaLevel& level(int l) const;
    int level_count() const { return static_cast<int>(levels_.size()); }

    // Builds a CategoryEvent representing this gymkhana run (kind 7 = TA, 8 = CA, table 3).
    CategoryEvent make_event(int course, int level, bool is_ca) const;

    // FUN_0032C910 / FUN_0031F910: raw sponsor bonus sum for a 0xD8-byte car record.
    int32_t sponsor_sum(const uint8_t* car_rec) const;
    // Sponsor bonus for category table 0 (NORMAL x1), 1 (ADVANCE x2), 2 (MASTER x3), 3 (GYMKHANA x f32[L]).
    int32_t sponsor_bonus(const uint8_t* car_rec, int cat_table, int gym_level = 0) const;

    // Cleared bits (gymkhana.md 0, 5): TA sys+0xD088+4c, CA sys+0xD05C+4c, bit L.
    static bool cleared(const saveio::SaveData& save, int course, int level, bool is_ca);

private:
    bool loaded_ = false;
    std::array<GymkhanaTaRecord, kRecords> ta_{};
    std::array<GymkhanaCaRecord, kRecords> ca_{};
    std::vector<GymkhanaLevel> levels_;
    std::array<SponsorRecord, kSponsors> sponsors_{};
    std::array<int32_t, 16> slot_class_{};     // ELF 0x3DDBC0
    std::array<float, 10> gym_mult_{};         // ELF 0x3B1EA0
    int16_t fallback_gates_[2] = {};           // ELF 0x3B1FC0 / 0x3B1FB8
};

// Pure gate-crossing state machine (FUN_001B7400 -> FUN_001B8620, gymkhana.md 4.1).
class GymkhanaRun {
public:
    void reset(const std::vector<GymkhanaGate>& gates, const std::vector<std::array<float, 3>>& grid,
               float start_x, float start_z);
    void clear();

    // Advances one tick with current car position (x, z). Returns true once finished.
    bool tick(float x, float z);

    int next() const { return next_; }
    int count() const { return static_cast<int>(gates_.size()); }
    bool finished() const { return count() > 0 && next_ >= count(); }
    bool active() const { return count() > 0; }
    bool current_gate(int& a, int& b) const;

private:
    std::vector<GymkhanaGate> gates_;
    std::vector<std::array<float, 2>> grid_xz_;
    float hist_x_[2] = {};
    float hist_z_[2] = {};
    int next_ = 0;
};

// Award table 3 (FUN_00230940, gymkhana.md 5): stats, CP every time, cleared bit on 1ST only, no items, no fans gain.
CategoryAward gymkhana_apply_award(saveio::SaveData& save, const CategoryTable& cat_table,
                                   const CategoryEvent& ev, int course, int level, bool is_ca,
                                   int rnk, int32_t sponsor_bonus);

// Gate arrow yaw in radians from grid indices (gymkhana.md 4.2).
// Returns false when the arrow should not be drawn (A == B or (A, B) == (20, 21)).
bool gymkhana_arrow_yaw(int a, int b, float& yaw_deg);

}  // namespace game
