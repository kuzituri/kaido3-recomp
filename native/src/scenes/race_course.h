#pragma once
// Race course layer: the TEST COURSE start view (native/docs/scenes/race_start.md 9..13), a port of the prototype
// native/tools/course_render.py --rules --sky --fog. The disc is read at run time: BUILD.TOC entries 14190 (polyline: start
// slot), 14191 (course texture package: pictures, sky / mountain / hill chains) and 14192 (pictures + the per-type GS state
// table at 0x36DB0), and the 41 geometry sections 14193..14233 (VIF1 chains: positions, UV, vertex colour bytes).
//
// GPU path: one static vertex / index buffer for the whole course, one draw per run of triangles that share a texture rule,
// drawn by the race-course program (ModelDraw::program 1, shaders/course_vs.hlsl + course_ps.hlsl) in one ModelPass into a
// 640 x 448 RGBA8 target with a D32 depth buffer: the sky objects first (no depth test, clamp sampling, no fog), then the
// 41 sections and the hills (strict GREATER, region-clamp texture taps, alpha test, fog). The view is a VU1-form matrix
// (RaceCamera) that the scene may replace each frame (set_camera).
//
// HOOKS for the next tasks: the car is drawn by the GARAGE car renderer into pass() (append its draws after the course draws;
// the depth buffer of pass() is shared; course depth = near / w, larger = nearer, test GREATER); the HUD and the countdown draw on top of frame() with the 2D flow.
#include <cstdint>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "game/course_table.h"
#include "game/driver_view.h"
#include "game/race_air.h"
#include "game/race_skid.h"
#include "game/race_smoke.h"
#include "game/race_lens.h"
#include "game/race_petals.h"
#include "game/race_weather.h"
#include "game/replay_camera.h"
#include "render/gs_batch.h"
#include "scenes/garage3d.h"
#include "scenes/race_cones.h"
#include "render/model_gpu.h"
#include "render/model_pass.h"
#include "render/renderer.h"
#include "vfs/file_source.h"

namespace race {

// --road-filter: 4-tap filter of distant road and ground texels against flicker (course_ps.hlsl). Not in the game, default off.
inline bool& road_filter() {
    static bool v = false;
    return v;
}

// View of the course: eye, look-at target and the VU1 matrix [x y z 1] * mvp = (clip.x, clip.y, 0, clip.w) (row-major).
struct RaceCamera {
    double eye[3] = {0, 0, 0};
    double target[3] = {0, 0, 0};
    double mvp[16] = {};
    double car[16] = {};   // car model -> world (row-major, row vectors: rows f, u, r, translation P; race_start.md 12.3)
    double focal = 0.0;    // 0 = that of the race cameras
    double follow_back = 6.4239845;
    double follow_up = 1.6960847;
    double hub_drop = 0.3118759;     // body origin above the mean wheel hub, the point the camera hangs from
    double target_up = 0.9881236;
    game::SeatPoint seat;            // view from the driver's seat
    float slot[3] = {0, 0, 0};        // start slot on the course line
    float slot_ahead[3] = {0, 0, 0};   // its neighbours in the driving direction
    float slot_behind[3] = {0, 0, 0};
    float slot_right[3] = {0, 0, 0};   // the course edges at the slot
    float slot_left[3] = {0, 0, 0};
};

class RaceCourse {
public:
    bool load(Renderer& r, const IFileSource& game, const game::CourseSelect& sel, std::string& err, uint32_t car_id = 247, uint8_t cam_opt = 2,
              bool spectators = false);
    // Before load: a half of VS BATTLE has a fog window of its own (group 2: 100 m on most courses) and neither sky nor hills.
    void set_split(bool on) { split_ = on; }
    void unload(Renderer& r);
    const RaceCones& cones() const { return cones_; }
    void set_gate_arrow(bool show, const float pos[3], float yaw_deg);
    bool loaded() const { return loaded_; }

    // The start camera (14190 polyline start slot + follow constants, race_start.md 12.2 / 13.1).
    const RaceCamera& start_camera() const { return start_cam_; }
    void set_hub_drop(double v) { start_cam_.hub_drop = v; }   // CarSpec::hub_drop of the driven car
    // Replaces the view of the pass (all draws).
    void set_camera(const RaceCamera& cam);

