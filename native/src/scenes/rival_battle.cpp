// RIVAL BATTLE of KAIDO THEATER: the pages after the profile of the rival (start position, weather and time; type of the battle), docs/scenes/rival_battle.md.
#include <algorithm>

#include "scenes/info_screens.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace garage {

namespace {
constexpr uint32_t kTocCourse = 19314, kTocName = 19700, kTocType = 19701;
constexpr int kSeqCourseIn = 0x1D, kSeqCourseOut = 0x1E, kSeqPlate = 0x1F, kSeqNameIn = 0x34D, kSeqNameOut = 0x34E, kSeqTypeIn = 0x34F, kSeqTypeOut = 0x350,
              kSeqBlink = 0;
constexpr int kPropAlpha = 15;
constexpr int kNavy = 0x0B175E;
constexpr uint32_t kPlatePart = 77;   // the part of the sequence 0x1F in 19314
constexpr uint32_t kMsgHelp[3] = {0x3C1, 0x3C3, 0x3C4}, kMsgHelpType = 0xFA8, kMsgHelpAssist = 0x32E, kMsgType = 0xFA9;
constexpr uint32_t kMsgKind[3] = {0x39E, 0x37E, 0x38A}, kMsgBattle = 0x363;
}  // namespace

void InfoArt::battle_pages(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const RivalInfo& v, bool leaving) const {
    using Page = RivalInfo::Page;
    const int64_t L = cx.L;
    const bool out = v.page_out >= 0, open = v.open_at(L) && !leaving;
    const int64_t t = out ? L - v.page_out - 1 : L - v.page_from;
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto loop = [&](int seq, uint32_t obj) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - v.blink_from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const uint32_t course = static_cast<uint32_t>(v.course());
    const bool name_out = v.page == Page::kCourse && out && v.next == Page::kProfile;
    cx.frame_ov[{kTocName, 0}] = course;
    kit.play_seq(cx, kTocName, name_out ? kSeqNameOut : kSeqNameIn, name_out ? t : L - v.name_from, false);
    const auto name = [&] { kit.walk(cx, kTocName, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true); };   // over the plates of the rows

    TestRunArt::Boxes boxes;
    if (v.page == Page::kCourse) {
        const bool snow = course == 8 || course == 9;
        kit.play_seq(cx, kTocCourse, out ? kSeqCourseOut : kSeqCourseIn, t, false);
        cx.frame_ov[{kTocCourse, 71}] = course;
        cx.frame_ov[{kTocCourse, 13}] = snow ? 0x1Au : 0x19u;
        cx.frame_ov[{kTocCourse, 14}] = snow ? 0x1Bu : 0x1Cu;
        for (uint32_t i = 0; i < 3; ++i) alpha(kTocCourse, 59 + i, open && static_cast<int>(i) == v.row ? loop(kSeqPlate, kPlatePart) : 0.0);
        const uint32_t chosen[3] = {static_cast<uint32_t>(v.dir), 2 + static_cast<uint32_t>(v.weather), 6 + static_cast<uint32_t>(v.night)};
        for (uint32_t i = 0; i < 8; ++i) {
            const bool on = open && std::find(std::begin(chosen), std::end(chosen), i) != std::end(chosen);
            alpha(kTocCourse, 31 + i, on ? 1.0 : 0.0);
            alpha(kTocCourse, 20 + i, on && i == chosen[v.row] ? loop(kSeqBlink, 0) : 0.0);
        }
        if (v.only_day())
            for (uint32_t p : {12u, 13u, 14u, 16u}) alpha(kTocCourse, p, 0.3);
        kit.walk(cx, kTocCourse, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            const uint32_t weather[4] = {0x339, 0x33B, snow ? 0x33Du : 0x33Au, snow ? 0x33Eu : 0x33Cu};
            TestRunArt::collect_boxes(kit, kTocCourse, -1, 0.0, 0.0, boxes);
            TestRunArt::text_at(kit, cx, kTocCourse, boxes, 0, 1000, InfoText::kLatin, kNavy);
            TestRunArt::text_at(kit, cx, kTocCourse, boxes, 1, 0x333 + static_cast<uint32_t>(v.dir), InfoText::kLatin);
            TestRunArt::text_at(kit, cx, kTocCourse, boxes, 2, 999, InfoText::kLatin, kNavy);
            TestRunArt::text_at(kit, cx, kTocCourse, boxes, 3, weather[v.weather], InfoText::kLatin);
            TestRunArt::text_at(kit, cx, kTocCourse, boxes, 4, 0x3A5, InfoText::kLatin, kNavy);
            TestRunArt::text_at(kit, cx, kTocCourse, boxes, 5, 0x33F + static_cast<uint32_t>(v.night), InfoText::kLatin);
        }
        name();
        help_line(kit, cx, kMsgHelp[v.row]);
        return;
    }
    const bool under = v.page == Page::kAssist;   // the page lies under the question
    kit.play_seq(cx, kTocType, out ? kSeqTypeOut : kSeqTypeIn, under || (v.still && !out) ? 1000 : t, false);
    const bool on = open || under;
    alpha(kTocType, 28, on ? 1.0 : 0.0);
    alpha(kTocType, 30, open && !under ? 1.0 : 0.0);
    alpha(kTocType, 21, open && !under ? loop(kSeqPlate, kPlatePart) : 0.0);
    for (uint32_t i = 0; i < 3; ++i) {
        const bool chosen = on && static_cast<int>(i) == v.type;
        alpha(kTocType, 11 + i, chosen ? 1.0 : 0.0);
        alpha(kTocType, 7 + i, chosen && !under ? loop(kSeqBlink, 0) : 0.0);
    }
    kit.walk(cx, kTocType, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (on) {
        TestRunArt::collect_boxes(kit, kTocType, -1, 0.0, 0.0, boxes);
        TestRunArt::text_at(kit, cx, kTocType, boxes, 0, kMsgType, InfoText::kLatin, kNavy);
        const auto it = boxes.find(1);
        const home::HomeArt::Box b = kit.box(kTocType, 1);
        if (it != boxes.end())
            InfoText::put(kit, cx, kTocType, 1, it->second.first - b.x, it->second.second - b.y,
                          InfoText::message(kit, 0x35F, {kit.msg(kMsgKind[v.type]), kit.msg(kMsgBattle)}), InfoText::kLatin);
    }
    name();
    help_line(kit, cx, under ? kMsgHelpAssist : kMsgHelpType);
}

}  // namespace garage
