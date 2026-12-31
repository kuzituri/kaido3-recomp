#pragma once
// GARAGE 3D layer (the original's kind-2 layer): the car of the save, rendered into the 3D target T3 (640 x 448 RGBA8 +
// D32 depth) in the order of the oracle's GS recipe (native/docs/scenes/garage_render.md 2.1 G0..G12, 8), and composited
// under the 2D UI. Data sources: car DB + save (car_setup), car packages (car_db), wheel / tyre / rim packages, room 2858
// (environment layer A), TOC 19614 (floor), the EE tyre rewrite (tyre_rewrite) and the sub-part materials (car_material).
// Camera, depth constants, lighting and the turntable law are the decoded rules of oracle_3d_audit.md 11 / 12 and
// garage_render.md 10.4.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "formats/car_parts.h"
#include "formats/car_setup.h"
#include "formats/model_pkg.h"
#include "formats/save_data.h"
#include "formats/toc.h"
#include "render/gs_batch.h"
#include "render/model_xform.h"
#include "render/model_gpu.h"
#include "render/model_pass.h"
#include "render/renderer.h"
#include "vfs/file_source.h"

namespace garage {

// Stages of one frame (dev gates G1..G3; the flow uses kStageAll).
enum Garage3DStage : unsigned {
    kStageBackdrop = 1,   // clear + 2D backdrop into T3
    kStageMirror = 2,     // environment map, mirrored car, floor
    kStageUpright = 4,    // environment map (swapped), shadow, upright car, wheels
    kStageAll = 7,
};

struct CarFiles;   // one car read from the disc (garage3d.cpp)

class Garage3D {
public:
    bool load(Renderer& r, const IFileSource& game, const saveio::SaveData& save, std::string& err);
    void unload(Renderer& r);
    // Changes the car: read_car() reads and builds everything on the CPU (thread-safe), use_car() replaces the car that is shown.
    static std::shared_ptr<CarFiles> read_car(const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save, std::string& err);
    bool use_car(Renderer& r, const CarFiles& car, std::string& err);
    // Updates body paint colours and MAZIORA state in place without rebuilding GPU buffers or restarting the turntable.
    void repaint(const carmat::PaintTable& paint);
    // Refreshes only the window/body sticker atlas (LOD0 block 5) without reading the car files again.
    bool set_stickers(Renderer& r, const BuildToc& toc, const IFileSource& game, const uint8_t sticker[16],
                      std::string& err);
    bool loaded() const { return loaded_; }

    const GpuTexture& target() const { return t3_; }
    const GpuTexture& depth() const { return depth_; }

    // Free camera for previews (PARTS LIBRARY): view matrix, projection scales and horizontal screen shift (pixels).
    struct View {
        modelxf::Mat4 view = modelxf::view_matrix();
        float fx = modelxf::kFx, fy = modelxf::kFy, shift = 0.0f;
        bool head = false, side = false;   // the headlights / the small lamps beside them are lit (pages of the lamps)
    };
    // Adds the ops of one frame to `gs`: clear T3, `backdrop()` (the scene's 2D backdrop into T3), then the model passes
    // with the environment-map builds in between. `yaw_deg` = turntable yaw of the car (modelxf::turntable_yaw_deg).
    // `view` = optional free camera (null uses the default GARAGE camera).
    void emit(GsBatch& gs, double yaw_deg, unsigned stages, const std::function<void()>& backdrop, bool show_car = true,
              const View* view = nullptr);
    // Hub x of the front (+x) or rear wheels of the loaded car.
    float axle_x(bool front) const;
    // Place (body y offset included) where carparts::add_wing puts the wing; false without a wing.
    bool wing_place(float& x, float& y) const;
    // Room whose picture the car reflects (table 0x3CAAC0): GARAGE by day and at night, the car dealers.
    static constexpr int kRoomDay = 1, kRoomNight = 2, kRoomShop = 3, kRoomNotice = 4, kRoomDressUp = 5;
    bool use_room(Renderer& r, const BuildToc& toc, const IFileSource& game, int room, std::string& err);
    // Muffler preview model (TOC 2871 + room 2862 as env layer A), loaded once on demand.
    bool load_muffler(Renderer& r, const IFileSource& game, std::string& err);
    void emit_muffler(GsBatch& gs, const View& view, int cls, int mesh, const std::function<void()>& backdrop);

