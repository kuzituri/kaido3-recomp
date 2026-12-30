#include "scenes/test_run_art.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include "ui/ui_resource.h"

namespace garage {
namespace {

constexpr uint32_t kTocBack = 19601;     // backdrop of the TEST RUN screens (tune_up.md 9.1, instance 0x17A)
constexpr uint32_t kTocTiles = 19602;    // state 0: the course tiles (instance 0x17B)
constexpr uint32_t kTocCourse = 19605;   // state 1 / 7: START POSITION and WEATHER (instance 0x17E)
constexpr uint32_t kTocListBack = 19603; // states 2..5: backdrop (instance 0x17C)
constexpr uint32_t kTocOption = 19604;   // states 4 / 5: START POSITION, WEATHER, TIME (instance 0x17D)
constexpr uint32_t kTocGymkhana = 19606; // state 6: WEATHER, TIME (instance 0x17F)
constexpr uint32_t kTocNames = 19386;    // states 2 / 3: course names, length and height, badges, arrows (instance 0xA8)
constexpr uint32_t kTocMap = 19388;      // states 2 / 3: map of Japan with the place of each course (instance 0xAA)
constexpr uint32_t kTocPopup = 19307;    // shift assist popup (instance 0x7)
constexpr uint32_t kTocHeader = 19301;   // top info panel (shared)
constexpr uint32_t kTocHelp = 19241;     // help bar (shared)
constexpr int kSeqBlink = 0;             // highlight blink (period 31), as GARAGE / HOME / TUNE UP
constexpr int kBlinkPeriod = 31;
constexpr int kSeqPulse = 0x1f;           // generic 120-frame alpha pulse 0.2 -> 1.0 -> 0.2 (object 77 in its own package)
constexpr int64_t kPulseLen = 120;
constexpr int kBlinkPeriodCourse = 30;  // FIT: oracle gold frame restarts every 30 labels in state 1 (F3470, 3500, ..., 3620)
constexpr int kPropAlpha = 15;
constexpr int kPropBank = 23;
constexpr int kSeqBackIn = 0x26A;        // 19601 slot 0 (40 f): backdrop entry
constexpr int kSeqTilesIn = 0x26C;       // 19602 slot 0 (29 f): tiles entry
constexpr int kSeqPopupOpen = 0xa;       // 19307 popup opening (24 f)
constexpr int64_t kPopupTextAfter = 30;  // FIT: popup texts from popup first + 30 (excluded)
constexpr int kSeqBackLoop = 0x26B;      // 19601 slot 1 (140 f): looping sweep
constexpr int kSeqTilesExit = 0x26D;     // 19602 slot 1 (17 f): exit of the tiles (alpha 0), used when leaving state 0
constexpr int kSeqCourseIn = 0x272;      // 19605 slot 0 (35 f): state 1 entry
constexpr int kSeqListBackIn = 0x26E, kSeqListBackLoop = 0x26F;   // 19603
constexpr uint32_t kListBackPlate0 = 7, kListBackBase = 15;        // 19603: plates (draw layer 10), base (layer 15)
constexpr int kSeqOptionIn = 0x270;                               // 19604
constexpr int kSeqGymkhanaIn = 0x274, kSeqGymkhanaOut = 0x275;    // 19606
constexpr int kSeqOptionOut = 0x271, kSeqCourseOut = 0x273, kSeqPopupClose = 0xb;
constexpr int kSeqNamesIn = 0x90, kSeqNamesRight = 0x92, kSeqNamesLeft = 0x93;   // 19386
constexpr int kSeqMapIn = 0x96, kSeqMapMark = 0x98;                                // 19388
constexpr uint32_t kMsgListHelp = 0xE7E;
constexpr uint32_t kMsgOptionHelp[3] = {0x3C1, 0x3C3, 0x3C4};
constexpr uint32_t kMsgDownhill = 0x333, kMsgDaytime = 0x33F, kMsgTime = 0x3A5;
constexpr uint32_t kMsgWeatherIcon[4] = {0x339, 0x33B, 0x33A, 0x33C};   // FINE, CLOUDY, RAIN, STORM
constexpr uint32_t kMsgGymkhanaWeather[kGymkhanaWeathers] = {0x339, 0x33B, 0x33A, 0x33D, 0x33C, 0x33E};   // FINE, CLOUDY, RAIN, SNOW, STORM, SNOWSTORM
constexpr uint32_t kMsgSnow = 0x33D, kMsgSnowstorm = 0x33E;
constexpr int kListZao = 8, kListAso = 9;   // the snow courses (FUN_0022A200)
constexpr double kDisabledAlpha = 0.3;      // FIT: icons that cannot be chosen
constexpr uint32_t kIconPart0 = 2;       // 19602 group 1 (4 icons)
constexpr uint32_t kHlPart0 = 6;         // 19602 group 2 (4 highlight frames): parts 6..9, tile n = 6 + n
constexpr uint32_t kCaptionPart = 14;    // 19602 root text box (caption, tune_up.md 9.3)
constexpr uint32_t kMsgCaption0 = 0xBBB; // caption = 0xBBB + tile
constexpr uint32_t kHelpTiles0 = 0xBBF;  // help = 0xBBF + tile
constexpr uint32_t kHelpCourse0 = 0xBC5; // state 1 help = 0xBC5 + row (GUESS: row index)
constexpr uint32_t kMsgStart = 1000, kMsgWeather = 999;  // START POSITION, WEATHER
constexpr uint32_t kMsgClockWise = 0xBC3, kMsgWeatherFine = 0x339;
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8, kMsgShift = 0x343;
constexpr int kLabelFont = 2;            // Latin atlas 19072
constexpr int kHelpFont = 1;             // kanji / kana font 19068
constexpr int kHelpX = 24, kHelpY = 393; // help text pen (as GARAGE / TUNE UP)
constexpr int kTextDy = 0;               // glyph cell top = text box y
constexpr int kCourseTextRgb = 0x0B175E; // state 1 label / value colour: navy (11, 23, 94), the kanji font bank 4 colour

constexpr int kPropX = 2, kPropY = 3;

}  // namespace

// Text boxes of package pkid with their absolute origin: the walker's rule (child x = group x + x of the child), scale 1.
void TestRunArt::collect_boxes(const home::HomeArt& kit, uint32_t pkid, int gid, double gx, double gy, Boxes& out) {
    const UiPackage& pk = kit.pkg(pkid);
    const UiComp* row = pk.comp_of(gid);
    if (row == nullptr) return;
    for (uint32_t p = row->first; p < row->first + row->n; ++p) {
        int type = 0;
        uint32_t idx = 0;
        pk.part(p, type, idx);
        const double x = kit.node_default(pkid, p, kPropX), y = kit.node_default(pkid, p, kPropY);
        if (type == 1) {
            collect_boxes(kit, pkid, static_cast<int>(pk.groups[idx].id), gx + x, gy + y, out);
        } else if (type == 3) {
            const home::HomeArt::Box b = kit.box(pkid, p);
            out[p] = {gx + x + b.x, gy + y + b.y};
        }
    }
}

// One line of text in text box `part` of package pkid (box origin from collect_boxes).
void TestRunArt::text_at(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const Boxes& boxes, uint32_t part,
                         uint32_t msg_id, int font, int tint) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    home::HomeArt::Box b = kit.box(pkid, part);
    b.x = static_cast<int>(it->second.first);
    b.y = static_cast<int>(it->second.second);
    const std::vector<uint32_t> codes = kit.msg(msg_id);
    std::vector<int> advs;
    for (uint32_t c : codes) advs.push_back(kit.adv(c));
    kit.line(cx, codes, advs, b, 32, 16, kTextDy, font, 0, tint);
}

