#pragma once
// Corner arrows of the race HUD (FUN_002007F0 / FUN_00200AD0 build the list of the corners ahead, FUN_001F61A0 keeps the ones on screen).
// Spec: native/docs/scenes/race_courses.md. The corner lists are read from the ELF, the course line from BUILD.DAT.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/course_table.h"
#include "vfs/file_source.h"

namespace game {

struct CornerArrow {
    int kind = 0xB;    // 0..10, 0xB = none
    float t = 0.9f;    // 0..0.1 slides in, 0.9 holds, 0.9..1 slides out
    int id = -1;       // entry of the list
};

class CornerArrows {
public:
    // Table 0x3D6710: one list per course and direction, 12 bytes per corner {first, last, kind}, closed by kind 0xB. A position on the
    // course is 32 * point of the course line, counted from the first section.
    bool load(const IFileSource& game, const CourseInfo& ci, std::string& err) {
        *this = CornerArrows{};
        uint32_t va = 0;
        if (!word(game, 0x3D6710u + 8u * static_cast<uint32_t>(ci.sel.course) + (ci.sel.dir ? 4u : 0u), va, err)) return false;
        BuildToc toc;
        std::vector<uint8_t> d;
        if (!toc.load(game, err) || !toc.read_entry(game, ci.line, d, err)) return false;
        const CourseLine line(d);
        std::vector<int> starts;
        for (int s = 0; s < line.sections(); ++s) {
            starts.push_back(static_cast<int>(pts_.size()));
            if (s == ci.start_section) at_ = static_cast<int>(pts_.size()) + ci.start_point;
            for (int i = 0; i < line.count(s); ++i) {
                std::array<float, 3> p{};
                if (!line.point(s, i, 0, p.data())) {
                    err = "corner arrows: course line too short";
                    return false;
                }
                pts_.push_back(p);
            }
        }
        for (int i = 0; va != 0 && i < 256; ++i) {
            uint32_t a = 0, b = 0, k = 0;
            const uint32_t e = va + 12u * static_cast<uint32_t>(i);
            if (!word(game, e, a, err) || !word(game, e + 4, b, err) || !word(game, e + 8, k, err)) return false;
            if ((k & 0xFF) == 0xB) break;
            list_.push_back({static_cast<int>(a), static_cast<int>(b), static_cast<int>(k & 0xFF)});
        }
        up_ = ci.sel.dir != 0;
        // FUN_001CD910: two courses have tunnels, pairs of {section, point} closed by zeros.
        const uint32_t tunnels = ci.sel.course == 3 ? 0x3BE920u : ci.sel.course == 15 ? 0x3BE930u : 0u;
        for (uint32_t at = tunnels; at != 0 && tunnels_.size() < 8; at += 8) {
            uint32_t a = 0, b = 0;
            if (!word(game, at, a, err) || !word(game, at + 4, b, err)) return false;
            if ((a == 0 && b == 0) || (a & 0xFFFF) >= starts.size() || (b & 0xFFFF) >= starts.size()) break;
            tunnels_.push_back({starts[a & 0xFFFF] + static_cast<int>(a >> 16), starts[b & 0xFFFF] + static_cast<int>(b >> 16)});
        }
        return true;
    }

    // The position of the last step lies in a tunnel (FUN_001CD720).
    bool in_tunnel() const {
        return std::any_of(tunnels_.begin(), tunnels_.end(), [&](const std::array<int, 2>& t) { return at_ >= t[0] && at_ <= t[1]; });
    }
    bool has_tunnel() const { return !tunnels_.empty(); }

    // Direction of the course at the position of the last step (not normalised).
    std::array<float, 3> direction() const {
        if (pts_.size() < 2) return {};
        const auto &a = pts_[static_cast<size_t>(at_)], &b = pts_[static_cast<size_t>(at_) + 1];
        const float s = up_ ? 1.0f : -1.0f;
        return {s * (b[0] - a[0]), s * (b[1] - a[1]), s * (b[2] - a[2])};
    }

    // One frame: position of the car body and its speed. wrong_way: the corners are those of the other direction,
    // sign: the sign REVERSE takes their place.
    void step(double x, double z, float kmh, bool wrong_way, bool sign) {
        if (pts_.size() < 2) return;
        const int pos = position(x, z);
        if (list_.empty()) return;
        const bool up = up_ != wrong_way;
        // The corners ahead: at most two, a corner stays from the moment the look-ahead touches it until its end.
        const float v = std::min(kmh, 100.0f);
        const int reach = static_cast<int>(0.004f * (v * v) / 0.078125f);
        const int far = up ? pos + reach : pos - reach;
        const auto inside = [&](const Corner& c, int p) { return up ? (p >= c.first && p < c.last) : (p <= c.first && p > c.last); };
        std::vector<Ahead> now;
        for (size_t i = 0; i < list_.size() && now.size() < 2; ++i) {
            const Corner& c = list_[i];
            const int id = static_cast<int>(i);
            const bool in = inside(c, pos);
            const bool kept = std::any_of(ahead_.begin(), ahead_.end(), [&](const Ahead& a) { return a.id == id; }) &&
                              (up ? pos < c.last : pos > c.last);
            if (!in && !kept && !inside(c, far)) continue;
            now.push_back({c.kind, in ? static_cast<float>(pos - c.first) / static_cast<float>(c.last - c.first) : 0.01f, id});
        }
        ahead_ = now;
        if (sign) on_.fill(CornerArrow{0xB, 1.0f, -1});
        else track();
    }

