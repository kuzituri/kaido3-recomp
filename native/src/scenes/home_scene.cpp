#include "scenes/home_scene.h"

#include <vector>

#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/mode_select_scene.h"
#include "ui/gs_draw.h"

namespace home {

bool HomeScene::load(Renderer& r, std::string& err) {
    if (!art_.load(r, *game_, save_, err)) return false;
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    return true;
}

void HomeScene::unload(Renderer& r) {
    art_.unload(r);
    r.release_texture(fb_);
}

void HomeScene::start(int64_t first_label) {
    started_ = true;
    first_ = first_label;
    if (log_) log_info("home: start, first draw label %lld", static_cast<long long>(first_label));
}

void HomeScene::tick() {
    if (!started_) return;
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    if (!unlock_logged_ && input_open(L)) {
        unlock_logged_ = true;
        if (log_) log_info("home: input unlocked tick=%llu (label %lld)", static_cast<unsigned long long>(clock_),
                           static_cast<long long>(L));
    }
    // Cursor and menu actions are out of scope (home.md section 4.6): logged only.
    const PadFrame in = pad();
    const uint16_t act = pad::kLeft | pad::kRight | pad::kUp | pad::kDown | pad::kCross | pad::kCircle;
    if (log_ && input_open(L) && (in.triggered & act) != 0) {
        log_info("home: TODO input (not implemented) tick=%llu buttons=0x%X", static_cast<unsigned long long>(clock_),
                 static_cast<unsigned>(in.triggered & act));
    }
}

void HomeScene::draw_gs(GsBatch& gs, uint64_t frame) {
    // Frame F shows the reference label F - kDisplayLag + kLabelOfTick (progressive, one state per frame).
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    if (started_) {
        const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
        art_.label_draws(L, first_, fb_, list);
    }
    for (const GsDraw& d : list) emit_draw(d, gs);

    // present: fb_ (640x448) -> output, opaque copy of the texel (shader flag 32), as the select screen
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32},
                            {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32},
                            {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace home
