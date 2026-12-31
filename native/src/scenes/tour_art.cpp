#include "scenes/tour_art.h"

#include <cmath>

#include "formats/toc.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace tour {
namespace {

using garage::InfoText;

constexpr uint32_t kTocHelp = 19241, kTocIcons = 19544, kTocBack = 19545, kTocCar = 19546, kTocGroup = 19547, kTocMenu = 19548, kTocRankBack = 19550, kTocRank = 19551, kTocStage = 19733;
constexpr int kSeqBlink = 0, kSeqIconsIn = 0x1DF, kSeqBackIn = 0x1E1, kSeqBack = 0x1E2, kSeqMenuIn = 0x1E3, kSeqMenuOut = 0x1E4;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;
constexpr uint32_t kIconLabel = 17, kIconHighlights = 7, kMenuLabel = 20, kMenuHighlights = 8;
constexpr uint32_t kMsgGroup = 0x26E, kMsgExit = 0xA7F, kMsgHelpGroup = 0xA80, kMsgItem = 0xA85, kMsgHelpItem = 0xA8B, kMsgStage = 0xA94, kMsgHelpCar = 0x3BF, kMsgHelpColour = 0x3CD,
                   kMsgShift = 0x343, kMsgEnd = 0xA91, kMsgSave = 0xA01;
constexpr uint32_t kMsgTime = 0x3A5, kMsgLoss = 0x38D, kMsgTotal = 0x3A6, kMsgTotalPoints = 0xA97, kMsgClock = 0x3B7, kMsgNoTime = 0x374, kMsgPoints = 0xA95,
                   kMsgNoPoints = 0xA96, kMsgBehind = 0x3B8, kMsgAhead = 0x3B9, kMsgEven = 0x3BA;

}  // namespace

bool TourArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocIcons, kTocBack, kTocCar, kTocGroup, kTocMenu, kTocRankBack, kTocRank, kTocStage}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "RECORD TOUR package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