// Question of the popup (box 35 of 19307, 17 of 19306): kana / kanji font 19068, 22 px cells (11 for narrow codes), centred in the box.
void TestRunArt::question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const Boxes& boxes, uint32_t msg_id, uint32_t part) {
    const auto it = boxes.find(part);
    if (it == boxes.end()) return;
    const std::vector<uint32_t> codes = kit.msg(msg_id);
    int width = 0;
    for (uint32_t code : codes) width += code < 130 ? 11 : 22;
    int pen = static_cast<int>(it->second.first) + (kit.box(pkid, part).w - width) / 2;
    for (uint32_t code : codes) {
        kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, static_cast<int>(it->second.second) + (kit.box(pkid, part).h - 22) / 2 + kTextDy, 128);
        pen += code < 130 ? 11 : 22;
    }
}

void TestRunArt::backdrop(const home::HomeArt& kit, int64_t L, const TestRunView& v, const GpuTexture& fb,
                          std::vector<GsDraw>& out, const GsDraw* film) const {
    (void)L;
    if (v.mode != TestMode::kTest) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = v.back_first;
    cx.fb = &fb;
    cx.out = &out;
    if (v.screen == kScreenList || v.screen == kScreenOption || (v.screen == kScreenPopup && v.base == kScreenOption)) {
        const int64_t c = std::max<int64_t>(L - v.list_first, 0);
        kit.play_seq(cx, kTocListBack, kSeqListBackIn, c, false);
        kit.play_seq(cx, kTocListBack, kSeqListBackLoop, c, true);
        if (film != nullptr) {   // base, film, plates
            home::HomeArt::Ctx base = cx;
            for (uint32_t p = kListBackPlate0; p < kListBackBase; ++p) base.ov[{kTocListBack, p}][kPropAlpha] = 0.0;
            kit.walk(base, kTocListBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            out.push_back(*film);
            cx.ov[{kTocListBack, kListBackBase}][kPropAlpha] = 0.0;
        }
        kit.walk(cx, kTocListBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        return;
    }
    if (L >= v.back_first) {
        const int64_t c = L - v.back_first;  // the backdrop animates once per visit, not per state
        kit.play_seq(cx, kTocBack, kSeqBackIn, c, false);   // 0x26A on 19601 (40 f): plates slide / fade in
        kit.play_seq(cx, kTocBack, kSeqBackLoop, c, true);  // 0x26B (140 f): the four small sprites sweep across
    }
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

void TestRunArt::ui(const home::HomeArt& kit, int64_t L, const TestRunView& v, const GpuTexture& fb,
                    std::vector<GsDraw>& out) const {
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.first = v.first;
    cx.fb = &fb;
    cx.out = &out;
    if (v.mode == TestMode::kBlack) {
        kit.emit_black(cx, 128);
        return;
    }
    if (v.mode != TestMode::kTest) return;
    const int64_t f = v.first;
    const bool started = L >= f;
    const int64_t c = L - f;

    if (v.screen == kScreenTiles) {
        if (started) {
            kit.play_seq(cx, kTocTiles, kSeqTilesIn, c, false);  // 0x26C on 19602 (29 f); 0x26D (17 f) is the exit (alpha -> 0)
        }
        if (v.exit_c >= 0) kit.play_seq(cx, kTocTiles, kSeqTilesExit, v.exit_c, false);  // leaving state 0 (tile 0 OK)
        const auto dim = [](auto& o) { o[kPropAlpha] = kDisabledAlpha * (o.count(kPropAlpha) ? o[kPropAlpha] : 1.0); };
        if (!v.short_open) dim(cx.ov[{kTocTiles, kIconPart0 + 2}]);   // no SHORT COURSE is open (FUN_002217C0)
        // Highlight: the tile cursor blinks, the other tiles' highlight frames are hidden.
        for (uint32_t i = 0; i < 4; ++i) cx.ov[{kTocTiles, kHlPart0 + i}][kPropAlpha] = 0.0;
        if (started && L >= v.blink_origin && v.exit_c < 0) {
            const int64_t k = (L - v.blink_origin) % kBlinkPeriod;
            cx.ov[{kTocTiles, kHlPart0 + static_cast<uint32_t>(v.tile)}][kPropAlpha] =
                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        }
        kit.walk(cx, kTocTiles, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        const uint32_t tile = static_cast<uint32_t>(v.tile);
        if (L >= v.first + kTestInputAfter && v.exit_c < 0) {  // caption written when the input opens (oracle F3201)
            const std::vector<uint32_t> cap = kit.msg(kMsgCaption0 + tile);
            std::vector<int> advs;
            for (uint32_t cc : cap) advs.push_back(kit.adv(cc));
            kit.line(cx, cap, advs, kit.box(kTocTiles, kCaptionPart), 32, 16, kTextDy, kLabelFont, 0);
        }
        cx.cursor = v.tile;
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        kit.help_panel(cx);
        if (v.demo) cx.ov[{kTocHelp, 0}][kPropBank] = 2;   // SHORT CUT MENU cannot be opened
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        int pen = kHelpX;
        for (uint32_t code : kit.msg(v.help_next ? (v.tile == kTileGymkhana ? kMsgOptionHelp[1] : kHelpCourse0) : kHelpTiles0 + tile)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
    // Header, help bar without SHORT CUT MENU and one line of help, as state 1.
    const auto frame = [&](uint32_t help) {
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        kit.help_panel(cx);
        cx.ov[{kTocHelp, 0}][kPropBank] = 1;
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    };
    if (v.screen == kScreenList) {
        const int64_t input = v.back ? kTestInputAfterListBack : kTestInputAfterList;
        const uint32_t cur = static_cast<uint32_t>(v.list);
        // Name (parts 2 / 3), length and height (4 / 5), badge (6 / 7): the second part of each pair is the arriving course.
        kit.play_seq(cx, kTocNames, kSeqNamesIn, v.back ? kTestInputAfterList : std::max<int64_t>(c, 0), false);
        const int64_t mc = v.list_step != 0 ? L - v.list_move : kTestListMove;
        const bool moving = mc < kTestListMove;
        if (moving) kit.play_seq(cx, kTocNames, v.list_step > 0 ? kSeqNamesRight : kSeqNamesLeft, mc, false);
        const uint32_t shown = moving ? static_cast<uint32_t>(v.list_prev) : cur;
        const uint32_t base[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocNames, 2 + 2 * i}] = base[i] + shown;
            cx.frame_ov[{kTocNames, 3 + 2 * i}] = base[i] + cur;
        }
        if (v.list >= kListLong) cx.ov[{kTocNames, 11}][kPropAlpha] = 0.0;   // the SHORT COURSE has no badges
        const bool open = L >= f + input && !v.leaving;
        cx.ov[{kTocNames, 8}][kPropAlpha] = open && !v.list_single ? kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, (L - v.blink_origin) % kBlinkPeriod, 1.0) : 0.0;
        // The mark of the place starts when the screen takes input and again after a move.
        const int64_t mark = std::max(f + input, v.list_step != 0 ? v.list_move + kTestListMove : 0);
        kit.play_seq(cx, kTocMap, kSeqMapMark, std::max<int64_t>(L - mark, 0), true);
        kit.play_seq(cx, kTocMap, kSeqMapIn, std::max<int64_t>(c, 0), false);
        for (uint32_t i = 0; i < static_cast<uint32_t>(kListCourses); ++i)
            if (i != cur || !open || moving) cx.ov[{kTocMap, i}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocMap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.walk(cx, kTocNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        frame(kMsgListHelp);
    }
    if (v.screen == kScreenOption || (v.screen == kScreenPopup && v.base == kScreenOption)) {
        const int64_t cf = v.screen == kScreenPopup ? v.course_first : f;
        const int64_t oc = std::max<int64_t>(L - cf, 0);
        const bool sh = v.list >= kListLong;
        const uint32_t sel = static_cast<uint32_t>(v.sel);
        const bool leaving = v.screen == kScreenOption && v.exit_c >= 0;
        kit.play_seq(cx, kTocOption, kSeqOptionIn, oc, false);
        if (leaving) kit.play_seq(cx, kTocOption, kSeqOptionOut, v.exit_c, false);
        cx.frame_ov[{kTocOption, 71}] = static_cast<uint32_t>(v.list);   // course name
        // Rows 59..61: the plate of the cursor row pulses. Frames 20..27: cursor. Frames 31..38: the chosen icons.
        const bool open = !leaving && oc >= kTestInputAfterOption;
        for (uint32_t i = 0; i < 3; ++i) cx.ov[{kTocOption, 59 + i}][kPropAlpha] = 0.0;
        if (open) cx.ov[{kTocOption, 59 + sel}][kPropAlpha] =
            kit.seqs_.at(kSeqPulse).value(77, kPropAlpha, std::max<int64_t>(v.pulse, 0) % (kPulseLen + 1), 1.0);
        for (uint32_t i = 0; i < 8; ++i) {
            cx.ov[{kTocOption, 20 + i}][kPropAlpha] = 0.0;
            cx.ov[{kTocOption, 31 + i}][kPropAlpha] = 0.0;
        }
        const uint32_t chosen[3] = {static_cast<uint32_t>(v.dir), 2 + static_cast<uint32_t>(v.weather), 6 + static_cast<uint32_t>(v.night)};
        if (open) {
            for (uint32_t i : chosen) cx.ov[{kTocOption, 31 + i}][kPropAlpha] = 1.0;
            if (v.screen == kScreenOption)
                cx.ov[{kTocOption, 20 + chosen[sel]}][kPropAlpha] =
                    kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, L >= v.blink_origin ? (L - v.blink_origin) % kBlinkPeriod : 0, 1.0);
        }
        if (sh)
            for (uint32_t p : {12u, 13u, 14u, 16u}) cx.ov[{kTocOption, p}][kPropAlpha] = kDisabledAlpha;
        kit.walk(cx, kTocOption, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            Boxes boxes;
            collect_boxes(kit, kTocOption, -1, 0.0, 0.0, boxes);
            const bool snow = v.list == kListZao || v.list == kListAso;
            const uint32_t weather = snow && v.weather >= 2 ? (v.weather == 2 ? kMsgSnow : kMsgSnowstorm) : kMsgWeatherIcon[v.weather];
            text_at(kit, cx, kTocOption, boxes, 0, kMsgStart, kLabelFont, kCourseTextRgb);
            text_at(kit, cx, kTocOption, boxes, 1, kMsgDownhill + static_cast<uint32_t>(v.dir), kLabelFont);
            text_at(kit, cx, kTocOption, boxes, 2, kMsgWeather, kLabelFont, kCourseTextRgb);
            text_at(kit, cx, kTocOption, boxes, 3, weather, kLabelFont);
            text_at(kit, cx, kTocOption, boxes, 4, kMsgTime, kLabelFont, kCourseTextRgb);
            text_at(kit, cx, kTocOption, boxes, 5, kMsgDaytime + static_cast<uint32_t>(v.night), kLabelFont);
        }
        frame(kMsgOptionHelp[sel]);
    } else if (v.screen == kScreenGymkhana || (v.screen == kScreenPopup && v.base == kScreenGymkhana)) {
        const int64_t oc = std::max<int64_t>(L - (v.screen == kScreenPopup ? v.course_first : f), 0);
        const uint32_t sel = static_cast<uint32_t>(v.sel), weather = static_cast<uint32_t>(v.weather), night = static_cast<uint32_t>(v.night);
        const bool leaving = v.screen == kScreenGymkhana && v.exit_c >= 0;
        kit.play_seq(cx, kTocGymkhana, kSeqGymkhanaIn, oc, false);
        if (leaving) kit.play_seq(cx, kTocGymkhana, kSeqGymkhanaOut, v.exit_c, false);
        const auto alpha = [&](uint32_t part, double a) { cx.ov[{kTocGymkhana, part}][kPropAlpha] = a; };
        const bool open = !leaving && oc >= kTestInputAfterOption;
        // 48 / 49: the plate of the cursor row pulses. 16..21, 22 / 23: cursor.
        for (uint32_t i = 0; i < 2; ++i) alpha(48 + i, 0.0);
        if (open) alpha(48 + sel, kit.seqs_.at(kSeqPulse).value(77, kPropAlpha, std::max<int64_t>(v.pulse, 0) % (kPulseLen + 1), 1.0));
        for (uint32_t i = 0; i < 8; ++i) alpha(16 + i, 0.0);
        if (open && v.screen == kScreenGymkhana)
            alpha(sel == 0 ? 16 + weather : 22 + night, kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, L >= v.blink_origin ? (L - v.blink_origin) % kBlinkPeriod : 0, 1.0));
        // Marks of the chosen icons. The page has only four for the weather (26..29) and the game goes on into the ones of the time
        // (30 / 31), which it sets afterwards: STORM and SNOWSTORM have no mark.
        for (uint32_t i = 0; i < 6; ++i) alpha(26 + i, 0.0);
        if (open && weather < 4) alpha(26 + weather, 1.0);
        if (open) alpha(30 + night, 1.0);
        cx.ov[{kTocGymkhana, 13}][kPropAlpha] = kDisabledAlpha;   // no NIGHTTIME on this course
        kit.walk(cx, kTocGymkhana, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            Boxes boxes;
            collect_boxes(kit, kTocGymkhana, -1, 0.0, 0.0, boxes);
            text_at(kit, cx, kTocGymkhana, boxes, 0, kMsgWeather, kLabelFont, kCourseTextRgb);
            text_at(kit, cx, kTocGymkhana, boxes, 1, kMsgGymkhanaWeather[weather], kLabelFont);
            text_at(kit, cx, kTocGymkhana, boxes, 2, kMsgTime, kLabelFont, kCourseTextRgb);
            text_at(kit, cx, kTocGymkhana, boxes, 3, kMsgDaytime + night, kLabelFont);
        }
        frame(kMsgOptionHelp[1 + sel]);
    } else if (v.screen == kScreenCourse || v.screen == kScreenPopup) {
        const int64_t cf = v.screen == kScreenPopup ? v.course_first : f;   // state 1's own entry counter
        const int64_t c = L - cf;
        const bool leaving = v.screen == kScreenCourse && v.exit_c >= 0;
        if (L >= cf) {
            kit.play_seq(cx, kTocCourse, kSeqCourseIn, c, false);
            if (leaving) kit.play_seq(cx, kTocCourse, kSeqCourseOut, v.exit_c, false);
        }
        // Row plates: the cursor row's plate (group 17: object 50 / 51, A) pulses by the generic 120-frame alpha loop
        // 0.2 -> 1.0 -> 0.2 (motion bank seq 0x1f, keys only; its object is retargeted; loop period 121 as the kit's loops;
        // FIT: starts at first + 40, peaks measured at oracle F3525 / 3646 / 3768). The other row's A plate is hidden.
        cx.ov[{kTocCourse, 50}][kPropAlpha] = 0.0;
        cx.ov[{kTocCourse, 51}][kPropAlpha] = 0.0;
        if (started && !leaving && v.pulse >= 0) {
            const int64_t k = v.pulse % (kPulseLen + 1);
            cx.ov[{kTocCourse, 50 + static_cast<uint32_t>(v.sel)}][kPropAlpha] = kit.seqs_.at(kSeqPulse).value(77, kPropAlpha, k, 1.0);
        }
        // Option frames: the cursor frame blinks on the selected option of the cursor row (objects 0x18 / 0x19 = groups
        // 6 / 7), the selection marker (groups 9 / 10, alpha 0.4 by their parent) shows on the chosen option of both rows.
        for (uint32_t i = 0; i < 8; ++i) cx.ov[{kTocCourse, 16 + i}][kPropAlpha] = 0.0;
        for (uint32_t i = 0; i < 8; ++i) cx.ov[{kTocCourse, 26 + i}][kPropAlpha] = 0.0;
        const int64_t gate = kTestShow1;
        if (started && !leaving && c >= gate) {
            cx.ov[{kTocCourse, 26 + static_cast<uint32_t>(v.dir)}][kPropAlpha] = 1.0;
            cx.ov[{kTocCourse, 28}][kPropAlpha] = 1.0;  // weather FINE (the only weather of the test course)
        }
        if (started && !leaving && c >= gate) {  // the cursor frame holds the blink's first value until the input opens
            const int64_t k = L >= v.blink_origin ? (L - v.blink_origin) % kBlinkPeriodCourse : 0;
            const uint32_t part = v.sel == 0 ? 16 + static_cast<uint32_t>(v.dir) : 18;
            // Under the popup the cursor frame is off (F: oracle holds the bare cell from popup first; before it the blink runs).
            cx.ov[{kTocCourse, part}][kPropAlpha] = v.screen == kScreenPopup ? 0.0 : kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, k, 1.0);
        }
        kit.walk(cx, kTocCourse, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        Boxes boxes;
        collect_boxes(kit, kTocCourse, -1, 0.0, 0.0, boxes);
        if (!leaving && c >= kTestShowText1) {  // texts (oracle F3464)
        // The labels of state 1 are navy (oracle F3600: 0x0B175E on the text coverage), the values black.
        text_at(kit, cx, kTocCourse, boxes, 0, kMsgStart, kLabelFont, kCourseTextRgb);
        text_at(kit, cx, kTocCourse, boxes, 1, kMsgClockWise + static_cast<uint32_t>(v.dir), kLabelFont);
        text_at(kit, cx, kTocCourse, boxes, 2, kMsgWeather, kLabelFont, kCourseTextRgb);
        text_at(kit, cx, kTocCourse, boxes, 3, kMsgWeatherFine, kLabelFont);
        }
        cx.cursor = v.sel;
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
        kit.help_panel(cx);
        // Help bar of state 1: SELECT / SHORT CUT MENU in the disabled look (CLUT bank 1 of 19241 picture 1; measured F3600).
        cx.ov[{kTocHelp, 0}][kPropBank] = 1;
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        int pen = kHelpX;
        for (uint32_t code : kit.msg(kHelpCourse0 + static_cast<uint32_t>(v.sel))) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }
    if (v.screen == kScreenPopup) {
        // Shift assist popup over the state 1 screen (tune_up.md 9.3). Opening: motion seq 0xa (24 f: frame scale 0 -> 1, bars grow,
        // 19307 objects 16 / 17 / 34 / 38 / 39; its twin 0xb is the closing). The cursor option's gold bar is group 1 / 2.
        const int64_t pc = L - f;
        if (pc >= 0) {
            const bool closing = v.exit_c >= 0;
            kit.play_seq(cx, kTocPopup, closing ? kSeqPopupClose : kSeqPopupOpen, closing ? v.exit_c : pc, false);
            // Gold cursor bar: follows the white bars' alpha (object 38 of the opening seq), blinks once the input is open.
            const int64_t bk = L >= v.blink_origin ? (L - v.blink_origin) % kBlinkPeriod : 0;  // period 31 (F: measured 3798 / 3829 / 3860)
            const double gold = (pc < kTestInputAfterPopup || v.confirmed || closing) ? 0.0 : kit.seqs_.at(kSeqPopupOpen).value(38, kPropAlpha, pc, 1.0) *
                                kit.seqs_.at(kSeqBlink).value(0, kPropAlpha, bk, 1.0);
            cx.ov[{kTocPopup, 8}][kPropAlpha] = v.popup == 0 ? gold : 0.0;
            cx.ov[{kTocPopup, 9}][kPropAlpha] = v.popup == 1 ? gold : 0.0;
            kit.walk(cx, kTocPopup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            if (pc >= kPopupTextAfter && !closing) {
                Boxes boxes;
                collect_boxes(kit, kTocPopup, -1, 0.0, 0.0, boxes);
                text_at(kit, cx, kTocPopup, boxes, 0, kMsgYes, kLabelFont);
                text_at(kit, cx, kTocPopup, boxes, 1, kMsgNo, kLabelFont);
                question(kit, cx, kTocPopup, boxes, kMsgShift);
            }
        }
    }
    if (v.a128 > 0) kit.emit_black(cx, v.a128);
}

}  // namespace garage
