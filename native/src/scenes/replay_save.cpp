#include "scenes/replay_save.h"

#include <algorithm>
#include <cmath>

#include "audio/sound_system.h"
#include "scenes/battle_hud.h"
#include "scenes/info_text.h"
#include "scenes/load_waits.h"
#include "scenes/option_art.h"
#include "scenes/test_run_art.h"

namespace race {

namespace {

constexpr int kLines = 10;
constexpr int kCheckWait = 30, kWriteWait = 120, kWriteShort = 40;   // frames in PCSX2_ref (SEEN sv4, sv3)

constexpr uint32_t kTocBack = 19214, kTocList = 19274, kTocConquest = 19275, kTocRecordInfo = 19276, kTocCard = 19669, kTocRecord = 19216, kTocTour = 19217, kTocHeader = 19301, kTocHelp = 19241;
constexpr int kSeqBlink = 0x29, kSeqArrows = 0x2A, kSeqListIn = 0x40, kSeqListOut = 0x41, kSeqDown = 0x42, kSeqUp = 0x43, kSeqInfoIn = 0x44,
              kSeqInfoOut = 0x45, kSeqRecordIn = 0x46, kSeqRecordOut = 0x47;
constexpr int kPropY = 3, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kThumb = 0, kArrowUp = 5, kArrowDown = 6, kFirstText = 7, kFirstLight = 18, kRowTexts = 39, kLights = 40, kPlates = 41,
                   kArrows = 43, kRows = 44;
constexpr double kRowsX = 56.0, kTop = 104.0, kBottom = 342.0, kTrackY = 32.0, kTrackLen = 240.0, kThumbLen = 16.0;
constexpr int kHelpX = 24, kHelpY = 393, kLineH = 22;
constexpr uint32_t kTitlePicture = 23;
constexpr uint32_t kMsgReplayData = 0x3E5, kMsgGhostData = 0x3E6, kMsgGhost = 0x380, kMsgCheck = 0x3C4, kMsgAsk = 0x3CE, kMsgOver = 0x3CF, kMsgOverBroken = 0x3D0, kMsgWriting = 0x3D6,
                   kMsgDone = 0x3D7, kMsgFailed = 0x3D8, kMsgFull = 0x3DB, kMsgHelp = 0x3E8;
constexpr uint32_t kMsgNew = 0x6A5, kMsgReplay = 0x39A, kMsgData = 0x6A4, kMsgBroken = 0x6A6, kMsgConquest = 0x6A1, kMsgDays = 0x69D,
                   kMsgPractice = 0x69E, kMsgDate = 0x3AF, kMsgSize = 0x3B9, kMsgNumber = 0x326, kMsgTwo = 0x35F, kMsgBattle = 0x363,
                   kMsgAttack = 0x361, kMsgCourse = 0x2C9, kMsgGymkhana = 0x2DE, kMsgModel = 0x16, kMsgGrade = 0x142, kMsgRivalName = 0x45C;
constexpr int kFileKb = 105;

uint32_t weather_msg(int w) {
    static constexpr uint32_t kMsg[6] = {0x339, 0x33A, 0x33D, 0x33B, 0x33C, 0x33E};
    return kMsg[std::clamp(w, 0, 5)];
}

uint32_t kind_msg(int kind) {   // FUN_001E4130
    switch (kind) {
    case 0: return 0x39E;
    case 1:
    case 8: return 0x369;
    case 3: return 0x37E;
    case 4: return 0x38A;
    case 5: return 0x3A4;
    case 6: return 0x36B;
    default: return 0x3A5;
    }
}

}  // namespace

// ------------------------------------------------------------------ states
void ReplaySave::open(int64_t L, const replayio::Preview& p, bool ghost_data) {
    *this = ReplaySave{};
    ghost = ghost_data;
    on_ = true;
    own = p;
    first = L;
    enter(L, Page::kCheck);
}

void ReplaySave::enter(int64_t L, Page to) {
    const bool panel_open = panel() && to != Page::kList && page != to && out < 0;
    page = to;
    out = -1;
    if (!panel_open) from = L;
    state_from = panel_open ? L : L + (panel() ? kPanelIn : kListIn);
    blink = state_from;
    asked_ = answered_ = false;
    if (to == Page::kAsk) cursor = 1;
    if (to == Page::kList) list.open(static_cast<int>(rows.size()) + 1, kLines, state_from);
}

void ReplaySave::go(int64_t L, Page to) {
    if (panel() && to != Page::kList) {
        enter(L, to);
        return;
    }
    next = to;
    out = L;
}

int ReplaySave::slot() const {
    if (list.cursor > 0) return entry_slot(list.cursor);
    for (int i = 0; i < replayio::kSlots; ++i)
        if (slots_[static_cast<size_t>(i)].state == replayio::Slot::State::kFree) return i;
    return -1;
}

const replayio::Slot* ReplaySave::entry(int row) const {
    const int s = entry_slot(row);
    return s < 0 ? nullptr : &slots_[static_cast<size_t>(s)];
}

void ReplaySave::set_list(const std::array<replayio::Slot, replayio::kSlots>& slots) {
    want_list_ = false;
    answered_ = true;
    slots_ = slots;
    rows.clear();
    for (int i = 0; i < replayio::kSlots; ++i)
        if (slots_[static_cast<size_t>(i)].state != replayio::Slot::State::kFree) rows.push_back(i);
}

void ReplaySave::written(bool ok) {
    want_write_ = false;
    answered_ = true;
    ok_ = ok;
}

int ReplaySave::shade(int64_t L) const {
    int64_t a = std::max<int64_t>(kFade - (L - first), 0);
    if (leave >= 0) a = std::max(a, std::min<int64_t>(L - leave + 3, kFade));
    return static_cast<int>(a * 128 / kFade);
}

void ReplaySave::update(int64_t L, const PadFrame& in) {
    if (!on_ || leave >= 0) return;
    if (out >= 0) {
        if (L >= out + (panel() ? kPanelOut : kListOut)) enter(L, next);
        return;
    }
    if (!steady(L)) return;
    const auto pressed = [&](uint16_t b) { return (in.triggered & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    switch (page) {
    case Page::kCheck:
        if (!asked_) asked_ = want_list_ = true;
        else if (answered_ && L >= state_from + load_waits::frames(kCheckWait, 1)) go(L, Page::kList);
        break;
    case Page::kList:
        if (list.scrolled(L) >= 0) break;
        if (cancel) {
            audio::sound().cue(audio::kCueCancel);
            leave = L;
        } else if (ok) {
            audio::sound().cue(audio::kCueOk);
            go(L, slot() < 0 ? Page::kFull : Page::kAsk);
        } else if (pressed(pad::kUp) || pressed(pad::kDown)) {
            audio::sound().cue(list.step(pressed(pad::kDown) ? 1 : -1, L) ? audio::kCueMove : audio::kCueBlocked);
        }
        break;
    case Page::kAsk:
        if (cancel || (ok && cursor == 1)) {
            audio::sound().cue(audio::kCueCancel);
            go(L, Page::kList);
        } else if (ok) {
            audio::sound().cue(audio::kCueOk);
            go(L, Page::kSaving);
        } else if (pressed(pad::kUp) != pressed(pad::kDown) && cursor != (pressed(pad::kDown) ? 1 : 0)) {
            cursor = 1 - cursor;
            blink = L;
            audio::sound().cue(audio::kCueMove);
        }
        break;
    case Page::kSaving:
        // The file is written once the message has been on the screen for a moment.
        if (!asked_) {
            if (L >= state_from + 10) asked_ = want_write_ = true;
        } else if (answered_ && L >= state_from + load_waits::frames(kWriteWait, kWriteShort)) {
            go(L, ok_ ? Page::kDone : Page::kFail);
        }
        break;
    case Page::kDone:
        if (ok) {
            audio::sound().cue(audio::kCueOk);
            leave = L;
        }
        break;
    case Page::kFail:
    case Page::kFull:
        if (ok) {
            audio::sound().cue(audio::kCueOk);
            go(L, Page::kList);
        }
        break;
    }
}

// ------------------------------------------------------------------ pictures
void BattleHud::draw_replay_save(const home::HomeArt& kit, int64_t L, const ReplaySave& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                                 const BattleResult* record) const {
    if (!loaded_) return;
    home::HomeArt::Ctx cx;
    cx.fb = &fb;
    cx.out = &out;
    cx.L = L;
    cx.night = kit.save().night();
    // RECORD CHALLENGE: backdrop 19216 with the title and the RP, without the car and its bar.
    cx.ov[{kTocRecord, 13}][kPropAlpha] = 0.0;
    const bool tour = record != nullptr && record->tour();   // RECORD TOUR: the backdrop of its result pages
    if (tour) kit.walk(cx, kTocTour, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    else if (record != nullptr) kit.walk(cx, kTocRecord, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    else kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.panel()) draw_replay_panel(kit, cx, v);
    else draw_replay_list(kit, cx, v);
    if (tour) {
    } else if (record != nullptr) {
        garage::TestRunArt::Boxes boxes;
        garage::TestRunArt::collect_boxes(kit, kTocRecord, -1, 0.0, 0.0, boxes);
        const auto it = boxes.find(8);
        const home::HomeArt::Box b = kit.box(kTocRecord, 8);
        draw_text_box(kit, cx, kTocRecord, 8, it != boxes.end() ? it->second.first - b.x : 0.0, it != boxes.end() ? it->second.second - b.y : 0.0,
                      format_msg(kit, 0x6A8, {}, {record->record_info().points}), 0);
    } else {
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
    }

    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 1.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (!v.panel()) {
        double pen = kHelpX;
        for (uint32_t code : format_msg(kit, kMsgHelp, {plain_msg(kit, v.ghost ? kMsgGhostData : kMsgReplayData)})) {
            const GpuTexture* t = cell_tex(1, code, 0);
            if (t && t->tex) kit.emit_glyph(cx, t, pen, kHelpY, 128);
            pen += kit.glyph_adv(code, true);
        }
    }
    if (const int a = v.shade(L); a > 0) kit.emit_black(cx, a);
}

void BattleHud::draw_replay_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplaySave& v) const {
    using Page = ReplaySave::Page;
    const int64_t L = cx.L;
    const bool open = v.out < 0 && L >= v.from + ReplaySave::kPanelIn;
    option::OptionArt::CardPanel p;
    p.out = v.out >= 0;
    p.t = p.out ? L - v.out : L - v.from;
    p.title = v.ghost ? kTitlePicture + 2 : kTitlePicture;
    if (open) {
        if (v.page == Page::kCheck || v.page == Page::kSaving) p.dots = L - v.state_from;
        p.dots_save = v.page == Page::kSaving;
        p.yes_no = v.page == Page::kAsk;
        p.ok = v.page == Page::kDone || v.page == Page::kFail || v.page == Page::kFull;
    }
    p.cursor = v.cursor;
    p.blink = std::max<int64_t>(L - v.blink, 0);
    option::OptionArt::card(kit, cx, p);
    if (!open) return;

    uint32_t mid = kMsgCheck;
    switch (v.page) {
    case Page::kAsk: {
        const replayio::Slot* s = v.entry(v.list.cursor);
        mid = s == nullptr ? kMsgAsk : s->state == replayio::Slot::State::kBroken ? kMsgOverBroken : kMsgOver;
        break;
    }
    case Page::kSaving: mid = kMsgWriting; break;
    case Page::kDone: mid = kMsgDone; break;
    case Page::kFail: mid = kMsgFailed; break;
    case Page::kFull: mid = kMsgFull; break;
    default: break;
    }
    const std::vector<uint32_t> name = plain_msg(kit, v.ghost ? kMsgGhostData : kMsgReplayData);
    const std::vector<uint32_t> text = format_msg(kit, mid, {name, name, name}, {replayio::kSlots});
    std::vector<std::vector<uint32_t>> lines(1);
    for (uint32_t c : text) {
        if (c == garage::InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    constexpr int kBx = 56, kBy = 142, kBw = 528, kBh = 132;
    int y = kBy + (kBh - static_cast<int>(lines.size()) * kLineH) / 2;
    for (const std::vector<uint32_t>& line : lines) {
        int w = 0;
        for (uint32_t c : line) w += kit.glyph_adv(c, true);
        int pen = kBx + (kBw - w) / 2;
        for (uint32_t c : line) {
            const GpuTexture* t = c != 0 ? cell_tex(1, c, 0) : nullptr;
            if (t && t->tex) kit.emit_glyph(cx, t, pen, y, 128);
            pen += kit.glyph_adv(c, true);
        }
        y += kLineH;
    }
}

void BattleHud::draw_replay_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplaySave& v) const {
    const int64_t L = cx.L;
    const garage::ListView& l = v.list;
    const bool leaving = v.out >= 0;
    const int64_t t = leaving ? L - v.out : L - v.from;
    const bool texts = v.steady(L);
    const auto show = [&](uint32_t pk, uint32_t part, bool on) {
        if (!on) cx.ov[{pk, part}][kPropAlpha] = 0.0;
    };
    const auto blink = [&](int seq, uint32_t obj, int64_t from) {
        const auto it = seqs_.find(seq);
        return it == seqs_.end() ? 1.0
                                 : it->second.value(obj, kPropAlpha, std::max<int64_t>(L - from, 0) % (static_cast<int64_t>(it->second.length) + 1), 1.0);
    };
    const auto prop = [&](uint32_t part, int id) {
        const auto& node = cx.ov[{kTocList, part}];
        return node.count(id) != 0 ? node.at(id) : kit.node_default(kTocList, part, id);
    };

    // The lines: plates, the light of the cursor, texts; cut at the window while they move.
    play_seq(kit, cx, kTocList, leaving ? kSeqListOut : kSeqListIn, t, false);
    const int moving = l.scrolled(L);
    if (moving >= 0) play_seq(kit, cx, kTocList, l.dir > 0 ? kSeqDown : kSeqUp, moving, false);
    const double y = prop(kRows, kPropY);
    const double a = prop(kPlates, kPropAlpha);
    for (int i = 0; i < l.lines; ++i)
        cx.ov[{kTocList, kFirstLight + static_cast<uint32_t>(i)}][kPropAlpha] = texts && i == l.line ? blink(kSeqBlink, 0, l.blink) : 0.0;
    const size_t start = cx.out->size();
    kit.walk(cx, kTocList, 4, kRowsX, y, 1.0, 1.0, a, true);
    if (moving < 0) kit.walk(cx, kTocList, 3, kRowsX, y, 1.0, 1.0, 1.0, true);
    if (texts) {
        for (int i = 0; i <= l.lines; ++i) {
            const int row = l.entry(i, L);
            if (row < 0 || row >= l.total || (i == l.lines && moving < 0)) continue;
            std::vector<uint32_t> name = plain_msg(kit, kMsgNew);
            if (const replayio::Slot* s = v.entry(row)) {
                name = plain_msg(kit, kMsgBroken);
                if (s->state == replayio::Slot::State::kValid) {
                    name = plain_msg(kit, v.ghost ? kMsgGhost : kMsgReplay);
                    name.push_back(0);
                    const std::vector<uint32_t> tail = format_msg(kit, kMsgData, {}, {v.entry_slot(row) + 1});
                    name.insert(name.end(), tail.begin(), tail.end());
                }
            }
            const uint32_t part = kFirstText + static_cast<uint32_t>(i);
            draw_text_box(kit, cx, kTocList, part, kRowsX + kit.node_default(kTocList, kRowTexts, 2), y + kit.node_default(kTocList, kRowTexts, kPropY), name, 0);
        }
    }
    garage::InfoText::cut(*cx.out, start, kTop, kBottom);

    // The scroll bar.
    for (uint32_t k = 0; k < 2; ++k) {
        cx.ov[{kTocList, kThumb + k}][kPropSy] = kTrackLen / kThumbLen * std::min(1.0, static_cast<double>(l.lines) / std::max(l.total, 1));
        cx.ov[{kTocList, kThumb + k}][kPropY] = kTrackY + kTrackLen / std::max(l.total, 1) * (l.total > l.lines ? l.bar(L) : 0.0);
        show(kTocList, kThumb + k, texts || leaving || v.leave >= 0);
    }
    const int top = l.first() - (moving >= 0 ? l.dir : 0);
    show(kTocList, kArrowUp, top > 0);
    show(kTocList, kArrowDown, top + l.lines < l.total);
    cx.ov[{kTocList, kArrows}][kPropAlpha] = texts ? blink(kSeqArrows, 2, l.arrows) : 0.0;
    show(kTocList, kRows, false);
    kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // The race of the line under the cursor.
    const replayio::Slot* s = v.entry(l.cursor);
    const bool known = s == nullptr || s->state == replayio::Slot::State::kValid;
    const replayio::Preview& r = s != nullptr ? s->preview : v.own;
    const bool record = known && r.record();
    const uint32_t info_toc = record ? kTocRecordInfo : kTocConquest;
    play_seq(kit, cx, info_toc, leaving ? (record ? kSeqRecordOut : kSeqInfoOut) : record ? kSeqRecordIn : kSeqInfoIn, t, false);
    show(info_toc, record ? 40 : 43, false);
    show(info_toc, record ? 43 : 46, known);
    const uint32_t badge = record ? 18 : 21;
    cx.frame_ov[{info_toc, badge}] = r.drive_class == 4 ? (r.car_id == 0xB6 ? 4u : 3u) : static_cast<uint32_t>(r.drive_class) + 5u;
    cx.frame_ov[{info_toc, badge + 1}] = r.turbo ? 10u : 9u;
    kit.walk(cx, info_toc, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts || !known) return;

    garage::TestRunArt::Boxes boxes;
    garage::TestRunArt::collect_boxes(kit, info_toc, -1, 0.0, 0.0, boxes);
    const auto origin = [&](uint32_t part, double& gx, double& gy) {
        const auto it = boxes.find(part);
        const home::HomeArt::Box b = kit.box(info_toc, part);
        gx = it != boxes.end() ? it->second.first - b.x : 0.0;
        gy = it != boxes.end() ? it->second.second - b.y : 0.0;
    };
    const auto put = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0, size_t tail = 0, int tail_bank = 0) {
        double gx, gy;
        origin(part, gx, gy);
        draw_text_box(kit, cx, info_toc, part, gx, gy, codes, bank, -1, tail, tail_bank);
    };
    const auto narrow = [&](uint32_t part, uint32_t mid, int bank) {
        double gx, gy;
        origin(part, gx, gy);
        garage::InfoText::put(kit, cx, info_toc, part, gx, gy, garage::InfoText::message(kit, mid, {}, bank), garage::InfoText::kNarrow);
    };
    const auto car = static_cast<uint32_t>(std::max(r.car_id, 0));
    narrow(3, static_cast<uint32_t>(r.maker), 0);
    narrow(4, kMsgModel + car, 0);
    narrow(5, kMsgGrade + car, 4);
    put(6, format_msg(kit, kMsgDate, {}, {r.year, r.month, r.day}));
    put(7, format_msg(kit, kMsgSize, {}, {0, kFileKb, 4}), 0, 2, 4);
    put(8, plain_msg(kit, r.course == 8 ? kMsgGymkhana + static_cast<uint32_t>(r.gym_level) : kMsgCourse + static_cast<uint32_t>(r.course)));
    put(9, plain_msg(kit, r.course == 8 ? 0x371u : r.dir != 0 ? 0x334u : 0x333u));
    put(10, plain_msg(kit, weather_msg(r.weather)));
    put(11, plain_msg(kit, r.night != 0 ? 0x340u : 0x33Fu));
    if (r.record()) {
        const auto ms = std::max<int64_t>(r.time_ms, 0);
        put(12, format_msg(kit, kMsgTwo, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x3A5)}), r.tour() ? 0 : 4);
        put(13, format_msg(kit, 0x3B5, {}, {static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000)}));
        if (r.tour()) return put(41, plain_msg(kit, 0x6A0));
        put(41, format_msg(kit, kMsgTwo, {plain_msg(kit, 0x69F), plain_msg(kit, 0x3A3)}));
        return;
    }
    put(12, plain_msg(kit, kMsgDays), 4);
    put(13, format_msg(kit, kMsgNumber, {}, {std::min(r.days, 999)}));
    uint32_t kind = kind_msg(r.kind);
    if (r.practice()) {
        put(14, plain_msg(kit, kMsgPractice));
        put(16, format_msg(kit, kMsgTwo, {plain_msg(kit, kind), plain_msg(kit, kMsgAttack)}));
    } else {
        if (kind == 0x3A5) kind = 0x3A3;
        put(14, format_msg(kit, kMsgTwo, {plain_msg(kit, kind), plain_msg(kit, kMsgBattle)}));
        put(15, plain_msg(kit, kMsgRivalName + static_cast<uint32_t>(std::max(r.rival_id, 0))));
    }
    put(44, plain_msg(kit, kMsgConquest));
}

}  // namespace race
