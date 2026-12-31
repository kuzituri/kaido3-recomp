#pragma once
// RECORD CHALLENGE as a Scene (native/docs/scenes/record_challenge.md).
#include <array>
#include <cstdint>
#include <string>

#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/course_preview.h"
#include "scenes/record_course.h"
#include "scenes/record_state.h"
#include "scenes/replay_theater_state.h"
#include "scenes/scene.h"

namespace record {

class RecordScene : public Scene {
public:
    // The kit is that of HOME, which is loaded first and unloaded last.
    // root: folder of the saves (saveio::save_root).
    RecordScene(bool log_events, const IFileSource& game, home::HomeArt& kit, std::string root) : log_(log_events), game_(&game), kit_(&kit), root_(std::move(root)) {}
    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs, uint64_t frame);

    void set_clock(uint64_t t) { clock_ = t; }
    void start(int64_t first_label, int item = 0);
    void back(int64_t first_label, bool cancelled);   // the attack goes on
    void after_race(int64_t first_label);
    void after_exchange(int64_t first_label);
    void set_save(std::shared_ptr<saveio::SaveData> save) { save_ = std::move(save); }   // RECORD POINT EXCHANGE changes it in memory
    Record& attack() { return now_; }
    void set_last_run(const std::array<int, 4>& race) { last_run_ = race, last_kind_ = now_.item; }   // can be raced again as a ghost
    const replayio::Race& ghost_run() const { return ghost_run_; }   // of LOAD GHOST DATA
    Record::Goal goal() const { return now_.goal; }
    int64_t best_ms() const;   // BEST TIME of the chosen course, -1 = none
    std::vector<int64_t> best_parts() const;   // LOSS TIME, then the sections of the record; empty = none
    int64_t exit_label() const { return now_.leave >= 0 && now_.goal != Record::Goal::kCourse ? now_.leave + kFadeOut + load_waits::frames(now_.goal == Record::Goal::kRace ? 368 : now_.goal == Record::Goal::kCars && now_.item == Record::kExchange ? 44 : 14, 1) : -1; }   // first label of the next screen

private:
    bool log_;
    const IFileSource* game_;
    home::HomeArt* kit_;
    Record now_;
    RecordLog log_of_;
    void tick_course(int64_t L);
    Course course_;
    int last_kind_ = 0;                                      // kTime or kCa
    std::array<int, 4> last_run_{-1, -1, -1, -1};            // screen 0x1D
    CourseLog course_log_;
    void tick_ghosts(int64_t L);
    std::string root_;
    std::shared_ptr<saveio::SaveData> save_;
    std::vector<int32_t> rp_prices_;
    theater::ReplayTheater ghosts_;                          // screen 0x23
    theater::ReplayTheaterLog ghosts_log_;
    replayio::Race ghost_run_;
    bool on_ghosts_ = false;
    int64_t ghosts_from_ = -1, ghosts_end_ = -1;
    int64_t course_from_ = -1, course_end_ = -1;   // its first label and the first one after it
    bool course_seen_ = false;
    garage::CoursePreview preview_;
    Renderer* r_ = nullptr;
    uint64_t clock_ = 0;
    GpuTexture fb_, out_;
};

}  // namespace record
