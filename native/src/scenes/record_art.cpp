#include "scenes/record_art.h"

#include <algorithm>

#include "formats/toc.h"
#include "game/course_table.h"
#include "game/record_times.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace record {
namespace {

using garage::InfoText;

constexpr uint32_t kTocHelp = 19241, kTocBack = 19308, kTocMenu = 19309, kTocSub = 19310;
constexpr int kSeqBlink = 0, kSeqBackIn = 0xD, kSeqBack = 0xE, kSeqMenuIn = 0xF, kSeqMenuTitle = 0x10, kSeqMenuOut = 0x11, kSeqSubIn = 0x12, kSeqSubOut = 0x13;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;
constexpr uint32_t kPoints = 17, kMenuLabel = 23, kMenuHighlights = 9, kSubHighlights = 8;
constexpr double kSubTextX = 56.0, kSubTextY = 269.0;   // group 18 of 19310
constexpr uint32_t kMsgItem = 0xA27, kMsgHelp = 0xA2E, kMsgPrepare = 0xA35, kMsgRanking = 0x356, kMsgHelpPrepare = 0xA36, kMsgHelpRanking = 0xA39,
                   kMsgLeave = 0xA3A, kMsgSave = 0xA01, kMsgPoints = 0x326;
constexpr uint32_t kMsgExchange = 0xA56, kMsgHelpExchange = 0xA58, kMsgSoldOut = 0xA5A;
constexpr int kHelpX = 24, kHelpY = 393, kHelpFont = 1;
constexpr int kPointsAt = 0xEC68;

// The confirmation.
constexpr uint32_t kTocConfirm = 19491, kTocIcons = 19492, kTocTitle = 19493, kTocTable = 19494, kTocCategory = 19316;
constexpr int kSeqConfirmIn = 0x184, kSeqConfirmLoop = 0x185, kSeqConfirmMove = 0x18C, kSeqIconsIn = 0x186, kSeqIconsOut = 0x187, kSeqTitleIn = 0x188, kSeqTitleOut = 0x2C6,
              kSeqTableIn = 0x189, kSeqTableOut = 0x2C7, kSeqTableRow = 0x18B, kSeqCategoryIn = 0x22, kSeqCategoryOut = 0x23;
constexpr int kBlue = 4;
constexpr uint32_t kConfirmPoints = 10, kIconLabel = 11, kConfirmHighlights = 5, kRows = 90, kRowsCourse = 0x33, kRowsCar = 0x38, kRowsEnd = 0x3C;
constexpr uint32_t kMsgNone = 0x371, kMsgNoDrive = 0x36F, kMsgCircuit = 0x370, kMsgHelpGo = 0xA48, kMsgHelpCourse = 0xA4B, kMsgHelpCar = 0xA4C, kMsgGo = 0xA4D, kMsgNoCar = 0xA55,
                   kMsgCategory = 0x35A, kMsgHelpCategory = 0x3CA, kMsgTime = 0x3B7;
constexpr uint32_t kWord = 9, kWordCa = 9, kMsgBestCa = 0xA43, kMsgCaPoints = 0x3FD;
constexpr int kTimeRecords = 0x15E70;   // 0x630 a course, 0x318 a direction, 0x108 a category

}  // namespace