    // The course pass (colour target(), depth depth()). Car draws of the next task are appended to pass().draws.
    ModelPass& pass() { return pass_; }
    const GpuTexture& target() const { return color_; }
    const GpuTexture& depth() const { return depth_; }
    const GpuTexture& env_target() const { return env_color_; }

    // Draws the player's car with the GARAGE car renderer into the course target / depth (after the course draws).
    // Builds the environment maps into `gs` the first time and the draw list once; call before emit().
    void attach_car(Renderer& r, garage::Garage3D& g, GsBatch& gs);

    // Stage 1/2: updates car world position, chase camera, tail-lamp quads, wheel spin/steer/suspension, skid marks, and smoke.
    // rot: rows F, U, Right of the body matrix; cam_q: filtered camera quaternion (x, y, z, w), see race_camera_model.md.
    void update_car_pose(garage::Garage3D& g, const double pos[3], const float rot[9], const float cam_q[4], const float wheel_spin[4],
                         const garage::Garage3D::CarLamps& lamps = {}, const float* ground = nullptr, const float* shade = nullptr,
                         const std::vector<game::SmokeParticle>* smoke = nullptr,
                         float steer_vis = 0.0f, const float* wheel_susp = nullptr,
                         const game::RaceSkidMarks* skids = nullptr, int64_t display_tick = -1,
                         const float* wheel_omega = nullptr,
                         const game::RaceFlame::Particles* flames = nullptr, const game::ViewState& view = {});
    // Appends the rival car draws (body, wheels, lights, shadow) into the same race pass after update_car_pose().
    // The other car, whose headlights fall on ours; head = 0: none. Set before update_car_pose.
    void set_other_car(const double pos[3], const float rot[9], float head);
    void append_rival_car(garage::Garage3D& rival_g, const double pos[3], const float rot[9], const float wheel_spin[4],
                          const garage::Garage3D::CarLamps& lamps = {}, const float* ground = nullptr, const float* shade = nullptr,
                          float steer_vis = 0.0f, const float* wheel_susp = nullptr, const float* wheel_omega = nullptr,
                          const float* ghost_box = nullptr);   // ghost: {min, max} of the car in its frame
    void set_shot(const game::ReplayShot* s) { shot_ = s ? *s : game::ReplayShot{}; }   // camera of a replay in place of the one of the car
    void set_spectators(bool on) { spectators_on_ = on; }   // a replay has none (SEEN rp2, rp5)
    void set_mirror(bool on) { mirror_wanted_ = on; }   // the mirror of the view from the seat (OPTION)
    bool mirror_on() const { return mirror_wanted_; }
    void emit_mirror(GsBatch& gs, const GpuTexture& fb) const;
    void emit_flares(GsBatch& gs, const GpuTexture& fb) const;   // over the finished picture, before the dials
    void emit_lens(GsBatch& gs, const game::RaceLens::Drops& drops);   // after emit(), before the picture is copied
    // ground, shade (optional): points {x, y, z} of the road under the four wheels and the mean road colour, for the ground shadow.

    // Adds the course pass to `gs`.
    void emit(GsBatch& gs);
    // Heavy rain and blizzard: darkens the finished picture `fb`, before the HUD.

