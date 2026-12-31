#include "scenes/replay_theater_art.h"

#include <algorithm>

#include "formats/toc.h"
#include "scenes/info_text.h"
#include "scenes/option_art.h"
#include "scenes/record_art.h"
#include "scenes/test_run_art.h"

namespace theater {
namespace {

using garage::InfoText;
using garage::TestRunArt;
using Page = ReplayTheater::Page;

constexpr uint32_t kTocHelp = 19241, kTocBack = 19664, kTocMenu = 19665, kTocList = 19666, kTocInfo = 19667, kTocRecord = 19668;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B, kSeqBack = 0x39E, kSeqBackIn = 0x2ED, kSeqTitleOut = 0x2EE, kSeqTitleIn = 0x2EF, kSeqMenuIn = 0x2F0,
              kSeqMenuOut = 0x2F1, kSeqListIn = 0x2F2, kSeqListOut = 0x2F3, kSeqDown = 0x2F4, kSeqUp = 0x2F5, kSeqInfoIn = 0x2F6, kSeqInfoOut = 0x2F7,
              kSeqRecordIn = 0x2F8, kSeqRecordOut = 0x2F9;
constexpr int kPropY = 3, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;

// Parts of 19664, 19665 and 19666.
constexpr uint32_t kTitle = 8, kHighlights = 6, kLabel = 14;
constexpr uint32_t kThumb = 0, kArrowUp = 5, kArrowDown = 6, kFirstText = 7, kFirstLight = 18, kRowTexts = 39, kLights = 40, kPlates = 41, kArrows = 43, kRows = 44;
constexpr double kRowsX = 56.0, kTop = 104.0, kBottom = 342.0, kTrackY = 32.0, kTrackLen = 240.0, kThumbLen = 16.0;
constexpr uint32_t kTitlePicture = 22;   // LOAD REPLAY DATA
constexpr uint32_t kTitleGhost = 24;     // LOAD GHOST DATA

constexpr uint32_t kMsgMode = 0xAF5, kMsgModeHelp = 0xAFA, kMsgPractice = 0xAF9, kMsgBroken = 0xAFE, kMsgReplayData = 0x434, kMsgGhostData = 0x435, kMsgGhost = 0x380, kMsgHelp = 0x438, kMsgCheck = 0x413,
                   kMsgAsk = 0x41A, kMsgLoading = 0x420, kMsgDone = 0x421, kMsgFailed = 0x422, kMsgNothing = 0x43C;
constexpr uint32_t kMsgReplay = 0x39A, kMsgData = 0x43A, kMsgDays = 0x43B, kMsgDate = 0x3AF, kMsgSize = 0x3B0, kMsgNumber = 0x326, kMsgTwo = 0x35F,
                   kMsgBattle = 0x363, kMsgAttack = 0x361, kMsgCourse = 0x2C9, kMsgGymkhana = 0x2DE, kMsgModel = 0x16, kMsgGrade = 0x142, kMsgTeam = 0x6C0,
                   kMsgTotal = 0x3A6, kMsgTime = 0x3A5, kMsgClock = 0x3B7;
constexpr int kFileKb = 105, kBlue = 4;
constexpr int kHelpX = 24, kHelpY = 393, kLineH = 22;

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

bool ReplayTheaterArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocMenu, kTocList, kTocInfo, kTocRecord}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "REPLAY THEATER package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

double ReplayTheaterArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

void ReplayTheaterArt::draw(const home::HomeArt& kit, int64_t L, const ReplayTheater& v, const GpuTexture& fb, std::vector<GsDraw>& out) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= ReplayTheater::kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    if (!v.ghost) {
        kit.play_seq(cx, kTocBack, kSeqBackIn, L - v.first + 1, false, true);
        kit.play_seq(cx, kTocBack, kSeqBack, L - v.first, true, true);
    }
    if (v.page != Page::kMenu) cx.ov[{kTocBack, kTitle}][kPropAlpha] = 0.0;
    else if (v.out >= 0) kit.play_seq(cx, kTocBack, kSeqTitleOut, L - v.out, false, true);
    else if (v.from != v.first) kit.play_seq(cx, kTocBack, kSeqTitleIn, L - v.from, false, true);
    if (v.ghost) record::RecordArt::backdrop(kit, cx, v.first, v.item == ReplayTheater::kChallengeCa ? 1 : 0);
    else kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.page == Page::kMenu) menu(kit, cx, v);
    else if (v.page == Page::kList) list(kit, cx, v);
    else panel(kit, cx, v);

    const bool open = v.open_at(L), question = v.page == Page::kAsk || v.page == Page::kList;
    const bool ok = v.page == Page::kMenu || (open && (question || v.page == Page::kDone || v.page == Page::kFail || v.page == Page::kNone));
    kit.help_panel(cx);
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off
    if (!ok) cx.ov[{kTocHelp, 1}][kPropBank] = 2.0;
    if (v.page != Page::kMenu && !(open && question)) cx.ov[{kTocHelp, 2}][kPropBank] = 2.0;
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (!v.panel()) {
        const InfoText::Glyphs text = v.page == Page::kMenu ? InfoText::message(kit, kMsgModeHelp + static_cast<uint32_t>(v.item))
                                                            : InfoText::message(kit, kMsgHelp, {InfoText::message(kit, v.ghost ? kMsgGhostData : kMsgReplayData)});
        int pen = kHelpX;
        for (uint32_t c : text) {
            const uint32_t code = c & 0xFFFF;
            if (code != 0) kit.emit_glyph(cx, kit.cell_texture(InfoText::kBig, code, static_cast<int>(c >> 16)), pen, kHelpY, 128);
            pen += kit.glyph_adv(code, true);
        }
    }
    const int64_t c = L - v.first + 1;
    if (c < ReplayTheater::kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (ReplayTheater::kFadeInLen - c) / ReplayTheater::kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / ReplayTheater::kFadeOut));
}