    // Race placement of the car (TEST COURSE start view, race_start.md 14): `car` = model -> world (row vectors: rows = the
    // car's axes, row 3 = position), `view` = world -> camera (x right, y down, z = depth, the garage convention), the
    // projection is the course's (fx, fy, centre 2048). The depth written is near / w, the course depth law.
    // Lamp intensities 0..1 of the race car (ramps of FUN_0013AE20).
    struct CarLamps {
        float brake = 1.0f, reverse = 0.0f;
        float tail = 0.0f;    // tail lamps and the licence-plate lamp: at night and in rain or snow
        float head = 0.0f;    // headlights: at night
        float reach = 0.7f;   // size of their beam: 0.7 .. 1.0 by the grade of the lamps
        bool night = false;
        bool no_side = false;   // the small lamps beside the headlights stay dark (parked cars)
        bool pool = false;      // the headlights draw their light on the ground as a picture (FUN_001833C4)
    };
    struct RaceView {
        modelxf::Mat4 car;
        modelxf::Mat4 view;
        float fx = 614.714f, fy = 560.93f, near = 0.5f;
        float width = 640.0f, height = 448.0f;   // of the target
        float draw = 150.0f;                     // draw distance: the glows of the lamps grow by its tenth
        const GpuTexture* env = nullptr;   // the reflection map of the car (race: the rear-view picture), null = the GARAGE map
        float wheel_spin[4] = {0.0f, 0.0f, 0.0f, 0.0f};   // per-wheel spin angle (rad, FR/FL/RR/RL)
        float wheel_omega[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // per-wheel angular velocity (rad/s, FR/FL/RR/RL) for rim spin blur
        float wheel_susp[4] = {0.0f, 0.0f, 0.0f, 0.0f};   // per-wheel vertical suspension travel (m, FR/FL/RR/RL)
        float steer_angle = 0.0f;                         // front-wheel visual steering angle (rad, positive = right turn, FUN_0016C200 C+0x14C)
        CarLamps lamps;
        float window_rgb[3] = {0.0f, 0.0f, 0.0f}, window_refl = 0.0f;   // scene record of the course
        float window_near = 0.0f, window_far = 0.0f;                     // distances where the windows begin to close and are opaque
        float fog_near = 0.0f, fog_far = 0.0f, fog_col[3] = {0.0f, 0.0f, 0.0f};   // fog of the course (far 0 = none)
        // Road points under the wheels (FR, FL, RR, RL): the ground shadow lies on the plane through them. Without them: a flat road.
        bool have_ground = false;
        float ground[4][3] = {};
        float shadow_alpha = 0.9f;
        // Night: a shadow away from each of the nearest street lamps (at most 3) in place of the one away from the sun.
        struct LampShadow {
            float dir[3], alpha;
        };
        std::vector<LampShadow> lamp_shadows;
    };
    // Builds the environment maps once (call before the pass that holds the race draws; no-op when already built).
    void ensure_env(GsBatch& gs);
    // The draws of the car (ground shadow, body, wheels) for the race view, appended to `out` (model program 0).
    // `road`: receives what lies on the road (shadows, light of the headlights) instead of `out`.
    void race_draws(const RaceView& v, std::vector<ModelDraw>& out, std::vector<ModelDraw>* road = nullptr);
    // The car mirrored in the road, all black (the coarsest model, without wheels): it keeps the light of the sun off the wet road.
    void race_reflection(const RaceView& v, std::vector<ModelDraw>& out) const;
    // Lights of the race car (VU1 data memory qw 5..11 of the car runs, race_start.md 14.3 / 15.1): the sun, nothing opposite to it, a weak
    // light straight down, the ambient constant. The values come from the scene record of the course.
    void set_race_light(const ModelDrawSpec::RaceLight& l) { race_light_ = l; }
    float ride_height() const { return setup_.body_y; }   // of the body above level ground
    float rake() const { return static_cast<float>(setup_.body_pitch_deg * 3.14159265358979 / 180.0); }
    void set_env_gain(float g) { if (g != room_gain_) { room_gain_ = g; env_built_ = false; } }   // brightness of the reflection map
    // Ground contact of physics wheel `w` (0=FR, 1=FL, 2=RR, 3=RL) in the car frame (x, y, z along F, U, Right of the car matrix), `radius` below the hub.
    bool wheel_contact_local(int w, float radius, float out[3]) const;
    bool exhaust_local(int pipe, float out[3]) const;   // 0..3; false = the car does not have this pipe

    // Lamp points of the shared package: headlights (nodes 77, 78), tail lamps (85..88), brake lamps (91..94).
    struct Hinge {
        bool valid = false;
        float pos[3] = {0, 0, 0}, rot[3] = {0, 0, 0};   // rot: degrees at the end of the way
    };
    struct LampPoint {
        char kind = 0;   // 'h', 't', 'b'
        float pos[3] = {0, 0, 0};
    };