    // Statistics of the load (log).
    size_t triangle_count() const { return tri_count_; }

private:
    bool loaded_ = false;
    RaceCamera start_cam_;
    game::ReplayShot shot_;
    bool spectators_on_ = true;
    modelxf::Mat4 mirror_view_{};   // course -> view of the mirror, left and right exchanged
    ModelPass pass_;
    ModelPass car_pass_;
    ModelPass ghost_pass_;    // the ghost of a CA / TA rival, half through
    GpuTexture ghost_under_;  // the picture without it
    ModelPass env_pass_;      // the rear-view picture (128 x 128): the car's reflection map (race_start.md 14)
    GpuTexture env_color_, env_depth_;
    float window_rgb_[3] = {0.0f, 0.0f, 0.0f}, window_refl_ = 0.0f, window_near_ = 0.0f, window_far_ = 0.0f;
    float car_fog_[5] = {};                     // near, far, colour of the course fog
    float env_back_[3] = {};                    // colour behind everything in the reflection map
    float env_fog_[5] = {};                     // far, 255 / (far - near), colour of the fog of the reflection map
    bool wet_ = false;                          // any weather but fine
    bool rain_ = false;                         // rain or storm: the car is mirrored in the road
    bool road_mirror_ = false;                  // it is this frame
    ModelPass road_pass_;     // the mirrored car, black on white, on the pixels of the glow map
    GpuTexture road_color_, road_depth_;
    bool car_built_ = false;
    bool has_last_view_ = false;
    garage::Garage3D::RaceView last_race_view_;
    // Tyre smoke (fx3), tail-lamp glow, and skid marks: drawn into the race target (depth test, no depth write).
    Renderer* r_ = nullptr;
    GpuTexture smoke_tex_;   // TOC 19740 pic[13] (asphalt tyre smoke)
    GpuTexture flame_tex_[2];   // TOC 19740 pic[0] / pic[1] (exhaust flame)
    GpuTexture spray_tex_, mud_tex_[2];   // TOC 19740 pic[15] / pic[4], pic[5] (wet road: types 1 / 10, 11)
    GpuTexture stir_tex_[2];                    // leaf and petal from the road
    GpuTexture dirt_tex_;    // TOC 19740 pic[6] (dirt/grass billowing dust, types 5 to 9)
    GpuTexture skid_tex_;    // TOC 19740 pic[2] (tyre mark tread, black)
    GpuBufferObj* smoke_vb_ = nullptr;
    GpuBufferObj* smoke_ib_ = nullptr;
    GpuBufferObj* skid_vb_ = nullptr;
    GpuBufferObj* skid_ib_ = nullptr;
    void build_skid_marks(const garage::Garage3D::RaceView& v, const game::RaceSkidMarks& skids, int64_t display_tick);
    struct FxTarget;
    void build_smoke(const garage::Garage3D::RaceView& v, const std::vector<game::SmokeParticle>& smoke, const FxTarget& to);
    // Street lamps: glow pictures that face the camera, part 2 of the class packages (race_courses.md).
    struct StreetLamp {
        float pos[3];
        float size;                 // side (m)
        float col[3];               // GS colour, 128 = 1
        size_t pic;
    };
    std::vector<StreetLamp> street_lamps_;
    std::vector<StreetLamp> spectators_;
    std::vector<std::array<float, 3>> shadow_lamps_;   // the lamps of them that throw shadows (flag 1)
    void lamp_shadows(garage::Garage3D::RaceView& v) const;
    RaceCones cones_;   // GYMKHANA
    bool gate_arrow_on_ = false;
    float gate_arrow_pos_[3] = {};
    float gate_arrow_yaw_deg_ = 0.0f;
    std::vector<ModelDraw> arrow_draws_;
    GpuBufferObj* arrow_vb_ = nullptr;
    GpuBufferObj* arrow_ib_ = nullptr;
    game::RaceWeather weather_;
    int64_t weather_tick_ = -1;
    GpuTexture weather_tex_;                    // white (rain)
    GpuTexture mist_tex_;                       // mist of bad weather, raw alpha
    GpuTexture mist_target_, mist_sum_;         // cells of the mist puffs in the small resolution, and a brighter copy
    std::vector<GsVertex> mist_verts_;
    GpuBufferObj* weather_vb_ = nullptr;
    GpuBufferObj* weather_ib_ = nullptr;
    GpuBufferObj* screen_vb_ = nullptr;
    GpuBufferObj* screen_ib_ = nullptr;
    void draw_screen(float shade, float flash);
    float draw_distance_ = 0;
    void step_weather(const float eye[3], const float dir[3], int64_t tick);
    void draw_weather(const garage::Garage3D::RaceView& v, int64_t tick);
    game::RacePetals petals_;
    int64_t petal_tick_ = -1;
    GpuTexture petal_tex_;
    GpuBufferObj* petal_vb_ = nullptr;
    GpuBufferObj* petal_ib_ = nullptr;
    void draw_petals(const garage::Garage3D::RaceView& v, int64_t tick);
    game::RaceAir air_;                         // moths, leaves, clouds of mist
    int64_t air_tick_ = -1;
    GpuTexture air_tex_[5];                     // moth, leaf, maple leaf, mist, snowflake
    GpuBufferObj* air_vb_ = nullptr;
    GpuBufferObj* air_ib_ = nullptr;
    void draw_air(const garage::Garage3D::RaceView& v, int64_t tick);
    GpuBufferObj* street_vb_ = nullptr;
    GpuBufferObj* street_ib_ = nullptr;
    GpuBufferObj* spectator_vb_ = nullptr;
    GpuBufferObj* spectator_ib_ = nullptr;
    // A pass with buffers of its own for the pictures that face its camera.
    struct FxTarget {
        ModelPass* pass = nullptr;
        GpuBufferObj **lamp_vb = nullptr, **lamp_ib = nullptr, **smoke_vb = nullptr, **smoke_ib = nullptr;
    };
    void draw_street_lamps(const garage::Garage3D::RaceView& v, const FxTarget& to);
    void draw_spectators(const garage::Garage3D::RaceView& v);
    // Mirror of the view from the seat (view 6 of the game): 256 x 64 at (192, 72), with a draw distance and a fog of its own, no sky.
    bool mirror_wanted_ = true;
    GpuTexture mirror_color_, mirror_depth_;
    GpuTexture sun_tex_[5];   // the sun, the light around it, the pictures of the lens flares
    std::vector<uint8_t> flares_;   // table 0x3B1A10
    void emit_sun(GsBatch& gs) const;
    bool sun_behind_mirror() const;
    GpuTexture lens_;   // small copy of the picture
    ModelPass mirror_pass_;
    std::vector<ModelDraw> mirror_all_draws_;   // like boxes_
    float mirror_far_ = 0.0f;                   // draw distance
    float env_draw_ = 0.0f;
    float draw_ = 0.0f;   // draw distance of the view                     // that of the reflection map
    bool split_ = false;
    float mirror_fog_[5] = {};                  // like env_fog_
    float mirror_back_[3] = {};
    void update_mirror(const RaceCamera& cam, const double up[3]);
    std::vector<ModelDraw> rv_sky_;   // sky of the rear-view picture (chain 5, picture 14191:52)
    // Course draws outside the view or beyond the end of the fog are left out of the passes.
    struct Box {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        float far = 0;            // greatest view depth, 0 = none
        float env_far = 0;        // the same for the reflection map
        float reach = 0;          // draw distance on the ground, 0 = none
        bool main = true;         // drawn into the picture of the player
        bool env = true;          // drawn into the reflection map as well
        bool mirror = true;       // and into the mirror
        int section = -1;         // section it belongs to
        bool model = false;       // gate or cone
        uint32_t cut = 0;         // header flags 0x20000 (never cut) and 0x40000 (cut at the far plane)
        bool lit = true;          // the headlights reach it: not the gates and cones
    };
    // Sections are drawn as a whole or not at all (FUN_0018E100): by distance, by view, and not when a wall or a hill stands between
    // the eye and their middle (FUN_00367EB0).
    struct Section {
        uint32_t file = 0;        // entry of the archive
        float centre[2] = {}, corner[4][2] = {};
        Box box;
        bool on = true;           // near enough and not hidden, for the eye of this frame
        bool in_view = true;      // of the pass that is being built
    };
    struct HideWall { float a[2], b[2]; };
    struct HideGroup {
        float lo[2] = {}, hi[2] = {};
        std::vector<HideWall> walls;
    };
    std::vector<Section> sections_;
    std::vector<HideGroup> hides_;
    void load_sections(const std::vector<uint8_t>& table, const std::vector<uint8_t>& hides, const game::CourseInfo& ci, float draw);
    bool hidden(const float eye[2], const float at[2]) const;
    void sections_of_eye(const double eye[3]);
    void sections_of_view(const float mvp[16], float half_w, float half_h, float far);   // far 0 = that of the section
    bool walled(const Box& b, const double eye[3]) const;
    bool box_shown(const Box& b, const double eye[3], const float mvp[16], float half_w, float half_h) const;
    static bool in_reach(const Box& b, const double eye[3]);
    static float far_plane(const Box& b, const float mvp[16], float far, const float* guard);   // CourseVsUniform::light[7]
    static void set_limits(ModelDraw& d, const Box& b, const float mvp[16]);
    static bool visible(const Box& b, const float mvp[16], float half_w, float half_h);
    std::vector<ModelDraw> all_draws_, env_all_draws_;   // sky draws first, then the course draws; the passes hold the visible ones
    std::vector<Box> boxes_;                             // one per course draw
    size_t sky_draws_ = 0;      // the first sky_draws_ draws of pass_ use the camera-centred sky matrix
    size_t tri_count_ = 0;
    GpuTexture color_, depth_;
    GpuBufferObj* vb_ = nullptr;
    GpuBufferObj* ib_ = nullptr;
    std::vector<GpuTexture> pics_;
    // Sun glow on the road (race_start.md 27): values of the scene record, read from the ELF at load.
    struct SunGlow {
        bool ok = false;
        double dir[3] = {0, 0, 0};          // toward the mirror image of the sun below the ground
        double scale[2] = {0, 0};           // stretch of the glow picture
        double side = 0;                    // its side (texels)
        double map_keep = 0;                // darkening of the reflection map (factor)
        float road_grey = 0;                // colour of the glow map of the road without a sun (r + 256 g + 65536 b)
        double glare = 0;                   // strength of the sun glare in the reflection map
        int glare_squares = 3;              // its exponent as a number of squarings
        double disc[2] = {0, 0};            // size of the sun
        double star = 0;                    // size of the light around it
        bool shown = false;                 // in front of the camera
        double at[2] = {0, 0};              // place in the picture (whole pixels)
    } sun_;
    // Half sphere of the sun glare in the reflection map (race_start.md 28), a triangle list.
    struct GlareVertex {
        float x = 0, y = 0;                 // map pixels
        float n[3] = {0, 0, 0};             // normal in the camera frame
        float c = 0;                        // colour of this frame
    };
    std::vector<GlareVertex> glare_;
    ModelDrawSpec::RaceLight car_light_{};   // sun at full strength
    float sun_level_ = 0.0f;                    // light of the sun on the car, this frame
    void set_car_light(garage::Garage3D& g, const float* shade, float glow = 0.0f, const float* from = nullptr);
    static float headlight_glow(const float lit[3], const float lamp[3], const float forward[3], float head, float from[3]);
    size_t cars_end_ = 0;                       // in car_pass_: the draws of the cars end here, effects follow
    double other_car_[16] = {};                 // rows: forward, up, side, position
    float other_head_ = 0.0f;
    void update_env(const RaceCamera& cam);
    void set_glow(const RaceCamera& cam);
    GpuTexture headlight_tex_;                  // beam of the headlights, raw alpha
    float headlight_[16] = {};                  // course -> beam, [3] = 1: on
    static void beam_of(const double car[16], double reach, float out[16]);
    void set_headlights(const double car[16], const garage::Garage3D::CarLamps& lamps);
    void light_draw(ModelDraw& d, const float* world) const;
    // Banners over the road (race_courses.md): one geometry for all places, moved by the wind on the CPU (FUN_0018A7B0).
    struct BannerPlace {
        float world[16];                    // row vectors
        int look = 0;                       // draw of banner_draws_: size * 2 + picture
        Box box;
    };
    std::vector<BannerPlace> banners_;
    std::vector<ModelDraw> banner_draws_;
    std::vector<ModelVertex> banner_rest_;  // rest pose, banner_first_[k]..banner_first_[k + 1] = vertices of draw k
    size_t banner_first_[5] = {};
    GpuBufferObj* banner_vb_ = nullptr;
    GpuBufferObj* banner_ib_ = nullptr;
    int64_t banner_tick_ = 0;
    void move_banners(int64_t tick);
    struct PicAnim {
        int period = 1;                      // ticks per picture
        std::vector<size_t> frames, draws;   // indices into pics_ and all_draws_
    };
    std::vector<PicAnim> pic_anims_;
    void change_pictures(int64_t tick);
    // A picture other than that of the player: seen mirrored, with its own fog and near plane.
    struct SubView {
        float w, h, near;
        const float* fog;
    };
    void add_banners(ModelPass& pass, const double eye[3], const float course[16], float half_w, float half_h, const SubView* sub);
    static void set_sub_view(ModelDraw& d, const SubView& sub);
    std::vector<GpuTexture> road_pics_;     // road pictures with their raw alpha, the glow picture below
    std::vector<size_t> road_draws_;        // draws of all_draws_ that receive the glow
};

}  // namespace race