void ReplayTheaterArt::menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocMenu, kSeqMenuIn, L - v.from, false, true);
    if (v.out >= 0 && L > v.out) kit.play_seq(cx, kTocMenu, kSeqMenuOut, L - v.out - 1, false, true);
    const bool open = v.steady(L);
    for (uint32_t i = 0; i < ReplayTheater::kItems; ++i)
        cx.ov[{kTocMenu, kHighlights + i}][kPropAlpha] = open && static_cast<int>(i) == v.item ? blink(kit, kSeqBlink, 0, L - v.blink) : 0.0;
    kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open) InfoText::put(kit, cx, kTocMenu, kLabel, 0.0, 0.0, InfoText::message(kit, kMsgMode + static_cast<uint32_t>(v.item)), InfoText::font_of(kit, kTocMenu, kLabel));
}

void ReplayTheaterArt::panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v) {
    const int64_t L = cx.L;
    const bool open = v.open_at(L);
    option::OptionArt::CardPanel p;
    p.out = v.out >= 0;
    p.t = p.out ? L - v.out : L - v.from;
    p.title = v.ghost ? kTitleGhost : kTitlePicture;
    if (open) {
        if (v.page == Page::kCheck || v.page == Page::kLoading) p.dots = L - v.state_from;
        p.yes_no = v.page == Page::kAsk;
        p.ok = v.page == Page::kDone || v.page == Page::kFail || v.page == Page::kNone;
    }
    p.cursor = v.cursor;
    p.blink = std::max<int64_t>(L - v.blink, 0);
    option::OptionArt::card(kit, cx, p);
    if (!open) return;

    const uint32_t mid = v.page == Page::kAsk ? kMsgAsk : v.page == Page::kLoading ? kMsgLoading : v.page == Page::kDone ? kMsgDone : v.page == Page::kFail ? kMsgFailed
                         : v.page == Page::kNone ? kMsgNothing : kMsgCheck;
    const InfoText::Glyphs name = InfoText::message(kit, v.ghost ? kMsgGhostData : kMsgReplayData);
    std::vector<garage::TextArg> args;
    for (uint16_t c : kit.raw_msg(mid)) {
        if (c == 0xFFFF) break;
        if (c == 0xFFFB) args.emplace_back(name);
        else if (c <= 0xFFFA && c > 0xFFF0) args.emplace_back(1);   // MEMORY CARD slot 1
    }
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : InfoText::message(kit, mid, args)) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    constexpr int kBx = 56, kBy = 142, kBw = 528, kBh = 132;
    int y = kBy + (kBh - static_cast<int>(lines.size()) * kLineH) / 2;
    for (const InfoText::Glyphs& line : lines) {
        int pen = kBx + (kBw - InfoText::width(kit, line, InfoText::kBig)) / 2;
        for (uint32_t c : line) {
            const uint32_t code = c & 0xFFFF;
            if (code != 0) kit.emit_glyph(cx, kit.cell_texture(InfoText::kBig, code, static_cast<int>(c >> 16)), pen, y, 128);
            pen += kit.glyph_adv(code, true);
        }
        y += kLineH;
    }
}

