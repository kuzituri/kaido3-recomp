#pragma once
// The view from the driver's seat and the button that looks back (FUN_00132B20, FUN_001393B0, FUN_001391B0). Spec: native/docs/scenes/race_view.md.
#include <array>
#include <cmath>
#include <cstdint>

#include "game/car_physics.h"
#include "input/pad_state.h"

namespace game {

// What the frame of one tick shows.
struct ViewState {
    bool driver = false;   // else the camera behind the car
    bool back = false;     // R3 held: from the seat, backwards
    float turn = 0.0f;     // how far the view leads the car in a bend (rad, about the up axis of the car)
    bool seat() const { return driver || back; }
};

// Eye and target in the car frame, in m from the body origin.
struct SeatPoint {
    double eye_back = 0.0, target_ahead = 0.0, up = 0.0;
};
inline SeatPoint seat_point(uint32_t length_mm, uint32_t height_mm) {
    return {(length_mm / 10) / 1000.0, (length_mm >> 1) / 1000.0, (height_mm >> 1) / 1000.0};
}

// rot: rows forward, up, right of the body; pos: body origin in the world.
inline void seat_camera(const SeatPoint& p, const ViewState& v, const double pos[3], const double rot[9], double eye[3], double target[3]) {
    const double len = p.eye_back + p.target_ahead, c = std::cos(v.turn) * len, s = std::sin(v.turn) * len;
    for (int i = 0; i < 3; ++i) {
        eye[i] = pos[i] - p.eye_back * rot[i] + p.up * rot[3 + i];
        const double d = c * rot[i] - s * rot[6 + i];   // positive = to the left
        target[i] = v.back ? eye[i] - d : eye[i] + d;
    }
}

class DriverView {
public:
    void reset(bool driver_seat = false) {
        *this = DriverView{};
        v_.driver = driver_seat;
    }

    // One tick after the physics step. back = function 15 held, toggle = function 6 edge.
    void step(bool back, bool toggle, CarPhysics& car) {
        const bool was_seat = v_.seat(), was_back = v_.back;
        if (!back && toggle) v_.driver = !v_.driver;
        v_.back = back;
        const float* rot = car.state().rot;
        if (v_.seat() && (!was_seat || !filters_valid_ || was_back != back)) {   // every change of the view starts the filters anew
            quat_from_rot(rot, q_);
            ring_.fill(0.0f);
            at_ = 0;
            filters_valid_ = true;
        }
        if (!v_.seat()) {
            if (was_seat) car.reset_camera_filter();
            v_.turn = 0.0f;
            return;
        }
        float c[4], d = 0.0f;
        quat_from_rot(rot, c);
        for (int i = 0; i < 4; ++i) d += c[i] * q_[i];
        for (int i = 0; i < 4; ++i) q_[i] = 0.95f * q_[i] + (d < 0.0f ? -0.05f : 0.05f) * c[i];   // the game does not normalise it
        const float x = q_[0], y = q_[1], z = q_[2], w = q_[3];
        const float f[3] = {w * w + x * x - y * y - z * z, 2.0f * (x * y + z * w), 2.0f * (x * z - y * w)};
        float along = 0.0f, side = 0.0f;
        for (int i = 0; i < 3; ++i) along += f[i] * rot[i], side += f[i] * rot[6 + i];
        ring_[at_] = (1.0f - along) * (side < 0.0f ? -2.0f : 2.0f);   // the view points outwards of the bend, where the car comes from
        at_ = (at_ + 1) % ring_.size();
        float sum = 0.0f;
        for (float r : ring_) sum += r;
        v_.turn = sum / static_cast<float>(ring_.size());
    }
    const ViewState& view() const { return v_; }

private:
    ViewState v_;
    bool filters_valid_ = false;
    float q_[4] = {0, 0, 0, 1};
    std::array<float, 30> ring_{};
    size_t at_ = 0;
};

}  // namespace game
