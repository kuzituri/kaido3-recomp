#pragma once
// Course road surface and wall edges (both from TOC 14189) collision queries.
// Spec: native/docs/scenes/race_driving_stage2.md sections 5 and 6.
#include <cstdint>
#include <string>
#include <vector>

#include "vfs/file_source.h"

namespace game {

struct GroundHit {
    float surface_y = 0.05f;               // road height + 0.05 m surface offset
    float normal[3] = {0.0f, 1.0f, 0.0f};  // unit surface normal
    uint8_t kind = 0;                      // surface kind (0=asphalt, 7=kerb, 8=off-road, etc.)
    bool hit = false;
};

// Oriented box of the car collision shape (FUN_00195120): centre, axes F/U/R (world), half extents.
struct Obb {
    float c[3] = {};
    float ax[3][3] = {};   // axes F, U, R
    float h[3] = {};
};

// Contact between the car box and a wall edge quad (FUN_00194D00 flag 0x1000000).
struct WallContact {
    float point[3] = {};
    float normal[3] = {};  // quad normal (-dz, 0, dx)/len for the edge v0 -> v1
    float depth = 0.0f;    // heuristic depth +0x30, not geometric
    float pen = 0.0f;      // geometric penetration of the box through the wall plane along the normal (robustness floor)
    float cos_in = 0.0f;   // |unit(disp) . normal|
    uint32_t id = 0;       // visited-edge counter (unique per edge)
};

class CourseCollision {
public:
    bool load(const IFileSource& game, std::string& err);
    bool loaded() const { return loaded_; }

    // Port of gq.py / FUN_0018FA40 on TOC 14189: highest triangle/quad containing (x, z)
    // with surface_y <= y + 0.5f.
    bool query_ground(float x, float y, float z, GroundHit& out) const;

    // Wall edges of TOC 14189 (section +0x50 table, type 0): vertical quads (edge v0 -> v1, y from lowest-1 to +100).
    // box = current car box (end of frame), disp_c = centre displacement (cur.c - prev.c, used by FUN_00195BB0 swept SAT),
    // disp_avg = mean displacement (0.5 * ((cur.c - prev.c) + (corner0 - prev_corner0)), used for depth/incidence in FUN_00194D00).
    void query_walls(const Obb& box, const float disp_c[3], const float disp_avg[3], std::vector<WallContact>& out) const;

private:
    struct Vec3 {
        float x, y, z;
    };
    struct Tri {
        uint16_t v[4];   // v3 == 0xFFFF for triangle, else quad
        uint16_t type;
        uint16_t flags;  // bit 0: use 2-diagonal quad average (FUN_0018FA40)
        uint8_t kind;
    };
    struct WallEdge {
        float a[3] = {};
        float b[3] = {};
        uint16_t v0 = 0;
        uint16_t v1 = 0;
        uint16_t type = 0xFFFF;
        int32_t strip = -1;
    };
    struct WallStrip {
        uint16_t wall_start = 0;
        uint16_t wall_count = 0;
    };

    bool loaded_ = false;
    std::vector<Vec3> road_verts_;
    std::vector<Tri> road_tris_;

    // Uniform XZ grid for fast road triangle lookup.
    static constexpr int kGridN = 128;
    float grid_min_x_ = 0.0f, grid_min_z_ = 0.0f;
    float grid_inv_dx_ = 1.0f, grid_inv_dz_ = 1.0f;
    std::vector<std::vector<uint32_t>> road_grid_;

    std::vector<WallEdge> wall_edges_;
    std::vector<WallStrip> wall_strips_;
    std::vector<std::vector<uint32_t>> wall_grid_;

    static uint8_t type_to_kind(uint16_t type);
    void build_grids();
};

// Merges raw wall contacts by id (FUN_001579E0): keeps insertion order, averages point positions
// for matching ids (0.5 * (a + b)), and returns true with the deepest contact whose depth > 0.01f.
bool merge_wall_contacts(const std::vector<WallContact>& raw, std::vector<WallContact>& out, WallContact& deepest,
                         float& max_depth);

}  // namespace game
