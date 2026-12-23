#pragma once
// Rain, snow and drifting mist of the race: port of the particle objects that FUN_00380250 creates per weather (SLPM_660.22). They live in a
// box around the camera and take one step per 1/60 s frame. No value of the game is stored here: counts and parameters come from the user's
// ELF at run time (counts 0x3CB6D0: one row of 8 per weather; the parameter addresses are at the loads below).
//   rain  FUN_0037F790 (weather 1 and 4): new streaks in every frame, more of them the faster the camera moves.
//   snow  FUN_00379CB0 / FUN_00379800 (2 and 5): flakes that wrap around the box; in weather 5 the wind carries them.
//   mist  FUN_0037B940 / FUN_0037B5E0 (3 to 5): large faint puffs that drift with the wind.
//   shade FUN_00386AC0 (4 and 5): the picture becomes (Cd - colour) * factor.
//   lightning FUN_0032DD60 / 0x381E60 (4): six frames that fade from white to black, the thunder comes 10 to 59 frames later.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "formats/car_db.h"
#include "vfs/file_source.h"

namespace game {

struct WeatherStreak {
    float a[3], b[3];   // ends (world)
    float alpha;
};
struct WeatherPuff {
    float pos[3];
    float size;    // m (mist: side, snow: half of the side)
    float alpha;   // GS alpha, 128 = 1
    float vx = 0, vz = 0;
    float sn = 0;  // snow: turn of the picture
};

class RaceWeather {
public:
    bool load(const IFileSource& game, int weather, bool night, std::string& err) {
        *this = RaceWeather{};
        if (weather <= 0 || weather > 5) return true;
        uint8_t row[32], p[48];
        if (!cardb::elf_read(game, 0x3CB6D0u + 32u * static_cast<uint32_t>(weather), row, sizeof row, err)) return false;
        if (weather == 1 || weather == 4) {
            if (!cardb::elf_read(game, weather == 1 ? 0x3CB3C0u : 0x3CB3E0u, p, 0x14, err)) return false;
            const float ang = f(p, 0);
            rain_max_ = std::min(u(row, 4 * 6), kMax);
            rain_min_ = f(p, 4);
            rain_vec_[0] = std::sin(ang) * f(p, 8);
            rain_vec_[1] = -0.6f;
            rain_vec_[2] = std::cos(ang) * f(p, 8);
            std::copy(p + 0x10, p + 0x13, rain_col_);
            rain_alpha_ = p[0x13];
        }
        if (weather == 2 || weather == 5) {
            if (!cardb::elf_read(game, weather == 2 ? 0x3CB1F0u : 0x3CB220u, p, 0x30, err)) return false;
            snow_.resize(std::min(u(row, 4 * 1), kMax));
            windy_ = u(p, 0) != 0;
            snow_wind_[0] = std::sin(f(p, 4));
            snow_wind_[2] = std::cos(f(p, 4));
            snow_box_[0] = snow_box_[2] = f(p, 0x08);
            snow_box_[1] = f(p, 0x0C);
            fall_ = f(p, 0x18);
            fall_var_ = f(p, 0x1C);
            shake_ = f(p, 0x20);
            damp_ = f(p, 0x24);
            std::copy(p + 0x29, p + 0x2C, snow_col_);
            for (WeatherPuff& s : snow_) {
                s.size = f(p, 0x10) + f(p, 0x14) * rnd();
                s.alpha = p[0x28] + p[0x2C] * rnd();
                s.sn = rnd() < 0.5f ? -0.0245412f : 0.0f;   // FUN_001414F0 with a whole angle of -3..3: one step of its table or none
            }
        }
        if (weather >= 3) {
            if (!cardb::elf_read(game, (weather == 3 ? 0x3CB410u : 0x3CB440u) + (night ? 0x60u : 0u), p, 0x24, err)) return false;
            mist_.resize(std::min(u(row, 4 * 5), kMax));
            mist_box_[0] = mist_box_[2] = f(p, 0x00);
            mist_box_[1] = f(p, 0x04);
            for (WeatherPuff& s : mist_) {
                s.size = f(p, 0x08);   // FUN_0037B940 also makes a random size, but its draw type does not use it
                s.alpha = f(p, 0x10) + f(p, 0x14) * rnd();
            }
            drift_ = f(p, 0x18);
            drift_var_ = f(p, 0x1C);
            mist_wind_[0] = std::sin(f(p, 0x20));
            mist_wind_[1] = std::cos(f(p, 0x20));
        }
        if (weather >= 4) {
            uint8_t s[8];
            if (!cardb::elf_read(game, night ? 0x3CB400u : 0x3CB3F8u, s, 8, err)) return false;
            std::copy(s, s + 3, shade_col_);
            shade_ = static_cast<float>(u(s, 4));
        }
        if (weather == 4) next_flash_ = 8 + pick(0x3E0);
        return true;
    }

