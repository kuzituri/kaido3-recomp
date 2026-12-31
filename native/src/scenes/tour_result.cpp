// RECORD TOUR, the pages after a race (native/docs/scenes/record_tour.md 9).
#include <algorithm>

#include "scenes/battle_hud.h"
#include "scenes/rival_info.h"
#include "scenes/test_run_art.h"

namespace race {
namespace {

using Page = BattleResult::TourPage;

constexpr uint32_t kTocBg = 19217, kTocPlayer = 19234, kTocStage = 19235, kTocTotal = 19236, kTocPlace = 19237, kTocFirst = 19279;
constexpr int kPropAlpha = 15;
constexpr int kSeqStageArrows = 0x2E, kSeqTotalArrows = 0x31, kSeqBlink = 0, kBlinkPeriod = 31;
constexpr int kNameFont = 3;
constexpr uint32_t kLatinName = 0x15;   // from the name of a course to the one in Latin letters

}  // namespace

void BattleHud::draw_tour_result(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const BattleHudState& st, const BattleResult& res) const {
    const BattleResult::TourInfo& v = res.tour_info();
    const Page page = res.tour_page();
    const uint32_t group = static_cast<uint32_t>(std::clamp(v.group, 0, 3));
    kit.walk(cx, kTocBg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    garage::TestRunArt::Boxes boxes;
    uint32_t pk = 0;
    const auto open = [&](uint32_t id) {
        pk = id;
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        garage::TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);
    };
    const auto text = [&](uint32_t part, const std::vector<uint32_t>& codes, int bank = 0, int tail_bank = -1) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        const home::HomeArt::Box b = kit.box(pk, part);
        if (tail_bank < 0) draw_text_box(kit, cx, pk, part, it->second.first - b.x, it->second.second - b.y, codes, bank);
        else draw_text_box(kit, cx, pk, part, it->second.first - b.x, it->second.second - b.y, codes, bank, -1, 4, tail_bank);
    };
    const auto name = [&](uint32_t part, uint32_t msg, int bank) {   // cars and teams are written with a fixed step
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        double pen = it->second.first;
        for (uint32_t c : plain_msg(kit, msg)) {
            const GpuTexture* t = c != 0 ? kit.cell_texture(kNameFont, c, bank) : nullptr;
            if (t && t->tex) kit.emit_glyph(cx, t, pen, it->second.second, 128);
            pen += c < 100 ? 10 : 24;
        }
    };
    const auto time = [&](uint32_t msg, int64_t ms) {
        ms = std::clamp<int64_t>(ms, 0, 99LL * 60000 + 59999);
        return format_msg(kit, msg, {}, {static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000)});
    };
    const auto course_picture = [&](uint32_t part, double dy) {
        if (course_name_toc_ == 0 || kit.pk_.count(course_name_toc_) == 0) return;
        for (uint32_t p = 0; p < 5; ++p)
            if (p != part) cx.ov[{course_name_toc_, p}][kPropAlpha] = 0.0;
        kit.walk(cx, course_name_toc_, -1, 0.0, dy, 1.0, 1.0, 1.0, false);
    };
    const std::vector<uint32_t> none = plain_msg(kit, 0x374);

    if (page == Page::kPlayer) {
        open(kTocPlayer);
        course_picture(1, -12.0);
        text(0x4F, plain_msg(kit, 0x26E + group), 1);
        name(0x50, v.maker, 0);
        name(0x51, 0x16u + v.model, 0);
        name(0x52, 0x142u + v.model, 4);
        text(0x53, plain_msg(kit, st.dir != 0 ? 0x334u : 0x333u));
        text(0x54, plain_msg(kit, st.night != 0 ? 0x340u : 0x33Fu));
        text(0x55, plain_msg(kit, weather_name(st.weather)));
        for (uint32_t i = 0; i < 9; ++i) text(0x56 + i, format_msg(kit, 0x3B4, {}, {static_cast<int>(i) + 1}), 1);
        text(0x5F, plain_msg(kit, 0x394), 1);
        text(0x60, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A6), plain_msg(kit, 0x3A5)}), 1);
        text(0x61, format_msg(kit, 0x35F, {plain_msg(kit, 0x3A9), plain_msg(kit, 0x395)}), 1);
        text(0x78, format_msg(kit, 0x3BA, {}, {0, v.points, 4}), 0, 4);
        if (v.retired) {
            for (uint32_t i = 0; i < 9; ++i) text(0x62 + i, none), text(0x6D + i, none);
            text(0x6B, plain_msg(kit, 0x69B));
            text(0x76, time(0x3B6, v.loss_ms));
            text(0x6C, time(0x3B5, v.loss_ms));
            text(0x77, none);
            return;
        }
        // The time and what it is above (red) or below (blue) the reference of the rivals.
        const auto both = [&](uint32_t part, uint32_t diff_part, int64_t ms, int64_t ref) {
            const int64_t d = ms - ref;
            const int bank = d == 0 ? 0 : d > 0 ? 3 : 6;
            text(part, time(0x3B5, ms), bank);
            text(diff_part, time(d > 0 ? 0x3B6 : d < 0 ? 0x3B7 : 0x3B8, d < 0 ? -d : d), bank);
        };
        int64_t total = v.loss_ms, reference = 0;
        for (int64_t r : v.reference) reference += r;
        for (size_t i = 0; i < v.sections.size(); ++i) {
            total += v.sections[i];
            if (i < 9) both(0x62 + static_cast<uint32_t>(i), 0x6D + static_cast<uint32_t>(i), v.sections[i], i < v.reference.size() ? v.reference[i] : 0);
        }
        text(0x6B, format_msg(kit, 0x3AC, {}, {0, std::min(v.hits, 999), 4}), 0, 4);
        text(0x76, time(0x3B6, v.loss_ms));
        both(0x6C, 0x77, total, reference);
        return;
    }

    if (page == Page::kPlace) {
        const bool first = v.place == 0;
        pk = first ? kTocFirst : kTocPlace;
        const int n = v.place + 1;
        constexpr uint32_t kGroup[4] = {3, 2, 0, 1}, kGroupFirst[4] = {0x0C, 0x0B, 9, 0x0A};
        if (first) {
            cx.frame_ov[{pk, 8u}] = kGroupFirst[group];
        } else {
            cx.frame_ov[{pk, 0u}] = static_cast<uint32_t>(n / 10 + 4);
            cx.frame_ov[{pk, 1u}] = static_cast<uint32_t>(n % 10 + 4);
            cx.frame_ov[{pk, 2u}] = n == 2 ? 0x0Eu : n == 3 ? 0x0Fu : 0x12u;
            if (n < 10) cx.ov[{pk, 0u}][kPropAlpha] = 0.0;
            cx.frame_ov[{pk, 5u}] = kGroup[group];
            cx.ov[{pk, v.retired ? 3u : 4u}][kPropAlpha] = 0.0;   // the word RETIRE in place of the number
        }
        kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        course_picture(first ? 4 : 3, 0.0);
        return;
    }

    const bool stage = page == Page::kStage;
    pk = stage ? kTocStage : kTocTotal;
    constexpr int kRows = BattleResult::kTourRows;
    const int top = res.tour_top();
    const int count = static_cast<int>(stage ? v.order.size() : v.totals.size());
    const auto id_at = [&](int rank) { return rank >= count ? -1 : stage ? v.order[static_cast<size_t>(rank)].id : v.totals[static_cast<size_t>(rank)].id; };
    const uint32_t light = stage ? 0x86 : 0x8A, plates = stage ? 51 : 56;   // the row, and its two ends that blink
    const auto bit = kit.seqs_.find(kSeqBlink);
    const double blink = bit != kit.seqs_.end() ? bit->second.value(0, kPropAlpha, res.win_blink_c() % kBlinkPeriod, 1.0) : 1.0;
    play_seq(kit, cx, pk, stage ? kSeqStageArrows : kSeqTotalArrows, res.win_blink_c(), true);
    for (uint32_t i = 0; i <= static_cast<uint32_t>(kRows); ++i) {
        const int rank = top + static_cast<int>(i);
        const bool shown = i < static_cast<uint32_t>(kRows);
        cx.frame_ov[{pk, i}] = static_cast<uint32_t>(std::min(rank, 11)) + 0x0Du;
        cx.ov[{pk, light + i}][kPropAlpha] = shown && id_at(rank) == game::kTourPlayer ? 1.0 : 0.0;
        if (shown) cx.ov[{pk, plates + i}][kPropAlpha] = id_at(rank) == game::kTourPlayer ? blink : 0.0;
        const int points = stage ? game::tour_points(rank) : rank < count ? v.totals[static_cast<size_t>(rank)].points : 0;
        if (stage) {
            cx.frame_ov[{pk, 7 + i}] = static_cast<uint32_t>(points) + 0x19u;
        } else {
            cx.frame_ov[{pk, 7 + 2 * i}] = static_cast<uint32_t>(points / 10 % 10) + 0x19u;
            cx.frame_ov[{pk, 8 + 2 * i}] = static_cast<uint32_t>(points % 10) + 0x19u;
            if (points < 10) cx.ov[{pk, 7 + 2 * i}][kPropAlpha] = 0.0;
        }
    }
    // The seventh row comes in only while the table moves.
    for (uint32_t p : stage ? std::initializer_list<uint32_t>{120u, 127u, 140u, 147u} : std::initializer_list<uint32_t>{125u, 132u, 144u, 151u}) cx.ov[{pk, p}][kPropAlpha] = 0.0;
    cx.ov[{pk, 6u}][kPropAlpha] = 0.0;
    if (top <= 0) cx.ov[{pk, stage ? 0x25u : 0x24u}][kPropAlpha] = 0.0;
    if (top + kRows >= count) cx.ov[{pk, stage ? 0x26u : 0x25u}][kPropAlpha] = 0.0;
    open(pk);
    text(stage ? 0x81 : 0x86, plain_msg(kit, 0x26E + group), 1);
    if (stage) text(0x82, plain_msg(kit, garage::RivalTable::course_name_message(v.stage) + kLatinName));
    for (int i = 0; i < kRows; ++i) {
        const int rank = top + i, id = id_at(rank);
        if (id < 0) continue;
        const uint32_t row = static_cast<uint32_t>(i), at = stage ? 0x0E + 3 * row : 0x15 + 2 * row;
        if (id == game::kTourPlayer) name(at, 0x699, 3);
        else name(at, 0x66Du + static_cast<uint32_t>(id) + group * 11u, 0);
        text(at + 1, plain_msg(kit, 0x397), 4);
        if (stage) text(at + 2, time(0x3B5, v.order[static_cast<size_t>(rank)].ms));
    }
}

}  // namespace race
