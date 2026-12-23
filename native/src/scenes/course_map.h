#pragma once
// The map on the last page of COURSE INFO (info_screens.md 5): one package per course with the line of the road cut into sections, the
// ground with its grid, the marks of the start and the goal, their places, and one camera per section.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "render/gs_batch.h"
#include "render/model_gpu.h"
#include "render/model_pass.h"
#include "render/renderer.h"
#include "vfs/file_source.h"

namespace garage {

class CourseMap {
public:
    // The camera goes to a section (0 = the whole course) from label `at` on.
    struct Move {
        int section = 0;
        int64_t at = 0;
    };
    struct View {
        int start = 9, goal = 0;     // numbers of the points
        bool ca = false;             // the CA AREA tab
        uint32_t ca_open = 0;        // sections whose CA area is known (save)
        std::vector<Move> moves;     // in order of time
    };
    static constexpr int kMoveLen = 15;
    static int map_of(int list);     // number of the map, which also counts the names of the courses

    // Reads the map of course `list` (0..18, order of the course list) unless it is the one in memory.
    bool load(Renderer& r, const IFileSource& game, int list, std::string& err);
    void release(Renderer& r);
    // Draws it into `color` (cleared) as it is at label L.
    void emit(GsBatch& gs, const GpuTexture& color, const GpuTexture& depth, const View& v, int64_t L);

private:
    struct Point {
        double p[3] = {};
    };
    struct Camera {
        Point eye, target;
    };
    // A sub-part of a chunk and the number of its colour (-1 = its own).
    struct Entry {
        int sub, colour;
    };
    enum { kRoad, kGround, kStart, kGoal, kModels };
    Camera camera(const View& v, int64_t L) const;
    int loaded_ = -1;
    std::array<ModelGpu, kModels> model_;
    std::vector<Entry> road_;            // drawing order of the road
    std::vector<Point> marks_;           // places of the start and the goal
    std::vector<Camera> cameras_;        // one per section
    std::array<uint32_t, 5> colours_{};  // 0xRRGGBB: other sections, start and goal, road, CA area (closed), CA area
    ModelPass pass_;
};

}  // namespace garage
