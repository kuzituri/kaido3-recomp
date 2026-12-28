#pragma once
// Recorded run of a CA / TA rival (native/docs/scenes/go_pass.md 5.4): the controls of every frame and the place of the car every 2 frames.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game/car_physics.h"
#include "vfs/file_source.h"

namespace game {

class GhostRun {
public:
    static constexpr int kGoFrame = 210;   // frame of the recording in which the clock starts

    // easier: the slower run, for a rival that won before. False without an error when the rival has no recording.
    bool load(const IFileSource& game, int rival_id, bool easier, std::string& err);
    bool loaded() const { return frames_ > 0; }
    int frames() const { return frames_; }

    CarInput input(int frame) const;
    // Puts the car where it was recorded, with the speeds that belong to it. After the last frame it stands still.
    void place(int frame, CarPhysics& car) const;

private:
    struct Pose {
        double pos[3];   // body origin
        double q[4];
    };
    Pose pose(int frame) const;

    int frames_ = 0;
    std::array<std::vector<uint8_t>, 6> ch_;   // throttle, brake, handbrake, steering (128 = middle), buttons, -
    std::vector<Pose> poses_;                  // every 2 frames
};

}  // namespace game
