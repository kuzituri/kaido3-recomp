#include "scenes/info_screens.h"

#include <algorithm>
#include <cstring>

#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocHeader = 19301, kTocHelp = 19241;
constexpr uint32_t kTocBack = 19425, kTocPlayer = 19435;
constexpr int kSeqBackIn = 0xF8, kSeqPlayerIn = 0x132;
constexpr int kPropBank = 23;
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
            (ri.page == RivalInfo::Page::kProfile && RivalTable::status(kit.save(), id) < 3))
            cx.ov[{kTocHelp, 1}][kPropBank] = 2.0;   // OK is off
    }
    if (v.item == kSponsorInfoItem) {
        sponsor(kit, cx, v.sponsor_at(L), gone > 0);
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
    if (in + 1 < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - in - 1) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kCancelFade));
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
