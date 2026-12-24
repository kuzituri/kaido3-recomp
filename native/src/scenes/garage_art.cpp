#include "scenes/garage_art.h"

#include <algorithm>

#include "formats/toc.h"
#include "scenes/mode_select_submenu.h"

namespace garage {
namespace {

constexpr uint32_t kTocBackdrop = 19500;  // instance 0x123
constexpr uint32_t kTocMenu = 19501;      // instance 0x124
constexpr uint32_t kTocHeader = 19301;    // top info panel (shared with HOME)
constexpr uint32_t kTocCar = 19305;       // stats block = UI object 4 (GARAGE; HOME uses 19304, garage_render.md 11.3)
constexpr uint32_t kTocTuneUp = 19556;   // TUNE UP icon row (tune_up_art.cpp; loaded here with the GARAGE packages)
constexpr uint32_t kTocHelp = 19241;      // help bar (shared with HOME)
constexpr int kSeqEntry = 386;            // entry animation (35 vsyncs, slot 0 of instance 0x124)
constexpr int64_t kTuneExitDelay = 1;     // seq 387 starts one label after the OK label (FIT, oracle F2391..2406; highlight is gone at the same label)
constexpr int kSeqTuneExit = 387;         // exit to TUNE UP (17 vsyncs, slot 1; garage.md 11.5)
constexpr int kSeqBlink = 0;              // highlight blink (period 31), as HOME
constexpr int kPropAlpha = 15;
constexpr uint32_t kHlPart0 = 11;         // group 2 (9 highlight frames): parts 11..19, item n = 11 + n
constexpr uint32_t kLabelBoxPart = 29;    // text box record of 19501 (other 0): item label
constexpr int kLabelFont = 2;             // Latin atlas 19072 (as the HOME icon label)
constexpr int kHelpFont = 1;              // kanji / kana font 19068
constexpr int kHelpX = 24, kHelpY = 393;  // help text pen (authored, garage_render.md 11.3)
// Glyph cell top = text box y + 1 (garage_render.md 11.3, the HOME text rule of home_art.cpp).
constexpr int kTextDy = 0;  // glyph cell top = text box y

}  // namespace

bool GarageArt::load(Renderer& r, const IFileSource& game, std::shared_ptr<const saveio::SaveData> save, std::string& err) {
    if (!kit_.load(r, game, std::move(save), err) || !info_.load(game, err) || !car_pages_.load(game, err)) return false;
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBackdrop, kTocMenu, kTocCar, kTocTuneUp, 19568u, 19601u, 19602u, 19603u, 19604u, 19605u, 19606u, 19307u, 19386u, 19388u}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit_.pk_[id].parse(std::move(data), err)) {
            err = "GARAGE package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    for (uint32_t id : kCarSelectPackages) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit_.pk_[id].parse(std::move(data), err)) {
            err = "PLAYER'S CAR package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    for (uint32_t id : kCarPagesPackages) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit_.pk_[id].parse(std::move(data), err)) {
            err = "car list package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    for (uint32_t id : kInfoPackages) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit_.pk_[id].parse(std::move(data), err)) {
            err = "information screen package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void GarageArt::unload(Renderer& r) { kit_.unload(r); }

void GarageArt::backdrop(int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    // Backdrop package defaults: group 0 (two 320x224 halves, alpha 0.7 at y 48), the 0.3 full-screen picture and the
    // gradient shape, in the order of the oracle draws G2 / G3 / G4 (garage_render.md 2.2 / 8).
    kit_.walk(cx, kTocBackdrop, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

// Every element is placed from its package record (x, y of the group / part / text box) with the HOME emitters. GARAGE
// and HOME use the same field rule (prog_dy, gs_draw.h).
void GarageArt::ui(int64_t L, int64_t enter, bool fade_in, bool stats, const GarageState& st, const GpuTexture& fb,
                   std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = enter;
    cx.cursor = st.cursor;
    cx.show = st.ui_visible;
    cx.car_pkid = kTocCar;
    cx.fb = &fb;
    cx.out = &out;

    // Entry animation: item icons (objects 20..28 scale), GARAGE word, title and plates (garage.md 11.5).
    if (L >= enter) kit_.play_seq(cx, kTocMenu, kSeqEntry, L - enter, false);
    // OK exit: the highlight is gone from the label after the OK label (measured on the oracle: blue of the TUNE UP icon box jumps
    // at state OK+1 and the icons then fade to bank 0). Exit to TUNE UP (garage.md 11.5): from the OK label the items shrink (seq 387); the label keeps its
    // last state (frozen blink, GarageState::blink_L).
    if (st.ok_label >= 0 && L >= st.ok_label + kTuneExitDelay) kit_.play_seq(cx, kTocMenu, kSeqTuneExit, L - st.ok_label - kTuneExitDelay, false);
    // Highlight: child n of group 2 carries the blink alpha (phase reset at each move), the others are hidden.
    for (uint32_t i = 0; i < static_cast<uint32_t>(kItems); ++i) cx.ov[{kTocMenu, kHlPart0 + i}][kPropAlpha] = 0.0;
    if (st.ui_visible && st.blink_origin >= 0 && !(st.ok_label >= 0 && L > st.ok_label)) {
        const int64_t k = (st.blink_L - st.blink_origin) % kBlinkPeriod;
        const double v = kit_.seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        cx.ov[{kTocMenu, kHlPart0 + static_cast<uint32_t>(st.cursor)}][kPropAlpha] = v;
    }
    kit_.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Item label (message 983 + n) in the label bar, written from E + 36 (oracle c = 37, garage_render.md 11.2).
    if (st.ui_visible && !((st.cursor == kPlayersCarItem || st.cursor == kDollItem) && st.ok_label >= 0)) {   // gone at once when these open
        const std::vector<uint32_t> codes = kit_.msg(kLabelMsg0 + static_cast<uint32_t>(st.cursor));
        std::vector<int> advs;
        for (uint32_t c : codes) advs.push_back(kit_.adv(c));
        kit_.line(cx, codes, advs, kit_.box(kTocMenu, kLabelBoxPart), 32, 16, kTextDy, kLabelFont, 0);
    }
    // Stats block (UI object 4, TOC 19305); after another screen it stays on.
    if (st.ui_visible || stats) kit_.car_block(cx);

    // Top info panel (header 19301, money) and the help bar (19241 + help text, message 2827 + n).
    kit_.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit_.cp_text(cx);
    kit_.help_panel(cx);
    // SELECT / SHORT CUT MENU (part 0) in CLUT bank 2, the faded label, as the oracle (V2160 draws 54102/03, csa 2) and as
    // mode_select_art.cpp does for the same sprite. 23 = kPropBank (home_art.cpp).
    cx.ov[{kTocHelp, 0}][23] = 2.0;
    kit_.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    int pen = kHelpX;
    for (uint32_t code : kit_.msg(kHelpMsg0 + static_cast<uint32_t>(st.cursor))) {
        kit_.emit_glyph(cx, kit_.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }

    // Fade-in overlay: A = int(128 (20 - c) / 20) for c = L - E + 1 = 1..18 (oracle c = tick - ctor, garage_render.md 11.2).
    const int64_t c = L - enter + 1;
    if (fade_in && c >= 1 && c < kFadeInLen - 1) {
        kit_.emit_black(cx, static_cast<int>(128.0 * (kFadeInLen - c) / static_cast<double>(kFadeInLen)));
    }
    // CANCEL fade-out: A = floor(128 k / 40), black from k = 40 (garage_render.md 11.4).
    if (st.fade_k >= 1) kit_.emit_black(cx, modesel::sub_fade_alpha(std::min<int64_t>(st.fade_k, kCancelFade)));
}

void GarageArt::tune_ui(int64_t L, int64_t build, const TuneUpState& st, const GpuTexture& fb,
                        std::vector<GsDraw>& out) const {
    tune_.ui(kit_, L, build, st, fb, out);
}

void GarageArt::test_backdrop(int64_t L, const TestRunView& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                              const GsDraw* film) const {
    test_.backdrop(kit_, L, v, fb, out, film);
}

void GarageArt::test_ui(int64_t L, const TestRunView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    test_.ui(kit_, L, v, fb, out);
}

void GarageArt::black_overlay(int a128, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    kit_.emit_black(cx, a128);
}

}  // namespace garage
