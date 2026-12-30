#include "scenes/record_scene.h"

#include "audio/sound_system.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/record_art.h"
#include "ui/gs_draw.h"

namespace record {

bool RecordScene::load(Renderer& r, std::string& err) {
    if (!RecordArt::load(*kit_, *game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void RecordScene::unload(Renderer& r) { r.release_texture(fb_); }

void RecordScene::start(int64_t first_label, int item) {
    now_.open(first_label, item);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void RecordScene::back(int64_t first_label, bool cancelled) {
    now_.back(first_label, cancelled);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void RecordScene::tick() {
    using Event = Record::Event;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    now_.update(L);
    const Event e = now_.tick(L, pad().triggered);
    log_of_.keep(L, now_);
    if (e == Event::kNone) return;
    if (log_) log_info("record: press at label %lld: event %d, page %d, item %d", static_cast<long long>(L), static_cast<int>(e), static_cast<int>(now_.page), now_.item);
    audio::sound().cue(e == Event::kMove ? audio::kCueMove : e == Event::kBlocked ? audio::kCueBlocked : e == Event::kOk ? audio::kCueOk : audio::kCueCancel);
}

void RecordScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    RecordArt::draw(*kit_, L, log_of_.at(L), fb_, list);
    for (const GsDraw& d : list) emit_draw(d, gs);
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);   // as HomeScene
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace record
