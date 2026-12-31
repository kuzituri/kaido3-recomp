#pragma once
// Course road surface and wall edges (both from the road mesh package of the course) collision queries.
// Spec: native/docs/scenes/race_driving_stage2.md sections 5 and 6.
#include <cstdint>
#include <string>
#include <vector>

#include "game/ps2_ee.h"
#include "vfs/file_source.h"

namespace game {

struct GroundHit {
    float surface_y = 0.05f;               // road height + 0.05 m surface offset
    float normal[3] = {0.0f, 1.0f, 0.0f};  // unit surface normal
    uint8_t kind = 0;                      // surface kind (0=asphalt, 7=kerb, 8=off-road, etc.)
    float draw_y = 0.05f;                  // surface_y without the extra 5 mm of a kerb: the height the game's draw code gets
    float shade[3] = {1.0f, 1.0f, 1.0f};   // baked road colour, 0..1 (FUN_00190C80)
    bool hit = false;
};

// Oriented box of the car collision shape (FUN_00159720): centre, axes F / U / R (world), half extents, first corner (all maxima).
struct Obb {
    ee::V3 c;
    ee::V3 ax[3];
    ee::F h[3];
    ee::F half[3];       // the half sizes themselves; h went through the planes and has their rounding (boxes of cars only)
    ee::V3 corner0;
    ee::V3 corners[8];   // bit 0 = -x, bit 1 = -y, bit 2 = -z; corners[0] = corner0 (boxes of cars only)
    ee::F plane[6];      // of the faces +x, +y, +z, -x, -y, -z: normal . point (boxes of cars only)
};

// Contact between the car box and a wall edge quad (FUN_00194D00) or a GYMKHANA cone (FUN_001945C0).
struct WallContact {
    ee::V3 point;      // mean of the part of the quad inside the box; the response uses its x and z only (of a cone also y)
    ee::V3 normal;     // quad normal
    ee::F depth;       // push-out distance, estimated from the motion since the previous frame
    uint32_t id = 0;   // counter of the visited edges
    bool cone = false;
};

class CourseCollision {
public:
    // road_toc = CourseInfo::road (14189 on the TEST COURSE).
    // ca_open: CA areas of the race (CourseSelect); the road in them is loose ground.
    bool load(const IFileSource& game, uint32_t road_toc, uint32_t ca_open, std::string& err);
    bool loaded() const { return loaded_; }

    // Port of gq.py / FUN_0018FA40 on TOC 14189: highest triangle/quad containing (x, z)
    // with surface_y <= y + 0.5f.
    bool query_ground(float x, float y, float z, GroundHit& out) const;
    // The search of the game from the road strip of a wheel: this strip first, then its neighbours. The polygons of neighbours overlap.
    // Without a result there (or with strip -1) the search above.
    bool query_ground(float x, float y, float z, int32_t strip, GroundHit& out) const;
    // Road strip whose own quad contains the point, searched from the strip of the last frame (-1 = everywhere). FUN_0018F4D0.
    int32_t find_strip(float x, float y, float z, int32_t strip) const;

    // Wall edges of the road mesh (section +0x50 table, type 0): vertical quads (edge v0 -> v1, y from lowest-1 to +100).
    // Types 17 to 26 are the GYMKHANA cones: upright cylinders whose diameter is the edge.
    // box / prev = car box of this frame and of the previous one: the test is swept along the motion between them.
    // strips = road strips of the four wheels (find_strip): only their walls and those of the neighbours are tested, in this order.
    void query_walls(const Obb& box, const Obb& prev, const int32_t strips[4], std::vector<WallContact>& out) const;

private:
    struct Vec3 {
        float x, y, z;
    };
    static constexpr uint32_t kNoVertex = 0xFFFFFFFFu;
    struct Tri {
        uint32_t v[4];   // v3 == kNoVertex for a triangle, else quad
        uint16_t type;
        uint16_t flags;  // bit 0: use 2-diagonal quad average (FUN_0018FA40)
        uint8_t kind;
    };
    struct WallEdge {
        float a[3] = {};
        float b[3] = {};
        uint32_t v0 = 0;
        uint32_t v1 = 0;
        uint16_t type = 0xFFFF;
    };
    struct WallStrip {
        uint32_t wall_start = 0;
        uint32_t wall_count = 0;
        uint32_t tri_start = 0;
        uint32_t tri_count = 0;
        uint32_t section = 0;
        float quad[4][2] = {};   // its area on the plan: x, z
        int corners = 0;
        float y = 0.0f;
    };
    struct Section {
        int32_t first_strip = 0, strips = 0;
        struct Link {
            int16_t strip, to_section, to_strip;   // strip -1 = none
        } links[6];   // joints to other sections
    };

    struct Hit {
        const Tri* t = nullptr;
        ee::F h;
        ee::V3 n;
    };
    bool test_tri(const Tri& t, float x, float z, Hit& hit) const;
    bool in_strip(int32_t strip, float x, float y, float z) const;
    bool strip_hit(int32_t strip, float x, float z, bool skip_kerb, Hit& hit) const;
    void fill_hit(const Hit& hit, const Hit* road, float x, float z, GroundHit& out) const;
    static bool is_cone(uint16_t type) { return type >= 17 && type <= 26; }
    void road_shade(const Tri& t, float x, float z, float out[3]) const;

    bool loaded_ = false;
    uint32_t ca_open_ = 0;
    std::vector<Vec3> road_verts_;
    std::vector<uint16_t> road_colours_;   // 5:5:5 per vertex
    std::vector<Tri> road_tris_;

    // Uniform XZ grid for fast road triangle lookup.
    static constexpr int kGridN = 128;
    float grid_min_x_ = 0.0f, grid_min_z_ = 0.0f;
    float grid_inv_dx_ = 1.0f, grid_inv_dz_ = 1.0f;
    std::vector<std::vector<uint32_t>> road_grid_;

    std::vector<WallEdge> wall_edges_;
    std::vector<WallStrip> wall_strips_;
    std::vector<Section> sections_;

    static uint8_t type_to_kind(uint16_t type, uint32_t ca_open);
    bool add_section(const std::vector<uint8_t>& d, size_t S, std::string& err);
    void build_grids();
};

// Merges the contacts with the same id into `out` (FUN_001579E0: insertion order, the points are averaged). Returns the deepest
// contact when it is deeper than 0.01 m, else nullptr.
const WallContact* merge_wall_contacts(const std::vector<WallContact>& raw, std::vector<WallContact>& out);

}  // namespace game