void ReplayTheaterArt::list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v) {
    const int64_t L = cx.L;
    const garage::ListView& l = v.list;
    const bool leaving = v.out >= 0, texts = v.steady(L);
    const int64_t t = leaving ? std::max<int64_t>(L - v.out - 1, 0) : L - v.from;
    const auto hide = [&](uint32_t pk, uint32_t part) { cx.ov[{pk, part}][kPropAlpha] = 0.0; };
    const auto value = [&](uint32_t part, int prop) {
        const auto& node = cx.ov[{kTocList, part}];
        return node.count(prop) != 0 ? node.at(prop) : kit.node_default(kTocList, part, prop);
    };

    // The lines: plates, the light of the cursor, texts; cut at the window while they move.
    kit.play_seq(cx, kTocList, leaving ? kSeqListOut : kSeqListIn, t, false, true);
    const int moving = l.scrolled(L);
    if (moving >= 0) kit.play_seq(cx, kTocList, l.dir > 0 ? kSeqDown : kSeqUp, moving, false, true);
    const double y = value(kRows, kPropY), a = value(kPlates, kPropAlpha);
    for (int i = 0; i < l.lines; ++i)
        cx.ov[{kTocList, kFirstLight + static_cast<uint32_t>(i)}][kPropAlpha] = texts && i == l.line ? blink(kit, kSeqBlink, 0, L - l.blink) : 0.0;
    const size_t start = cx.out->size();
    kit.walk(cx, kTocList, 4, kRowsX, y, 1.0, 1.0, a, true);
    if (moving < 0) kit.walk(cx, kTocList, 3, kRowsX, y, 1.0, 1.0, 1.0, true);
    if (texts) {
        for (int i = 0; i <= l.lines; ++i) {
            const int row = l.entry(i, L);
            const replayio::Slot* s = v.entry(row);
            if (s == nullptr || (i == l.lines && moving < 0)) continue;
            InfoText::Glyphs name = InfoText::message(kit, kMsgBroken);
            if (s->state == replayio::Slot::State::kValid) {
                name = InfoText::message(kit, v.ghost ? kMsgGhost : kMsgReplay);
                name.push_back(0);
                const InfoText::Glyphs tail = InfoText::message(kit, kMsgData, {v.rows[static_cast<size_t>(row)] + 1});
                name.insert(name.end(), tail.begin(), tail.end());
            }
            const uint32_t part = kFirstText + static_cast<uint32_t>(i);
            InfoText::put(kit, cx, kTocList, part, kRowsX + kit.node_default(kTocList, kRowTexts, 2), y + kit.node_default(kTocList, kRowTexts, kPropY), name,
                          InfoText::font_of(kit, kTocList, part));
        }
    }
    InfoText::cut(*cx.out, start, kTop, kBottom);

    // The scroll bar.
    for (uint32_t k = 0; k < 2; ++k) {
        cx.ov[{kTocList, kThumb + k}][kPropSy] = kTrackLen / kThumbLen * std::min(1.0, static_cast<double>(l.lines) / std::max(l.total, 1));
        cx.ov[{kTocList, kThumb + k}][kPropY] = kTrackY + kTrackLen / std::max(l.total, 1) * (l.total > l.lines ? l.bar(L) : 0.0);
        if (!texts && !leaving) hide(kTocList, kThumb + k);
    }
    const int top = l.first() - (moving >= 0 ? l.dir : 0);
    if (top <= 0) hide(kTocList, kArrowUp);
    if (top + l.lines >= l.total) hide(kTocList, kArrowDown);
    cx.ov[{kTocList, kArrows}][kPropAlpha] = texts ? blink(kit, kSeqArrows, 2, L - l.arrows) : 0.0;
    hide(kTocList, kRows);
    kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // The race of the line under the cursor.
    const bool record = v.item != ReplayTheater::kConquest;
    const uint32_t pk = record ? kTocRecord : kTocInfo;
    const replayio::Slot* s = v.entry(l.cursor);
    const bool known = s != nullptr && s->state == replayio::Slot::State::kValid;
    kit.play_seq(cx, pk, leaving ? (record ? kSeqRecordOut : kSeqInfoOut) : record ? kSeqRecordIn : kSeqInfoIn, t, false, true);
    hide(pk, record ? 40 : 43);
    if (!known) hide(pk, record ? 43 : 46);
    const replayio::Preview r = known ? s->preview : replayio::Preview{};
    const uint32_t badge = record ? 18 : 21;
    cx.frame_ov[{pk, badge}] = r.drive_class == 4 ? (r.car_id == 0xB6 ? 4u : 3u) : static_cast<uint32_t>(r.drive_class) + 5u;
    cx.frame_ov[{pk, badge + 1}] = r.turbo ? 10u : 9u;
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (texts && known) race(kit, cx, v, r);
}

