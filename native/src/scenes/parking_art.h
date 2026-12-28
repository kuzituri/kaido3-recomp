#pragma once
// GO PASS (screen 0x0B, states 0/1) and Parking Area (screen 0x09) 2D art and Parking 3D renderer.
// Specs: native/docs/scenes/go_pass.md and native/docs/scenes/parking.md.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/model_pkg.h"
#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "render/gs_batch.h"
#include "render/model_gpu.h"
#include "render/model_pass.h"
#include "render/model_xform.h"
#include "render/renderer.h"
#include "scenes/garage3d.h"
#include "scenes/home_art.h"
#include "scenes/parking_state.h"
#include "scenes/rival_info.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

#include "scenes/test_run_art.h"

namespace partslib {
struct PartsData;
}

namespace garage {

class Parking3D {
public:
    struct Camera {
        float eye[3] = {0.0f, 1.55f, 6.59f};
        float target[3] = {0.0f, 0.5f, 0.0f};
        float f6 = 50.0f;
        float f7 = 41.421f;
    };
    struct CarPlace {
        float pos[3] = {0.0f, 0.0f, 0.0f};
        float rgb[3] = {1.0f, 1.0f, 1.0f};
    };

    // Loads environment pack TOC = parking_env_toc(group, night, weather, area).
    bool load_env(Renderer& r, const BuildToc& toc, const IFileSource& game,
                  int group, int night, int weather, int area, std::string& err);
    void unload(Renderer& r);
    bool env_ready() const { return env_loaded_; }
    uint32_t current_toc() const { return env_toc_; }

    // Loads up to 6 rival cars for the current area (skips empty slots).
    void load_area_cars(Renderer& r, const BuildToc& toc, const IFileSource& game,
                        const saveio::SaveData& save, const RivalTable& rivals, int area);
    void unload_cars(Renderer& r);

    // Emits environment + all occupied area cars into target/depth using the camera for slot (10-frame lerp).
    void emit(GsBatch& gs, const GpuTexture& target, const GpuTexture& depth,
              const ParkingState& st, int64_t L);

    const Camera& camera(int slot) const { return cams_[std::clamp(slot, 0, kParkingSlots - 1)]; }
    const CarPlace& place(int slot) const { return places_[std::clamp(slot, 0, kParkingSlots - 1)]; }

private:
    static modelxf::Mat4 look_at(const float eye[3], const float target[3]);
    static modelxf::Mat4 proj_from_lens(float f6, float f7);

    bool env_loaded_ = false;
    uint32_t env_toc_ = 0;
    ModelGpu env_model_;
    bool env_has_model_ = false;
    std::array<Camera, kParkingSlots> cams_{};
    std::array<CarPlace, kParkingSlots> places_{};
    std::array<int, kParkingSlots> loaded_ids_{};   // the rivals whose cars are loaded: a beaten one leaves
    int loaded_area_ = -1;
    std::array<Garage3D, kParkingSlots> cars_{};
    std::array<bool, kParkingSlots> car_ok_{};
    ModelDrawSpec::RaceLight light_{};
    struct Lamp {   // street lamp: a glow that faces the camera, and a shadow of the cars near it
        float pos[3], size, col[3];
        uint32_t pic;
    };
    std::vector<Lamp> lamps_;
    // Reflection map: darkening and glare of the light, from the same scene table as the light of the cars.
    float map_keep_ = 0.5f, glare_ = 0.0f, scene_light_ = 0.0f;
    int glare_squares_ = 3;
    struct Fog {
        float draw = 300.0f, near = 0.0f, far = 0.0f, col[3] = {0, 0, 0};
    };
    Fog fog_[2];   // main view, reflection map
    struct GlareVertex {
        float x, y, n[3];
    };
    std::vector<GlareVertex> glare_mesh_;
    void draw_glare(GsBatch& gs, const float fwd[3]) const;
    void draw_lamps(GsBatch& gs, const GpuTexture& target, const modelxf::Mat4& view, float fx, float fy) const;
    void env_draws(ModelPass& pass, const ModelDrawSpec& spec, const TextureBanks& banks, bool map) const;

    void light_ground(ModelPass& pass, const ParkingState& st) const;
    modelxf::Mat4 car_matrix(int slot) const;

    GpuTexture beam_tex_;
    std::array<float, kParkingSlots> beam_reach_{};
    static constexpr int kMapSize = 128;
    GpuTexture map_color_, map_depth_;   // reflection map of the cars, kept until the scene goes
    ModelPass map_pass_;
    ModelPass env_pass_;
    std::array<ModelPass, kParkingSlots> car_pass_{};
};

class ParkingArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);

    // Screen 0x0B: GO PASS (states 0, 1, 3, 6, 7, 8). Draws film (if non-null) behind frame 19387.
    void draw_go_pass(const home::HomeArt& kit, int64_t L, const GoPassState& st,
                      const GpuTexture& fb, std::vector<GsDraw>& out, const GsDraw* film = nullptr,
                      const saveio::SaveData* save = nullptr, const partslib::PartsData* parts = nullptr) const;

    // Screen 0x09: Parking Area map (state 0) or card view (states 1, 2, 3, 6, 0xF).
    void draw_parking(const home::HomeArt& kit, int64_t L, const ParkingState& st,
                      const saveio::SaveData& save, const RivalTable& rivals,
                      const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    static void draw_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t msg_id, bool dim_shortcuts);
    static void put_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const TestRunArt::Boxes& boxes, uint32_t part, uint32_t msg_id);
    // Cards over the parking area: rival data (19529, R1) and profile (19533).
    void rival_sheet(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ParkingState& st, const saveio::SaveData& save, const RivalTable& rivals, int id) const;
    mutable game::CarStats stats_;   // of the rival whose card was drawn last
    mutable int stats_id_ = -1;
    static void draw_text_line(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const TestRunArt::Boxes& boxes, uint32_t part,
                               const std::vector<uint32_t>& codes, int font, int tint = -1);
};

}  // namespace garage
