#pragma once
// GYMKHANA: the nine numbered cones (FUN_0018C600). Part 5 of the texture package of the course holds {25 points of a 5 x 5 grid, number
// pictures, cone model, arrow model}; the arrow belongs to the timed event and is not shown in TEST RUN.
// Spec: native/docs/scenes/race_courses.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "render/model_pass.h"
#include "render/renderer.h"
#include "scenes/garage3d.h"

namespace race {

class RaceCones {
public:
    static constexpr int kCones = 9;

    // `blob` = part 5; an empty one (every other course) leaves the object empty.
    bool load(Renderer& r, const std::vector<uint8_t>& blob, std::string& err);
    void unload(Renderer& r);
    bool any() const { return !points_.empty(); }
    const float* place(int cone) const { return points_[static_cast<size_t>(cone + 6 + 2 * (cone / 3))].data(); }
    const std::vector<std::array<float, 3>>& grid() const { return points_; }
    const float* grid_point(int idx) const { return points_[static_cast<size_t>(idx)].data(); }
    // Place on the plan of the course: 0..1 between the first and the last point of the grid.
    void plan(double x, double z, double out[2]) const;
    const std::vector<uint8_t>& model() const { return model_; }
    const std::vector<uint8_t>& arrow_model() const { return arrow_model_; }
    // The number above every cone: a picture that faces the camera, as wide as it is high on the screen.
    void draw_numbers(Renderer& r, const garage::Garage3D::RaceView& v, ModelPass& pass);

private:
    std::vector<std::array<float, 3>> points_;
    std::vector<uint8_t> model_;
    std::vector<uint8_t> arrow_model_;
    GpuTexture numbers_[kCones];
    GpuBufferObj* vb_ = nullptr;
    GpuBufferObj* ib_ = nullptr;
};

}  // namespace race
