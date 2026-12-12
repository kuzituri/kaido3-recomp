#pragma once
// --dev-race: the TEST COURSE start view alone (scenes/race_course.h): course pass, then the GARAGE field composite
// (shader flag 64, 192 with --field-phase-odd) into the frame target and the opaque copy into the output.
// raw = no composite: the course target itself is copied to the output (for scoring against course_render.py).
#include "formats/save_data.h"
#include "scenes/garage3d.h"
#include "scenes/race_course.h"
#include "scenes/scene.h"
#include "vfs/file_source.h"

namespace race {

// Adds the GARAGE field composite of `src` (the course target) into `fb` (flag 64, 192 for the odd-field phase).
void composite_course(GsBatch& gs, const GpuTexture& src, const GpuTexture& fb, bool odd_field);
// Adds the composite of `src` (the course target) into `fb` and the copy `fb` -> `out`; `raw` copies `src` -> `out` only.
void present_course(GsBatch& gs, const GpuTexture& src, const GpuTexture& fb, const GpuTexture& out, bool raw, bool odd_field);

class RaceScene : public Scene {
public:
    RaceScene(const IFileSource& game, bool raw, std::string memcard = {}, std::string game_dir = {})
        : game_(game), raw_(raw), memcard_(std::move(memcard)), game_dir_(std::move(game_dir)) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override {}
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs) override;

private:
    const IFileSource& game_;
    bool raw_;
    std::string memcard_, game_dir_;
    RaceCourse course_;
    garage::Garage3D car_;   // the car of the save (GARAGE car renderer), drawn into the course target
    bool car_ok_ = false;
    Renderer* r_ = nullptr;
    GpuTexture fb_, out_;
};

}  // namespace race
