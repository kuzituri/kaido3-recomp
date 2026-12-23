#pragma once
// Small things in the air of some courses, port of three particle objects that FUN_00380260 creates (SLPM_660.22):
//   moths   FUN_0037A630 / FUN_0037A1D0 (object 0): fine nights on the courses 0, 4 and 11, seen in the light of the car's lamps.
//   leaves  FUN_00379090 / FUN_00378AA0 (object 2): courses 2 and 3 in every weather with a count.
//   clouds  FUN_00383B80 / FUN_003837B0 (object 4): mist at fixed places of course 12 in fine weather.
// They take one step per 1/60 s frame. Counts, parameters and places come from the user's ELF at run time.
// Spec: native/docs/scenes/race_courses.md 4.2.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "formats/car_db.h"
#include "game/race_petals.h"
#include "game/race_weather.h"
#include "vfs/file_source.h"

namespace game {

struct AirSprite {
    float pos[3];
    float size;
    float col[3];        // GS colour, 128 = 1
    float alpha;
    float cs, sn;        // moths and clouds: turn of the picture
    float vel[3];
    int turn[2], angle[2];   // leaves, like the petals
    float age, life;     // clouds
};

class RaceAir {
public:
    bool load(const IFileSource& game, int course, int weather, bool night, std::string& err) {
        *this = RaceAir{};
        if (weather < 0 || weather > 5) return true;
        uint8_t row[32], p[0x40];
        if (!cardb::elf_read(game, 0x3CB6D0u + 32u * static_cast<uint32_t>(weather), row, sizeof row, err)) return false;
        const auto f = [&](int o) { return at<float>(p + o); };
        // FUN_00380E70: only a fine day passes no car, in every other case the lamps light the moths and the leaves.
        lit_ = night || weather != 0;
        if (weather == 0 && night && (course == 0 || course == 4 || course == 11)) {
            if (!cardb::elf_read(game, 0x3CB1C0u, p, 0x24, err)) return false;
            moth_box_[0] = moth_box_[2] = f(0x00), moth_box_[1] = f(0x04);
            moth_shake_y_ = f(0x10), moth_push_ = f(0x14), moth_damp_ = f(0x18);
            moths_.resize(std::min(at<uint32_t>(row), kMax));
            for (AirSprite& s : moths_) {
                s = AirSprite{};
                s.size = f(0x08) + f(0x0C) * rnd();
                for (int k = 0; k < 3; ++k) s.col[k] = p[0x1D + k];
                s.alpha = p[0x1C] + p[0x20] * rnd();
                const float a = 0.7853982f * rnd() - 0.3926991f;
                s.cs = std::cos(a), s.sn = std::sin(a);
            }
        }
        if (course == 2 || course == 3) {
            if (!cardb::elf_read(game, weather >= 4 ? 0x3CB2C0u : 0x3CB280u, p, 0x38, err)) return false;
            windy_ = at<uint32_t>(p) != 0;
            leaf_wind_[0] = std::sin(f(0x04)), leaf_wind_[2] = std::cos(f(0x04));
            leaf_box_[0] = leaf_box_[2] = f(0x08), leaf_box_[1] = f(0x0C);
            leaf_shake_ = f(0x20), leaf_drift_ = f(0x24), leaf_damp_ = f(0x28);
            const int turn = at<int32_t>(p + 0x2C), turn_var = at<int32_t>(p + 0x30);
            if (turn_var <= 0) {
                err = "leaves: bad parameters";
                return false;
            }
            leaves_.resize(std::min(at<uint32_t>(row + 8), kMax));
            for (AirSprite& s : leaves_) {
                s = AirSprite{};
                s.size = f(0x10) + f(0x14) * rnd();
                for (int k = 0; k < 3; ++k) s.col[k] = p[0x35 + k] * (0.8f + 0.2f * rnd()) * (windy_ && k != 1 ? 0.55f : 1.0f);
                s.alpha = p[0x34];
                s.vel[1] = -(f(0x18) + f(0x1C) * rnd());
                for (int k = 0; k < 2; ++k) s.turn[k] = turn + static_cast<int>(raw() % static_cast<uint32_t>(turn_var));
            }
        }
        if (weather == 0 && course == 12) {
            constexpr uint32_t kPlaces = 0x32;   // immediate in FUN_00380260
            uint8_t xyz[12 * kPlaces];
            if (!cardb::elf_read(game, night ? 0x3CB510u : 0x3CB4D0u, p, 0x34, err) || !cardb::elf_read(game, 0x3CE8B0u, xyz, sizeof xyz, err)) return false;
            places_.resize(kPlaces);
            for (uint32_t i = 0; i < kPlaces; ++i)
                for (int k = 0; k < 3; ++k) places_[i][k] = 10.0f * at<float>(&xyz[12 * i + 4 * k]);
            for (int k = 0; k < 12; ++k) cloud_[k] = f(4 * k);
            clouds_.resize(std::min(at<uint32_t>(row + 16), kMax));
            for (size_t i = 0; i < clouds_.size(); ++i) {
                AirSprite& s = clouds_[i];
                s = AirSprite{};
                place_cloud(i);
                for (int k = 0; k < 3; ++k) s.col[k] = p[0x30 + k];
                s.alpha = p[0x33];
                s.cs = s.sn = cloud_[2];   // the game writes the size here too: the picture is turned by 45 degrees and enlarged
            }
        }
        return true;
    }

