#pragma once
// Roadside cameras of a replay (FUN_00136DB0, FUN_001369E0, FUN_00134250, FUN_00135380). Spec: native/docs/scenes/replay.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game/course_table.h"
#include "game/rival_ai.h"
#include "vfs/file_source.h"

namespace game {

// One picture of a camera: places in the world, roll in rad, focal length in pixels of a 640 pixel wide picture.
struct ReplayShot {
    bool on = false;
    double eye[3] = {}, target[3] = {};
    double roll = 0.0, focal = 0.0;
};

// Which cameras are used: camera of the line-up, of the start and of the end, and one bit for every part of the road.
struct ReplayPick {
    uint32_t parts[2] = {0, 0};
    int32_t line_up = 0, start = 0, end = 0;
};

class ReplayCamera {
public:
    static constexpr int kLineUp = 210, kStart = 180, kEnd = 180;   // frames of the cameras before and after GO and after the goal

    bool load(const IFileSource& game, const CourseInfo& ci, const GlobalCourseLine& road, std::string& err);
    bool loaded() const { return !fixed_.cams.empty(); }

    // FUN_001366A0: a race takes the first camera of every part, the second one or either.
    ReplayPick pick(uint32_t seed) const;

    void reset(const ReplayPick& p);
    // The state after the step n of the race (GO = 210). goal: steps since the goal line, -1 = not there. rot: rows forward, up, right;
    // idx, frac: place on the road.
    const ReplayShot& step(int64_t n, int64_t goal, const float pos[3], const float rot[9], int idx, float frac);
    const ReplayShot& shot() const { return shot_; }

    // Two cars (VS BATTLE): the part of the road with this place (-1 = none), the one shown last, and a change of the car. pos and rot:
    // of the new car one frame before.
    int part_of(int idx) const;
    int part() const { return part_; }
    void ride(const float pos[3], const float rot[9]);

private:
    struct Channel {
        uint32_t curve = 0;   // 0 = constant
        float value = 0.0f;
        uint32_t key = 0;
    };
    struct Key {
        float t, in, out, slope_in, slope_out;
        uint32_t type;
    };
    struct Part {
        int32_t from = 0, to = 0;
        uint32_t cam = 0;
    };
    using Camera = std::array<Channel, 50>;
    struct File {
        std::vector<Part> parts;
        std::vector<Camera> cams;
        std::vector<Key> keys;
        bool parse(const std::vector<uint8_t>& d);
        float value(uint32_t cam, uint32_t offset, float t) const;
    };
    struct Frame {
        double at[3], rot[3][3];   // rows along the road, up, across
    };
    Frame road_frame(int idx, double t) const;
    void point(const File& f, uint32_t cam, float t, uint32_t base, int fixed_idx, double out[3]) const;
    void shoot(const File& f, uint32_t cam, float t, int fixed_idx);
    void shake(float amount, int64_t c);

    File parts_, fixed_, shake_;
    const GlobalCourseLine* road_ = nullptr;
    int dir_ = 1;
    int line_idx_ = 0, goal_idx_ = 0;   // start line and goal
    uint32_t start_mask_ = 15, end_mask_ = 15;
    ReplayPick pick_;
    ReplayShot shot_;
    bool have_car_ = false;
    int part_ = -1;
    float car_pos_[3] = {}, car_rot_[9] = {};   // of the frame before
};

}  // namespace game
