#include "scenes/info_screens.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace garage {
namespace {

constexpr uint32_t kTocHeader = 19301, kTocHelp = 19241;
constexpr uint32_t kTocNotice = 19306, kTocAsk = 19307;
constexpr uint32_t kTocBack = 19425, kTocPlayer = 19435;
constexpr int kSeqBlink = 0;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9, kSeqAskIn = 0xA, kSeqAskOut = 0xB;
constexpr int kSeqBackIn = 0xF8, kSeqPlayerIn = 0x132;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr uint32_t kNoticeText = 17, kAskText = 35;
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgSponsorAsk = 0xE65, kMsgSponsorDone = 0xE64, kMsgSponsorEmpty = 0xE67;
constexpr uint32_t kMsgBattleAsk = 0xFA7, kMsgAssist = 0x343;
constexpr uint32_t kMsgRivalAsk = 0xE55, kMsgRivalDone = 0xE56;
constexpr int64_t kTextsFrom = 31;                       // the values are written when the entry animation has ended
constexpr uint32_t kPlayerNames = 0xE3F;                 // names of the 15 rows
constexpr int kNameBank = 4;                             // blue
constexpr double kValueX = 48.0, kNameX = 332.0, kRowsY = 120.0;   // groups 34 and 35 of 19435

}  // namespace

void InfoArt::help_line(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t mid) {
    constexpr int kHelpFont = 1;
    constexpr double kHelpX = 24.0, kHelpY = 393.0;
    kit.help_panel(cx);
    double pen = kHelpX;
    for (uint32_t code : kit.msg(mid)) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
}

bool InfoArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
    const UiPackage& pk = kit.pkg(pkid);
    const UiComp* row = pk.comp_of(gid);
    if (row == nullptr) return false;
    for (uint32_t p = row->first; p < row->first + row->n; ++p) {
        if (p == part) return true;
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        if (type != 1 || !origin(kit, pkid, part, static_cast<int>(pk.groups[idx].id), x, y)) continue;
        x += pk.groups[idx].x;
        y += pk.groups[idx].y;
        return true;
    }
    return false;
}

void InfoArt::centered_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, const std::vector<TextArg>& args) {
    constexpr int kLine = 22;
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    const home::HomeArt::Box b = kit.box(pk, part);
    std::vector<InfoText::Glyphs> lines(1);
    for (uint32_t c : InfoText::message(kit, mid, args)) {
        if (c == InfoText::kBreak) lines.emplace_back();
        else lines.back().push_back(c);
    }
    y += (b.h - kLine * static_cast<int>(lines.size())) / 2;
    for (const InfoText::Glyphs& line : lines) {
        InfoText::put(kit, cx, pk, part, x + std::floor((b.w - InfoText::width(kit, line, InfoText::kBig)) / 2.0), y, line, InfoText::kBig);
        y += kLine;
    }
}

void InfoArt::popup_ok(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int64_t out, uint32_t mid, const std::vector<TextArg>& args) {
    const bool closing = out >= 0;
    const int64_t c = cx.L - (closing ? out : from);
    const auto it = kit.seqs_.find(kSeqNoticeIn);
    const int64_t in_len = it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : 17;
    kit.play_seq(cx, kTocNotice, closing ? kSeqNoticeOut : kSeqNoticeIn, c, false);
    kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!closing && c >= in_len) centered_msg(kit, cx, kTocNotice, kNoticeText, mid, args);
}

void InfoArt::popup_yes_no(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int64_t out, int ask, int64_t blink_from, uint32_t mid,
                           const std::vector<TextArg>& args) {
    const bool closing = out >= 0;
    const int64_t c = cx.L - (closing ? out : from);
    const auto it = kit.seqs_.find(kSeqAskIn);
    const int64_t in_len = it != kit.seqs_.end() ? static_cast<int64_t>(it->second.length) : 26;
    kit.play_seq(cx, kTocAsk, closing ? kSeqAskOut : kSeqAskIn, c, false);
    const bool texts = !closing && c >= in_len;
    const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
    const double bl = sq.value(0, kPropAlpha, std::max<int64_t>(cx.L - blink_from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    for (int i = 0; i < 2; ++i) {
        cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && ask == i) ? bl : 0.0;
    }
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;
    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, InfoText::kLatin);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, InfoText::kLatin);
    centered_msg(kit, cx, kTocAsk, kAskText, mid, args);
}