    // eye: camera position; car: body matrix (rows forward, up, right, position), whose lamps light the moths and the leaves.
    void step(const float eye[3], const float car[4][4]) {
        if (!started_) {
            std::copy(eye, eye + 3, prev_);
            for (AirSprite& s : moths_) scatter(s, eye, moth_box_, 0.5f);
            for (AirSprite& s : leaves_) scatter(s, eye, leaf_box_, 0.25f);
            started_ = true;
        }
        for (AirSprite& s : moths_) {
            for (int k = 0; k < 3; k += 2) s.vel[k] = (s.vel[k] + moth_push_ * spread()) * moth_damp_;
            s.pos[0] += s.vel[0];
            s.pos[1] -= moth_shake_y_ * spread();
            s.pos[2] += s.vel[2];
            RaceWeather::wrap(s.pos, eye, moth_box_);
            s.alpha = lit_ ? lamp(s.pos, car) : s.alpha;
        }
        if (!leaves_.empty()) {
            float w[3] = {};
            if (windy_) RaceWeather::follow(leaf_wind_, eye, prev_, w);
            for (AirSprite& s : leaves_) {
                for (int k = 0; k < 3; k += 2) {
                    if (windy_) s.vel[k] = w[k] * (0.5f + 3.0f * rnd()) / 6.0f;
                    else s.vel[k] = (s.vel[k] + (k ? leaf_drift_ : 0.0f) + leaf_shake_ * spread()) * leaf_damp_ + leaf_wind_[k] * 0.02f / 60.0f;
                }
                for (int k = 0; k < 3; ++k) s.pos[k] += s.vel[k];
                for (int k = 0; k < 2; ++k) s.angle[k] += s.turn[k];
                RaceWeather::wrap(s.pos, eye, leaf_box_);
                if (lit_) s.col[0] = s.col[1] = s.col[2] = lamp(s.pos, car);
            }
        }
        for (size_t i = 0; i < clouds_.size(); ++i) {
            AirSprite& s = clouds_[i];
            s.pos[0] += std::sin(cloud_[11]) * (cloud_[6] + cloud_[7] * rnd());
            s.pos[2] += std::cos(cloud_[11]) * (cloud_[6] + cloud_[7] * rnd());
            s.alpha = cloud_[4] * std::sin(3.1415927f / s.life * s.age);
            s.age += cloud_[10];
            if (s.age > s.life) {
                place_cloud(i);
                s.alpha = 0.0f;
            }
        }
        std::copy(eye, eye + 3, prev_);
    }

    bool any() const { return !moths_.empty() || !leaves_.empty() || !clouds_.empty(); }
    const std::vector<AirSprite>& moths() const { return moths_; }
    // The first half of the leaves has picture 9, the second half picture 10 (FUN_00378A10).
    const std::vector<AirSprite>& leaves() const { return leaves_; }
    const std::vector<AirSprite>& clouds() const { return clouds_; }

private:
    static constexpr uint32_t kMax = 4096;
    template <typename T>
    static T at(const uint8_t* p) {
        T v;
        std::memcpy(&v, p, sizeof v);
        return v;
    }
    uint32_t raw() {   // FUN_00141480
        rng_ = rng_ * 0x41c64e6du + 0x3039u;
        return (rng_ >> 16) & 0x7fff;
    }
    float rnd() { return static_cast<float>(raw()) * 3.051851e-05f; }
    float spread() { return 2.0f * rnd() - 1.0f; }
    // Light of the lamps: strongest straight ahead of the car, full up to 10 m, then with the square of the distance.
    static float lamp(const float p[3], const float car[4][4]) {
        float d[3], len = 0.0f, c = 0.0f;
        for (int k = 0; k < 3; ++k) d[k] = p[k] - car[3][k], len += d[k] * d[k];
        len = std::sqrt(len);
        if (len <= 0.0f) return 0.0f;
        for (int k = 0; k < 3; ++k) c += d[k] / len * car[0][k];
        const float far = std::max(1.0f, len / 10.0f);
        return 128.0f * std::max(0.0f, c * c * c / (far * far));
    }
    void scatter(AirSprite& s, const float eye[3], const float box[3], float z) {
        for (int i = 0; i < 3; ++i) s.pos[i] = eye[i] + (i == 2 ? z : 0.5f) * box[i] * spread();
    }
    void place_cloud(size_t i) {
        AirSprite& s = clouds_[i];
        const std::array<float, 3>& at = places_[i % places_.size()];
        for (int k = 0; k < 3; ++k) s.pos[k] = at[k] + 0.5f * cloud_[k == 1 ? 1 : 0] * spread() + (k == 1 ? 12.0f : 0.0f);
        s.size = cloud_[2] + cloud_[3] * rnd();
        s.age = 0.0f;
        s.life = cloud_[8] + cloud_[9] * rnd();
    }

    uint32_t rng_ = 0x1EAF5u;
    bool started_ = false, lit_ = false, windy_ = false;
    float prev_[3] = {};
    float moth_box_[3] = {}, moth_shake_y_ = 0, moth_push_ = 0, moth_damp_ = 0;
    float leaf_box_[3] = {}, leaf_wind_[3] = {}, leaf_shake_ = 0, leaf_drift_ = 0, leaf_damp_ = 0;
    float cloud_[12] = {};   // box side, height, size, its variation, alpha, -, drift, its variation, life, its variation, step of the age, wind angle
    std::vector<std::array<float, 3>> places_;
    std::vector<AirSprite> moths_, leaves_, clouds_;
};

}  // namespace game
