#pragma once
// CA points of a race: points for sliding inside the "caps", stretches of the course (rules of kind 1; practice.md section 8).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "formats/car_db.h"
#include "game/car_physics.h"
#include "vfs/file_source.h"

namespace game {

// Test of kind 6 (CAT): points asked for in each cap (ELF table 0x3C7070, rows of 0x24 bytes: number, points).
inline std::vector<int> cap_marks(const IFileSource& game, int row) {
    std::array<uint8_t, 0x24> b{};
    std::string err;
    std::vector<int> marks;
    if (row < 0 || row >= 0x40 || !cardb::elf_read(game, 0x3C7070 + 0x24 * static_cast<uint32_t>(row), b.data(), b.size(), err)) return marks;
    const auto word = [&](size_t i) { return b[4 * i] | b[4 * i + 1] << 8 | b[4 * i + 2] << 16 | b[4 * i + 3] << 24; };
    for (int i = 0, n = std::clamp(word(0), 0, 8); i < n; ++i) marks.push_back(word(static_cast<size_t>(i) + 1));
    return marks;
}

class CaPoints {
public:
    // caps: first and last road piece of each, as numbers along the course. Only those between the start and the goal count.
    void init(const std::vector<std::pair<int, int>>& caps, int start, int goal) {
        *this = CaPoints{};
        caps_ = caps;
        step_ = goal > start ? 1 : -1;
        const int lo = std::min(start, goal), hi = std::max(start, goal);
        const auto in = [&](int i) { return lo <= i && i < hi; };
        for (int i = 0; i < static_cast<int>(caps.size()); ++i) {
            const auto& c = caps[static_cast<size_t>(i)];
            if (!in(c.first) || !in(c.second)) continue;
            if (rest_ == 0 || step_ < 0) next_ = i;
            ++rest_;
        }
    }

    // One tick (FUN_001B7880). at = road piece under the car, slip = car+0x6C (rad), hit = the car touches a wall.
    void tick(const CarPhysics& car, int at, float slip, bool hit) {
        if (rest_ == 0 || next_ < 0 || next_ >= static_cast<int>(caps_.size())) return;
        const auto [a, b] = std::minmax(caps_[static_cast<size_t>(next_)].first, caps_[static_cast<size_t>(next_)].second);
        const bool in = a <= at && at <= b;
        if (!inside_) {
            if (in) {
                inside_ = true;
                lost_ = false;
                section_ = 0;
            }
            return;
        }
        section_ += points(car, slip);
        if (!in) {
            leave();
            const int before = combo_;
            combo_ = section_ < kGood ? 0 : combo_ + 1;
            total_ += section_ + (combo_ > before ? bonus() : 0);
        } else if (hit || car.state().speed_ms * 3.6f < 3.0f) {
            leave();
            lost_ = true;
            section_ = 0;
            combo_ = 0;
        }
    }

    int section() const { return section_; }   // points of this cap, or of the last one
    int total() const { return total_; }
    int rest() const { return rest_; }
    void end_combo() { combo_ = 0; }
    int combo() const { return combo_; }       // caps in a row with 1000 points or more
    bool inside() const { return inside_; }
    bool lost() const { return lost_; }        // the last cap ended at a wall or at a standstill

    // FUN_001B65F0: drift points for one tick (used by caps and GYMKHANA CA).
    static int drift_points(const CarPhysics& car, float slip) { return points(car, slip); }

private:
    static constexpr int kGood = 1000;

    void leave() {
        inside_ = false;
        next_ += step_;
        --rest_;
    }
    int bonus() const { return combo_ < 2 ? 0 : combo_ == 2 ? 1000 : combo_ == 3 ? 1500 : combo_ == 4 ? 2000 : 3000; }

    // FUN_001B65F0.
    static int points(const CarPhysics& car, float slip) {
        const CarPhysicsState& s = car.state();
        float p = std::fabs(slip * 57.29578f);
        if (p < 10.0f || s.speed_ms < 8.333333f) return 0;
        p *= s.speed_ms * ((s.speed_ms - 8.333333f) * 0.1f / 2.7777777f + 1.0f);
        if (-s.steer_angle * slip < 0.0f) p *= 1.5f;   // counter steer
        const int spin = (s.wheel_slip_x[0] > 0.3f) + (s.wheel_slip_x[1] > 0.3f);
        if (spin > 0) p *= static_cast<float>(spin) * 0.2f + 1.0f;
        const bool cut = s.rev_cut || (s.shift_timer > 0.0f && s.old_gear != 0);
        const float throttle = cut ? 0.0f : s.gear == -1 ? s.rev_throttle : s.throttle;
        // The game compares the revs with half of a fraction, so any speed of the engine will do.
        if (throttle > 0.5f && s.rpm > car.spec().redline_frac * 0.5f) p *= 1.2f;
        p *= (car.front_share_now() * 0.3f + 1.0f) * 0.02f;
        return static_cast<int>(p);
    }

