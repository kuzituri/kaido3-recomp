#include "scenes/replay_theater_scene.h"

#include "audio/sound_system.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/replay_theater_art.h"
#include "ui/gs_draw.h"

namespace theater {
namespace {

replayio::Set set_of(int item) {
    return item == ReplayTheater::kChallengeTa ? replayio::Set::kTimeAttack : item == ReplayTheater::kChallengeCa ? replayio::Set::kCaAttack : replayio::Set::kConquest;
}

}  // namespace

bool ReplayTheaterScene::load(Renderer& r, std::string& err) {
    if (!ReplayTheaterArt::load(*kit_, *game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void ReplayTheaterScene::unload(Renderer& r) { r.release_texture(fb_); }

void ReplayTheaterScene::start(int64_t first_label, int item) {
    now_.open(first_label, item);
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void ReplayTheaterScene::tick() {
    using Event = ReplayTheater::Event;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    now_.update(L);
    if (now_.wants_list()) {
        // The replays of RECORD TOUR are not ported: none are shown.
        now_.set_list(now_.item == ReplayTheater::kTour ? std::array<replayio::Slot, replayio::kSlots>{} : replayio::list(root_, set_of(now_.item)));
        if (log_) log_info("replays: %zu of mode %d", now_.rows.size(), now_.item);
    }
    if (now_.wants_replay()) {
        std::string err;
        const bool ok = replayio::load(root_, set_of(now_.item), now_.slot(), replay_, err);
        log_info("replays: number %d of mode %d %s%s", now_.slot() + 1, now_.item, ok ? "loaded" : "not loaded: ", err.c_str());
        now_.loaded(ok);
    }
    const Event e = now_.tick(L, pad().triggered);
    log_of_.keep(L, now_);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: audio::sound().cue(audio::kCueMove); break;
    case Event::kBlocked: audio::sound().cue(audio::kCueBlocked); break;
    case Event::kOk: audio::sound().cue(audio::kCueOk); break;
    case Event::kCancel: audio::sound().cue(audio::kCueCancel); break;
    }
}

void ReplayTheaterScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    ReplayTheaterArt::draw(*kit_, L, log_of_.at(L), fb_, list);
    for (const GsDraw& d : list) emit_draw(d, gs);
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);   // as HomeScene
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace theater
