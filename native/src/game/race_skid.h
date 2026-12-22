#pragma once
// Tyre skid marks of the race: port of SLPM_660.22 FUN_00371cf0 (emitter) + FUN_0037b1d0 / 0037b2b0 (ring buffer)
// with descriptor 0x003CB550 (lifetime 600 frames, width 0.20 m, peak GS alpha 64, fade 180 frames) and param table
// 0x003CB570 + 0x98 (30 km/h = 8.333 m/s slip threshold on asphalt surfaces kind != 1, 2, 8).
#include <cstdint>
#include <deque>
#include <vector>

namespace game {

struct SkidNode {
    float pos[3] = {0, 0, 0};     // world contact position lifted slightly along road normal
    float right[3] = {1, 0, 0};   // unit lateral vector on road plane (half-width = 0.10 m)
    float alpha = 64.0f;          // peak GS alpha (0..128)
    int64_t tick = 0;             // simulation tick when this node was recorded (synced with kDisplayLag)
    int life = 600;               // remaining frames (fades over final 180 frames)
    bool start = false;           // true = start of a new ribbon strip (no quad from previous node)
};

class RaceSkidMarks {
public:
    static constexpr int kLifeFrames = 600;       // 0x003CB550 +0x00
    static constexpr float kWidthM = 0.20f;       // 0x003CB550 +0x04
    static constexpr float kPeakAlpha = 64.0f;    // 0x003CB550 +0x08 (GS 0..128)
    static constexpr int kFadeFrames = 180;       // 0x003CB550 +0x0C
    static constexpr size_t kMaxNodesPerWheel = 250;   // ring size (object +0x40)

    void reset();
    // tick: current simulation tick; contact: world contact point per wheel (0=FR, 1=FL, 2=RR, 3=RL);
    // slip: wheel slip speed (m/s); grounded: wheel_load > 0; kind: surface kind;
    // car_right: car's unit right axis; road_n: unit road normal.
    void step(int64_t tick, const float contact[4][3], const float slip[4], const bool grounded[4], const uint8_t kind[4],
              const float car_right[3], const float road_n[3]);

    // Returns per-wheel node lists for rendering.
    const std::deque<SkidNode>& wheel(int w) const { return wheels_[w]; }
    bool empty() const;

private:
    std::deque<SkidNode> wheels_[4];
    bool active_[4] = {false, false, false, false};
    int slip_frames_[4] = {0, 0, 0, 0};
};

}  // namespace game