void TourArt::backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out, double weight) {
    const size_t from = out.size();
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.fb = &fb;
    cx.out = &out;
    kit.walk(cx, kTocCar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (weight >= 1.0) return;
    for (size_t i = from; i < out.size(); ++i)
        for (GsVtx& p : out[i].verts) p.a = static_cast<int32_t>(std::floor(p.a * weight + 0.5));
}

void TourArt::stage_head(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int stage, int weather) {
    constexpr uint32_t kWeatherIcon[6] = {0x0C, 0x0D, 0x0E, 0x0B, 0x10, 0x0F};
    cx.frame_ov[{kTocStage, 1u}] = kWeatherIcon[std::clamp(weather, 0, 5)];
    cx.frame_ov[{kTocStage, 3u}] = static_cast<uint32_t>(stage);
    kit.walk(cx, kTocStage, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    InfoText::put(kit, cx, kTocStage, 0, 0.0, 0.0, InfoText::message(kit, kMsgStage, {stage + 1}), InfoText::font_of(kit, kTocStage, 0));
}

void TourArt::ranking(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Tour& v, const Ranking& rank, const game::CarStats& stats) {
    if (v.stage == 0) cx.ov[{kTocRank, 0x78u}][kPropAlpha] = 0.0;
    kit.walk(cx, kTocRank, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    garage::TestRunArt::Boxes boxes;
    garage::TestRunArt::collect_boxes(kit, kTocRank, -1, 0.0, 0.0, boxes);
    const auto put = [&](uint32_t part, const InfoText::Glyphs& g) {
        const auto it = boxes.find(part);
        if (it == boxes.end()) return;
        const home::HomeArt::Box b = kit.box(kTocRank, part);
        InfoText::put(kit, cx, kTocRank, part, it->second.first - b.x, it->second.second - b.y, g,
                      part >= 0x73 ? InfoText::kNarrow : InfoText::font_of(kit, kTocRank, part));
    };
    const auto msg = [&](uint32_t mid, int bank = 0, const std::vector<garage::TextArg>& args = {}) { return InfoText::message(kit, mid, args, bank); };
    const auto time = [&](uint32_t mid, int64_t ms, int bank = 0) {
        return msg(mid, bank, {static_cast<int>(ms / 60000), static_cast<int>(ms / 1000 % 60), static_cast<int>(ms % 1000)});
    };
    const auto pair = [&](uint32_t a, uint32_t b) {
        InfoText::Glyphs g = msg(a, 1);
        for (uint32_t c : InfoText::ascii(" ", 1)) g.push_back(c);
        for (uint32_t c : msg(b, 1)) g.push_back(c);
        return g;
    };
    const uint32_t car = static_cast<uint32_t>(v.car());
    put(0x72, msg(kMsgGroup + static_cast<uint32_t>(v.group), 1));
    put(0x73, msg(static_cast<uint32_t>(stats.maker_msg)));
    put(0x74, msg(0x142 + car, 4));
    put(0x75, msg(0x16 + car));
    put(0, msg(kMsgTime, 1));
    put(2, pair(kMsgLoss, kMsgTime));
    put(4, pair(kMsgTotal, kMsgTime));
    put(7, msg(kMsgTotalPoints, 1));
    const int64_t total = rank.time + rank.loss;
    const bool any = rank.stages > 0;
    put(1, any ? time(kMsgClock, rank.time) : msg(kMsgNoTime));
    put(3, any ? time(kMsgClock, rank.loss) : msg(kMsgNoTime));
    put(5, any ? time(kMsgClock, total) : msg(kMsgNoTime));
    put(8, any ? msg(kMsgPoints, 0, {rank.points}) : msg(kMsgNoPoints, 0, {4}));
    if (!any || rank.leading) {
        put(6, msg(kMsgNoTime, any ? 4 : 0));
        put(9, msg(kMsgNoPoints, 0, {4}));
    } else {
        const int64_t d = total - rank.lead_time;
        put(6, d > 0 ? time(kMsgBehind, d, 4) : d < 0 ? time(kMsgAhead, -d, 4) : time(kMsgEven, 0, 4));
        put(9, msg(kMsgPoints, 0, {rank.points - rank.lead_points}));
    }
    for (int i = 0; i < static_cast<int>(rank.got.size()); ++i) {
        const uint32_t part = 0x22 - static_cast<uint32_t>(i) * 2;
        put(part, msg(kMsgStage, i == rank.stages - 1 ? 3 : 5, {i + 1}));
        put(part + 1, i < rank.stages ? msg(kMsgPoints, 0, {rank.got[static_cast<size_t>(i)]}) : msg(kMsgNoPoints, 0, {4}));
    }
}

void TourArt::draw(const home::HomeArt& kit, int64_t L, const Tour& v, int weather, const game::DealerData& data, const dayshop::SeqLens& lens,
                   const game::CarStats& stats, const Ranking& rank, const GpuTexture& fb, std::vector<GsDraw>& out) {
    using Page = Tour::Page;
    using dayshop::DayShopArt;
    const int64_t black = v.leave >= 0 ? v.leave : v.fade;
    const int64_t gone = black >= 0 ? std::max<int64_t>(L - black, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.car_pkid = 19305;
    cx.fb = &fb;
    cx.out = &out;
    const bool out_now = v.out >= 0 && L > v.out;
    const bool open = L > v.page_from + v.length_in() && v.out < 0 && gone == 0;
    const int64_t in = v.still ? kOver : L - v.page_from + 1;
    const auto blink = [&](uint32_t pk, uint32_t first, int n, int at) {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqBlink);
        const double a = sq.value(0, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
        for (int i = 0; i < n; ++i) cx.ov[{pk, first + static_cast<uint32_t>(i)}][kPropAlpha] = open && i == at ? a : 0.0;
    };
    const auto put = [&](uint32_t pk, uint32_t part, uint32_t mid, const std::vector<garage::TextArg>& args = {}) {
        InfoText::put(kit, cx, pk, part, 0.0, 0.0, InfoText::message(kit, mid, args), InfoText::font_of(kit, pk, part));
    };
    uint32_t help = 0;
    if (v.page == Page::kGroup) {
        const int64_t since = L - v.first;
        kit.play_seq(cx, kTocBack, kSeqBackIn, since, false, true);
        kit.play_seq(cx, kTocBack, kSeqBack, since - 1, true, true);
        kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.play_seq(cx, kTocIcons, kSeqIconsIn, in, false, true);
        blink(kTocIcons, kIconHighlights, Tour::kGroups + 1, v.group);
        kit.walk(cx, kTocIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (L > v.page_from + v.length_in()) put(kTocIcons, kIconLabel, v.group == Tour::kGroups ? kMsgExit : kMsgGroup + static_cast<uint32_t>(v.group));
        help = kMsgHelpGroup + static_cast<uint32_t>(v.group);
    } else if (v.page == Page::kRanking) {
        kit.walk(cx, kTocRankBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        ranking(kit, cx, v, rank, stats);
        stage_head(kit, cx, v.stage, weather);
    } else {
        DayShopArt::draw_name(kit, cx, v.car(), std::max<int64_t>(L - v.name_from, 0));
        if (v.page == Page::kCar) DayShopArt::draw_car_list(kit, cx, L, v.cursor, static_cast<int>(v.cars.size()), v.page_from, v.out, v.blink, true);
        if (v.page == Page::kColour) DayShopArt::draw_colours(kit, cx, L, v.page_from, v.out, v.blink, v.car(), v.colour, v.colours, v.colour_win, data, lens);
        const bool menu = v.page == Page::kMenu || v.asking();
        if (menu) {
            const bool over = v.asking() || (out_now && (v.next == Page::kShift || v.next == Page::kEnd));
            kit.play_seq(cx, kTocMenu, out_now && !over ? kSeqMenuOut : kSeqMenuIn, over ? kOver : out_now ? L - v.out - 1 : in - Tour::kMenuWait, false, true);
            blink(kTocMenu, kMenuHighlights, Tour::kItems, v.page == Page::kMenu ? v.item : -1);
            kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            if (over || out_now || L > v.page_from + v.length_in()) put(kTocMenu, kMenuLabel, kMsgItem + static_cast<uint32_t>(v.item));
        }
        cx.car_index = -1;
        kit.car_block(cx, &stats, false);
        cx.frame_ov[{kTocGroup, 0u}] = static_cast<uint32_t>(v.group);
        kit.walk(cx, kTocGroup, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (menu) {
            stage_head(kit, cx, v.stage, weather);
        }
        help = v.page == Page::kCar ? kMsgHelpCar : v.page == Page::kColour ? kMsgHelpColour : kMsgHelpItem + static_cast<uint32_t>(v.item);
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off
    if (help != 0) garage::InfoArt::help_line(kit, cx, help);
    else kit.help_panel(cx, home::HomeArt::HelpBar::kClosed);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (v.asking()) {
        DayShopArt::draw_ask_panel(kit, cx, L, v.page_from, out_now ? v.out : -1, v.blink, v.leave, v.ask, lens,
                                   v.page == Page::kShift ? kMsgShift : v.page == Page::kEnd ? kMsgEnd : kMsgSave, {}, v.page != Page::kShift || v.manual_ok);
    }
    const int64_t c = L - v.first + 1;
    if (c < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

}  // namespace tour