    // The licence plates of the types 5 and 6 shine in races at night (FUN_0013A0D0); everywhere else they look like the types 3 and 4.
    void set_night_plate(Renderer& r, const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save, bool night);

    // Dump of the transformed vertices of the passes at `yaw_deg` (native/tools/check_xform_vs_oracle.py).
    bool dump_xform(const std::string& path, double yaw_deg, std::string& err) const;

private:
    struct WheelSet {   // the GPU copies of the wheel packages of one axle
        ModelGpu tyre, rim, parts, parts_r;   // parts: brakes (TOC 2576); parts_r: its chunk 1, for the z > 0 wheels
    };

    void release_car(Renderer& r);
    static void raw_picture(Renderer& r, const modelpkg::Package& p, size_t block, GpuTexture& out);
    void build_passes(double yaw_deg, bool car, const View* view);
    void append_body_mirror(ModelPass& pass, const ModelDrawSpec& spec) const;
    void append_body_race(ModelPass& pass, const ModelDrawSpec& spec, float lights_up, const std::function<void(uint32_t)>& after_mesh = {}) const;
    void append_body_upright(ModelPass& pass, const ModelDrawSpec& spec, const std::function<void(uint32_t)>& after_mesh = {}) const;
    void append_wheels(ModelPass& pass, double theta, bool mirror, ModelCull cull, const GpuTexture* env,
                       const modelxf::Mat4* race_car = nullptr, const modelxf::Mat4* race_view = nullptr,
                       const modelxf::Mat4* race_proj = nullptr, const float* wheel_spin = nullptr,
                       float race_steer = 0.0f, const float* wheel_susp = nullptr,
                       const float* wheel_omega = nullptr, const View* cam = nullptr) const;
    int room_ = 0;            // picture in env_a_ (0 = none)
    float room_gain_ = 1.0f;
    void build_env(GsBatch& gs, const GpuTexture& target, bool flip_a);
    void floor_quad(ModelPass& pass) const;

    bool loaded_ = false;
    carsetup::CarSetup setup_;
    carparts::Look look_;
    uint32_t model_id_ = 0;
    bool car_ready_ = false;
    ModelGpu lod0_, lod1_, lod1r_, shared_;
    ModelGpu race_textures_;   // LOD2 pictures only: the race draws the LOD1 body with them
    enum { kPicLens, kPicGlow, kPicHead, kPicPool, kLampPics };
    GpuTexture lamp_pics_[kLampPics];   // with the alpha of the disc (128 = 1.0)
    Hinge hinge_[2];
    bool night_plate_ = false;
    bool side_lamps_ = false;   // record +0x3F
    int head_kind_ = 0;   // level of the HEAD LIGHT part: picture and size of the headlight glow
    ModelGpu lamp_fx_;   // TOC 18: lamp glows and the headlight picture on the road
    ModelGpu lod4_;   // the coarsest model, for race_reflection
    TextureBanks banks_;
    TextureBanks race_banks_;
    std::unique_ptr<WheelSet> wheels_[2];   // axle 0 / axle 1

    GpuTexture t3_, depth_, e_mirror_, e_real_;
    GpuTexture env_a_;        // room 2858 picture (environment layer A)
    GpuTexture env_b_;        // generated reflection map (environment layer B)
    GpuTexture floor_tex_;    // TOC 19614
    GpuBufferObj* quad_vb_ = nullptr;
    GpuBufferObj* quad_ib_ = nullptr;
    bool env_built_ = false;
    // The highlights of the lights in layer B belong to a camera: made again when the camera moves.
    void env_for_view(const View* view, bool muffler = false);
    Renderer* r_ = nullptr;
    const IFileSource* game_ = nullptr;
    bool env_has_view_ = false, env_muffler_ = false;
    modelxf::Mat4 env_view_{};
    ModelDrawSpec::RaceLight race_light_{};
    bool exhaust_[4] = {};
    float exhaust_local_[4][3] = {};
    bool has_wing_ = false;
    float wing_x_ = 0.0f, wing_y_ = 0.0f;
    std::vector<LampPoint> lamp_points_;
    void append_lamp_glows(ModelPass& pass, const RaceView& v, const modelxf::Mat4& proj) const;

    bool muffler_loaded_ = false;
    bool muffler_env_built_ = false;
    ModelGpu muffler_[2];
    GpuTexture muffler_env_a_, muffler_env_;
    ModelPass muffler_pass_;

    ModelPass pass_a_, pass_b_;
    double built_yaw_ = -1e9;
    bool built_car_ = false;
    bool built_has_view_ = false;
    View built_view_{};
};

}  // namespace garage
