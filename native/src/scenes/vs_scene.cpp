#include "scenes/vs_scene.h"

#include "audio/sound_system.h"
#include "formats/toc.h"
#include "input/pad_state.h"
#include "platform/log.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"
#include "scenes/mode_select_scene.h"
#include "scenes/record_art.h"
#include "scenes/test_run_art.h"
#include "ui/gs_draw.h"

namespace versus {

namespace {
using garage::InfoText;
constexpr uint32_t kTocHelp = 19241, kTocBack = 19719, kTocMode = 19720, kTocSource = 19721;
constexpr int kSeqBlink = 0, kSeqBackIn = 0x37E, kSeqBackLoop = 0x37F, kSeqModeIn = 0x380, kSeqModeOut = 0x381, kSeqSourceIn = 0x382, kSeqSourceOut = 0x383;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;
constexpr uint32_t kHighlights = 5, kModeLabel = 12, kSourceLabel = 14, kPlayerPlate = 11, kPlayerNumber = 12, kNamePlate = 11;
constexpr uint32_t kMsgMode = 0x2829, kMsgHelpMode = 0x282C, kMsgCollide = 0x282F, kMsgSource = 0x2830, kMsgHelpSource = 0x2833;
constexpr int kToRules = 14, kToCourse = 30, kToCars = 0, kToSelect = 30;   // frames in PCSX2_ref between the end of the fade and the next page
constexpr int kSecondSlot = 2;
}  // namespace

void Rules::open(int64_t from, Page at, int who) {
    first = from;
    page = next = at;
    player = next_player = who;
    page_from = from + 1;
    out = leave = -1;
    still = false;
    goal = Goal::kNone;
    blink = page_from + length_in() + 1;
}

void Rules::turn(int64_t L, Page to, int who) {
    next = to;
    next_player = who;
    out = L;
}

void Rules::update(int64_t L) {
    const bool over = page == Page::kMode && next == Page::kAsk;   // the question opens over the page
    const int64_t wait = over ? kGap - 1 : page == Page::kAsk ? kAskOut : kOut;
    if (out < 0 || L <= out + wait) return;
    const Page before = page;
    page_from = out + wait + 1;
    out = -1;
    page = next;
    player = next_player;
    still = page == Page::kMode && before == Page::kAsk;
    if (page == Page::kAsk) ask = 0;
    if (page == Page::kSource) source = 0;
    blink = page_from + length_in() + 1;
}

Rules::Event Rules::tick(int64_t L, uint16_t edges) {
    if (!steady(L)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    if (cancel) {
        if (page == Page::kMode || guest) {
            leave = L;
            goal = Goal::kCourse;
        } else if (page == Page::kAsk) {
            turn(L, Page::kMode, 0);
        } else {
            turn(L, player == 0 ? Page::kMode : Page::kSource, 0);   // player 2: back to the car of player 1
        }
        return Event::kCancel;
    }
    if (ok) {
        if (page == Page::kMode) {
            ask = 0;
            turn(L, mode == kSp ? Page::kSource : Page::kAsk, 0);
        } else if (page == Page::kAsk) {
            turn(L, Page::kSource, 0);
        } else if (source == kSecondSlot) {
            return Event::kBlocked;   // there is no second memory card
        } else {
            leave = L;
            goal = Goal::kCars;
        }
        return Event::kOk;
    }
    const bool aside = page != Page::kAsk;
    const int step = pressed(aside ? pad::kRight : pad::kDown) ? 1 : pressed(aside ? pad::kLeft : pad::kUp) ? -1 : 0;
    if (step == 0) return Event::kNone;
    int& cursor = page == Page::kMode ? mode : page == Page::kAsk ? ask : source;
    const int n = page == Page::kAsk ? 2 : 3;
    cursor = (cursor + step + n) % n;
    blink = L;
    return Event::kMove;
}

bool VersusScene::load(Renderer& r, std::string& err) {
    BuildToc toc;
    if (!toc.load(*game_, err)) return false;
    for (uint32_t id : {19717u, 19718u, kTocBack, kTocMode, kTocSource, 19722u, 19723u}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(*game_, id, data, err) || !kit_->pk_[id].parse(std::move(data), err)) {
            err = "VS BATTLE package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, fb_, err)) return false;
    out_ = r.output_target();
    r_ = &r;
    return true;
}

void VersusScene::unload(Renderer& r) {
    preview_.close(r);
    r.release_texture(fb_);
}

void VersusScene::start(int64_t first_label) {
    course_ = record::Course{};
    course_.versus = true;
    course_.open(first_label, kit_->save().usable() ? kit_->save().u32(0xD4E8) : 0x7FFFFu);
    course_log_ = {};
    course_log_.keep(first_label - 1, course_);
    course_from_ = first_label;
    rules_ = Rules{};
    rules_from_ = -1;
}

void VersusScene::to_source(int64_t first_label, int player) {
    rules_.open(first_label, Rules::Page::kSource, player);
    rules_.guest = guest_;
    if (player != 0) rules_.source = 0;
    rules_log_ = {};
    rules_log_.keep(first_label - 1, rules_);
    rules_from_ = first_label;
}

Choice VersusScene::choice() const {
    return {course_.course, course_.dir, course_.weather, course_.night, rules_.mode, rules_.mode == Rules::kSp || rules_.ask == 0};
}

VersusScene::Goal VersusScene::goal() const {
    if (rules_from_ < 0 && course_.left == record::Course::Left::kCancel) return Goal::kSelect;
    if (rules_from_ >= 0 && rules_.goal == Rules::Goal::kCars) return Goal::kCars;
    if (rules_from_ >= 0 && rules_.goal == Rules::Goal::kCourse && rules_.guest) return Goal::kSelect;
    return Goal::kNone;
}

int64_t VersusScene::exit_label() const {
    switch (goal()) {
    case Goal::kSelect: return (rules_from_ >= 0 ? rules_.leave : course_.leave) + record::Course::kFadeOut + load_waits::frames(kToSelect, 1);
    case Goal::kCars: return rules_.leave + Rules::kFadeOut + load_waits::frames(kToCars, 1);
    case Goal::kNone: break;
    }
    return -1;
}

void VersusScene::tick() {
    const int64_t L = static_cast<int64_t>(clock_) + modesel::kLabelOfTick;
    int sound = -1;
    const auto cue = [&](int kind) {   // none, move, blocked, ok, cancel
        if (kind != 0) sound = kind == 1 ? audio::kCueMove : kind == 2 ? audio::kCueBlocked : kind == 3 ? audio::kCueOk : audio::kCueCancel;
    };
    if (rules_from_ < 0) {
        course_.update(L);
        cue(static_cast<int>(course_.tick(L, pad().triggered)));
        course_log_.keep(L, course_);
        const int64_t next = course_.leave + record::Course::kFadeOut + load_waits::frames(kToRules, 1);
        if (course_.left == record::Course::Left::kChosen && L >= next) {
            rules_ = Rules{};
            rules_.open(next, Rules::Page::kMode, 0);
            rules_log_ = {};
            rules_log_.keep(next - 1, rules_);
            rules_from_ = next;
        }
    } else {
        rules_.update(L);
        cue(static_cast<int>(rules_.tick(L, rules_.player == 0 || guest_ ? pad().triggered : pad2().triggered)));
        rules_log_.keep(L, rules_);
        const int64_t next = rules_.leave + Rules::kFadeOut + load_waits::frames(kToCourse, 1);
        if (rules_.goal == Rules::Goal::kCourse && !rules_.guest && L >= next) {
            course_.reopen_option(next);
            course_log_ = {};
            course_log_.keep(next - 1, course_);
            course_from_ = next;
            rules_from_ = -1;
        }
    }
    if (sound >= 0) {
        audio::sound().cue(static_cast<decltype(audio::kCueMove)>(sound));
        if (log_) log_info("versus: press at label %lld: page %d, mode %d, collision %d, source %d, player %d", static_cast<long long>(L),
                           static_cast<int>(rules_from_ < 0 ? static_cast<int>(course_.page) : 10 + static_cast<int>(rules_.page)), rules_.mode, rules_.ask, rules_.source, rules_.player + 1);
    }
}

void VersusScene::show(int64_t L, const Rules& v, std::vector<GsDraw>& out) const {
    using Page = Rules::Page;
    const home::HomeArt& kit = *kit_;
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= Rules::kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb_;
    cx.out = &out;
    const bool out_now = v.out >= 0 && L > v.out, open = L > v.page_from + v.length_in() && v.out < 0 && (v.leave < 0 || L <= v.leave);
    const int64_t since = L - v.first + 1, t = out_now ? L - v.out - 1 : v.still ? kOver : L - v.page_from + 1;
    kit.play_seq(cx, kTocBack, kSeqBackIn, since, false, true);
    kit.play_seq(cx, kTocBack, kSeqBackLoop, since - 1, true, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const bool asking = v.page == Page::kAsk, leaves_ask = asking && out_now && v.next == Page::kSource;
    const bool shown = open || asking || (out_now && v.next == Page::kAsk) || (v.still && !out_now);
    const uint32_t toc = v.page == Page::kSource ? kTocSource : kTocMode, label = v.page == Page::kSource ? kSourceLabel : kModeLabel;
    const int cursor = v.page == Page::kSource ? v.source : v.mode;
    const bool page_out = out_now && !(v.page == Page::kMode && v.next == Page::kAsk) && (!asking || leaves_ask);
    if (v.page == Page::kSource) {
        cx.frame_ov[{toc, kPlayerPlate}] = 9 + static_cast<uint32_t>(v.player);
        cx.frame_ov[{toc, kPlayerNumber}] = 4 + static_cast<uint32_t>(v.player);
        kit.play_seq(cx, toc, page_out ? kSeqSourceOut : kSeqSourceIn, t, false, true);
    } else {
        kit.play_seq(cx, toc, page_out ? kSeqModeOut : kSeqModeIn, page_out ? t : asking || out_now ? kOver : t, false, true);
    }
    const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
    const double blink = sq.value(0, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    for (uint32_t i = 0; i < 3; ++i) cx.ov[{toc, kHighlights + i}][kPropAlpha] = open && !asking && static_cast<int>(i) == cursor ? blink : 0.0;
    kit.walk(cx, toc, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.page == Page::kSource) {   // VS BATTLE lies over the plate of the player
        for (uint32_t p = 0; p < 18; ++p) cx.ov[{kTocMode, p}][kPropAlpha] = p == kNamePlate ? 1.0 : 0.0;
        kit.walk(cx, kTocMode, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    if (shown && !page_out) {
        garage::TestRunArt::Boxes boxes;
        garage::TestRunArt::collect_boxes(kit, toc, -1, 0.0, 0.0, boxes);
        const auto it = boxes.find(label);
        const home::HomeArt::Box b = kit.box(toc, label);
        if (it != boxes.end())
            InfoText::put(kit, cx, toc, label, it->second.first - b.x, it->second.second - b.y,
                          InfoText::message(kit, (v.page == Page::kSource ? kMsgSource : kMsgMode) + static_cast<uint32_t>(cursor)), InfoText::font_of(kit, toc, label));
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
    if (asking) kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
    else garage::InfoArt::help_line(kit, cx, v.page == Page::kSource ? kMsgHelpSource + static_cast<uint32_t>(cursor) : kMsgHelpMode + static_cast<uint32_t>(cursor));
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (asking) garage::InfoArt::popup_yes_no(kit, cx, v.page_from, out_now ? v.out : -1, v.ask, v.blink, kMsgCollide);
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / Rules::kFadeOut));
    else if (since < Rules::kFadeIn - 1) kit.emit_black(cx, static_cast<int>(128 * (Rules::kFadeIn - since) / Rules::kFadeIn));
}

void VersusScene::draw_gs(GsBatch& gs, uint64_t frame) {
    std::vector<GsDraw> list;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb_;
    list.push_back(clear);
    const int64_t L = static_cast<int64_t>(frame) - modesel::kDisplayLag + modesel::kLabelOfTick;
    const bool on_course = rules_from_ < 0 ? L >= course_from_ : L < rules_from_;
    if (on_course) {
        const record::Course& v = course_log_.at(L);
        preview_.update(*r_, *game_, true, false, v.course, v.circuit() ? 0 : v.night, v.first + load_waits::frames(v.film_wait), L);
        GsDraw film;
        record::RecordArt::course(*kit_, L, v, fb_, preview_.picture(fb_, film) ? &film : nullptr, list);
    } else {
        preview_.close(*r_);
        show(L, rules_log_.at(L), list);
    }
    for (const GsDraw& d : list) emit_draw(d, gs);
    const float W = static_cast<float>(Renderer::kTargetW), H = static_cast<float>(Renderer::kTargetH);   // as HomeScene
    const GsVertex t1[3] = {{0, 0, 0, 0, 128, 128, 128, 128, 32}, {W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}};
    const GsVertex t2[3] = {{W, 0, 1, 0, 128, 128, 128, 128, 32}, {0, H, 0, 1, 128, 128, 128, 128, 32}, {W, H, 1, 1, 128, 128, 128, 128, 32}};
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t1);
    gs.add_triangle(out_, &fb_, GsBlend::kNormal, t2);
}

}  // namespace versus