    std::vector<std::pair<int, int>> caps_;
    int step_ = 1, next_ = -1, rest_ = 0;
    int section_ = 0, total_ = 0, combo_ = 0;
    bool inside_ = false, lost_ = false;
};

// What the HUD shows of it (FUN_001DA830, FUN_001EEFA0): the counter of the cap runs over into the total afterwards; words come up
// beside the car. Six motions of the package 19269, each at a frame of its sequence.
class CaView {
public:
    enum Slot { kRise, kPop, kAction, kPraise, kCombo, kLost, kSlots };
    static constexpr int kLen[kSlots] = {20, 18, 90, 90, 104, 90};
    enum class Sound { kNone, kAction, kGood, kLost };

    void reset() { *this = CaView{}; }

    void tick(const CaPoints& p, bool race_over) {
        sound = Sound::kNone;
        const bool was_in = in_, was_rising = rising_, was_lost = lost_, was_out = out_;
        const int section = p.section();
        in_ = p.inside();
        rising_ = in_ && shown < section;
        lost_ = p.lost();
        out_ = !in_ && !lost_;
        if (in_) drain_ = false;
        const bool good = out_ && section >= 100, many = good && p.combo() >= 2;
        if (!drain_) shown = std::min(section, 99999);
        else shown = race_over ? 0 : std::max(0, shown - 20);
        total = std::clamp(!drain_ && !out_ ? p.total() : p.total() - shown, 0, 999999);
        rest = p.rest();

        if (in_ && !was_in) {
            start(kAction);
            sound = Sound::kAction;
        } else if (!in_ && was_in) {
            stop(kAction);
        }
        if (in_) play(kAction);
        if (rising_ && !was_rising) start(kRise);
        else if (!rising_ && was_rising) stop(kRise);
        if (rising_ && !play(kRise)) start(kRise);
        if (lost_ && !was_lost) {
            start(kLost);
            sound = Sound::kLost;
        } else if (!lost_ && was_lost) {
            stop(kLost);
        }
        if (lost_) play(kLost);
        if (!out_) {
            if (was_out) for (Slot s : {kPop, kPraise, kCombo}) stop(s);
            return;
        }
        if (!was_out && begun_) {
            start(kPop);
            if (good) {
                praise = section <= 1000 ? 4 : section <= 2500 ? 3 : section <= 4000 ? 2 : section <= 7500 ? 5 : 6;
                start(kPraise);
                if (section >= 1000) sound = Sound::kGood;
            }
            if (many) {
                bonus = p.combo() == 2 ? 10 : p.combo() == 3 ? 14 : p.combo() == 4 ? 20 : 30;
                start(kCombo);
            }
        }
        begun_ = true;
        bool busy = play(kPop);
        if (!busy) drain_ = true;
        busy = good && play(kPraise);
        if (!busy && many) play(kCombo);
    }

    bool rising() const { return rising_; }

    int shown = 0, total = 0, rest = 0;
    int praise = 4;     // picture of the word after a cap
    int bonus = 10;     // pictures of the two digits before "00", from picture 11 on ("5" is picture 15)
    int at[kSlots] = {kLen[0], kLen[1], kLen[2], kLen[3], kLen[4], kLen[5]};   // at its end a motion shows nothing (the digits: at rest)
    Sound sound = Sound::kNone;

private:
    void start(Slot s) {
        at[s] = next_[s] = 0;
        on_[s] = true;
    }
    void stop(Slot s) {
        at[s] = kLen[s];
        on_[s] = false;
    }
    bool play(Slot s) {
        if (!on_[s]) return false;
        at[s] = next_[s]++;
        if (at[s] >= kLen[s]) on_[s] = false;
        return true;
    }

    int next_[kSlots] = {};
    bool on_[kSlots] = {};
    bool in_ = false, rising_ = false, lost_ = false, out_ = false, drain_ = false, begun_ = false;
};

}  // namespace game
