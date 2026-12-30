// The pages of STATE CAR: SPEC, EQUIPMENT and PARTS (car_select.md 8).
#include <algorithm>
#include <cmath>
#include <cstring>

#include "scenes/car_pages_art.h"
#include "scenes/info_text.h"

namespace garage {
namespace {

using Glyphs = InfoText::Glyphs;
using Page = CarPages::Page;

constexpr uint32_t kTocSpec = 19429, kTocTabs = 19430, kTocEquip = 19431, kTocPartsTitle = 19432, kTocSpare = 19580;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B, kSeqSpareArrows = 0x14A;
constexpr int kSeqSpecIn = 0xDD, kSeqSpecOutLeft = 0xDF, kSeqSpecFromLeft = 0xE0, kSeqTabsIn = 0xE1;
constexpr int kSeqEquipFromRight = 0xE3, kSeqEquipOutLeft = 0xE4, kSeqEquipFromLeft = 0xE5, kSeqEquipOutRight = 0xE6;
constexpr int kSeqDown = 0xE8, kSeqUp = 0xEB;          // of the first two pages; the other pairs follow
constexpr int kSeqTitleIn = 0xEE, kSeqTitleOut = 0xEF, kSeqSpareOut = 0x20F, kSeqSpareDown = 0x210, kSeqSpareUp = 0x211;
constexpr int kPropX = 2, kPropY = 3, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr int kBlue = 4, kGrey = 5;
constexpr int64_t kOver = 1000;

// 19429.
constexpr uint32_t kSpecValues = 30, kSpecLabels = 31, kSpecShapeOff = 33;
constexpr int kSpecRows = 13;
// 19430.
constexpr uint32_t kTabSpec = 2, kTabEquip = 3, kTabParts = 4;
constexpr double kTabOff = 0.3;
constexpr uint32_t kTocShopTabs = 19552;   // parts 1 SPEC, 2 EQUIPMENT
// 19431.
constexpr uint32_t kEngineBadge = 18, kTurboBadge = 47, kSheet = 235, kSheetArrows = 237, kArrowUp = 228, kArrowDown = 229, kThumb = 230;
constexpr int kSheetGroup = 86;
constexpr double kSheetTop = 96.0, kSheetBottom = 358.0, kPageY[CarPages::kPartPages] = {96.0, -120.0, -360.0, -576.0};
constexpr double kRowsX = 8.0, kRowsY = 29.0, kRowStep = 24.0, kTrackY = 32.0, kTrackLen = 224.0, kThumbLen = 16.0;
struct Block { uint32_t part, title, rows; int n; };
constexpr Block kBlocks[] = {{220, 0x13, 0x00, 3}, {221, 0x30, 0x17, 4}, {222, 0x46, 0x34, 3}, {223, 0x68, 0x4A, 5},
                             {224, 0x78, 0x6C, 2}, {225, 0x88, 0x7C, 2}, {226, 0x98, 0x8C, 2}, {227, 0xD8, 0x9C, 10}};
// 19580.
constexpr uint32_t kDownMark = 136, kUpMark = 137, kSpareArrows = 138, kColumn = 140, kIcons = 141, kTexts = 142, kLights = 143, kPlates = 144;
constexpr uint32_t kSpareThumb = 2, kInstalled = 7, kIcon = 18, kFirstText = 29, kRowTexts = 62, kLight = 93;
constexpr double kListTop = 112.0, kListBottom = 350.0;

constexpr uint32_t kMsgName = 0x16, kMsgGrade = 0x142, kMsgDrive = 0x349, kMsgKm = 0x30A, kMsgNumber = 0x326, kMsgSpace = 0x32E, kMsgTwo = 0x35F, kMsgSecret = 0x36F;
constexpr uint32_t kMsgFront = 0x31C, kMsgNone = 0x370, kMsgPart = 0x966;

Glyphs operator+(Glyphs a, const Glyphs& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

// FUN_00319C40: "LEVEL n", or the words of the parts that have no levels.
uint32_t level_msg(int cat, int n) {
    const uint32_t u = static_cast<uint32_t>(n);
    switch (cat) {
        case 0x19: case 0x1A: case 0x1B: case 0x1C: return n == 0 ? 0x9A1 : 0x98E + u;
        case 0x1D: case 0x21: case 0x22: case 0x23: case 0x26: return n == 0 ? 0x9A1 : 0x9A2;
        case 0x1E: case 0x1F: return n == 2 ? 0x9A0 : n == 1 ? 0x98E : 0x9A1;
        case 0x20: return n == 0 ? 0x9A1 : 0x9B1 + u;
        case 0x24: return n == 0 ? 0x9A1 : 0x999 + u;
        default: return 0x98E + u;
    }
}

// Names and values of the parts.
struct PartText {
    const home::HomeArt& kit;
    const game::PartList& parts;
    int bank = 0;

    Glyphs msg(uint32_t id) const { return InfoText::message(kit, id, {}, bank); }
    Glyphs level(int cat, int n) const { return msg(level_msg(cat, n)); }
    // The maker or the kind in front of the level, when there is a part.
    Glyphs made(int cat, uint32_t kind, int n) const { return n == 0 ? level(cat, n) : msg(kind) + msg(kMsgSpace) + level(cat, n); }
    Glyphs engine(int type) const { return msg(type == 1 ? 0x9C4 : type == 2 ? 0x9C3 : 0x9C2 + static_cast<uint32_t>(type & 3)); }   // S, H, V, R
    Glyphs engine_part(int cat, int maker, int n) const { return made(cat, 0x9A5 + static_cast<uint32_t>(maker), n); }
    Glyphs turbo_part(int cat, int maker, int n) const { return made(cat, 0x9AA + static_cast<uint32_t>(maker), n); }
    Glyphs muffler(int kind, int n) const { return made(9, kind == 1 ? 0x9A4 : 0x9A3, n); }
    Glyphs lsd(int type, int n) const { return made(0x10, 0x9AF + static_cast<uint32_t>(type), n); }
    Glyphs tyre(int type, int n) const { return (n == 0 ? Glyphs{} : msg(0x9BD + static_cast<uint32_t>(type)) + msg(kMsgSpace)) + msg(0x98E + static_cast<uint32_t>(n)); }
    Glyphs wheel(int id) const {   // FUN_003190E0
        if (id == 0) return msg(0x92B);
        return msg(0x92C + static_cast<uint32_t>(parts.wheel_brand(id))) + msg(kMsgSpace) + msg(0x2C6) + InfoText::message(kit, kMsgNumber, {parts.wheel_number(id)}, bank);
    }
    // FUN_00318B70, FUN_003187C0.
    Glyphs name(const game::Part& p) const {
        const uint32_t c = static_cast<uint32_t>(p.cat);
        if (p.cat <= 3) return engine(p.type) + msg(kMsgPart + c);
        if (p.cat == 10 || p.cat == 11) return engine(p.type) + msg(0x96F);
        if (p.cat >= 17 && p.cat <= 19) return msg(0x976);
        if (p.cat == 24) return msg(kMsgPart + 0x19 + static_cast<uint32_t>(p.type));
        return msg(kMsgPart + c);
    }
    Glyphs value(const game::Part& p) const {
        const int c = p.cat;
        if (c <= 3) return engine_part(c, p.maker, p.level);
        if (c >= 6 && c <= 8) return turbo_part(c, p.maker, p.level);
        if (c == 10 || c == 11) return made(c, c == 11 ? 0x9A4 : 0x9A3, p.level);
        if (c >= 17 && c <= 19) return made(c, 0x99E + static_cast<uint32_t>(c), p.level);
        if (c == 29 || c == 33 || c == 34 || c == 35 || c == 38) return level(c, 0);
        if (c == 39) return wheel(p.level);
        return level(c, p.level);
    }
};

// FUN_002190D0.
uint32_t icon_of(int cat) {
    return cat <= 3 ? 9 : cat <= 8 ? 10 : cat <= 13 ? 11 : cat <= 21 ? 12 : cat <= 23 ? 13 : cat <= 28 ? 14 : cat == 39 ? 15 : 16;
}

}  // namespace

// The page, and over it the tabs.
void CarPagesArt::sheet(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const {
    if (v.page == Page::kSpec) spec(kit, cx, v);
    else if (v.page == Page::kParts) equipment(kit, cx, v);
    else spares(kit, cx, v);
    if (v.sheet->in_shop) {   // SPEC and EQUIPMENT only
        cx.ov[{kTocShopTabs, 1u}][kPropBank] = v.page == Page::kSpec ? 1.0 : 0.0;
        cx.ov[{kTocShopTabs, 2u}][kPropBank] = v.page == Page::kSpec ? 0.0 : 1.0;
        if (v.sheet->rec[0xC4] != 0) cx.ov[{kTocShopTabs, 2u}][kPropAlpha] = kTabOff;
        kit.walk(cx, kTocShopTabs, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        return;
    }
    kit.play_seq(cx, kTocTabs, kSeqTabsIn, cx.L - v.first + 1, false, true);
    const uint32_t on = v.page == Page::kSpec ? kTabSpec : v.page == Page::kParts ? kTabEquip : kTabParts;
    for (uint32_t t : {kTabSpec, kTabEquip, kTabParts}) cx.ov[{kTocTabs, t}][kPropBank] = t == on ? 1.0 : 0.0;
    if (v.sheet->no_parts()) cx.ov[{kTocTabs, kTabEquip}][kPropAlpha] = kTabOff;
    kit.walk(cx, kTocTabs, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

// FUN_002BD440.
void CarPagesArt::spec(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const {
    const int64_t L = cx.L;
    const CarSheet& s = *v.sheet;
    if (v.aside_in == 0) kit.play_seq(cx, kTocSpec, kSeqSpecIn, L - v.page_from + 1, false, true);
    else {
        kit.play_seq(cx, kTocSpec, kSeqSpecIn, kOver, false, true);
        kit.play_seq(cx, kTocSpec, kSeqSpecFromLeft, L - v.page_from + 1, false, true);
    }
    if (v.page_out >= 0) kit.play_seq(cx, kTocSpec, kSeqSpecOutLeft, L - v.page_out, false, true);
    cx.ov[{kTocSpec, kSpecShapeOff}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocSpec, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.aside_in == 0 && L <= v.steady_from()) return;

    const uint8_t* r = s.rec.data();
    const game::CarStats& n = kit.car(s.index).stats;
    const auto msg = [&](uint32_t id, const std::vector<TextArg>& a = {}) { return InfoText::message(kit, id, a); };
    uint32_t days = 0;
    float mileage = 0.0f;
    std::memcpy(&days, r + 0xD0, sizeof days);
    std::memcpy(&mileage, r + 0xCC, sizeof mileage);
    const bool secret = r[0xC4] == 3;
    const Glyphs values[kSpecRows] = {
        msg(static_cast<uint32_t>(s.maker)), msg(kMsgName + s.car), msg(kMsgGrade + s.car), msg(0xE24u + r[0xC4]), msg(kMsgDrive + static_cast<uint32_t>(s.drive)),
        n.known ? msg(0x2F5, {n.weight_kg, 0}) : msg(0x306, {0}), msg(0xE28u + r[0x0A]), n.known ? msg(0x2F6, {n.cc, 0}) : msg(0x307, {0}), msg(n.turbo ? 0xE37 : 0xE30),
        n.known ? msg(0x2F8, {n.ps, 0, 0, n.ps_rpm, 0}) : msg(0x308, {0, 0, 0}),
        n.known ? msg(0x2FA, {n.torque_x10 / 10, n.torque_x10 % 10, 0, 0, n.torque_rpm}) : msg(0x309, {0, 0, 0}),
        (secret ? msg(kMsgSecret) : msg(kMsgNumber, {static_cast<double>(days)})) + msg(0xE39),
        (secret ? msg(kMsgSecret) : InfoText::thousands(kit, static_cast<uint32_t>(std::max(mileage, 0.0f)))) + msg(kMsgKm)};
    for (int i = 0; i < kSpecRows; ++i) {
        const uint32_t u = static_cast<uint32_t>(i), label = kSpecRows + u;
        const auto put = [&](uint32_t group, uint32_t part, const Glyphs& g) {
            InfoText::put(kit, cx, kTocSpec, part, cx.ov[{kTocSpec, group}][kPropX], kit.node_default(kTocSpec, group, kPropY), g, InfoText::font_of(kit, kTocSpec, part));
        };
        put(kSpecValues, u, values[i]);
        put(kSpecLabels, label, InfoText::message(kit, 0xE17 + u, {}, kBlue));
    }
}

// FUN_002BCB80.
void CarPagesArt::equipment(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const {
    const int64_t L = cx.L;
    const CarSheet& s = *v.sheet;
    const uint8_t* r = s.rec.data();
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{kTocEquip, part}][kPropAlpha] = a; };
    kit.play_seq(cx, kTocEquip, v.aside_in > 0 ? kSeqEquipFromRight : kSeqEquipFromLeft, L - v.page_from + 1, false, true);
    if (v.page_out >= 0) kit.play_seq(cx, kTocEquip, v.aside_out > 0 ? kSeqEquipOutLeft : kSeqEquipOutRight, L - v.page_out, false, true);
    cx.ov[{kTocEquip, kSheet}][kPropY] = kPageY[v.part];
    double bar = v.part;
    if (v.turned >= 0 && L < v.turned + CarPages::kTurn) {
        const int64_t t = std::max<int64_t>(L - v.turned, 0);
        kit.play_seq(cx, kTocEquip, v.part > v.part_before ? kSeqDown + v.part_before : kSeqUp + v.part, t, false, true);
        bar = v.part_before + (v.part - v.part_before) * static_cast<double>(t) / CarPages::kTurn;
    }
    for (uint32_t k = 0; k < 2; ++k) {
        cx.ov[{kTocEquip, kThumb + k}][kPropSy] = kTrackLen / kThumbLen / CarPages::kPartPages;
        cx.ov[{kTocEquip, kThumb + k}][kPropY] = kTrackY + kTrackLen / CarPages::kPartPages * bar;
    }
    const bool steady = L > v.steady_from() && v.page_out < 0 && v.leave < 0;
    const modesel::MotionSeq& arrows = kit.seqs_.at(kSeqArrows);
    alpha(kSheetArrows, steady ? arrows.value(2, kPropAlpha, (L - v.steady_from()) % (static_cast<int64_t>(arrows.length) + 1), 1.0) : 0.0);
    if (v.part == 0) alpha(kArrowUp, 0.0);
    if (v.part == CarPages::kPartPages - 1) alpha(kArrowDown, 0.0);
    const auto badge = [&](uint32_t part, int match) {   // CRITICAL, or the picture of a part of the set
        if (match == 0) alpha(part, 0.0);
        else cx.frame_ov[{kTocEquip, part}] = match == 2 ? 2 : 3;
    };
    badge(kEngineBadge, s.engine_match);
    badge(kTurboBadge, s.turbo_match);
    const double x = cx.ov[{kTocEquip, kSheet}][kPropX], y = cx.ov[{kTocEquip, kSheet}][kPropY];
    alpha(kSheet, 0.0);
    kit.walk(cx, kTocEquip, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const size_t from = cx.out->size();
    kit.walk(cx, kTocEquip, kSheetGroup, x, y, 1.0, 1.0, 1.0, true);
    const PartText name{kit, catalog_.parts(), 0}, val{kit, catalog_.parts(), kBlue}, head{kit, catalog_.parts(), kGrey};
    const auto two = [&](uint32_t a, uint32_t b) { return InfoText::message(kit, kMsgTwo, {kit.msg(a), kit.msg(b)}, kGrey); };
    const Glyphs titles[] = {two(0xE2E, 0xE36), two(0xE37, 0xE36), two(0xE31, 0xE36), two(0xE31, 0xE35), two(0xE2D, 0xE36), head.msg(0xE34), head.msg(0xE38), head.msg(0xE2F)};
    std::vector<std::pair<Glyphs, Glyphs>> rows[std::size(kBlocks)];
    for (int k = 0; k < 3; ++k)
        rows[0].push_back({name.engine(r[0x0A]) + name.msg(0x967 + static_cast<uint32_t>(k)), val.engine_part(1, r[0x0C + 2 * k], r[0x0B + 2 * k])});
    const bool turbo = kit.car(s.index).stats.turbo;
    for (int k = 0; k < 4; ++k)
        rows[1].push_back({name.msg(0x96B + static_cast<uint32_t>(k)), !turbo ? val.msg(kMsgNone) : k == 0 ? val.level(5, r[0x12]) : val.turbo_part(5, r[0x12 + 2 * k], r[0x11 + 2 * k])});
    rows[2] = {{name.engine(r[0x19]) + name.msg(0x96F), val.muffler(r[0x1A], r[0x1B])}, {name.msg(0x972), val.level(0x0C, r[0x1E])}, {name.msg(0x973), val.level(0x0D, r[0x1F])}};
    rows[3] = {{name.msg(0x974), val.level(0x0E, r[0x20])}, {name.msg(0x975), val.level(0x0F, r[0x21])}, {name.msg(0x976), val.lsd(r[0x22], r[0x23])},
               {name.msg(0x97A), val.level(0x14, r[0x24])}, {name.msg(0x97B), val.level(0x15, r[0x25])}};
    rows[4] = {{name.msg(0x97C), val.level(0x16, r[0x27])}, {name.msg(0x97D), val.level(0x17, r[0x28])}};
    rows[5] = {{name.msg(kMsgFront), val.tyre(r[0x29], r[0x2A])}, {name.msg(kMsgFront + 1), val.tyre(r[0x2D], r[0x2E])}};
    rows[6] = {{name.msg(kMsgFront), val.wheel(r[0x2B])}, {name.msg(kMsgFront + 1), val.wheel(r[0x2F])}};
    static constexpr uint8_t kDress[] = {0x31, 0x32, 0x33, 0x34, 0x35, 0x37, 0x38, 0x39, 0x3D, 0x3F};
    for (int k = 0; k < 10; ++k) rows[7].push_back({name.msg(0x983 + static_cast<uint32_t>(k)), val.level(0x1D + k, r[kDress[k]])});
    for (size_t b = 0; b < std::size(kBlocks); ++b) {
        const Block& bl = kBlocks[b];
        const double top = y + kit.node_default(kTocEquip, bl.part, kPropY);
        const auto put = [&](uint32_t part, double dx, double dy, const Glyphs& g) {
            if (top + dy + kRowStep < kSheetTop || top + dy > kSheetBottom) return;
            InfoText::put(kit, cx, kTocEquip, part, x + dx, top + dy, g, InfoText::font_of(kit, kTocEquip, part));
        };
        put(bl.title, 0.0, 0.0, titles[b]);
        for (int i = 0; i < bl.n; ++i) {
            const uint32_t part = bl.rows + 2 * static_cast<uint32_t>(i);
            put(part, kRowsX, kRowsY + kRowStep * i, rows[b][static_cast<size_t>(i)].first);
            put(part + 1, kRowsX, kRowsY + kRowStep * i, rows[b][static_cast<size_t>(i)].second);
        }
    }
    InfoText::cut(*cx.out, from, kSheetTop, kSheetBottom);
}

// Display name of a part row: name + space + maker/level.
InfoText::Glyphs CarPagesArt::part_name(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p) {
    const PartText text{kit, parts, 0};
    return text.name(p) + text.msg(kMsgSpace) + text.value(p);
}

InfoText::Glyphs CarPagesArt::part_label(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p) {
    return PartText{kit, parts, 0}.name(p);
}

InfoText::Glyphs CarPagesArt::part_value(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p) {
    return PartText{kit, parts, 0}.value(p);
}

InfoText::Glyphs CarPagesArt::part_level(const home::HomeArt& kit, int cat, int level) {
    return InfoText::message(kit, level_msg(cat, level));
}

InfoText::Glyphs CarPagesArt::part_maker(const home::HomeArt& kit, const game::Part& p) {
    if (p.level == 0) return {};
    if (p.cat >= 1 && p.cat <= 3) return InfoText::message(kit, 0x9A5u + static_cast<uint32_t>(p.maker));
    if (p.cat >= 6 && p.cat <= 8) return InfoText::message(kit, 0x9AAu + static_cast<uint32_t>(p.maker));
    if (p.cat == 9 || p.cat == 10 || p.cat == 11) {
        const int sub = p.cat == 10 ? 0 : p.cat == 11 ? 1 : p.a;
        return InfoText::message(kit, sub == 1 ? 0x9A4u : 0x9A3u);
    }
    return {};
}

InfoText::Glyphs CarPagesArt::engine_prefix(const home::HomeArt& kit, int eng_type) {
    const uint32_t mid = eng_type == 1 ? 0x9C4u : eng_type == 2 ? 0x9C3u : 0x9C2u + static_cast<uint32_t>(eng_type & 3);
    return InfoText::message(kit, mid);
}

InfoText::Glyphs CarPagesArt::engine_part_value(const home::HomeArt& kit, const game::PartList& parts, int cat, int maker, int level) {
    return PartText{kit, parts, 0}.engine_part(cat, maker, level);
}

InfoText::Glyphs CarPagesArt::turbo_part_value(const home::HomeArt& kit, const game::PartList& parts, int cat, int maker, int level) {
    return PartText{kit, parts, 0}.turbo_part(cat, maker, level);
}

InfoText::Glyphs CarPagesArt::muffler_value(const home::HomeArt& kit, const game::PartList& parts, int kind, int level) {
    return PartText{kit, parts, 0}.muffler(kind, level);
}

InfoText::Glyphs CarPagesArt::lsd_value(const home::HomeArt& kit, const game::PartList& parts, int type, int level) {
    return PartText{kit, parts, 0}.lsd(type, level);
}

InfoText::Glyphs CarPagesArt::tyre_value(const home::HomeArt& kit, const game::PartList& parts, int type, int level) {
    return PartText{kit, parts, 0}.tyre(type, level);
}

InfoText::Glyphs CarPagesArt::wheel_value(const home::HomeArt& kit, const game::PartList& parts, int wheel_id) {
    return PartText{kit, parts, 0}.wheel(wheel_id);
}

// Shared drawing of package 19580 (FUN_002193C0): used by CAR PARTS and SCRAP PARTS.
void CarPagesArt::draw_spares(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const SparesDraw& s) {
    const int64_t L = cx.L;
    const ListView& l = *s.view;
    const auto& list = *s.list;
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{kTocSpare, part}][kPropAlpha] = a; };
    const auto show = [&](uint32_t part, bool on) {
        if (!on) alpha(part, 0.0);
    };
    const auto of = [&](uint32_t part, int prop) {
        const auto& node = cx.ov[{kTocSpare, part}];
        return node.count(prop) != 0 ? node.at(prop) : kit.node_default(kTocSpare, part, prop);
    };
    const auto blink = [&](int seq, uint32_t obj, int64_t from) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    if (s.show_title) kit.play_seq(cx, kTocPartsTitle, kSeqTitleIn, L - s.page_from, false, true);
    kit.play_seq(cx, kTocSpare, s.seq_in, L - s.page_from, false, true);
    if (s.page_out >= 0) {
        if (s.show_title) kit.play_seq(cx, kTocPartsTitle, kSeqTitleOut, L - s.page_out, false, true);
        kit.play_seq(cx, kTocSpare, kSeqSpareOut, L - s.page_out, false, true);
    }
    if (s.show_title) kit.walk(cx, kTocPartsTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const int moving = l.scrolled(L);
    if (moving >= 0) kit.play_seq(cx, kTocSpare, l.dir > 0 ? kSeqSpareDown : kSeqSpareUp, moving, false, true);
    const bool steady = s.active && L > s.steady_from && s.page_out < 0;
    show(kDownMark, steady && l.cursor < l.total - 1);
    show(kUpMark, steady && l.cursor > 0);
    const int top = l.first() - (moving >= 0 ? l.dir : 0);
    alpha(kSpareArrows, steady && l.total > l.lines ? blink(kSeqSpareArrows, 2, l.arrows) : 0.0);
    show(0, top > 0);
    show(1, top + l.lines < l.total);
    for (uint32_t k = 0; k < 2; ++k) {
        show(kSpareThumb + k, s.thumb_from >= 0 ? L >= s.thumb_from : L > s.steady_from);   // not before the page has come in
        cx.ov[{kTocSpare, kSpareThumb + k}][kPropSy] = kTrackLen / kThumbLen * std::min(1.0, static_cast<double>(l.lines) / std::max(l.total, 1));
        cx.ov[{kTocSpare, kSpareThumb + k}][kPropY] = kTrackY + kTrackLen / std::max(l.total, 1) * l.bar(L);
    }
    for (int i = 0; i < l.lines; ++i) alpha(kLight + static_cast<uint32_t>(i), steady && l.total > 0 && i == l.line ? blink(kSeqBlink, 0, l.blink) : 0.0);
    const auto entry = [&](int i) -> const game::PartList::Spare* {
        const int n = l.entry(i, L);
        return n >= 0 && n < l.total ? &list[static_cast<size_t>(n)] : nullptr;
    };
    for (int i = 0; i <= l.lines; ++i) {
        const uint32_t u = static_cast<uint32_t>(i);
        const auto* e = entry(i);
        show(kIcon + u, e != nullptr);
        show(kInstalled + u, e != nullptr && e->installed && s.show_fitted && L >= s.texts_from);
        if (e != nullptr) cx.frame_ov[{kTocSpare, kIcon + u}] = icon_of(e->part.cat);
    }
    const auto group = [&](uint32_t part, int gid) {
        kit.walk(cx, kTocSpare, gid, of(part, kPropX), of(part, kPropY), 1.0, 1.0, of(part, kPropAlpha), true);
        alpha(part, 0.0);
    };
    const double x = of(kTexts, kPropX), y = of(kTexts, kPropY);
    const size_t from = cx.out->size();
    group(kPlates, 38);
    group(kLights, 26);
    const PartText text{kit, *s.parts, 0};
    for (int i = 0; i <= l.lines; ++i) {
        const auto* e = entry(i);
        if (e == nullptr || L < s.texts_from) continue;
        const uint32_t u = static_cast<uint32_t>(i), part = kFirstText + 3 * u;
        const double row = y + of(kRowTexts + u, kPropY);
        const auto put = [&](uint32_t p, const Glyphs& g) { InfoText::put(kit, cx, kTocSpare, part + p, x, row, g, InfoText::font_of(kit, kTocSpare, part + p)); };
        put(0, text.name(e->part));
        put(1, text.value(e->part));
        if (s.show_count) put(2, e->count == 0 ? text.msg(0x345) : InfoText::message(kit, kMsgNumber, {e->count}));
    }
    group(kIcons, 3);
    group(kColumn, 2);
    InfoText::cut(*cx.out, from, kListTop, kListBottom);
    kit.walk(cx, kTocSpare, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

// FUN_002193C0.
void CarPagesArt::spares(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const {
    SparesDraw s;
    s.list = &v.sheet->spares;
    s.parts = &catalog_.parts();
    s.view = &v.spare;
    s.page_from = v.page_from - 1;
    s.page_out = v.page_out;
    s.steady_from = v.steady_from();
    s.active = v.leave < 0;
    s.show_fitted = v.current >= 0;
    s.show_title = true;
    draw_spares(kit, cx, s);
}

}  // namespace garage