    // eye: camera position, dir: unit view direction.
    void step(const float eye[3], const float dir[3]) {
        if (!started_) {
            std::copy(eye, eye + 3, prev_);
            for (WeatherPuff& s : snow_) scatter(s, eye, snow_box_);
            for (WeatherPuff& s : mist_) scatter(s, eye, mist_box_);
            started_ = true;
        }
        flash_ = 0.0f;
        thunder_ = 0;
        if (next_flash_ > 0) {
            if (next_thunder_ > 0 && --next_thunder_ == 0) thunder_ = 0x60 - pick(0x20);
            if (--next_flash_ == 0) {
                next_flash_ = 8 + pick(0x3E0);
                next_thunder_ = 10 + pick(0x32);
            } else if (next_flash_ < 7) {
                flash_ = std::trunc(0.14f * 112.0f * static_cast<float>(next_flash_));
            }
        }
        streaks_.clear();
        if (rain_max_ > 0) {
            float c[3];
            const float w = follow(rain_vec_, eye, prev_, c);
            const float n0 = std::trunc(static_cast<float>(rain_max_) * rain_min_);
            const int n = static_cast<int>(n0 + w * (static_cast<float>(rain_max_) - n0));
            const float k = 1.0f - 0.4f * (1.0f - w);
            // Side vector: up x view direction. The streaks start around a point 2 m in front of the camera.
            const float sl = std::max(1e-6f, std::hypot(dir[0], dir[2]));
            const float side[2] = {dir[2] / sl, -dir[0] / sl};
            for (int i = 0; i < n; ++i) {
                WeatherStreak s;
                const float fx = 2.0f * dir[0] * spread(), fz = 2.0f * dir[2] * spread();
                s.a[0] = eye[0] + 2.0f * dir[0] + fx + 3.0f * side[0] * spread();
                s.a[2] = eye[2] + 2.0f * dir[2] + fz + 3.0f * side[1] * spread();
                s.a[1] = eye[1] + 2.0f * dir[1] + spread();
                for (int a = 0; a < 3; ++a) s.b[a] = s.a[a] + k * c[a];
                s.alpha = rain_alpha_;
                streaks_.push_back(s);
            }
        }
        if (!snow_.empty()) {
            float c[3] = {};
            if (windy_) follow(snow_wind_, eye, prev_, c);
            for (WeatherPuff& s : snow_) {
                if (windy_) {
                    s.vx = c[0] * (1.0f + 2.5f * rnd()) / 6.0f;
                    s.vz = c[2] * (1.0f + 2.5f * rnd()) / 6.0f;
                } else {
                    s.vx = (s.vx + shake_ * spread()) * damp_;
                    s.vz = (s.vz + shake_ * spread()) * damp_;
                }
                s.pos[0] += s.vx;
                s.pos[1] -= fall_ + fall_var_ * rnd();
                s.pos[2] += s.vz;
                wrap(s.pos, eye, snow_box_);
            }
        }
        for (WeatherPuff& s : mist_) {
            s.pos[0] += mist_wind_[0] * (drift_ + drift_var_ * rnd());
            s.pos[2] += mist_wind_[1] * (drift_ + drift_var_ * rnd());
            wrap(s.pos, eye, mist_box_);
        }
        std::copy(eye, eye + 3, prev_);
    }

