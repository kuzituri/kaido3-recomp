#include "scenes/category_art.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "formats/toc.h"
#include "scenes/car_pages_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_art.h"
#include "scenes/test_run_art.h"

namespace garage {
namespace {

constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;
constexpr uint32_t kTocNotice = 19306;
constexpr uint32_t kTocPopup = 19307;
constexpr uint32_t kTocBg = 19437;          // f8
constexpr uint32_t kTocData = 19438;        // f9
constexpr uint32_t kTocGymData = 19439;     // fa
constexpr uint32_t kTocGymPhoto = 19440;    // fb
constexpr uint32_t kTocIcons = 19441;       // fc
constexpr uint32_t kTocGymIcons = 19613;    // fd
constexpr uint32_t kTocHelpBg = 19442;      // fe
constexpr uint32_t kTocHelpData = 19443;    // ff
constexpr uint32_t kTocLogoBase = 19462;    // + course
constexpr uint32_t kTocPhotoBase = 19473;   // + course

constexpr uint32_t kLoadList[] = {
    kTocBg, kTocData, kTocGymData, kTocGymPhoto, kTocIcons, kTocGymIcons, kTocHelpBg, kTocHelpData, kTocNotice, kTocPopup,
};

// Sequences (TOC 19297, category_race_layout.md 2.3, 3, 4, 5).
constexpr int kSeqBlink = 0;
constexpr int kSeqArrows = 0x2B;
constexpr int kSeqBgIn = 0x105;
constexpr int kSeqBgLoop = 0x106;
constexpr int kSeqPhotoIn = 0x107;
constexpr int kSeqDataIn = 0x10A;
constexpr int kSeqRowsOut = 0x10B;
constexpr int kSeqRowsIn = 0x10C;
constexpr int kSeqNameNext = 0x10D;
constexpr int kSeqNamePrev = 0x10E;
constexpr int kSeqPhotoSwap = 0x10F;
constexpr int kSeqLogoIn = 0x112;
constexpr int kSeqLogoNext = 0x113;
constexpr int kSeqLogoPrev = 0x114;
constexpr int kSeqGymIn = 0x11B;
constexpr int kSeqGymOut = 0x11C;
constexpr int kSeqGymFromIcons = 0x11D;
constexpr int kSeqGymLevelNext = 0x11E;
constexpr int kSeqGymLevelPrev = 0x11F;
constexpr int kSeqGymLoop = 0x120;
constexpr int kSeqGymPhotoIn = 0x122;
constexpr int kSeqGymIconsIn = 0x285;
constexpr int kSeqGymIconsOut = 0x286;
constexpr int kSeqIconsIn = 0x123;
constexpr int kSeqIconsOut = 0x124;
constexpr int kSeqHelpIn = 0x125;
constexpr int kSeqHelpOut = 0x126;
constexpr int kSeqHelpDataIn = 0x127;
constexpr int kSeqHelpDataOut = 0x128;
constexpr int kSeqHelpScrollUp = 0x129;
constexpr int kSeqHelpScrollDown = 0x12A;
constexpr int kSeqHelpBtnLoop = 0x12E;
constexpr int kSeqNoticeOpen = 0x8;
constexpr int kSeqNoticeClose = 0x9;
constexpr int kSeqPopupOpen = 0xA;
constexpr int kSeqPopupClose = 0xB;

constexpr int kPropX = 2;
constexpr int kPropY = 3;
constexpr int kPropClipX1 = 6;
constexpr int kPropAlpha = 15;
constexpr int kPropBank = 23;
constexpr int kHelpFont = 1;
constexpr int kLabelFont = 2;
constexpr int kHelpX = 24;
constexpr int kHelpY = 393;
constexpr int kBlinkLoop = 31;

constexpr int64_t kHelpScrollLen = 6;
constexpr uint32_t kGymTitle = 56;   // group "GYMKHANA LEVEL n" of 19439
constexpr int kWhite = 1, kGold = 2;   // CLUT banks of the fonts
constexpr uint32_t kMsgDashes = 0x371;
constexpr uint32_t kMsgWin = 0x374;
constexpr uint32_t kMsgSlash = 0x405;
constexpr uint32_t kMsgNumber = 0x326;
constexpr uint32_t kMsgTime = 0x3B7;
constexpr uint32_t kMsgPts = 0x3B1;
constexpr uint32_t kMsgDash4 = 0x370;
constexpr uint32_t kMsgPtsWord = 0x397;
constexpr uint32_t kMsgClv = 0xF1A;
constexpr uint32_t kMsgPrizeName = 0x9C6;
constexpr uint32_t kMsgYes = 0x2C7;
constexpr uint32_t kMsgNo = 0x2C8;
constexpr uint32_t kMsgAssistQ = 0x343;
constexpr uint32_t kMsgHelpEvents = 0xEDC;
constexpr uint32_t kMsgIconLabel = 0xEDD;
constexpr uint32_t kMsgGymIconLabel = 0xEE0;
constexpr uint32_t kMsgIconHelp = 0xEE2;
constexpr uint32_t kMsgGymIconHelp = 0xEE7;
constexpr uint32_t kMsgGymTa = 0x3A3;
constexpr uint32_t kMsgGymCa = 0x369;
constexpr uint32_t kMsgGymAttack = 0x361;
constexpr uint32_t kMsgGymDescBase = 0x272;
constexpr uint32_t kMsgGymHelpTa = 0xF17;
constexpr uint32_t kMsgGymHelpCa = 0xF18;
constexpr uint32_t kMsgModel = 0x16;
constexpr uint32_t kMsgGrade = 0x142;

constexpr uint32_t kNoticeText = 17;
constexpr int kBlue = 4;

// Frame index in photo (19473+c) and logo (19462+c) packages (category_race_layout.md 2.1).
uint32_t event_pic_frame(const game::CategoryTable& table, int table_idx, int course, int event_idx) {
    if (event_idx < 0) return 0;
    if (table_idx == 2) return 4u;  // MASTER
    if (table_idx == 0) {           // NORMAL: CA, TA, TAC = 5, 6, 7
        const int first = course * 3;
        return static_cast<uint32_t>(5 + std::max(0, event_idx - first));
    }
    // ADVANCE: n = event index - first index of this course in table 1.
    int first = event_idx;
    const int n = game::CategoryTable::table_size(1);
    for (int i = 0; i < n; ++i) {
        if (table.event(1, i).course == course) {
            first = i;
            break;
        }
    }
    return static_cast<uint32_t>(std::max(0, event_idx - first));
}

InfoText::Glyphs time_glyphs(const home::HomeArt& kit, uint32_t frames, int bank = 0) {
    constexpr int64_t kMaxMs = 99LL * 60000 + 59LL * 1000 + 999;
    const int64_t total_ms = std::clamp<int64_t>(static_cast<int64_t>(frames) * 1000 / 60, 0, kMaxMs);
    const int mins = static_cast<int>(total_ms / 60000);
    const int secs = static_cast<int>((total_ms / 1000) % 60);
    const int ms = static_cast<int>(total_ms % 1000);
    return InfoText::message(kit, kMsgTime, {mins, secs, ms}, bank);
}

InfoText::Glyphs item_name_glyphs(const home::HomeArt& kit, const game::PartList* parts, int item_type, int item_id) {
    if (item_id < 0) return InfoText::message(kit, kMsgDashes);
    if (item_type == 1) return InfoText::message(kit, kMsgPrizeName + static_cast<uint32_t>(item_id));
    if (item_type == 2) {
        if (!parts) return InfoText::message(kit, kMsgDashes);
        return CarPagesArt::part_name(kit, *parts, parts->part(item_id));
    }
    if (item_type == 3) {
        InfoText::Glyphs g = InfoText::message(kit, kMsgModel + static_cast<uint32_t>(item_id));
        g.push_back(0u);
        const InfoText::Glyphs gr = InfoText::message(kit, kMsgGrade + static_cast<uint32_t>(item_id));
        g.insert(g.end(), gr.begin(), gr.end());
        return g;
    }
    return InfoText::message(kit, kMsgDashes);
}

}  // namespace

void CategoryArt::put_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid,
             const TestRunArt::Boxes& boxes, uint32_t part, const InfoText::Glyphs& g,
             InfoText::Font font, bool use_box_font) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    const home::HomeArt::Box b = kit.box(pkid, part);
    const InfoText::Font f = use_box_font ? InfoText::font_of(kit, pkid, part) : font;
    InfoText::put(kit, cx, pkid, part, it->second.first - b.x, it->second.second - b.y, g, f);
}

