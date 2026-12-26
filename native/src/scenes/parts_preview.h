#pragma once
// 3D preview controller of PARTS LIBRARY (screen 0x17, native/docs/scenes/parts_library.md 8):
// car preview (with the hovered part fitted on a copy of the save) and muffler viewer.
// Loads asynchronously (one read at a time) except when CoursePreview::wait_for_pictures is set.
#include <array>
#include <cstdint>
#include <future>
#include <memory>

#include "formats/save_data.h"
#include "formats/toc.h"
#include "game/car_tuning.h"
#include "render/renderer.h"
#include "scenes/garage3d.h"
#include "scenes/parts_state.h"
#include "vfs/file_source.h"

namespace partslib {

// Camera preset B at rest (view row 0, with its horizontal shift), used by the DAY SHOP menu.
garage::Garage3D::View preset_b_view();
// Camera preset A orbit (parts_library.md 8.2), used by STICKER TUNE (views 1..4).
garage::Garage3D::View preset_a_view(float pitch, float yaw, float dolly, float pan_x, float pan_y);

class PartsPreview {
public:
    enum class Kind { kNone, kCar, kMuffler };

    static Kind kind_of(const Parts& v);

    // Drops any pending load result (does not block) and resets camera/state.
    void reset();

    // Ensures the wanted car copy or muffler model is loaded (async unless wait_for_pictures).
    void sync(Renderer& r, garage::Garage3D& g3d, const BuildToc& toc, const IFileSource& game,
              const saveio::SaveData& save, const Parts& shown, const PartsData& data);

    // Steps the camera once per label (up to 300 skipped labels).
    void step(int64_t L, const Parts& shown, const garage::Garage3D& g3d, const PartsData& data);

    Kind kind() const { return kind_; }
    garage::Garage3D::View view() const { return view_; }
    double yaw_deg() const { return theta_deg_; }
    bool ready() const { return kind_ == Kind::kMuffler ? muffler_ready_ : (kind_ == Kind::kCar && car_ready_); }
    int muffler_class() const { return muffler_class_; }
    int muffler_mesh() const { return muffler_mesh_; }

private:
    static std::array<uint8_t, game::kSaveCarBytes> wanted_record(const saveio::SaveData& save, const Parts& shown,
                                                                  const PartsData& data);
    void apply_car(Renderer& r, garage::Garage3D& g3d, const std::shared_ptr<garage::CarFiles>& car,
                   const std::array<uint8_t, game::kSaveCarBytes>& rec);
    void start_read(const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save,
                    const std::array<uint8_t, game::kSaveCarBytes>& rec);
    void poll_read(Renderer& r, garage::Garage3D& g3d, bool wait);

    Kind kind_ = Kind::kNone;
    bool car_ready_ = false;
    bool had_car_ = false;
    bool car_changed_ = false;
    bool muffler_ready_ = false;
    int muffler_class_ = 0;
    int muffler_mesh_ = 0;

    bool have_wanted_ = false;
    std::array<uint8_t, game::kSaveCarBytes> wanted_rec_{};
    std::array<uint8_t, game::kSaveCarBytes> load_rec_{};
    std::array<uint8_t, game::kSaveCarBytes> shown_rec_{};
    std::array<uint8_t, game::kSaveCarBytes> prev_shown_rec_{};

    std::future<std::shared_ptr<garage::CarFiles>> load_fut_;
    uint64_t load_gen_ = 0;
    uint64_t fut_gen_ = 0;

    // Camera state (parts_library.md 8.2)
    int64_t last_label_ = -1;
    int64_t last_back_from_ = -1;
    int last_view_num_ = -1;
    int last_preview_view_ = 0;
    float pitch_ = 0.0f, yaw_ = 0.0f, dolly_ = 0.0f, spin_ = 0.0f;
    float pitch_t_ = 0.0f, yaw_t_ = 0.0f, dolly_t_ = 0.0f, spin_t_ = 0.0f;
    float pan_x_ = 0.0f, pan_y_ = 0.0f;
    float pan_tx_ = 0.0f, pan_ty_ = 0.0f;
    double theta_deg_ = 0.0;
    garage::Garage3D::View view_{};
};

}  // namespace partslib