bool RecordArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocMenu, kTocSub, kTocConfirm, kTocIcons, kTocTitle, kTocTable, kTocCategory, 19311u, 19312u, 19313u, 19314u, 19315u, 19553u}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "RECORD CHALLENGE package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void RecordArt::draw(const home::HomeArt& kit, int64_t L, const Record& v, const GpuTexture& fb, std::vector<GsDraw>& out) {
    using Page = Record::Page;
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    const auto put = [&](uint32_t pk, uint32_t part, const InfoText::Glyphs& text, double x = 0.0, double y = 0.0) {
        InfoText::put(kit, cx, pk, part, x, y, text, InfoText::font_of(kit, pk, part));
    };
    const auto blink = [&] {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
        return sq.value(0, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const bool notice = v.page == Page::kSold, sub = v.page == Page::kSub || notice, out_now = v.out >= 0 && L > v.out;
    const bool open = L > v.page_from + v.length_in() && v.out < 0 && (v.leave < 0 || L <= v.leave);
    const int64_t in = L - v.page_from + 1;

    if (v.confirming()) {
        confirmation(kit, cx, v);
        cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
        garage::InfoArt::help_line(kit, cx, v.page == Page::kCategory ? kMsgHelpCategory + static_cast<uint32_t>(v.category) : v.go == 0 ? kMsgHelpGo + static_cast<uint32_t>(v.item)
                                            : v.go == 1 ? kMsgHelpCourse : kMsgHelpCar);
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        if (v.page == Page::kNotice) garage::InfoArt::popup_ok(kit, cx, v.page_from, out_now ? v.out : -1, kMsgNoCar);
        const int64_t c = L - v.first + 1;   // back from another screen
        if (c < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
        if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
        return;
    }
    const int64_t since = L - v.first;   // the backdrop starts with the screen
    kit.play_seq(cx, kTocBack, kSeqBackIn, v.formed ? kOver : since, false, true);
    kit.play_seq(cx, kTocBack, kSeqBack, since - 1, true, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const int points = kit.save().usable() ? static_cast<int16_t>(kit.save().u8(kPointsAt) | kit.save().u8(kPointsAt + 1) << 8) : 0;
    if (since > 60 || v.formed) put(kTocBack, kPoints, InfoText::message(kit, kMsgPoints, {points}));

    // The menu; under the sub menu only its name plate is left.
    const bool menu_in = v.page == Page::kMenu && !v.still && !out_now;
    kit.play_seq(cx, kTocMenu, kSeqMenuIn, menu_in ? in : kOver, false, true);
    kit.play_seq(cx, kTocMenu, kSeqMenuTitle, menu_in && v.page_from <= v.first + 1 ? in : kOver, false, true);
    if (sub) kit.play_seq(cx, kTocMenu, kSeqMenuOut, kOver, false, true);
    else if (v.page == Page::kMenu && out_now && v.next == Page::kSub) kit.play_seq(cx, kTocMenu, kSeqMenuOut, L - v.out - 1, false, true);
    for (uint32_t i = 0; i < Record::kItems; ++i)
        cx.ov[{kTocMenu, kMenuHighlights + i}][kPropAlpha] = v.page == Page::kMenu && open && static_cast<int>(i) == v.item ? blink() : 0.0;
    kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.page != Page::kMenu || v.still || out_now || v.page_from > v.first + 1 || L > v.page_from + v.length_in())
        put(kTocMenu, kMenuLabel, InfoText::message(kit, kMsgItem + static_cast<uint32_t>(v.item)));
    if (sub) {
        kit.play_seq(cx, kTocSub, out_now ? kSeqSubOut : kSeqSubIn, notice || (v.still && !out_now) || (out_now && v.next == Page::kSold) ? kOver : out_now ? L - v.out - 1 : in, false, true);
        for (uint32_t i = 0; i < 2; ++i) cx.ov[{kTocSub, kSubHighlights + i}][kPropAlpha] = open && static_cast<int>(i) == v.sub ? blink() : 0.0;
        kit.walk(cx, kTocSub, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open || notice || v.leave >= 0) {
            const bool exchange = v.item == Record::kExchange;
            put(kTocSub, 0, InfoText::message(kit, exchange ? kMsgExchange : kMsgPrepare), kSubTextX, kSubTextY);
            put(kTocSub, 1, InfoText::message(kit, exchange ? kMsgExchange + 1 : kMsgRanking), kSubTextX, kSubTextY);
        }
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off
    kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    int pen = kHelpX;
    const uint32_t help = !sub ? kMsgHelp + static_cast<uint32_t>(v.item) : v.item == Record::kExchange ? kMsgHelpExchange + static_cast<uint32_t>(v.sub) : v.sub == 0 ? kMsgHelpPrepare + static_cast<uint32_t>(v.item) : kMsgHelpRanking;
    for (uint32_t code : kit.msg(help)) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
        pen += code < 130 ? 11 : 22;
    }
    if (notice) garage::InfoArt::popup_ok(kit, cx, v.page_from, out_now ? v.out : -1, kMsgSoldOut + static_cast<uint32_t>(v.sub));
    if (v.asking()) garage::InfoArt::popup_yes_no(kit, cx, v.page_from, out_now ? v.out : -1, v.ask, v.blink, v.page == Page::kLeave ? kMsgLeave : kMsgSave);
    const int64_t c = L - v.first + 1;
    if (c < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

bool RecordArt::best_time(const saveio::SaveData& save, const Record& v, int& minutes, int& seconds, int& thousandths, std::vector<int64_t>* parts) {
    const int at = kTimeRecords + v.course * 0x630 + v.dir * 0x318 + v.category * 0x108;
    const auto u16 = [&](int a) { return save.u8(a) | save.u8(a + 1) << 8; };
    // A time: minutes * 2 (bit 0 = the sign), then thousandths * 64 + seconds.
    const auto time = [&](int a) { return (u16(a) >> 1) * 60000 + (u16(a + 2) & 0x3F) * 1000 + (u16(a + 2) >> 6); };
    minutes = 99, seconds = 59, thousandths = 999;
    if (parts) parts->clear();
    if (!save.usable() || u16(at + 0x30) == 0) return false;
    const int list = at + 0xD4;   // the penalties, their number, the time
    int total = time(list + 0x2C);
    if (parts) parts->push_back(total);
    for (uint32_t i = 0; i < std::min<uint32_t>(save.u32(list + 0x28), 10); ++i) {
        const int t = time(list + 4 * static_cast<int>(i));
        if (parts) parts->push_back(t);
        total += t;
    }
    minutes = total / 60000;
    seconds = total / 1000 % 60;
    thousandths = total % 1000;
    return true;
}

// States 7 to 9 (record_challenge.md 4).
void RecordArt::backdrop(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t from, int kind) {
    if (kind == 1) cx.frame_ov[{kTocConfirm, kWord}] = kWordCa;
    const int64_t since = cx.L - from + 1;
    kit.play_seq(cx, kTocConfirm, kSeqConfirmIn, since, false, true);
    kit.play_seq(cx, kTocConfirm, kSeqConfirmLoop, since - 1, true, true);
    kit.play_seq(cx, kTocConfirm, kSeqConfirmMove, since - 1, true, true);
    kit.walk(cx, kTocConfirm, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const saveio::SaveData& save = kit.save();
    const int points = save.usable() ? static_cast<int16_t>(save.u8(kPointsAt) | save.u8(kPointsAt + 1) << 8) : 0;
    garage::TestRunArt::Boxes boxes;
    garage::TestRunArt::collect_boxes(kit, kTocConfirm, -1, 0.0, 0.0, boxes);
    const auto it = boxes.find(kConfirmPoints);
    if (it == boxes.end()) return;
    const home::HomeArt::Box b = kit.box(kTocConfirm, kConfirmPoints);
    InfoText::put(kit, cx, kTocConfirm, kConfirmPoints, it->second.first - b.x, it->second.second - b.y, InfoText::message(kit, kMsgPoints, {points}),
                  InfoText::font_of(kit, kTocConfirm, kConfirmPoints));
}

void RecordArt::confirmation(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Record& v) {
    using Page = Record::Page;
    using garage::TestRunArt;
    const int64_t L = cx.L;
    const bool out_now = v.out >= 0 && L > v.out;
    const int64_t t = out_now ? L - v.out - 1 : v.still || v.page == Page::kNotice ? kOver : L - v.page_from + 1;
    const bool out = out_now && v.page != Page::kNotice && v.next != Page::kNotice;
    const bool open = L > v.page_from + v.length_in() && !out_now;
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto loop = [&](int seq, uint32_t obj) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    TestRunArt::Boxes boxes;
    const auto put = [&](uint32_t pk, uint32_t part, const InfoText::Glyphs& text) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        const home::HomeArt::Box b = kit.box(pk, part);
        InfoText::put(kit, cx, pk, part, it->second.first - b.x, it->second.second - b.y, text, InfoText::font_of(kit, pk, part));
    };
    const saveio::SaveData& save = kit.save();

    const bool ca = v.item == Record::kCa;
    backdrop(kit, cx, v.confirm_from, ca ? 1 : 0);
    if (ca) cx.frame_ov[{kTocTitle, 0}] = 1;

    if (v.page == Page::kCategory) {
        kit.play_seq(cx, kTocCategory, out ? kSeqCategoryOut : kSeqCategoryIn, t, false, true);
        for (uint32_t i = 0; i < 3; ++i) alpha(kTocCategory, kConfirmHighlights + i, open && static_cast<int>(i) == v.category ? loop(kSeqBlink, 0) : 0.0);
        kit.walk(cx, kTocCategory, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        boxes.clear();
        TestRunArt::collect_boxes(kit, kTocCategory, -1, 0.0, 0.0, boxes);
        if (open) put(kTocCategory, kIconLabel, InfoText::message(kit, kMsgCategory + static_cast<uint32_t>(v.category)));
        return;
    }
    const bool texts = open || v.page == Page::kNotice || (out_now && v.next == Page::kNotice);
    kit.play_seq(cx, kTocTitle, out ? kSeqTitleOut : kSeqTitleIn, t, false, true);
    kit.walk(cx, kTocTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.play_seq(cx, kTocTable, out ? kSeqTableOut : kSeqTableIn, t, false, true);
    for (uint32_t p = kRowsCourse; p < kRowsEnd; ++p) alpha(kTocTable, p, (v.go == 1 && p < kRowsCar) || (v.go == 2 && p >= kRowsCar) ? 1.0 : 0.0);
    alpha(kTocTable, kRows, open && v.page == Page::kConfirm ? loop(kSeqTableRow, kRows) : 0.0);
    kit.walk(cx, kTocTable, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    kit.play_seq(cx, kTocIcons, out ? kSeqIconsOut : kSeqIconsIn, t, false, true);
    for (uint32_t i = 0; i < 3; ++i) alpha(kTocIcons, kConfirmHighlights + i, open && v.page == Page::kConfirm && static_cast<int>(i) == v.go ? loop(kSeqBlink, 0) : 0.0);
    kit.walk(cx, kTocIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;
    boxes.clear();
    TestRunArt::collect_boxes(kit, kTocIcons, -1, 0.0, 0.0, boxes);
    put(kTocIcons, kIconLabel, InfoText::message(kit, kMsgGo + static_cast<uint32_t>(v.go)));
    boxes.clear();
    TestRunArt::collect_boxes(kit, kTocTable, -1, 0.0, 0.0, boxes);
    const auto msg = [&](uint32_t part, uint32_t mid, int bank = 0) { put(kTocTable, part, InfoText::message(kit, mid, {}, bank)); };
    constexpr uint32_t kNames[][2] = {{0, 0xA50}, {2, 0xA3F}, {4, 0xA40}, {6, 0xA41}, {8, 0xA42}, {10, 0xA44}, {12, 0xA45}, {14, 0xA46}, {19, 0xA47}};
    for (const auto& n : kNames) msg(n[0], ca && n[0] == 0 ? kMsgBestCa : n[1], kBlue);
    if (ca) {
        int64_t points = 0;
        for (int64_t p : game::record_best_points(save, v.course, v.dir, v.category)) points += p;
        put(kTocTable, 1, InfoText::message(kit, kMsgCaPoints, {1, static_cast<int>(points), 1}, 1));
    } else {
        int m = 0, s = 0, ms = 0;
        best_time(save, v, m, s, ms);
        put(kTocTable, 1, InfoText::message(kit, kMsgTime, {m, s, ms}, 1));
    }
    constexpr uint32_t kWeather[] = {0x339, 0x33A, 0x33D, 0x33B, 0x33C, 0x33E};
    const int course = game::course_of_list(v.course);
    const bool circuit = v.course >= 11 && v.course <= 18;
    msg(3, 0x2DE + static_cast<uint32_t>(course));
    msg(5, 0x333 + static_cast<uint32_t>(v.dir));
    msg(7, circuit ? kMsgCircuit : kWeather[std::clamp(game::course_weather(course, v.weather), 0, 5)]);
    msg(9, circuit ? kMsgCircuit : 0x33F + static_cast<uint32_t>(v.night));
    msg(11, 0x357 + static_cast<uint32_t>(v.ghost));
    msg(20, 0xA51 + (v.shift_assist ? 1u : 0u));
    if (v.car < 0) {
        for (uint32_t p : {13u, 15u, 16u, 18u}) msg(p, kMsgNone);
        msg(17, kMsgNoDrive);
        return;
    }
    const uint32_t car = static_cast<uint32_t>(v.car);
    msg(13, kMsgCategory + static_cast<uint32_t>(v.category));
    msg(15, static_cast<uint32_t>(v.maker));
    msg(16, 0x142 + car);
    msg(17, 0x349 + static_cast<uint32_t>(v.drive));
    msg(18, 0x16 + car);
}

}  // namespace record
