#pragma once
// Petals that fall from the trees of some courses in fine weather: port of FUN_003784B0 (start), FUN_00378100 (one step) and
// FUN_00377E40 (which trees are drawn) of SLPM_660.22, created by FUN_00380260. Spec: native/docs/scenes/race_courses.md 4.1.
// Every value comes from the user's ELF at run time.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "formats/car_db.h"
#include "vfs/file_source.h"

namespace game {

struct Petal {
    float pos[3];        // m, from the tree
    float size;
    float vel[3];        // m per frame
    float top;           // height at which it started
    int turn[2];         // angle speed, 65536 = one turn
    int angle[2];
};

class RacePetals {
public:
    bool load(const IFileSource& game, int course, int weather, bool night, std::string& err) {
        *this = RacePetals{};
        struct Trees { int course; uint32_t count, va; };
        static constexpr Trees kTrees[] = {{1, 0x80, 0x3CC790}, {20, 0x22, 0x3CCD90}, {9, 0x21F, 0x3CCF30}};   // immediates in FUN_00380260
        const Trees* t = nullptr;
        for (const Trees& k : kTrees)
            if (k.course == course) t = &k;
        if (!t || weather != 0) return true;
        uint8_t n[4], p[0x34];
        std::vector<uint8_t> xyz(12u * t->count);
        if (!cardb::elf_read(game, 0x3CB6D0u + 4u * 3u, n, sizeof n, err) || !cardb::elf_read(game, night ? 0x3CB340u : 0x3CB300u, p, sizeof p, err) ||
            !cardb::elf_read(game, t->va, xyz.data(), static_cast<uint32_t>(xyz.size()), err))
            return false;
        const auto f = [&](int o) { return at<float>(p + o); };
        top_ = f(0x00), drop_ = f(0x04), size_ = f(0x08), size_var_ = f(0x0C), fall_ = f(0x10), fall_var_ = f(0x14), shake_ = f(0x18), damp_ = f(0x1C);
        turn_ = at<int32_t>(p + 0x20), turn_var_ = at<int32_t>(p + 0x24), group_ = at<int32_t>(p + 0x28), far_ = f(0x2C);
        alpha_ = p[0x30];
        std::memcpy(col_, p + 0x31, 3);
        const uint32_t count = at<uint32_t>(n);
        if (group_ <= 0 || turn_var_ <= 0 || count > 4096 || count < static_cast<uint32_t>(group_)) {
            err = "petals: bad parameters";
            return false;
        }
        trees_.resize(t->count);
        for (uint32_t i = 0; i < t->count; ++i)
            for (int k = 0; k < 3; ++k) trees_[i][k] = 10.0f * at<float>(&xyz[12 * i + 4 * k]);
        petals_.resize(count);
        for (Petal& s : petals_) {
            place(s);
            s.vel[0] = s.vel[2] = 0.0f;
            s.vel[1] = -(fall_ + fall_var_ * rnd());
            for (int k = 0; k < 2; ++k) s.turn[k] = turn_ + static_cast<int>(raw() % static_cast<uint32_t>(turn_var_)), s.angle[k] = 0;
        }
        return true;
    }

    void step() {
        for (Petal& s : petals_) {
            if (std::fabs(s.pos[1] - s.top) > drop_) {
                place(s);   // keeps its speed and its angles
                continue;
            }
            for (int k = 0; k < 3; k += 2) s.vel[k] = (s.vel[k] + shake_ * (rnd() - 0.5f)) * damp_;
            for (int k = 0; k < 3; ++k) s.pos[k] += s.vel[k];
            for (int k = 0; k < 2; ++k) s.angle[k] += s.turn[k];
        }
    }

    // Calls fn(petal, world position) for the petals of every tree that is near and in front of the camera. Neighbouring trees share the petals.
    // The angles are compared without a wrap, like in the game.
    template <class Fn>
    void visit(const float eye[3], const float dir[3], Fn fn) const {
        if (petals_.empty()) return;
        const float view = std::atan2(-dir[0], -dir[2]);
        const size_t groups = petals_.size() / static_cast<size_t>(group_);
        for (size_t i = 0; i < trees_.size(); ++i) {
            const float dx = eye[0] - trees_[i][0], dz = eye[2] - trees_[i][2];
            if (std::sqrt(dx * dx + dz * dz) > far_ || std::fabs(std::atan2(dx, dz) - view) > 1.5707964f) continue;
            for (size_t k = 0; k < static_cast<size_t>(group_); ++k) {
                const Petal& s = petals_[(i % groups) * static_cast<size_t>(group_) + k];
                const float p[3] = {trees_[i][0] + s.pos[0], trees_[i][1] + s.pos[1], trees_[i][2] + s.pos[2]};
                fn(s, p);
            }
        }
    }

    // Half diagonals of the petal on the picture plane (x right, y down), VU1 program 0x38BC10 at 0x2DE8 (draw type 0x100).
    static void axes(const Petal& s, float a[2], float b[2]) {
        float c[2], n[2];
        for (int k = 0; k < 2; ++k) {
            const float r = static_cast<float>((s.angle[k] >> 8) & 0xFF) * (6.2831855f / 256.0f);   // table of 256 angles
            c[k] = std::cos(r), n[k] = std::sin(r);
        }
        const float x = c[0] * s.size, y = s.size;
        a[0] = c[1] * x + n[1] * y, a[1] = -n[1] * x + c[1] * y;
        b[0] = -c[1] * x + n[1] * y, b[1] = n[1] * x + c[1] * y;
    }

    bool any() const { return !petals_.empty(); }
    const uint8_t* col() const { return col_; }
    uint8_t alpha() const { return alpha_; }

private:
    template <typename T>
    static T at(const uint8_t* p) {
        T v;
        std::memcpy(&v, p, sizeof v);
        return v;
    }
    uint32_t raw() {
        rng_ = rng_ * 0x41c64e6du + 0x3039u;
        return (rng_ >> 16) & 0x7fff;
    }
    float rnd() { return static_cast<float>(raw()) * 3.051851e-05f; }
    void place(Petal& s) {
        s.pos[0] = 3.0f * rnd() - 1.5f;
        const float half = (top_ + 2.0f) / 2.0f;
        s.pos[1] = top_ - half + 2.0f * half * rnd();
        s.pos[2] = 3.0f * rnd() - 1.5f;
        s.size = size_ + size_var_ * rnd();
        s.top = s.pos[1];
    }

    std::vector<Petal> petals_;
    std::vector<std::array<float, 3>> trees_;
    float top_ = 0, drop_ = 0, size_ = 0, size_var_ = 0, fall_ = 0, fall_var_ = 0, shake_ = 0, damp_ = 0, far_ = 0;
    int turn_ = 0, turn_var_ = 1, group_ = 1;
    uint8_t col_[3] = {}, alpha_ = 0;
    uint32_t rng_ = 0x5EED1u;
};

}  // namespace game