    // The arrows on screen: the nearest corner and the one behind it (FUN_001F6B6C draws two).
    std::array<CornerArrow, 2> shown() const { return {on_[0], on_[1]}; }

private:
    struct Corner { int first, last, kind; };
    struct Ahead { int kind; float progress; int id; };

    static bool word(const IFileSource& game, uint32_t va, uint32_t& v, std::string& err) {
        uint8_t b[4];
        if (!cardb::elf_read(game, va, b, 4, err)) return false;
        v = static_cast<uint32_t>(b[0]) | static_cast<uint32_t>(b[1]) << 8 | static_cast<uint32_t>(b[2]) << 16 | static_cast<uint32_t>(b[3]) << 24;
        return true;
    }

    int position(double x, double z) {
        const int n = static_cast<int>(pts_.size());
        double f = 0.0;
        for (int way = 0;;) {
            at_ = std::clamp(at_, 0, n - 2);
            const auto &a = pts_[static_cast<size_t>(at_)], &b = pts_[static_cast<size_t>(at_) + 1];
            const double dx = b[0] - a[0], dz = b[2] - a[2], len = dx * dx + dz * dz;
            f = len > 1e-9 ? ((x - a[0]) * dx + (z - a[2]) * dz) / len : (way < 0 ? -1.0 : 1.0);
            if (f >= 1.0 && way >= 0 && at_ < n - 2) ++at_, way = 1;
            else if (f < 0.0 && way <= 0 && at_ > 0) --at_, way = -1;
            else break;
        }
        return static_cast<int>(32.0 * (at_ + std::clamp(f, 0.0, 1.0)));
    }

    void track() {
        for (CornerArrow& a : on_) {
            const bool gone = a.id >= 0 && std::none_of(ahead_.begin(), ahead_.end(), [&](const Ahead& h) { return h.id == a.id; });
            a.t += 0.01f;
            if (gone) {
                if (a.t >= 1.0f) a = CornerArrow{0xB, 0.0f, -1};
            } else if (a.t >= 0.1f) {
                a.t = 0.9f;
            }
        }
        std::stable_partition(on_.begin(), on_.end(), [](const CornerArrow& a) { return a.id >= 0; });
        for (const Ahead& h : ahead_) {
            if (h.progress == 0.0f) continue;
            for (CornerArrow& a : on_) {
                if (a.id == h.id) break;
                if (a.id >= 0) continue;
                a = CornerArrow{h.kind, h.progress <= 0.05f ? 0.0f : 0.8f, h.id};
                break;
            }
        }
    }

    std::vector<std::array<float, 3>> pts_;
    std::vector<Corner> list_;
    std::vector<std::array<int, 2>> tunnels_;   // first and last point
    std::vector<Ahead> ahead_;
    std::array<CornerArrow, 4> on_{};
    int at_ = 0;
    bool up_ = false;
};

// The wrong-way flag (FUN_00171430, bit 0x20 of car +0x18F0) and the counter of its sign (FUN_001DAFB0). The test course and the gymkhana have none.
class WrongWay {
public:
    void reset() { *this = WrongWay{}; }
    // velocity of the body, direction of the course.
    void step(float kmh, const float vel[3], const std::array<float, 3>& dir) {
        const double v = std::sqrt(double(vel[0]) * vel[0] + double(vel[1]) * vel[1] + double(vel[2]) * vel[2]);
        const double d = std::sqrt(double(dir[0]) * dir[0] + double(dir[1]) * dir[1] + double(dir[2]) * dir[2]);
        double deg = 90.0;
        if (v > 0.0 && d > 0.0)
            deg = std::acos(std::clamp((vel[0] * dir[0] + vel[1] * dir[1] + vel[2] * dir[2]) / (v * d), -1.0, 1.0)) * 57.29577951308232;
        const bool wrong = kmh > 4.0f && deg > (on_ ? 90.0 : 125.0);
        if (wrong != on_ && ++count_ > 29) {   // the count stands still while both agree
            count_ = 0;
            on_ = wrong;
        }
        age_ = on_ ? age_ + 1 : -1;
    }
    void restart_sign() { age_ = -1; }   // by the pause menu
    bool on() const { return on_; }
    int age() const { return age_; }                  // ticks since the sign appeared, -1 = no sign
    bool beep() const { return age_ >= 0 && age_ % 40 == 1; }

private:
    bool on_ = false;
    int count_ = 0;
    int age_ = -1;
};

}  // namespace game