void ReplayTheaterArt::race(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v, const replayio::Preview& r) {
    const bool record = v.item != ReplayTheater::kConquest;
    const uint32_t pk = record ? kTocRecord : kTocInfo;
    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);
    const auto put = [&](uint32_t part, const InfoText::Glyphs& text, int font = -1) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        const home::HomeArt::Box b = kit.box(pk, part);
        InfoText::put(kit, cx, pk, part, it->second.first - b.x, it->second.second - b.y, text, font < 0 ? InfoText::font_of(kit, pk, part) : static_cast<InfoText::Font>(font));
    };
    const auto msg = [&](uint32_t mid, const std::vector<garage::TextArg>& args = {}, int bank = 0) { return InfoText::message(kit, mid, args, bank); };
    const auto car = static_cast<uint32_t>(std::max(r.car_id, 0));
    put(3, msg(static_cast<uint32_t>(r.maker)), InfoText::kNarrow);
    put(4, msg(kMsgModel + car), InfoText::kNarrow);
    put(5, msg(kMsgGrade + car, {}, kBlue), InfoText::kNarrow);
    put(6, msg(kMsgDate, {r.year, r.month, r.day}));
    put(7, msg(kMsgSize, {0, kFileKb, kBlue}));
    put(8, msg(r.course == 8 ? kMsgGymkhana + static_cast<uint32_t>(r.gym_level) : kMsgCourse + static_cast<uint32_t>(r.course)));
    put(9, msg(r.course == 8 ? 0x371u : r.dir != 0 ? 0x334u : 0x333u));
    put(10, msg(weather_msg(r.weather)));
    put(11, msg(r.night != 0 ? 0x340u : 0x33Fu));
    const uint32_t mode = kMsgMode + static_cast<uint32_t>(v.item);
    if (record) {
        const int64_t s = r.time_ms / 1000;
        const int ink = v.item == ReplayTheater::kTour ? 0 : kBlue;   // SEEN: black for RECORD TOUR
        put(12, msg(kMsgTwo, {msg(kMsgTotal, {}, ink), msg(kMsgTime, {}, ink)}, ink));
        put(13, msg(kMsgClock, {static_cast<int>(s / 60), static_cast<int>(s % 60), static_cast<int>(r.time_ms % 1000)}));
        put(41, msg(mode));
        return;
    }
    put(12, msg(kMsgDays, {}, kBlue));
    put(13, msg(kMsgNumber, {std::min(r.days, 999)}));
    uint32_t kind = kind_msg(r.kind);
    if (r.practice()) {
        put(14, msg(kMsgPractice));
        put(16, msg(kMsgTwo, {msg(kind), msg(kMsgAttack)}));
    } else {
        if (kind == 0x3A5) kind = 0x3A3;
        put(14, msg(kMsgTwo, {msg(kind), msg(kMsgBattle)}));
        put(15, msg(kMsgTeam + static_cast<uint32_t>(std::max(r.rival_id, 0))));
    }
    put(44, msg(mode));
}

}  // namespace theater
