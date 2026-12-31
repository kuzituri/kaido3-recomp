#include "scenes/tour_art.h"

#include <cmath>

#include "formats/toc.h"
#include "scenes/day_shop_art.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"

namespace tour {
namespace {

using garage::InfoText;

constexpr uint32_t kTocHelp = 19241, kTocIcons = 19544, kTocBack = 19545, kTocCar = 19546, kTocGroup = 19547, kTocMenu = 19548, kTocStage = 19733;
constexpr int kSeqBlink = 0, kSeqIconsIn = 0x1DF, kSeqBackIn = 0x1E1, kSeqBack = 0x1E2, kSeqMenuIn = 0x1E3, kSeqMenuOut = 0x1E4;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int64_t kOver = 1000;
constexpr uint32_t kIconLabel = 17, kIconHighlights = 7, kMenuLabel = 20, kMenuHighlights = 8;
constexpr uint32_t kMsgGroup = 0x26E, kMsgExit = 0xA7F, kMsgHelpGroup = 0xA80, kMsgItem = 0xA85, kMsgHelpItem = 0xA8B, kMsgStage = 0xA94, kMsgHelpCar = 0x3BF, kMsgHelpColour = 0x3CD,
                   kMsgShift = 0x343, kMsgEnd = 0xA91, kMsgSave = 0xA01;

}  // namespace

bool TourArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocIcons, kTocBack, kTocCar, kTocGroup, kTocMenu, kTocStage}) {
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

void TourArt::draw(const home::HomeArt& kit, int64_t L, const Tour& v, int weather, const game::DealerData& data, const dayshop::SeqLens& lens,
                   const game::CarStats& stats, const GpuTexture& fb, std::vector<GsDraw>& out) {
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
            constexpr uint32_t kWeatherIcon[6] = {0x0C, 0x0D, 0x0E, 0x0B, 0x10, 0x0F};
            cx.frame_ov[{kTocStage, 1u}] = kWeatherIcon[std::clamp(weather, 0, 5)];
            cx.frame_ov[{kTocStage, 3u}] = static_cast<uint32_t>(v.stage);
            kit.walk(cx, kTocStage, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
            put(kTocStage, 0, kMsgStage, {v.stage + 1});
        }
        help = v.page == Page::kCar ? kMsgHelpCar : v.page == Page::kColour ? kMsgHelpColour : kMsgHelpItem + static_cast<uint32_t>(v.item);
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off
    garage::InfoArt::help_line(kit, cx, help);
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