size_t InfoArt::draw(const home::HomeArt& kit, int64_t L, const InfoView& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                     const GsDraw* film) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    GsDraw clear;
    clear.clear = true;
    clear.target = &fb;
    out.push_back(clear);
    if (L < v.first) return 0;
    const int64_t c = L - v.first;
    if (v.leave >= 0 && L >= v.leave + kCancelFade) return 0;
    if (v.item == kStatePlayerItem) player(kit, cx, c);
    size_t under = 0;
    if (v.item == kPrizeInfoItem) under = prize(kit, cx, v.prize_at(L), v.leave >= 0 && L >= v.leave);
    int64_t in = c, gone = v.leave >= 0 ? L - v.leave : 0;
    bool header = true, help = true;
    if (v.item == kRivalInfoItem) {
        const RivalInfo& ri = v.rival_at(L);
        if (ri.fading() && L >= ri.page_out + kCancelFade) return 0;
        under = rival(kit, cx, ri, gone > 0);
        in = L - ri.fade_from;
        if (ri.fading()) gone = L - ri.page_out;
        const int id = ri.shown(L);
        if ((ri.page == RivalInfo::Page::kRival && RivalTable::wins(kit.save(), id) == 0) ||
            (!ri.theater && ri.page == RivalInfo::Page::kProfile && RivalTable::status(kit.save(), id) < 3))
            cx.ov[{kTocHelp, 1}][kPropBank] = 2.0;   // OK is off
        header = !ri.theater;
        help = !ri.battle_page();
    }
    if (v.item == kSponsorInfoItem) {
        const SponsorInfo& si = v.sponsor_at(L);
        sponsor(kit, cx, si, gone > 0);
        in = L - si.fade_in_from;
        if (si.fade_out >= 0) gone = std::max<int64_t>(gone, L - si.fade_out);
        help = false;
    }
    if (v.item == kCourseInfoItem) {
        const CourseInfo& ci = v.course_at(L);
        if (ci.black(L)) return 0;
        under = course(kit, cx, ci, film);
        header = !ci.map();
        in = CourseInfo::fades(ci.before, ci.page) ? L - ci.page_from : kFadeInLen;
        if (ci.page_out >= 0 && CourseInfo::fades(ci.page, ci.next)) gone = L - ci.page_out;
        help = ci.map();   // else the page has written its help line on the panel
    }

    if (header) {
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off, as in GARAGE
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, help);
    // Popups lie above everything on the screen, below the fades.
    if (v.item == kRivalInfoItem) {
        const RivalInfo& ri = v.rival_at(L);
        if (ri.page == RivalInfo::Page::kQuestion) popup_yes_no(kit, cx, ri.dlg_from, ri.dlg_out, ri.ask, ri.blink_from, ri.theater ? kMsgBattleAsk : kMsgRivalAsk);
        else if (ri.page == RivalInfo::Page::kAssist) popup_yes_no(kit, cx, ri.dlg_from, ri.dlg_out, ri.ask, ri.blink_from, kMsgAssist);
        else if (ri.page == RivalInfo::Page::kDone) popup_ok(kit, cx, ri.dlg_from, ri.dlg_out, kMsgRivalDone);
    }
    if (v.item == kSponsorInfoItem) {
        const SponsorInfo& si = v.sponsor_at(L);
        if (si.state == SponsorInfo::State::kAsk) popup_yes_no(kit, cx, si.dlg_from, si.dlg_out, si.ask, si.blink_from, kMsgSponsorAsk);
        else if (si.state == SponsorInfo::State::kDone) popup_ok(kit, cx, si.dlg_from, si.dlg_out, kMsgSponsorDone);
        else if (si.state == SponsorInfo::State::kEmpty) popup_ok(kit, cx, si.dlg_from, si.dlg_out, kMsgSponsorEmpty);
    }
    if (in + 1 < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - in - 1) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * std::min<int64_t>(gone, kCancelFade) / kCancelFade));
    return under;
}

// FUN_002F6050.
void InfoArt::player(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t c) const {
    kit.play_seq(cx, kTocBack, kSeqBackIn, c, false);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.play_seq(cx, kTocPlayer, kSeqPlayerIn, c, false);
    kit.walk(cx, kTocPlayer, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (c < kTextsFrom) return;

    const saveio::SaveData& s = kit.save();
    const auto text = [&](uint32_t mid, const std::vector<TextArg>& a) { return InfoText::message(kit, mid, a); };
    const auto f32 = [&](size_t at) {
        const uint32_t u = s.u32(at);
        float f;
        std::memcpy(&f, &u, sizeof f);
        return static_cast<int>(f);
    };
    char name[12] = {};
    for (size_t i = 0; i + 1 < sizeof name; ++i) name[i] = static_cast<char>(s.u8(0xC + i));
    const int day = s.days() - 1;
    int prizes = 0;
    for (size_t bit = 0; bit < 40; ++bit) prizes += s.u8(0xCE5C + 0x1E0 + bit / 8) >> (bit % 8) & 1;
    const int minutes = static_cast<int>(s.u32(0x21E24) / 3600);   // counted at 60 Hz
    const InfoText::Glyphs rows[15] = {
        InfoText::ascii(name, sizeof name),
        text(0x35E, {kit.msg(0x650u + static_cast<uint32_t>(s.nick_word(0))), kit.msg(0x688u + static_cast<uint32_t>(s.nick_word(1)))}),
        text(0xE4F, {day / 28 % 12 + 1, day / 7 % 4 + 1}),
        text(0xE53, {std::min<int>(s.s16(0x24), 9999), std::min<int>(s.s16(0x26), 9999)}),
        text(0xE50, {std::min(f32(0xC80), 999)}),
        text(0x3B1, {0, std::min(s.s32(0xC74), 99999), 0}),
        InfoText::money(kit, s.cp_k()),
        InfoText::money(kit, s.s32(0xC78)),
        InfoText::money(kit, s.s32(0xC7C)),
        text(0x2F4, {std::min(f32(0xC84), 999999), 0}),
        text(0xE54, {std::min(minutes / 60, 999), minutes % 60}),
        text(0xE4E, {s.owned_cars()}),
        text(0xE4E, {s.s32(0x3878)}),
        text(0xE52, {static_cast<int>(s.fan())}),
        text(0xE51, {prizes}),
    };
    for (uint32_t i = 0; i < 15; ++i) {
        InfoText::put(kit, cx, kTocPlayer, i, kValueX, kRowsY, rows[i]);
        InfoText::put(kit, cx, kTocPlayer, 15 + i, kNameX, kRowsY, InfoText::message(kit, kPlayerNames + i, {}, kNameBank));
    }
}

}  // namespace garage