bool CategoryArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : kLoadList) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "category package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

bool CategoryArt::load_course(home::HomeArt& kit, const IFileSource& game, int course, std::string& err) {
    if (course < 0 || course >= kGoPassLongCount) return true;
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocLogoBase + static_cast<uint32_t>(course), kTocPhotoBase + static_cast<uint32_t>(course)}) {
        if (kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "category course package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

int64_t CategoryArt::seq_len(const home::HomeArt& kit, int seq_id) {
    const auto it = kit.seqs_.find(seq_id);
    return it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : 0;
}

void CategoryArt::fill_lengths(const home::HomeArt& kit, CategorySeqLens& out) {
    out.type_in = seq_len(kit, 0x103);
    out.type_out = seq_len(kit, 0x104);
    out.events_in = seq_len(kit, kSeqBgIn);
    out.events_bg_loop = seq_len(kit, kSeqBgLoop);
    out.photo_in = seq_len(kit, kSeqPhotoIn);
    out.data_in = seq_len(kit, kSeqDataIn);
    out.rows_out = seq_len(kit, kSeqRowsOut);
    out.rows_in = seq_len(kit, kSeqRowsIn);
    out.name_next = seq_len(kit, kSeqNameNext);
    out.name_prev = seq_len(kit, kSeqNamePrev);
    out.photo_swap = seq_len(kit, kSeqPhotoSwap);
    out.logo_in = seq_len(kit, kSeqLogoIn);
    out.logo_next = seq_len(kit, kSeqLogoNext);
    out.logo_prev = seq_len(kit, kSeqLogoPrev);
    out.icons_in = seq_len(kit, kSeqIconsIn);
    out.icons_out = seq_len(kit, kSeqIconsOut);
    out.help_in = seq_len(kit, kSeqHelpIn);
    out.help_out = seq_len(kit, kSeqHelpOut);
    out.help_data_in = seq_len(kit, kSeqHelpDataIn);
    out.help_data_out = seq_len(kit, kSeqHelpDataOut);
    out.help_scroll_up = seq_len(kit, kSeqHelpScrollUp);
    out.help_scroll_down = seq_len(kit, kSeqHelpScrollDown);
    out.popup_in = seq_len(kit, kSeqPopupOpen);
    out.popup_out = seq_len(kit, kSeqPopupClose);
    out.notice_in = seq_len(kit, kSeqNoticeOpen);
    out.notice_out = seq_len(kit, kSeqNoticeClose);
    out.gym_in = seq_len(kit, kSeqGymIn);
    out.gym_out = seq_len(kit, kSeqGymOut);
    out.gym_from_icons = seq_len(kit, kSeqGymFromIcons);
    out.gym_level_next = seq_len(kit, kSeqGymLevelNext);
    out.gym_level_prev = seq_len(kit, kSeqGymLevelPrev);
    out.gym_photo_in = seq_len(kit, kSeqGymPhotoIn);
    out.gym_icons_in = seq_len(kit, kSeqGymIconsIn);
    out.gym_icons_out = seq_len(kit, kSeqGymIconsOut);
}

void CategoryArt::draw_help_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t msg_id, bool dim_shortcuts) {
    kit.help_panel(cx, home::HomeArt::HelpBar::kOpen);   // open also without a text
    if (dim_shortcuts) cx.ov[{kTocHelp, 0}][kPropBank] = 1;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (!msg_id) return;
    int pen = kHelpX;
    for (uint32_t code : kit.msg(msg_id)) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
}

void CategoryArt::draw_event_base(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                  const game::CategoryTable& table, const CategorySeqLens& lens,
                                  const game::PartList* parts, bool hide_arrows, bool hide_rows_immediately) {
    const int64_t fc = std::max<int64_t>(L - st.frame_first, 0);
    const int64_t c = std::max<int64_t>(L - st.first, 0);
    const bool fresh_events = (st.state == CategoryState::State::kEvents && st.prev_state < 0 && !st.settled);
    const bool sliding = (st.event_move_at >= 0);
    const int64_t mt = sliding ? std::max<int64_t>(L - st.event_move_at, 0) : 0;

    const int ev_idx = st.current_event_index();
    const int prev_idx = (!st.event_list.empty() && st.event_prev_cursor >= 0 &&
                          st.event_prev_cursor < static_cast<int>(st.event_list.size()))
                             ? st.event_list[static_cast<size_t>(st.event_prev_cursor)]
                             : ev_idx;
    const game::CategoryEvent* ev = st.current_event(table);
    const bool cleared = (ev_idx >= 0) && game::CategoryTable::cleared(kit.save(), st.table_idx, ev_idx);

    // 1. Background f8 (19437): 0x105 fresh entry only, 0x106 loops.
    if (!st.settled) kit.play_seq(cx, kTocBg, kSeqBgIn, fresh_events ? c : lens.events_in, false);
    kit.play_seq(cx, kTocBg, kSeqBgLoop, fc, true);
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. Photo (19473+c) and logo (19462+c).
    const uint32_t photo_pk = kTocPhotoBase + static_cast<uint32_t>(st.course);
    const uint32_t logo_pk = kTocLogoBase + static_cast<uint32_t>(st.course);
    const uint32_t new_pic = event_pic_frame(table, st.table_idx, st.course, ev_idx);
    const uint32_t old_pic = event_pic_frame(table, st.table_idx, st.course, sliding ? prev_idx : ev_idx);

    if (kit.pk_.count(photo_pk) != 0) {
        if (!st.settled) kit.play_seq(cx, photo_pk, kSeqPhotoIn, fresh_events ? c : lens.photo_in, false);
        cx.frame_ov[{photo_pk, 0u}] = old_pic;
        cx.frame_ov[{photo_pk, 1u}] = new_pic;
        if (sliding) {
            kit.play_seq(cx, photo_pk, kSeqPhotoSwap, mt, false);
            // Draw new (p1) first, then old (p0) wiped horizontally by clip x1 (prop 6).
            const double clip_x1 = kit.seqs_.count(kSeqPhotoSwap)
                                       ? kit.seqs_.at(kSeqPhotoSwap).value(0, kPropClipX1, mt, 338.0)
                                       : 338.0;
            cx.ov[{photo_pk, 0u}][kPropAlpha] = 0.0;
            kit.walk(cx, photo_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            cx.ov[{photo_pk, 1u}][kPropAlpha] = 0.0;
            cx.ov[{photo_pk, 0u}][kPropAlpha] =
                kit.seqs_.count(kSeqPhotoSwap) ? kit.seqs_.at(kSeqPhotoSwap).value(0, kPropAlpha, mt, 1.0) : 1.0;
            const size_t p0_from = cx.out->size();
            kit.walk(cx, photo_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            InfoText::cut(*cx.out, p0_from, 0.0, std::max(0.0, clip_x1), true);
        } else {
            kit.walk(cx, photo_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        }
    }

    if (kit.pk_.count(logo_pk) != 0) {
        kit.play_seq(cx, logo_pk, kSeqLogoIn, fresh_events ? c : lens.logo_in, false);
        if (sliding) {
            kit.play_seq(cx, logo_pk, st.event_move_dir > 0 ? kSeqLogoNext : kSeqLogoPrev, mt, false);
        }
        cx.frame_ov[{logo_pk, 0u}] = old_pic;
        cx.frame_ov[{logo_pk, 1u}] = new_pic;
        const size_t logo_from = cx.out->size();
        kit.walk(cx, logo_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        InfoText::cut(*cx.out, logo_from, 192.0, 352.0, true);
    }

    // 3. Event data f9 (19438).
    if (!st.settled) kit.play_seq(cx, kTocData, kSeqDataIn, fresh_events ? c : lens.data_in, false);
    if (hide_rows_immediately) {
        const int64_t rt = st.from_info ? lens.rows_out : std::max<int64_t>(L - st.icons_first, 0);
        kit.play_seq(cx, kTocData, kSeqRowsOut, rt, false);
    } else if (st.state == CategoryState::State::kEvents && st.prev_state == static_cast<int>(CategoryState::State::kIcons)) {
        kit.play_seq(cx, kTocData, kSeqRowsIn, c, false);
    }
    if (sliding) {
        kit.play_seq(cx, kTocData, st.event_move_dir > 0 ? kSeqNameNext : kSeqNamePrev, mt, false);
    }
    // Arrows (group p45: p2 left, p3 right).
    if (hide_arrows || st.event_list.size() <= 1) {
        cx.ov[{kTocData, 45u}][kPropAlpha] = 0.0;
    } else {
        const double arrow_a = kit.seqs_.count(kSeqArrows)
                                   ? kit.seqs_.at(kSeqArrows).value(2, kPropAlpha, fc % 120, 1.0)
                                   : 1.0;
        cx.ov[{kTocData, 2u}][kPropAlpha] = st.cursor > 0 ? arrow_a : 0.0;
        cx.ov[{kTocData, 3u}][kPropAlpha] = (st.cursor + 1 < static_cast<int>(st.event_list.size())) ? arrow_a : 0.0;
    }
    // CLEAR mark (p43).
    if (!cleared) cx.ov[{kTocData, 43u}][kPropAlpha] = 0.0;
    // "R1 CATEGORY HELP" (p44).
    if (hide_arrows) cx.ov[{kTocData, 44u}][kPropAlpha] = 0.0;
    else kit.play_seq(cx, kTocData, kSeqHelpBtnLoop, fc, true);
    // Third label (p27): "CAR" (frame 0) for item type 3, else "PARTS" (frame 2).
    if (ev) cx.frame_ov[{kTocData, 27u}] = (ev->item_type == 3) ? 0u : 2u;

    const bool is_gap = ev && (ev->kind == 3 || ev->kind == 4);
    const bool is_ca = ev && (ev->kind == 1);
    if (is_gap) {
        for (uint32_t p = 34; p <= 38; ++p) cx.ov[{kTocData, p}][kPropAlpha] = 0.0;
        cx.ov[{kTocData, 40u}][kPropAlpha] = 0.0;
    } else {
        cx.ov[{kTocData, 39u}][kPropAlpha] = 0.0;
        cx.ov[{kTocData, 33u}][kPropAlpha] = 0.0;   // the "pts" of the WIN row
        if (!is_ca) cx.ov[{kTocData, 40u}][kPropAlpha] = 0.0;
    }
    kit.walk(cx, kTocData, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Visibility conditions (category_race_layout.md 2.4).
    const bool steady_events = (st.state == CategoryState::State::kEvents && L >= st.input_from(lens) && st.exit_at < 0);
    const bool show_common = steady_events || st.prev_state >= 0 || st.state != CategoryState::State::kEvents;
    const bool show_rows = !hide_rows_immediately &&
                             (steady_events || (st.state == CategoryState::State::kEvents && st.prev_state >= 0) ||
                              st.state == CategoryState::State::kHelp || st.state == CategoryState::State::kRefused);

    if (show_common && ev && ev_idx >= 0) {
        TestRunArt::Boxes boxes;
        TestRunArt::collect_boxes(kit, kTocData, -1, 0.0, 0.0, boxes);

        // Event name (p0 old, p1 new) clipped horizontally to 48..328.
        const size_t name_from = cx.out->size();
        double name_dx = 0.0;
        if (sliding) {
            const int seq_id = st.event_move_dir > 0 ? kSeqNameNext : kSeqNamePrev;
            if (kit.seqs_.count(seq_id)) {
                name_dx = kit.seqs_.at(seq_id).value(42, kPropX, mt, 48.0) - 48.0;
            }
            const auto p0_it = boxes.find(0u);
            if (p0_it != boxes.end()) {
                const home::HomeArt::Box b0 = kit.box(kTocData, 0u);
                InfoText::put(kit, cx, kTocData, 0u, p0_it->second.first - b0.x + name_dx, p0_it->second.second - b0.y,
                              InfoText::message(kit, game::CategoryTable::name_msg(st.table_idx, prev_idx)),
                              InfoText::font_of(kit, kTocData, 0u));
            }
            const auto p1_it = boxes.find(1u);
            if (p1_it != boxes.end()) {
                const home::HomeArt::Box b1 = kit.box(kTocData, 1u);
                const double p1_dx = st.event_move_dir > 0 ? 280.0 : -280.0;
                InfoText::put(kit, cx, kTocData, 1u, p1_it->second.first - b1.x + name_dx + p1_dx, p1_it->second.second - b1.y,
                              InfoText::message(kit, game::CategoryTable::name_msg(st.table_idx, ev_idx)),
                              InfoText::font_of(kit, kTocData, 1u));
            }
        } else {
            put_box(kit, cx, kTocData, boxes, 0u, InfoText::message(kit, game::CategoryTable::name_msg(st.table_idx, ev_idx)));
        }
        InfoText::cut(*cx.out, name_from, 48.0, 328.0, true);

        // C-EXP, PRIZE, PARTS / CAR values (p4, p5, p6).
        put_box(kit, cx, kTocData, boxes, 4u, InfoText::message(kit, kMsgPts, {0, static_cast<int>(ev->c_exp), kBlue}));
        if (!cleared && ev->item_type == 1) {
            put_box(kit, cx, kTocData, boxes, 5u, item_name_glyphs(kit, parts, ev->item_type, ev->item_id));
        } else {
            put_box(kit, cx, kTocData, boxes, 5u, InfoText::message(kit, kMsgDashes));
        }
        if (!cleared && (ev->item_type == 2 || ev->item_type == 3)) {
            put_box(kit, cx, kTocData, boxes, 6u, item_name_glyphs(kit, parts, ev->item_type, ev->item_id));
        } else {
            put_box(kit, cx, kTocData, boxes, 6u, InfoText::message(kit, kMsgDashes));
        }

        // Row texts (p7..p23).
        if (show_rows) {
            if (is_gap) {
                put_box(kit, cx, kTocData, boxes, 18u, InfoText::message(kit, kMsgWin));
                if (cleared) put_box(kit, cx, kTocData, boxes, 12u, InfoText::money(kit, static_cast<int>(ev->prizes[0]), 0, kBlue));
                else put_box(kit, cx, kTocData, boxes, 12u, InfoText::message(kit, kMsgDashes));
            } else {
                for (int i = 0; i < 5; ++i) {
                    const uint32_t ui = static_cast<uint32_t>(i);
                    if (is_ca) {
                        put_box(kit, cx, kTocData, boxes, 19u + ui, InfoText::message(kit, kMsgNumber, {static_cast<int>(ev->targets[i])}, kWhite));
                    } else {
                        put_box(kit, cx, kTocData, boxes, 13u + ui, time_glyphs(kit, ev->targets[i], kWhite));
                    }
                    if (i == 0 && st.table_idx == 1 && !cleared) {
                        put_box(kit, cx, kTocData, boxes, 7u, InfoText::message(kit, kMsgDashes));
                    } else {
                        put_box(kit, cx, kTocData, boxes, 7u + ui, InfoText::money(kit, static_cast<int>(ev->prizes[i]), 0, kBlue));
                    }
                }
            }
        }

        // C-Lv box (p51..p54).
        const int32_t c_exp = kit.save().usable() ? kit.save().s32(0xD0B4) : 0;
        const int c_lv = table.class_level(c_exp);
        const int32_t next_th = table.next_threshold(c_exp);
        put_box(kit, cx, kTocData, boxes, 51u, InfoText::message(kit, kMsgClv, {kGold, c_lv}, kWhite));
        put_box(kit, cx, kTocData, boxes, 52u, InfoText::message(kit, kMsgNumber, {c_exp}, kWhite));
        put_box(kit, cx, kTocData, boxes, 53u, InfoText::message(kit, kMsgSlash, {}, kWhite));
        if (next_th < 0) {
            InfoText::Glyphs max_g = InfoText::message(kit, kMsgDash4, {}, kWhite);
            const InfoText::Glyphs pts_w = InfoText::message(kit, kMsgPtsWord, {}, kWhite);
            max_g.insert(max_g.end(), pts_w.begin(), pts_w.end());
            put_box(kit, cx, kTocData, boxes, 54u, max_g);
        } else {
            put_box(kit, cx, kTocData, boxes, 54u, InfoText::message(kit, kMsgNumber, {next_th}, kWhite));
        }
    }

    // Car box top right (19304, FUN_00222AF0).
    if (show_common) {
        kit.car_block(cx);
    }
}

void CategoryArt::draw_icons(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                             const CategorySeqLens& lens, bool under_popup) {
    const bool leaving = (!under_popup && st.exit_at >= 0);
    const int64_t ic = leaving ? std::max<int64_t>(L - st.exit_at, 0)
                     : under_popup ? lens.icons_in
                     : (st.prev_state == static_cast<int>(CategoryState::State::kAssist)) ? lens.icons_in
                     : std::max<int64_t>(L - st.icons_first, 0);
    kit.play_seq(cx, kTocIcons, leaving ? kSeqIconsOut : kSeqIconsIn, ic, false);
    for (uint32_t i = 0; i < 3; ++i) cx.ov[{kTocIcons, 5u + i}][kPropAlpha] = 0.0;
    const bool open = !leaving && !under_popup && L >= st.input_from(lens);
    const int icon_cur = std::clamp(st.icon, 0, 2);
    if (open) {
        const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkLoop;
        cx.ov[{kTocIcons, 5u + static_cast<uint32_t>(icon_cur)}][kPropAlpha] =
            kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
    }
    kit.walk(cx, kTocIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    // Label p12: steady, or previous != 0 and next != 0, or target screen 4.
    const bool show_label = open || under_popup || st.info_at >= 0 ||
                            (!leaving && st.prev_state != static_cast<int>(CategoryState::State::kEvents));
    if (show_label) {
        TestRunArt::Boxes iboxes;
        TestRunArt::collect_boxes(kit, kTocIcons, -1, 0.0, 0.0, iboxes);
        TestRunArt::text_at(kit, cx, kTocIcons, iboxes, 12u, kMsgIconLabel + static_cast<uint32_t>(icon_cur), kLabelFont);
    }
}

void CategoryArt::draw_category_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                     const game::CategoryTable& table, const CategorySeqLens& lens,
                                     const game::PartList* parts, const std::vector<uint8_t>* car_db) {
    const bool leaving = (st.exit_at >= 0);
    const int64_t t = std::max<int64_t>(L - (leaving ? st.exit_at : st.first), 0);
    kit.play_seq(cx, kTocHelpBg, leaving ? kSeqHelpOut : kSeqHelpIn, t, false);
    kit.walk(cx, kTocHelpBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const int ev_idx = st.current_event_index();
    const game::CategoryEvent* ev = st.current_event(table);
    const bool cleared = (ev_idx >= 0) && game::CategoryTable::cleared(kit.save(), st.table_idx, ev_idx);
    const bool is_ca = ev && (ev->kind == 1);

    kit.play_seq(cx, kTocHelpData, leaving ? kSeqHelpDataOut : kSeqHelpDataIn, t, false);
    if (st.help_scroll_at >= 0) {
        kit.play_seq(cx, kTocHelpData, st.help_scroll_dir < 0 ? kSeqHelpScrollUp : kSeqHelpScrollDown,
                     std::max<int64_t>(L - st.help_scroll_at, 0), false);
    }
    if (!is_ca) cx.ov[{kTocHelpData, 12u}][kPropAlpha] = 0.0;
    if (ev) cx.frame_ov[{kTocHelpData, 15u}] = (ev->item_type == 3) ? 1u : 3u;   // CAR or PARTS
    const bool open = !leaving && L >= st.first + std::max(lens.help_in, lens.help_data_in);
    const int max_top = std::max(0, st.help_total - 3);
    // The fourth row is there only while the list slides down out of the page.
    const bool fourth = st.help_scroll_at >= 0 && st.help_scroll_dir < 0 && L - st.help_scroll_at < kHelpScrollLen;
    if (!fourth) for (const uint32_t p : {33u, 65u}) cx.ov[{kTocHelpData, p}][kPropAlpha] = 0.0;
    const double arrow_a = (open && kit.seqs_.count(kSeqArrows))
                               ? kit.seqs_.at(kSeqArrows).value(2, kPropAlpha, t % 120, 1.0)
                               : 0.0;
    cx.ov[{kTocHelpData, 16u}][kPropAlpha] = (open && st.help_top > 0) ? arrow_a : 0.0;
    cx.ov[{kTocHelpData, 17u}][kPropAlpha] = (open && st.help_top < max_top) ? arrow_a : 0.0;
    kit.walk(cx, kTocHelpData, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (!open || !ev || ev_idx < 0) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocHelpData, -1, 0.0, 0.0, boxes);
    put_box(kit, cx, kTocHelpData, boxes, 67u, InfoText::message(kit, game::CategoryTable::name_msg(st.table_idx, ev_idx)));
    put_box(kit, cx, kTocHelpData, boxes, 68u, InfoText::message(kit, kMsgClv, {kBlue, static_cast<int>(ev->req_clv)}, kBlue));
    put_box(kit, cx, kTocHelpData, boxes, 69u, InfoText::message(kit, game::CategoryTable::desc_msg(st.table_idx, ev_idx, ev->kind)));
    if (is_ca) put_box(kit, cx, kTocHelpData, boxes, 66u, time_glyphs(kit, ev->ca_limit_frames));
    put_box(kit, cx, kTocHelpData, boxes, 9u, InfoText::message(kit, kMsgPts, {0, static_cast<int>(ev->c_exp), kBlue}));
    if (!cleared && ev->item_type == 1) {
        put_box(kit, cx, kTocHelpData, boxes, 10u, item_name_glyphs(kit, parts, ev->item_type, ev->item_id));
    } else {
        put_box(kit, cx, kTocHelpData, boxes, 10u, InfoText::message(kit, kMsgDashes));
    }
    if (!cleared && (ev->item_type == 2 || ev->item_type == 3)) {
        put_box(kit, cx, kTocHelpData, boxes, 11u, item_name_glyphs(kit, parts, ev->item_type, ev->item_id));
    } else {
        put_box(kit, cx, kTocHelpData, boxes, 11u, InfoText::message(kit, kMsgDashes));
    }

    // Eligible player cars (4 rows x 3 columns: p18..p29).
    if (car_db && kit.save().usable()) {
        std::vector<int> eligible;
        const int owned = kit.save().owned_cars();
        for (int i = std::min(kit.save().current_index(), 0); i < owned; ++i) {
            saveio::SaveData sv = kit.save();
            sv.select_car(i);
            if (game::category_entry_ok(kit.save(), *ev, sv.car_record(), *car_db, nullptr)) eligible.push_back(i);
        }
        for (int r = 0; r < (fourth ? 4 : 3); ++r) {
            const int idx = st.help_top + r;
            if (idx < 0 || idx >= static_cast<int>(eligible.size())) break;
            const auto& ci = kit.car(eligible[static_cast<size_t>(idx)]);
            const uint32_t base = 18u + static_cast<uint32_t>(r * 3);
            put_box(kit, cx, kTocHelpData, boxes, base + 0u, InfoText::message(kit, static_cast<uint32_t>(ci.stats.maker_msg)), InfoText::Font::kNarrow, false);
            put_box(kit, cx, kTocHelpData, boxes, base + 1u, InfoText::message(kit, kMsgModel + ci.car_id), InfoText::Font::kNarrow, false);
            put_box(kit, cx, kTocHelpData, boxes, base + 2u, InfoText::message(kit, kMsgGrade + ci.car_id, {}, kBlue), InfoText::Font::kNarrow, false);
        }
    }
}

void CategoryArt::draw_gymkhana_base(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                     const game::GymkhanaTable* gym, const CategorySeqLens& lens, bool hide_arrows) {
    const int64_t fc = std::max<int64_t>(L - st.frame_first, 0);
    const int64_t c = std::max<int64_t>(L - st.first, 0);
    const bool fresh = (st.state == CategoryState::State::kGymkhana && st.prev_state < 0);
    const bool from_icons = (st.state == CategoryState::State::kGymkhana &&
                             st.prev_state == static_cast<int>(CategoryState::State::kGymkhanaIcons));
    const bool sliding = (st.gym_move_at >= 0);
    const int64_t mt = sliding ? std::max<int64_t>(L - st.gym_move_at, 0) : 0;
    const bool is_ca = (st.gym_mode == 1);
    const int lv = std::clamp(st.gym_level, 0, 9);
    // The numbers of the rows and the arrows are there only while the page takes input (FUN_0024E130).
    const bool rows_live = st.state != CategoryState::State::kGymkhana || sliding || L >= st.input_from(lens);
    // The page comes out of the black after COURSE DATA: no texts and no cursor yet (FUN_0024DDD0).
    const bool returning = st.from_info && st.state == CategoryState::State::kGymkhanaIcons && st.prev_state < 0 && L < st.input_from(lens);

    // 1. Background f8 (19437).
    // Back from COURSE DATA the original starts only the loop (FUN_0024FF00 case 4): the other parts stay as in the package.
    if (!st.from_info) kit.play_seq(cx, kTocBg, kSeqBgIn, fresh ? c : lens.events_in, false);
    kit.play_seq(cx, kTocBg, kSeqBgLoop, fc, true);
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 2. Photo fb (19440): frame 1 - m (TA = 1, CA = 0).
    if (!st.from_info) kit.play_seq(cx, kTocGymPhoto, kSeqGymPhotoIn, fresh ? c : lens.gym_photo_in, false);
    cx.frame_ov[{kTocGymPhoto, 0u}] = static_cast<uint32_t>(1 - st.gym_mode);
    cx.frame_ov[{kTocGymPhoto, 1u}] = static_cast<uint32_t>(1 - st.gym_mode);
    kit.walk(cx, kTocGymPhoto, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 3. Level page fa (19439).
    if (fresh) kit.play_seq(cx, kTocGymData, kSeqGymIn, c, false);
    else if (from_icons) kit.play_seq(cx, kTocGymData, kSeqGymFromIcons, c, false);
    else if (hide_arrows) kit.play_seq(cx, kTocGymData, kSeqGymOut, st.from_info ? 1000 : std::max<int64_t>(L - st.icons_first, 0), false);
    else kit.play_seq(cx, kTocGymData, kSeqGymIn, lens.gym_in, false);
    kit.play_seq(cx, kTocGymData, kSeqGymLoop, fc, true);
    if (sliding) {
        kit.play_seq(cx, kTocGymData, st.gym_move_dir > 0 ? kSeqGymLevelNext : kSeqGymLevelPrev, mt, false);
    }

    // Level picture parts 0x14 (20), 0x15 (21): frame L + 0x10.
    cx.frame_ov[{kTocGymData, 20u}] = static_cast<uint32_t>((sliding ? std::clamp(lv - st.gym_move_dir, 0, 9) : lv) + 0x10);
    cx.frame_ov[{kTocGymData, 21u}] = static_cast<uint32_t>(lv + 0x10);

    // Arrows group 0x36 (54): parts 0x12 (18) left, 0x13 (19) right.
    if (hide_arrows) {
        cx.ov[{kTocGymData, 54u}][kPropAlpha] = 0.0;
    } else {
        const double arrow_a = kit.seqs_.count(kSeqArrows)
                                   ? kit.seqs_.at(kSeqArrows).value(2, kPropAlpha, fc % 120, 1.0)
                                   : 1.0;
        cx.ov[{kTocGymData, 18u}][kPropAlpha] = lv > 0 && rows_live ? arrow_a : 0.0;
        cx.ov[{kTocGymData, 19u}][kPropAlpha] = lv < 9 && rows_live ? arrow_a : 0.0;
    }

    // TA/CA cursor parts 8 / 9 inside group 0x34 (52).
    const double gold = st.state == CategoryState::State::kGymkhana
                            ? kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, std::max<int64_t>(L - st.blink_origin, 0) % kBlinkLoop, 1.0)
                            : returning || st.info_at >= 0 ? 0.0 : 1.0;
    cx.ov[{kTocGymData, 8u}][kPropAlpha] = is_ca ? 0.0 : gold;
    cx.ov[{kTocGymData, 9u}][kPropAlpha] = is_ca ? gold : 0.0;

    // CLEAR marks: part 0x31 (49) = TA bit (D088), part 0x32 (50) = CA bit (D05C).
    const bool ta_clr = game::GymkhanaTable::cleared(kit.save(), st.course, lv, false);
    const bool ca_clr = game::GymkhanaTable::cleared(kit.save(), st.course, lv, true);
    if (!ta_clr) cx.ov[{kTocGymData, 49u}][kPropAlpha] = 0.0;
    if (!ca_clr) cx.ov[{kTocGymData, 50u}][kPropAlpha] = 0.0;

    // "pts" group 0x2F (47): hidden for TA.
    if (!is_ca) cx.ov[{kTocGymData, 47u}][kPropAlpha] = 0.0;

    // Part 0x37 (55): shown in state 3.
    if (hide_arrows) cx.ov[{kTocGymData, 55u}][kPropAlpha] = 0.0;

    // The title (group 0x38) slides inside its plate: drawn on its own and cut there.
    const auto title = [&](int prop) {
        const auto& node = cx.ov[{kTocGymData, kGymTitle}];
        const auto it = node.find(prop);
        return it != node.end() ? it->second : kit.node_default(kTocGymData, kGymTitle, prop);
    };
    const double title_x = title(kPropX), title_y = title(kPropY), title_a = title(kPropAlpha);
    cx.ov[{kTocGymData, kGymTitle}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocGymData, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const size_t title_from = cx.out->size();
    kit.walk(cx, kTocGymData, 8, title_x, title_y, 1.0, 1.0, title_a, true);
    InfoText::cut(*cx.out, title_from, 48.0, 304.0, true);

    const bool steady = (st.state == CategoryState::State::kGymkhana && L >= st.input_from(lens) && st.exit_at < 0);
    const bool show_common = !returning && (steady || st.prev_state >= 0 || st.state != CategoryState::State::kGymkhana);
    if (show_common) {
        TestRunArt::Boxes boxes;
        TestRunArt::collect_boxes(kit, kTocGymData, -1, 0.0, 0.0, boxes);

        // Button texts (p0 TA ATTACK, p1 CA ATTACK).
        auto make_attack = [&](uint32_t word_msg) {
            InfoText::Glyphs g = InfoText::message(kit, word_msg);
            g.push_back(0u);
            const InfoText::Glyphs atk = InfoText::message(kit, kMsgGymAttack);
            g.insert(g.end(), atk.begin(), atk.end());
            return g;
        };
        put_box(kit, cx, kTocGymData, boxes, 0u, make_attack(kMsgGymTa));
        put_box(kit, cx, kTocGymData, boxes, 1u, make_attack(kMsgGymCa));

        if (!hide_arrows && rows_live && gym && gym->loaded()) {
            const game::CategoryEvent ev = gym->make_event(st.course, lv, is_ca);
            for (int i = 0; i < 5; ++i) {
                const uint32_t ui = static_cast<uint32_t>(i);
                // CP prizes (0x16..0x1A = 22..26): blue.
                put_box(kit, cx, kTocGymData, boxes, 22u + ui,
                        InfoText::money(kit, static_cast<int>(ev.prizes[ui]), 0, kBlue));
                // Target rows: white numbers on the bars (TA 0x1B..0x1F = 27..31, CA 0x20..0x24 = 32..36).
                if (is_ca) {
                    put_box(kit, cx, kTocGymData, boxes, 32u + ui,
                            InfoText::message(kit, kMsgNumber, {static_cast<int>(ev.targets[ui])}, kWhite));
                } else {
                    put_box(kit, cx, kTocGymData, boxes, 27u + ui,
                            time_glyphs(kit, ev.targets[ui], kWhite));
                }
            }
        }
        kit.car_block(cx);
    }
}

void CategoryArt::draw_gymkhana_icons(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                      const CategorySeqLens& lens, bool under_popup) {
    const bool leaving = (!under_popup && st.exit_at >= 0);
    const int64_t ic = leaving ? std::max<int64_t>(L - st.exit_at, 0)
                     : under_popup ? lens.gym_icons_in
                     : (st.prev_state == static_cast<int>(CategoryState::State::kAssist)) ? lens.gym_icons_in
                     : std::max<int64_t>(L - st.icons_first, 0);
    kit.play_seq(cx, kTocGymIcons, leaving ? kSeqGymIconsOut : kSeqGymIconsIn, ic, false);
    // Two icons: cursor plates p4, p5.
    for (uint32_t i = 0; i < 2; ++i) cx.ov[{kTocGymIcons, 4u + i}][kPropAlpha] = 0.0;
    const bool open = !leaving && !under_popup && L >= st.input_from(lens);
    const int icon_cur = std::clamp(st.icon, 0, 1);
    if (open && st.info_at < 0) {
        const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkLoop;
        cx.ov[{kTocGymIcons, 4u + static_cast<uint32_t>(icon_cur)}][kPropAlpha] =
            kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
    }
    kit.walk(cx, kTocGymIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    // Label p9: always, but not while the icons of the level page come or go.
    const bool show_label = open || under_popup || st.prev_state != static_cast<int>(CategoryState::State::kGymkhana);
    if (show_label) {
        TestRunArt::Boxes iboxes;
        TestRunArt::collect_boxes(kit, kTocGymIcons, -1, 0.0, 0.0, iboxes);
        TestRunArt::text_at(kit, cx, kTocGymIcons, iboxes, 9u, kMsgGymIconLabel + static_cast<uint32_t>(icon_cur), kLabelFont);
    }
}

void CategoryArt::draw_gymkhana_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                     const game::GymkhanaTable* gym, const CategorySeqLens& lens) {
    const bool leaving = (st.exit_at >= 0);
    const int64_t t = std::max<int64_t>(L - (leaving ? st.exit_at : st.first), 0);
    kit.play_seq(cx, kTocHelpBg, leaving ? kSeqHelpOut : kSeqHelpIn, t, false);
    kit.walk(cx, kTocHelpBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const bool is_ca = (st.gym_mode == 1);
    const int lv = std::clamp(st.gym_level, 0, 9);

    kit.play_seq(cx, kTocHelpData, leaving ? kSeqHelpDataOut : kSeqHelpDataIn, t, false);
    if (st.help_scroll_at >= 0) {
        kit.play_seq(cx, kTocHelpData, st.help_scroll_dir < 0 ? kSeqHelpScrollUp : kSeqHelpScrollDown,
                     std::max<int64_t>(L - st.help_scroll_at, 0), false);
    }
    if (!is_ca) cx.ov[{kTocHelpData, 12u}][kPropAlpha] = 0.0;
    const bool open = !leaving && L >= st.first + std::max(lens.help_in, lens.help_data_in);
    const int max_top = std::max(0, st.help_total - 3);
    const bool fourth = st.help_scroll_at >= 0 && st.help_scroll_dir < 0 && L - st.help_scroll_at < kHelpScrollLen;
    if (!fourth) for (const uint32_t p : {33u, 65u}) cx.ov[{kTocHelpData, p}][kPropAlpha] = 0.0;
    const double arrow_a = (open && kit.seqs_.count(kSeqArrows))
                               ? kit.seqs_.at(kSeqArrows).value(2, kPropAlpha, t % 120, 1.0)
                               : 0.0;
    cx.ov[{kTocHelpData, 16u}][kPropAlpha] = (open && st.help_top > 0) ? arrow_a : 0.0;
    cx.ov[{kTocHelpData, 17u}][kPropAlpha] = (open && st.help_top < max_top) ? arrow_a : 0.0;
    kit.walk(cx, kTocHelpData, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (!open) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocHelpData, -1, 0.0, 0.0, boxes);
    // gymkhana.md 1.4: part 0x43 (67) = msg 0x272+L, 0x45 (69) = msg 0xF17 (TA) / 0xF18 (CA),
    // parts 9, 10, 11 = "------" (0x371), part 0x42 (66) = CA time limit (CA only).
    put_box(kit, cx, kTocHelpData, boxes, 67u, InfoText::message(kit, kMsgGymDescBase + static_cast<uint32_t>(lv)));
    put_box(kit, cx, kTocHelpData, boxes, 69u, InfoText::message(kit, is_ca ? kMsgGymHelpCa : kMsgGymHelpTa));
    if (is_ca && gym && gym->loaded()) {
        put_box(kit, cx, kTocHelpData, boxes, 66u, time_glyphs(kit, gym->ca(lv, st.course).limit_frames));
    }
    put_box(kit, cx, kTocHelpData, boxes, 9u, InfoText::message(kit, kMsgDashes));
    put_box(kit, cx, kTocHelpData, boxes, 10u, InfoText::message(kit, kMsgDashes));
    put_box(kit, cx, kTocHelpData, boxes, 11u, InfoText::message(kit, kMsgDashes));

    // All player's cars with no condition filter (rival's car -1 stands first when in use).
    if (kit.save().usable()) {
        std::vector<int> cars;
        const int owned = kit.save().owned_cars();
        for (int i = std::min(kit.save().current_index(), 0); i < owned; ++i) cars.push_back(i);
        for (int r = 0; r < (fourth ? 4 : 3); ++r) {
            const int idx = st.help_top + r;
            if (idx < 0 || idx >= static_cast<int>(cars.size())) break;
            const auto& ci = kit.car(cars[static_cast<size_t>(idx)]);
            const uint32_t base = 18u + static_cast<uint32_t>(r * 3);
            put_box(kit, cx, kTocHelpData, boxes, base + 0u, InfoText::message(kit, static_cast<uint32_t>(ci.stats.maker_msg)), InfoText::Font::kNarrow, false);
            put_box(kit, cx, kTocHelpData, boxes, base + 1u, InfoText::message(kit, kMsgModel + ci.car_id), InfoText::Font::kNarrow, false);
            put_box(kit, cx, kTocHelpData, boxes, base + 2u, InfoText::message(kit, kMsgGrade + ci.car_id, {}, kBlue), InfoText::Font::kNarrow, false);
        }
    }
}

void CategoryArt::draw(const home::HomeArt& kit, int64_t L, const CategoryState& st,
                       const game::CategoryTable& table, const CategorySeqLens& lens,
                       const game::PartList* parts, const std::vector<uint8_t>* car_db,
                       const GpuTexture& fb, std::vector<GsDraw>& out,
                       const game::GymkhanaTable* gym) {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = st.first;
    cx.fb = &fb;
    cx.out = &out;

    const bool is_gym = st.is_gymkhana();
    const bool on_events = (st.state == CategoryState::State::kEvents);
    const bool on_icons = (st.state == CategoryState::State::kIcons);
    const bool on_help = (st.state == CategoryState::State::kHelp);
    const bool on_gym = (st.state == CategoryState::State::kGymkhana);
    const bool on_gym_icons = (st.state == CategoryState::State::kGymkhanaIcons);
    const bool on_gym_help = (st.state == CategoryState::State::kGymkhanaHelp);
    const bool on_assist = (st.state == CategoryState::State::kAssist);
    const bool on_refused = (st.state == CategoryState::State::kRefused);

    if (is_gym) {
        draw_gymkhana_base(kit, cx, L, st, gym, lens,
                           /*hide_arrows=*/on_gym_icons || on_assist);
        if (on_gym_icons || on_assist) {
            draw_gymkhana_icons(kit, cx, L, st, lens, /*under_popup=*/on_assist);
        }
        if (on_gym_help) {
            draw_gymkhana_help(kit, cx, L, st, gym, lens);
        }
    } else {
        draw_event_base(kit, cx, L, st, table, lens, parts,
                        /*hide_arrows=*/on_icons || on_assist || on_refused,
                        /*hide_rows_immediately=*/on_icons || on_assist);

        if (on_icons || on_assist) {
            draw_icons(kit, cx, L, st, lens, /*under_popup=*/on_assist);
        }

        if (on_help) {
            draw_category_help(kit, cx, L, st, table, lens, parts, car_db);
        }
    }

    // Shift assist dialog (19307, state 6).
    if (on_assist) {
        const bool closing = (st.exit_at >= 0);
        const int64_t pc = closing ? std::max<int64_t>(L - st.exit_at, 0) : std::max<int64_t>(L - st.first, 0);
        kit.play_seq(cx, kTocPopup, closing ? kSeqPopupClose : kSeqPopupOpen, pc, false);
        const int64_t bk = std::max<int64_t>(L - st.blink_origin, 0) % kBlinkLoop;
        const double gold = (closing || pc < lens.popup_in) ? 0.0
            : kit.seqs_.at(kSeqPopupOpen).value(38, kPropAlpha, pc, 1.0) * kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
        cx.ov[{kTocPopup, 8u}][kPropAlpha] = (st.assist == 0) ? gold : 0.0;  // 0 YES
        cx.ov[{kTocPopup, 9u}][kPropAlpha] = (st.assist == 1) ? gold : 0.0;  // 1 NO
        kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && pc >= lens.popup_in) {
            TestRunArt::Boxes pboxes;
            TestRunArt::collect_boxes(kit, kTocPopup, -1, 0.0, 0.0, pboxes);
            TestRunArt::text_at(kit, cx, kTocPopup, pboxes, 0u, kMsgYes, kLabelFont);
            TestRunArt::text_at(kit, cx, kTocPopup, pboxes, 1u, kMsgNo, kLabelFont);
            TestRunArt::question(kit, cx, kTocPopup, pboxes, kMsgAssistQ);
        }
    }

    // Refusal popup (19306, states 7..9).
    if (on_refused) {
        const bool closing = (st.exit_at >= 0);
        const int64_t pc = closing ? std::max<int64_t>(L - st.exit_at, 0) : std::max<int64_t>(L - st.first, 0);
        kit.play_seq(cx, kTocNotice, closing ? kSeqNoticeClose : kSeqNoticeOpen, pc, false);
        kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (!closing && pc >= lens.notice_in && st.refused_msg != 0) {
            InfoText::Glyphs msg;
            if (st.refused_state == 9) {
                msg = InfoText::message(kit, st.refused_msg, {static_cast<int>(st.refused_param)});
            } else {
                msg = InfoText::message(kit, st.refused_msg);
            }
            partslib::PartsArt::question(kit, cx, kTocNotice, kNoticeText, msg);
        }
    }

    kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.cp_text(cx);

    uint32_t help_msg = 0;
    bool dim_select = true;
    if (on_events || on_gym) {
        help_msg = kMsgHelpEvents;
        dim_select = false;
    } else if (on_gym_icons || (is_gym && on_assist)) {
        help_msg = kMsgGymIconHelp + static_cast<uint32_t>(std::clamp(st.icon, 0, 1));
        dim_select = true;
    } else if (on_icons || on_assist) {
        help_msg = kMsgIconHelp + static_cast<uint32_t>(std::clamp(st.icon, 0, 2));
        dim_select = true;
    }
    draw_help_bar(kit, cx, help_msg, dim_select);

    const int fade = st.a128(L);
    if (fade > 0) kit.emit_black(cx, fade);
}

}  // namespace garage