    const std::vector<WeatherStreak>& streaks() const { return streaks_; }
    const std::vector<WeatherPuff>& snow() const { return snow_; }
    const std::vector<WeatherPuff>& mist() const { return mist_; }
    const uint8_t* rain_col() const { return rain_col_; }
    const uint8_t* snow_col() const { return snow_col_; }
    bool any() const { return rain_max_ > 0 || !snow_.empty() || !mist_.empty(); }
    // Factor of the shade in 1/128 (0 = none) and its colour.
    float shade() const { return shade_; }
    const uint8_t* shade_col() const { return shade_col_; }

    // Lightning of this step, in 1/128 (0 = none), and the volume of a thunder that starts now (0 = none).
    float flash() const { return flash_; }
    int thunder() const { return thunder_; }

    // FUN_00386D70: turns `v` towards the way the camera moved, by its step per frame.
    static float follow(const float v[3], const float eye[3], const float prev[3], float out[3]) {
        const float d[3] = {eye[0] - prev[0], eye[1] - prev[1], eye[2] - prev[2]};
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        const float t = (std::clamp(len, 0.1f, 0.7f) - 0.1f) / (0.7f - 0.1f), w = 0.85f * t * t;
        for (int i = 0; i < 3; ++i) out[i] = v[i] * (1.0f - w) + (len > 0.0f ? d[i] / len : 0.0f) * w;
        return w;
    }
    static void wrap(float pos[3], const float eye[3], const float box[3]) {
        for (int i = 0; i < 3; ++i) {
            const float d = pos[i] - eye[i];
            if (d > 0.5f * box[i]) pos[i] -= box[i];
            if (d < -0.5f * box[i]) pos[i] += box[i];
        }
    }

private:
    static constexpr uint32_t kMax = 4096;
    static float f(const uint8_t* p, size_t o) {
        float v;
        std::memcpy(&v, p + o, 4);
        return v;
    }
    static uint32_t u(const uint8_t* p, size_t o) {
        uint32_t v;
        std::memcpy(&v, p + o, 4);
        return v;
    }
    float rnd() {   // FUN_00141480 / 32768
        rng_ = rng_ * 0x41c64e6du + 0x3039u;
        return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
    }
    int pick(int n) { return static_cast<int>(rnd() * 32768.0f) % n; }
    float spread() { return 2.0f * rnd() - 1.0f; }
    void scatter(WeatherPuff& s, const float eye[3], const float box[3]) {
        for (int i = 0; i < 3; ++i) s.pos[i] = eye[i] + 0.5f * box[i] * spread();
    }
    uint32_t rng_ = 0x3456789u;
    bool started_ = false, windy_ = false;
    float prev_[3] = {0, 0, 0};
    uint32_t rain_max_ = 0;
    float rain_min_ = 0, rain_alpha_ = 0, rain_vec_[3] = {0, 0, 0};
    uint8_t rain_col_[3] = {0, 0, 0}, snow_col_[3] = {0, 0, 0}, shade_col_[3] = {0, 0, 0};
    float snow_wind_[3] = {0, 0, 0}, snow_box_[3] = {0, 0, 0}, mist_box_[3] = {0, 0, 0}, mist_wind_[2] = {0, 0};
    float fall_ = 0, fall_var_ = 0, shake_ = 0, damp_ = 0, drift_ = 0, drift_var_ = 0, shade_ = 0;
    int next_flash_ = 0, next_thunder_ = 0, thunder_ = 0;
    float flash_ = 0;
    std::vector<WeatherStreak> streaks_;
    std::vector<WeatherPuff> snow_, mist_;
};

}  // namespace game
