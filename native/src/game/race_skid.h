#pragma once
// Tyre skid marks of the race: port of SLPM_660.22 FUN_00371cf0 (emitter) + FUN_0037b1d0 / 0037b2b0 (ring buffer)
// with descriptor 0x003CB550 and param table 0x003CB570 + 0x94.., read at run time (race_fx_params.h). Asphalt surfaces only
// (kind != 1, 2, 8).
#include <cstdint>
#include <deque>
#include <vector>

namespace game {

struct SkidNode {
    float pos[3] = {0, 0, 0};     // world contact position lifted slightly along road normal
    float right[3] = {1, 0, 0};   // unit lateral vector on road plane 
    float alpha = 0.0f;           // peak GS alpha (0..128)
    int64_t tick = 0;             // simulation tick when this node was recorded (synced with kDisplayLag)
    int life = 0;                 // remaining frames (fades at the end)
    bool start = false;           // true = start of a new ribbon strip (no quad from previous node)
};

class RaceSkidMarks {
public:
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
