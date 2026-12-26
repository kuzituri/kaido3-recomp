#include "scenes/option_scene.h"

#include <vector>

#include "audio/sound_system.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "scenes/option_art.h"
#include "ui/gs_draw.h"

namespace option {

bool OptionScene::load(Renderer& r, std::string& err) {
    if (!OptionArt::load(*kit_, *game_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void OptionScene::unload(Renderer& r) {
    r.release_texture(fb_);
}

void OptionScene::start(int64_t first_label, int64_t back_wait) {
    back_wait_ = back_wait;
    now_.open(first_label, save_.get());
    repeat_.reset();
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void OptionScene::start_save(int64_t first_label) {
    back_wait_ = kWaitHome;
    now_.open_save(first_label, save_.get());
    repeat_.reset();
    log_of_ = {};
    log_of_.keep(first_label - 1, now_);
}

void OptionScene::tick() {
    using Event = Option::Event;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    audio::SoundSystem& s = audio::sound();
    now_.update(L, save_.get());
    if (now_.page == Option::Page::kLoadCard && now_.page_out < 0) {
        if (now_.load_need_check) {
            if (now_.card_mode == Option::CardMode::kSave) {
                const std::string root = saveio::save_root(memcard_, memcard_write_, game_dir_);
                const saveio::SlotState st = root.empty() ? saveio::SlotState::kNew : saveio::inspect_slot(root, *game_);
                if (log_) {
                    log_info("option: save slot check at label %lld: %s", static_cast<long long>(L),
                             root.empty() ? "no folder" : st == saveio::SlotState::kNew ? "new"
                             : st == saveio::SlotState::kValid ? "valid" : "broken");
                }
                now_.finish_save_check(L, st);
            } else {
                const bool exists = saveio::save_exists(memcard_, game_dir_);
                if (log_) log_info("option: card check at label %lld: %s", static_cast<long long>(L), exists ? "found" : "missing");
                now_.finish_check(L, exists);
            }
        } else if (now_.save_need_write) {
            now_.save_need_write = false;
            const std::string root = saveio::save_root(memcard_, memcard_write_, game_dir_);
            std::string backup, err;
            const bool ok = saveio::write_save(root, *game_, *save_, backup, err);
            if (ok) {
                log_info("save: written to %s, backup %s", root.c_str(), backup.empty() ? "(none)" : backup.c_str());
            } else {
                log_info("save: FAILED (%s)", err.c_str());
            }
            now_.finish_write(ok);
        } else if (now_.load_need_read) {
            std::string err;
            const saveio::ReloadResult res = saveio::reload_save(memcard_, game_dir_, *save_, err);
            if (res == saveio::ReloadResult::kOk) {
                now_.reload_from_save(save_.get());
                if (save_->usable()) s.set_levels(now_.bgm, now_.se);
                kit_->cars_changed();
                if (log_) log_info("option: card reload at label %lld: ok", static_cast<long long>(L));
            } else if (log_) {
                log_info("option: card reload at label %lld: failed (%s)", static_cast<long long>(L), err.c_str());
            }
            now_.finish_read(res);
        }
    }
    const uint16_t edges = repeat_.edges(pad());
    if (now_.leave >= 0) {
        log_of_.keep(L, now_);
        return;
    }
    const Option::Page before = now_.page;
    const Event e = now_.tick(L, edges, save_.get());
    log_of_.keep(L, now_);
    if (e == Event::kNone) return;
    if (log_) log_info("option: press at label %lld: event %d, page %d, item %d", static_cast<long long>(L), static_cast<int>(e), static_cast<int>(before), now_.item);
    switch (e) {
    case Event::kNone: break;
    case Event::kMove: s.cue(audio::kCueMove); break;
    case Event::kBlocked: s.cue(audio::kCueBlocked); break;
    case Event::kOk:
        if (before == Option::Page::kDone) s.set_levels(now_.bgm, now_.se);
        s.cue(audio::kCueOk);
        break;
    case Event::kCancel:
        if (before == Option::Page::kSound) s.set_levels(now_.bgm, now_.se);
        s.cue(audio::kCueCancel);
        break;
    case Event::kLeave: s.cue(audio::kCueCancel); break;
    case Event::kVolume:
        s.set_levels(now_.bgm, now_.se);
        s.cue(audio::kCueMove);
        break;
    case Event::kDefault:
        if (before == Option::Page::kSound) s.set_levels(now_.bgm, now_.se);
        s.cue(audio::kCueOk);
        break;
    }
}

void OptionScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    OptionArt::draw(*kit_, L, log_of_.at(L), fb_, list);
    for (const GsDraw& d : list) emit_draw(d, gs);
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace option
