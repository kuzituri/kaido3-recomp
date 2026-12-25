#include "scenes/parts_art.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "game/part_change.h"
#include "scenes/car_pages_art.h"
#include "scenes/day_shop_art.h"
#include "scenes/test_run_art.h"

namespace partslib {
namespace {

using garage::CarPagesArt;
using garage::InfoText;
using garage::TextArg;
using garage::TestRunArt;
using Glyphs = InfoText::Glyphs;

// Packages
constexpr uint32_t kTocNotice = 19306;
constexpr uint32_t kTocAsk = 19307;
constexpr uint32_t kTocCarGarage = 19305;

constexpr uint32_t kTocEqTitle = 19569, kTocEqIcons = 19338;
constexpr uint32_t kTocToTitle = 19576, kTocToIcons = 19577;

constexpr uint32_t kTocFrameList = 19352;
constexpr uint32_t kTocFrameDress = 19368;
constexpr uint32_t kTocFrameWheel = 19584;
constexpr uint32_t kTocListTitle = 19571;
constexpr uint32_t kTocListSubTitle = 19572;
constexpr uint32_t kTocPartPic = 19353;
constexpr uint32_t kTocTyreBar = 19366;
constexpr uint32_t kTocWheelBar = 19370;

constexpr uint32_t kTocList19570 = 19570;
constexpr uint32_t kTocList19361 = 19361;
constexpr uint32_t kTocList19367 = 19367;
constexpr uint32_t kTocList19359 = 19359;
constexpr uint32_t kTocList19372 = 19372;

constexpr uint32_t kTocHelpEngine = 19349;
constexpr uint32_t kTocHelpTurbo = 19348;

constexpr uint32_t kPagePkgEq[8] = {19339, 19341, 19342, 19343, 19344, 19611, 19346, 19347};
constexpr uint32_t kPagePkgTo[8] = {19339, 19341, 19342, 19343, 19344, 19611, 19612, 19347};
constexpr uint32_t kPageLight[8] = {0x24, 0x3D, 0x24, 0x3C, 0x18, 0x22, 0x2E, 0x4A};
constexpr int kPageSeqIn[8] = {0x50, 0x54, 0x56, 0x57, 0x58, 0x283, 0x5A, 0x5B};

// Sequences
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B;
constexpr int kSeqNoticeIn = 0x8, kSeqNoticeOut = 0x9;
constexpr int kSeqAskIn = 0xA, kSeqAskOut = 0xB;
constexpr int kSeqEqTitleIn = 0x218, kSeqEqTitleLoop = 0x219, kSeqEqIconsIn = 0x43;
constexpr int kSeqToTitleIn = 0x221, kSeqToTitleLoop = 0x222, kSeqToIconsIn = 0x223;
constexpr int kSeqDressDown = 0x253, kSeqDressUp = 0x252;

constexpr int kSeqHelpPicIn = 0x47, kSeqHelpPicOut = 0x48, kSeqHelpEnginePicOut = 0x4D, kSeqHelpTurn = 0x297;

constexpr int kSeqListTitleIn = 0x251, kSeqPartPicIn = 0x255, kSeqTyreBarIn = 0x25A, kSeqWheelBarIn = 0x261;
constexpr int kSeqSubTitleIn = 0x21A, kSeqSubTitleOut = 0x21B;
constexpr int kSeq19570In = 0x24D, kSeq19570Out = 0x24E, kSeq19570Down = 0x250, kSeq19570Up = 0x24F;
constexpr int kSeq19367In = 0x25D, kSeq19367Out = 0x25E, kSeq19367Down = 0x25F, kSeq19367Up = 0x260;
constexpr int kSeq19361In = 0x268, kSeq19361Out = 0x269;
constexpr int kSeq19359In = 0x262, kSeq19359Out = 0x263, kSeq19359Next = 0x264, kSeq19359Prev = 0x265;
constexpr int kSeq19372In = 0x266, kSeq19372Out = 0x267;

// Node properties
constexpr int kPropAlpha = 15, kPropY = 3;

// Common messages
constexpr uint32_t kMsgYes = 0x2C7, kMsgNo = 0x2C8;
constexpr uint32_t kMsgSpace = 0x32E, kMsgLineBreak = 0x401;
constexpr uint32_t kMsgConfirm = 0x3F6, kMsgDone = 0x3F7;
constexpr uint32_t kMsgKindBase = 0x966;
constexpr uint32_t kMsgCatNameBase = 0xD4E;
constexpr uint32_t kMsgSideBase = 0x31B;   // BOTH / FRONT / REAR
constexpr uint32_t kMsgNormal = 0x98E;
constexpr uint32_t kMsgCannotFit = 0xDEE;
constexpr uint32_t kMsgTypeN = 0xE06;
constexpr uint32_t kMsgTurboWarn = 0xE12, kMsgTurboLow = 0xE13;
constexpr uint32_t kMsgToWarn = 0xE0C, kMsgToAsk = 0xE0D, kMsgToDone = 0xE0E;
constexpr uint32_t kMsgToAllAsk = 0xE0F, kMsgToAllDone = 0xE10;
constexpr uint32_t kMsgToEmpty = 0xDE4;
constexpr uint32_t kMsgCarNameBase = 0x16;
constexpr uint32_t kNoticeText = 17;
constexpr int kLatin = 2;
constexpr int kDimAlpha = 38;   // 0.3 * 128
constexpr int kLabelBank = 4;   // the labels of the rows are blue
constexpr uint32_t kEqScreenName = 27, kEqScreenNameFrame = 0;   // 19338: EQUIPMENT instead of PARTS SHOP

Glyphs concat(Glyphs a, const Glyphs& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Glyphs blue(Glyphs g) {
    for (uint32_t& c : g) c = (c & 0xFFFFu) | (static_cast<uint32_t>(kLabelBank) << 16);
    return g;
}

// Helper for computing visible row index during scrolling.
int part_picture_index(const Parts& v, int row_cat) {
    return PartsArt::part_pic_index(v.cat, v.row, row_cat, v.rec.data());
}

// Simple cache so game::car_stats does not reload TOC 2870 on every frame.
struct StatsCache {
    bool valid = false;
    uint32_t car_id = 0;
    int part_id = -1;
    int opt[3] = {0, 0, 0};
    std::array<uint8_t, game::kSaveCarBytes> rec = {};
    game::CarStats stats;
};

const game::CarStats* hovered_car_stats(const Parts& v, const PartsData& data, int part_id) {
    if (!data.valid) return nullptr;
    return PartsArt::preview_car_stats(data.game, v.car_id(), v.rec.data(), part_id, v.opt_cursor, data.parts);
}

Glyphs offset_text(const home::HomeArt& kit, int k) {   // FUN_00319020
    return k == 0 ? InfoText::message(kit, 0x371u) : InfoText::message(kit, 0x965u, {k});
}
Glyphs offset_choice(const home::HomeArt& kit, int k) {
    const Glyphs sp = InfoText::message(kit, kMsgSpace);
    if (k == 0) return concat(concat(InfoText::message(kit, 0x391u), sp), InfoText::message(kit, 0x963u));
    return concat(concat(InfoText::message(kit, 0x965u, {k}), sp), InfoText::message(kit, 0x964u));
}

Glyphs option_row_text(const home::HomeArt& kit, const Parts& v, int idx) {
    const int rc = v.active_part_cat();
    const Parts::Page page = Parts::is_dialog(v.page) ? v.under : v.page;
    if (page == Parts::Page::kMufflerTip) {
        return InfoText::message(kit, kMsgTypeN, {idx + 1});
    }
    if (page == Parts::Page::kWheelSide) {
        return InfoText::message(kit, kMsgSideBase + static_cast<uint32_t>(idx));
    }
    if (page == Parts::Page::kWheelOffset) {
        return offset_choice(kit, idx);
    }
    if (page == Parts::Page::kOptionList && v.cat == 5) {
        return InfoText::message(kit, kMsgKindBase + 0x19u + static_cast<uint32_t>(idx));
    }
    if (page == Parts::Page::kColorList && rc == 0x15) {
        return InfoText::message(kit, 0x9B5u + static_cast<uint32_t>(idx));
    }
    if (page == Parts::Page::kColorList && rc == 0x25) {
        return InfoText::message(kit, 0x9B9u + static_cast<uint32_t>(idx));
    }
    const std::string s = std::to_string(idx + 1);
    return InfoText::ascii(s.c_str(), s.size());
}

Glyphs part_value_for_list(const home::HomeArt& kit, const PartsData& data, const game::Part& p) {
    return PartsArt::part_value_for_list(kit, data.parts, p);
}

}  // namespace

int PartsArt::entry_at(int c, int lines, int top, int prev, bool moving) {
    if (!moving) return c < lines ? top + c : -1;
    return top < prev && c == lines ? top : prev + c;
}

int PartsArt::part_pic_index(int cat, int row, int row_cat, const uint8_t* rec) {
    if (cat == 0) return row + (rec && rec[0x0A] == 3 ? 6 : 3);
    if (cat == 5) return 14;
    switch (row_cat) {
    case 5: return 17;
    case 6: return 9;
    case 7: return 16;
    case 8: return 0;
    case 0xC: return 2;
    case 0xD: return 12;
    case 0xE: return 15;
    case 0xF: return 1;
    case 0x10: return 10;
    case 0x14: return 13;
    case 0x16: return 11;
    case 0x17: return 18;
    default: return -1;
    }
}

void PartsArt::draw_part_picture(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int cat, int row, int row_cat,
                                 const uint8_t* rec, int64_t from) {
    const int pic = part_pic_index(cat, row, row_cat, rec);
    if (pic < 0) return;
    kit.play_seq(cx, kTocPartPic, kSeqPartPicIn, cx.L - from, false, true);
    cx.frame_ov[{kTocPartPic, 0u}] = static_cast<uint32_t>(pic);
    kit.walk(cx, kTocPartPic, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

const game::CarStats* PartsArt::preview_car_stats(const IFileSource* game, uint32_t car_id, const uint8_t* rec,
                                                  int part_id, const int opt[3], const game::PartList& parts) {
    static StatsCache cache;
    if (!game || !rec || part_id < 0) return nullptr;
    const int o0 = opt ? opt[0] : 0;
    const int o1 = opt ? opt[1] : 0;
    const int o2 = opt ? opt[2] : 0;
    std::array<uint8_t, game::kSaveCarBytes> cur{};
    std::copy_n(rec, cur.size(), cur.begin());
    if (cache.valid && cache.car_id == car_id && cache.part_id == part_id &&
        cache.opt[0] == o0 && cache.opt[1] == o1 && cache.opt[2] == o2 &&
        cache.rec == cur) {
        return &cache.stats;
    }
    std::array<uint8_t, game::kSaveCarBytes> tmp = cur;
    const game::Part p = parts.part(part_id);
    if (p.cat != 0) {
        parts.fit(tmp.data(), p);
    }
    game::CarStats st;
    std::string err;
    if (!game::car_stats(*game, car_id, tmp.data(), st, err)) return nullptr;
    cache.valid = true;
    cache.car_id = car_id;
    cache.part_id = part_id;
    cache.opt[0] = o0;
    cache.opt[1] = o1;
    cache.opt[2] = o2;
    cache.rec = cur;
    cache.stats = st;
    return &cache.stats;
}

Glyphs PartsArt::part_value_for_list(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p) {
    if (p.cat >= 1 && p.cat <= 3) return CarPagesArt::engine_part_value(kit, parts, p.cat, p.maker, p.level);
    if (p.cat >= 6 && p.cat <= 8) return CarPagesArt::turbo_part_value(kit, parts, p.cat, p.maker, p.level);
    return CarPagesArt::part_value(kit, parts, p);
}

Glyphs PartsArt::full_part_name(const home::HomeArt& kit, const Parts& v, const PartsData& data) {
    if (!data.valid) return {};
    if (v.page == Parts::Page::kTakeOffConfirm || v.page == Parts::Page::kTakeOffDone || v.page == Parts::Page::kTakeOffWarn) {
        if (v.take_off_all_flag) return InfoText::message(kit, kMsgCarNameBase + v.car_id());
        if (v.page == Parts::Page::kTakeOffWarn) {
            return InfoText::message(kit, kMsgKindBase + static_cast<uint32_t>(v.take_off_cat));
        }
        const int id = game::installed_id(data.parts, v.rec.data(), v.take_off_cat, v.side);
        if (id >= 0) return CarPagesArt::part_name(kit, data.parts, data.parts.part(id));
        return InfoText::message(kit, kMsgKindBase + static_cast<uint32_t>(v.take_off_cat));
    }
    if (v.selected_part >= 0) {
        return CarPagesArt::part_name(kit, data.parts, data.parts.part(v.selected_part));
    }
    return {};
}

void PartsArt::icon_and_row_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data,
                                 bool on_rows, bool under_dlg) {
    const int64_t L = cx.L;
    const bool is_to = v.entry == 2;
    const uint32_t t_pkg = is_to ? kTocToTitle : kTocEqTitle;
    const uint32_t i_pkg = is_to ? kTocToIcons : kTocEqIcons;
    const int t_in = is_to ? kSeqToTitleIn : kSeqEqTitleIn;
    const int t_loop = is_to ? kSeqToTitleLoop : kSeqEqTitleLoop;
    const int i_in = is_to ? kSeqToIconsIn : kSeqEqIconsIn;

    const int64_t bt = L - v.back_from;
    const bool name_shown = L >= v.back_from + v.icon_page_len(data) || v.icon_move_from >= 0;
    kit.play_seq(cx, t_pkg, t_in, bt, false, true);
    kit.play_seq(cx, t_pkg, t_loop, bt, true, true);
    kit.walk(cx, t_pkg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // The page comes between the title and the icons: its big letter lies under the name bar and the icon band.
    if (!(is_to && v.cat == 8)) {
        category_subpage(kit, cx, v, data, on_rows, under_dlg);
    }

    kit.play_seq(cx, i_pkg, i_in, bt, false, true);
    if (!is_to) cx.frame_ov[{i_pkg, kEqScreenName}] = kEqScreenNameFrame;
    const uint32_t mask_group = is_to ? 0x20u : 0x1Du;
    const uint32_t light_group = is_to ? 0x21u : 0x1Eu;
    const uint32_t name_box = is_to ? 0x1Du : 0x1Au;

    const uint32_t mask = on_rows ? (1u << v.cat) : v.cats_enabled;
    mask_children(kit, cx, i_pkg, mask_group, mask);

    const bool icon_steady = !on_rows && !under_dlg && L >= v.back_from + v.icon_page_len(data);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    light_children(kit, cx, i_pkg, light_group, (on_rows || under_dlg) ? -1 : v.cat, icon_steady || v.icon_move_from >= 0 ? bl : 0.0);

    kit.walk(cx, i_pkg, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Category name text changes immediately on LEFT/RIGHT.
    if (name_shown) {
        put_msg(kit, cx, i_pkg, name_box, kMsgCatNameBase + static_cast<uint32_t>(std::clamp(v.cat, 0, 8)));
    }
}

void PartsArt::draw_category_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CategoryPageParams& p) {
    const int64_t L = cx.L;
    const bool is_to = p.is_to;
    const int ci = std::clamp(p.cat, 0, 7);
    const uint32_t pk = p.pk;
    const int seq_in = p.seq_in;
    const int64_t pt = L - p.page_from;
    const int64_t text_ready = p.text_ready;
    const bool on_rows = p.on_rows;
    const bool under_dlg = p.under_dlg;

    kit.play_seq(cx, pk, seq_in, pt, false, true);

    // Slot 3 "R1 HELP" label on ENGINE (19339) and TURBO (19341) when on rows (not from help).
    if (!is_to && (ci == 0 || ci == 1)) {
        const uint32_t r1_part = ci == 0 ? 0x26u : 0x3Cu;
        if (on_rows && p.r1_from >= 0) {
            kit.play_seq(cx, pk, ci == 0 ? 0x51 : 0x55, L - p.r1_from, false, true);
        } else if (!on_rows) {
            cx.ov[{pk, r1_part}][kPropAlpha] = 0.0;
        }
    }

    // Dress-up scroll (19347) and up/down arrows (0 / 1).
    const bool dress_scroll = ci == 7 && p.dress_scrolling;
    if (dress_scroll) {
        kit.play_seq(cx, pk, p.row_scroll_dir > 0 ? kSeqDressDown : kSeqDressUp, L - p.row_scroll_from, false, true);
    }
    const bool show_texts = L >= text_ready;
    const int total_rows = p.total_rows;
    if (ci == 7) {
        const double abl = blink(kit, kSeqArrows, 2, L - p.arrow_from);
        cx.ov[{pk, 0u}][kPropAlpha] = (on_rows && !under_dlg && show_texts && p.row_top > 0) ? abl : 0.0;
        cx.ov[{pk, 1u}][kPropAlpha] = (on_rows && !under_dlg && show_texts && p.row_top + kDressVisible < total_rows) ? abl : 0.0;
    }

    // Engine / Turbo set badges (CRITICAL !! / GOOD): result 2 -> id 8, 1 -> id 9, else hidden.
    if ((ci == 0 || ci == 1) && p.rec != nullptr) {
        const int match = game::parts_match(p.rec, ci == 1);
        const uint32_t badge_obj = ci == 0 ? 0x28u : 0x40u;
        if (match == 0 || !show_texts) cx.ov[{pk, badge_obj}][kPropAlpha] = 0.0;
        else cx.frame_ov[{pk, badge_obj}] = match == 2 ? 8u : 9u;
    }

    // Row light (only on row page, allowed on dimmed rows).
    const int active_row = (on_rows && !under_dlg && show_texts) ? (ci == 7 ? p.row - p.row_top : p.row) : -1;
    light_children(kit, cx, pk, kPageLight[ci], active_row, blink(kit, kSeqBlink, 0, L - p.blink_from));

    if (ci == 1 && !p.shop_mode) {
        hide_child(kit, cx, pk, 62u, 4);   // the page has a fifth plate that TURBO TUNE in PARTS LIBRARY does not use
    } else if (ci == 1 && p.shop_mode) {
        // Object 0x3B alpha 1.0 when bolt-on turbo can be removed, 0.3 otherwise (parts_shop.md 8.1).
        cx.ov[{pk, 0x3Bu}][kPropAlpha] = p.bolt_on_turbo ? 1.0 : 0.3;
    }
    if (ci == 7) {
        for (int k = 0; k <= kDressVisible; ++k) {
            const int idx = entry_at(k, kDressVisible, p.row_top, p.row_prev_top, dress_scroll);
            if (idx < 0 || idx >= total_rows) hide_child(kit, cx, pk, 75u, k);
        }
    }

    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!show_texts || !p.valid || !p.rec || !p.parts) return;

    const uint8_t* r = p.rec;
    const game::PartList& parts = *p.parts;
    const auto row_alpha = [&](int idx) {
        return ((p.rows_enabled >> idx) & 1u) != 0 ? 128 : kDimAlpha;
    };

    const auto side_label = [&](uint32_t side) {   // FRONT TIRE, REAR WHEEL
        const Glyphs kind = InfoText::message(kit, kMsgKindBase + (ci == 5 ? 0x18u : 0x27u));
        return blue(concat(concat(InfoText::message(kit, kMsgSideBase + side), InfoText::message(kit, kMsgSpace)), kind));
    };

    if (ci == 0) {
        for (int k = 0; k < 3; ++k) {
            const uint32_t u = static_cast<uint32_t>(k);
            put_glyphs(kit, cx, pk, 2u * u, blue(concat(CarPagesArt::engine_prefix(kit, r[0x0A]), InfoText::message(kit, 0x967u + u))), row_alpha(k));
            put_glyphs(kit, cx, pk, 2u * u + 1u, CarPagesArt::engine_part_value(kit, parts, 1 + k, r[0x0C + 2 * k], r[0x0B + 2 * k]));
        }
    } else if (ci == 1) {
        for (int k = 0; k < 4; ++k) {
            const uint32_t u = static_cast<uint32_t>(k);
            put_msg(kit, cx, pk, 2u * u, 0x96Bu + u, {}, kLabelBank, row_alpha(k));
            const Glyphs val = k == 0 ? CarPagesArt::part_level(kit, 5, r[0x12])
                                      : CarPagesArt::turbo_part_value(kit, parts, 5 + k, r[0x12 + 2 * k], r[0x11 + 2 * k]);
            put_glyphs(kit, cx, pk, 2u * u + 1u, val);
        }
        if (p.shop_mode) {
            // Row 4: TAKE AWAY TURBO (box 8 = 0xD67 label, box 9 = 150 cost; alpha 1.0 bolt-on / 0.3).
            const int a4 = p.bolt_on_turbo ? 128 : kDimAlpha;
            put_msg(kit, cx, pk, 8u, 0xD67u, {}, kLabelBank, a4);
            const size_t from = cx.out->size();
            dayshop::DayShopArt::put_price_box(kit, cx, pk, 9u, p.turbo_remove_k);
            if (a4 != 128) {
                for (size_t i = from; i < cx.out->size(); ++i) {
                    for (GsVtx& vtx : (*cx.out)[i].verts) vtx.a = static_cast<int32_t>(std::floor(vtx.a * 0.3 + 0.5));
                }
            }
        }
    } else if (ci == 2) {
        put_glyphs(kit, cx, pk, 0u, blue(concat(CarPagesArt::engine_prefix(kit, r[0x19]), InfoText::message(kit, 0x96Fu))), row_alpha(0));
        put_glyphs(kit, cx, pk, 1u, CarPagesArt::muffler_value(kit, parts, r[0x1A], r[0x1B]));
        put_msg(kit, cx, pk, 2u, 0x972u, {}, kLabelBank, row_alpha(1));
        put_glyphs(kit, cx, pk, 3u, CarPagesArt::part_level(kit, 0x0C, r[0x1E]));
        put_msg(kit, cx, pk, 4u, 0x973u, {}, kLabelBank, row_alpha(2));
        put_glyphs(kit, cx, pk, 5u, CarPagesArt::part_level(kit, 0x0D, r[0x1F]));
    } else if (ci == 3) {
        static constexpr uint32_t kLbls[5] = {0x974u, 0x975u, 0x976u, 0x97Au, 0x97Bu};
        const Glyphs vals[5] = {
            CarPagesArt::part_level(kit, 0x0E, r[0x20]),
            CarPagesArt::part_level(kit, 0x0F, r[0x21]),
            CarPagesArt::lsd_value(kit, parts, r[0x22], r[0x23]),
            CarPagesArt::part_level(kit, 0x14, r[0x24]),
            CarPagesArt::part_level(kit, 0x15, r[0x25]),
        };
        for (int k = 0; k < 5; ++k) {
            const uint32_t u = static_cast<uint32_t>(k);
            put_msg(kit, cx, pk, 2u * u, kLbls[k], {}, kLabelBank, row_alpha(k));
            put_glyphs(kit, cx, pk, 2u * u + 1u, vals[k]);
        }
    } else if (ci == 4) {
        put_msg(kit, cx, pk, 0u, 0x97Cu, {}, kLabelBank, row_alpha(0));
        put_glyphs(kit, cx, pk, 1u, CarPagesArt::part_level(kit, 0x16, r[0x27]));
        put_msg(kit, cx, pk, 2u, 0x97Du, {}, kLabelBank, row_alpha(1));
        put_glyphs(kit, cx, pk, 3u, CarPagesArt::part_level(kit, 0x17, r[0x28]));
    } else if (ci == 5) {
        put_glyphs(kit, cx, pk, 0u, side_label(0u), row_alpha(0));
        put_glyphs(kit, cx, pk, 1u, side_label(1u), row_alpha(1));
        put_glyphs(kit, cx, pk, 2u, CarPagesArt::tyre_value(kit, parts, r[0x29], r[0x2A]));
        put_glyphs(kit, cx, pk, 3u, side_label(2u), row_alpha(2));
        put_glyphs(kit, cx, pk, 4u, CarPagesArt::tyre_value(kit, parts, r[0x2D], r[0x2E]));
    } else if (ci == 6) {
        if (!is_to) {
            put_glyphs(kit, cx, pk, 0u, side_label(1u));
            put_glyphs(kit, cx, pk, 1u, CarPagesArt::wheel_value(kit, parts, r[0x2B]));
            put_glyphs(kit, cx, pk, 2u, offset_text(kit, r[0x2C]));
            put_glyphs(kit, cx, pk, 3u, side_label(2u));
            put_glyphs(kit, cx, pk, 4u, CarPagesArt::wheel_value(kit, parts, r[0x2F]));
            put_glyphs(kit, cx, pk, 5u, offset_text(kit, r[0x30]));
        } else {
            put_glyphs(kit, cx, pk, 0u, side_label(0u), row_alpha(0));
            put_glyphs(kit, cx, pk, 1u, side_label(1u), row_alpha(1));
            put_glyphs(kit, cx, pk, 2u, CarPagesArt::wheel_value(kit, parts, r[0x2B]));
            put_glyphs(kit, cx, pk, 3u, offset_text(kit, r[0x2C]));
            put_glyphs(kit, cx, pk, 4u, side_label(2u), row_alpha(2));
            put_glyphs(kit, cx, pk, 5u, CarPagesArt::wheel_value(kit, parts, r[0x2F]));
            put_glyphs(kit, cx, pk, 6u, offset_text(kit, r[0x30]));
        }
    } else if (ci == 7) {
        static constexpr uint8_t kDressEqOff[8] = {0x31, 0x32, 0x33, 0x34, 0x35, 0x37, 0x39, 0x3D};
        static constexpr uint8_t kDressToOff[10] = {0x31, 0x32, 0x33, 0x34, 0x35, 0x37, 0x38, 0x39, 0x3D, 0x3F};
        for (int k = 0; k <= kDressVisible; ++k) {
            const int idx = entry_at(k, kDressVisible, p.row_top, p.row_prev_top, dress_scroll);
            if (idx < 0 || idx >= total_rows) continue;
            const int c = Parts::row_to_cat(p.entry_mode, 7, idx);
            const uint8_t off = (is_to || p.entry_mode == 2) ? kDressToOff[idx] : kDressEqOff[idx];
            const uint32_t u = static_cast<uint32_t>(k);
            put_msg(kit, cx, pk, 2u + 2u * u, kMsgKindBase + static_cast<uint32_t>(c), {}, kLabelBank, row_alpha(idx));
            put_glyphs(kit, cx, pk, 3u + 2u * u, CarPagesArt::part_level(kit, c, r[off]));
        }
    }
}

void PartsArt::category_subpage(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data,
                                bool on_rows, bool under_dlg) {
    const int64_t L = cx.L;
    const bool is_to = v.entry == 2;
    const int ci = std::clamp(v.cat, 0, 7);
    CategoryPageParams p;
    p.cat = ci;
    p.pk = is_to ? kPagePkgTo[ci] : kPagePkgEq[ci];
    p.seq_in = (is_to && ci == 6) ? 0x284 : kPageSeqIn[ci];
    p.page_from = v.page_from;
    p.text_ready = v.page_from + v.row_text_len(data);
    p.is_to = is_to;
    p.on_rows = on_rows;
    p.under_dlg = under_dlg;
    p.shop_mode = false;
    p.row = v.row;
    p.row_top = v.row_top;
    p.row_prev_top = v.row_prev_top;
    p.row_scroll_dir = v.row_scroll_dir;
    p.row_scroll_from = v.row_scroll_from;
    p.dress_scrolling = ci == 7 && v.dress_scrolling(L, data);
    p.total_rows = Parts::cat_row_count(v.entry, ci);
    p.rows_enabled = v.rows_enabled;
    p.r1_from = v.r1_from;
    p.blink_from = v.blink_from;
    p.arrow_from = v.arrow_from;
    p.rec = v.rec.data();
    p.parts = &data.parts;
    p.valid = data.valid;
    p.entry_mode = v.entry;
    draw_category_page(kit, cx, p);
}

void PartsArt::list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data,
                         bool under_dlg, bool skip_layer15) {
    const int64_t L = cx.L;
    const Parts::Page active = under_dlg ? v.under : v.page;
    const int rc = v.active_part_cat();
    const bool is_wheel = v.cat == 6 || active == Parts::Page::kWheelSide || active == Parts::Page::kWheelList || active == Parts::Page::kWheelOffset;
    const bool is_tyre = v.cat == 5;
    const bool is_dress_only = active == Parts::Page::kDressPreview;

    // 1. Frame (layer-15 parts were already emitted under the 3D when skip_layer15 is set).
    const uint32_t frame_pk = is_wheel ? kTocFrameWheel : is_dress_only ? kTocFrameDress : kTocFrameList;
    if (skip_layer15) cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kSkip15;
    kit.walk(cx, frame_pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (skip_layer15) cx.layer_filter = home::HomeArt::Ctx::LayerFilter::kAll;

    // The texts of the bars come with those of the first list page.
    const bool bar_texts = v.back_from != v.page_from || L >= v.page_from + v.length_in(active, data);

    // 2. Title bar 19571 (and second bar 19572 for tyres in state 7)
    kit.play_seq(cx, kTocListTitle, kSeqListTitleIn, L - v.page_from, false, true);
    kit.walk(cx, kTocListTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (is_tyre && active == Parts::Page::kOptionList) {
        put_msg(kit, cx, kTocListTitle, 3u, kMsgKindBase + 0x18u);
    } else if (is_tyre && active == Parts::Page::kPartList) {
        put_msg(kit, cx, kTocListTitle, 3u, kMsgKindBase + 0x19u + static_cast<uint32_t>(v.tyre_type));
    } else if (active == Parts::Page::kInstallPoint) {
        put_msg(kit, cx, kTocListTitle, 3u, 0xE05u);
    } else if (active == Parts::Page::kOptionList && rc == 0x24) {
        put_msg(kit, cx, kTocListTitle, 3u, 0xE03u);
    } else if (active == Parts::Page::kColorList && rc == 0x24) {
        put_msg(kit, cx, kTocListTitle, 3u, 0xE04u);
    } else {
        Glyphs name = InfoText::message(kit, kMsgKindBase + static_cast<uint32_t>(rc));
        if (rc >= 1 && rc <= 3) name = concat(CarPagesArt::engine_prefix(kit, v.rec[0x0A]), name);
        if (rc == game::PartList::kMuffler) name = concat(CarPagesArt::engine_prefix(kit, v.rec[0x19]), name);
        put_glyphs(kit, cx, kTocListTitle, 3u, name);
    }

    if (is_tyre) {   // the side stands beside the title on both pages
        kit.play_seq(cx, kTocListSubTitle, kSeqSubTitleIn, L - v.back_from, false, true);
        kit.walk(cx, kTocListSubTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (bar_texts) put_msg(kit, cx, kTocListSubTitle, 3u, kMsgSideBase + static_cast<uint32_t>(v.side));
    }

    // 3. Tyre bar 19366 / Wheel bar 19370
    if (is_tyre) {
        kit.play_seq(cx, kTocTyreBar, kSeqTyreBarIn, L - v.back_from, false, true);
        kit.walk(cx, kTocTyreBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (data.valid && bar_texts) {
            const auto tyre = [&](uint32_t box, int type, int level) {   // NORMAL has no type
                if (level != 0) put_msg(kit, cx, kTocTyreBar, box, kMsgKindBase + 0x19u + static_cast<uint32_t>(type));
                put_glyphs(kit, cx, kTocTyreBar, box + 1u, blue(level == 0 ? InfoText::message(kit, kMsgNormal) : CarPagesArt::part_level(kit, 0x19 + type, level)));
            };
            tyre(0u, v.rec[0x29], v.rec[0x2A]);
            tyre(2u, v.rec[0x2D], v.rec[0x2E]);
        }
    } else if (is_wheel) {
        kit.play_seq(cx, kTocWheelBar, kSeqWheelBarIn, L - v.back_from, false, true);
        if (active == Parts::Page::kWheelSide) cx.ov[{kTocWheelBar, 8u}][kPropAlpha] = 0.0;
        kit.walk(cx, kTocWheelBar, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (data.valid && bar_texts) {
            for (uint32_t box = 0; box < 2; ++box) {
                double x = 0.0, y = 0.0;
                origin(kit, cx, kTocWheelBar, box, -1, x, y);
                InfoText::put(kit, cx, kTocWheelBar, box, x, y, CarPagesArt::wheel_value(kit, data.parts, v.rec[box == 0 ? 0x2B : 0x2F]), InfoText::kNarrow);
            }
        }
    }

    // 4. Active list package
    const bool leaving = v.page_out >= 0;
    const int64_t t = L - (leaving ? v.page_out : v.page_from);
    const bool show_texts = !leaving && L >= v.page_from + v.length_in(active, data);
    const bool scrolling = !under_dlg && v.list_scrolling(L, data);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const double abl = under_dlg ? 0.0 : blink(kit, kSeqArrows, 2, L - v.arrow_from);

    if (active == Parts::Page::kDressPreview) {
    } else if (active == Parts::Page::kWheelSide || active == Parts::Page::kWheelOffset) {
        kit.play_seq(cx, kTocList19372, leaving ? kSeq19372Out : kSeq19372In, t, false, true);
        const int cnt = active == Parts::Page::kWheelSide ? 3 : std::clamp(v.wheel_offset_max, 1, 3);
        const int cur = active == Parts::Page::kWheelSide ? v.side : v.opt_cursor[0];
        for (int c = 0; c < 3; ++c) {
            if (c >= cnt) cx.ov[{kTocList19372, 0x15u + static_cast<uint32_t>(c)}][kPropAlpha] = 0.0;
        }
        light_children(kit, cx, kTocList19372, 0x1Bu, (show_texts && !under_dlg) ? cur : -1, bl);
        kit.walk(cx, kTocList19372, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts) {
            for (int c = 0; c < cnt; ++c) {
                put_glyphs(kit, cx, kTocList19372, 0x18u + static_cast<uint32_t>(c), option_row_text(kit, v, c));
            }
        }
    } else if (active == Parts::Page::kWheelList) {
        kit.play_seq(cx, kTocList19359, leaving ? kSeq19359Out : kSeq19359In, t, false, true);
        if (scrolling) kit.play_seq(cx, kTocList19359, v.list_scroll_dir > 0 ? kSeq19359Next : kSeq19359Prev, L - v.list_scroll_from, false, true);
        const int n = static_cast<int>(v.list_ids.size());
        cx.ov[{kTocList19359, 0xBu}][kPropAlpha] = (show_texts && v.list_top > 0) ? abl : 0.0;
        cx.ov[{kTocList19359, 0xCu}][kPropAlpha] = (show_texts && v.list_top + kWheelVisible < n) ? abl : 0.0;
        // Eight pictures, a ninth while the row moves; the light is on the picture of the cursor.
        for (int c = 0; c < 9; ++c) {
            const uint32_t k = static_cast<uint32_t>(c);
            const int idx = entry_at(c, kWheelVisible, v.list_top, v.list_prev_top, scrolling);
            if (idx < 0 || idx >= n) {
                cx.ov[{kTocList19359, 0xDu + k}][kPropAlpha] = cx.ov[{kTocList19359, 0x16u + k}][kPropAlpha] = 0.0;
            } else {
                const int id = v.list_ids[static_cast<size_t>(idx)];
                cx.frame_ov[{kTocList19359, 0xDu + k}] = id == 0x26B ? 0xA9u : static_cast<uint32_t>(std::max(0, id - 0x26C));
            }
            if (c < kWheelVisible) cx.ov[{kTocList19359, k}][kPropAlpha] = show_texts && !under_dlg && v.list_top + c == v.list_cursor ? bl : 0.0;
        }
        const int cur_id = (!v.list_ids.empty() && v.list_cursor < n) ? v.list_ids[static_cast<size_t>(v.list_cursor)] : -1;
        cx.ov[{kTocList19359, 8u}][kPropAlpha] = (show_texts && game::is_installed_side(data.parts, v.rec.data(), game::PartList::kWheel, cur_id, v.side)) ? 1.0 : 0.0;
        cx.ov[{kTocList19359, 9u}][kPropAlpha] = (show_texts && cur_id == game::installed_id(data.parts, v.rec.data(), game::PartList::kWheel, 1)) ? 1.0 : 0.0;
        cx.ov[{kTocList19359, 10u}][kPropAlpha] = (show_texts && cur_id == game::installed_id(data.parts, v.rec.data(), game::PartList::kWheel, 2)) ? 1.0 : 0.0;
        kit.walk(cx, kTocList19359, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts && cur_id >= 0 && data.valid) {
            put_glyphs(kit, cx, kTocList19359, 0x1Fu, CarPagesArt::wheel_value(kit, data.parts, data.parts.part(cur_id).level));
        }
    } else if (Parts::uses_19570(v.cat, rc) && active == Parts::Page::kPartList) {
        kit.play_seq(cx, kTocList19570, leaving ? kSeq19570Out : kSeq19570In, t, false, true);
        if (scrolling) kit.play_seq(cx, kTocList19570, v.list_scroll_dir > 0 ? kSeq19570Down : kSeq19570Up, L - v.list_scroll_from, false, true);
        const int n = static_cast<int>(v.list_ids.size());
        cx.ov[{kTocList19570, 0u}][kPropAlpha] = (show_texts && v.list_top > 0) ? abl : 0.0;
        cx.ov[{kTocList19570, 1u}][kPropAlpha] = (show_texts && v.list_top + kListVisible < n) ? abl : 0.0;
        light_children(kit, cx, kTocList19570, 0x5Au, (show_texts && !under_dlg && n > 0) ? (v.list_cursor - v.list_top) : -1, bl);
        const auto at = [&](int c) { return entry_at(c, kListVisible, v.list_top, v.list_prev_top, scrolling); };
        for (int c = 0; c <= kListVisible; ++c) {
            const int idx = at(c);
            if (idx < 0 || idx >= n) hide_child(kit, cx, kTocList19570, 91u, c);
            const bool fit = show_texts && idx >= 0 && idx < n && game::is_installed_side(data.parts, v.rec.data(), rc, v.list_ids[static_cast<size_t>(idx)], v.side);
            cx.ov[{kTocList19570, 0x14u + static_cast<uint32_t>(c)}][kPropAlpha] = fit ? 1.0 : 0.0;
        }
        kit.walk(cx, kTocList19570, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts && data.valid) {
            for (int c = 0; c <= kListVisible; ++c) {
                const int idx = at(c);
                if (idx < 0 || idx >= n) continue;
                const game::Part p = data.parts.part(v.list_ids[static_cast<size_t>(idx)]);
                if (p.level == 0) {
                    put_msg(kit, cx, kTocList19570, 2u * static_cast<uint32_t>(c) + 3u, kMsgNormal);
                } else {
                    put_glyphs(kit, cx, kTocList19570, 2u * static_cast<uint32_t>(c) + 2u, CarPagesArt::part_maker(kit, p));
                    put_glyphs(kit, cx, kTocList19570, 2u * static_cast<uint32_t>(c) + 3u, CarPagesArt::part_level(kit, p.cat, p.level));
                }
            }
        }
    } else if (rc == 0x24 && (active == Parts::Page::kInstallPoint || active == Parts::Page::kOptionList || active == Parts::Page::kColorList)) {
        kit.play_seq(cx, kTocList19361, leaving ? kSeq19361Out : kSeq19361In, t, false, true);
        const int cnt = v.current_option_count();
        const int cur = active == Parts::Page::kInstallPoint ? v.opt_cursor[1] : active == Parts::Page::kOptionList ? v.opt_cursor[0] : v.opt_cursor[2];
        const int fitted = v.current_option_fitted();
        for (int c = 0; c < 4; ++c) {
            cx.ov[{kTocList19361, static_cast<uint32_t>(c)}][kPropAlpha] = (show_texts && c < cnt && c == fitted) ? 1.0 : 0.0;
            if (c >= cnt) hide_child(kit, cx, kTocList19361, 42u, c);
        }
        light_children(kit, cx, kTocList19361, 0x29u, (show_texts && !under_dlg) ? cur : -1, bl);
        kit.walk(cx, kTocList19361, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts) {
            for (int c = 0; c < cnt && c < 4; ++c) {
                put_glyphs(kit, cx, kTocList19361, 0x24u + static_cast<uint32_t>(c), option_row_text(kit, v, c));
            }
        }
    } else {
        // Generic list 19367
        kit.play_seq(cx, kTocList19367, leaving ? kSeq19367Out : kSeq19367In, t, false, true);
        if (scrolling) kit.play_seq(cx, kTocList19367, v.list_scroll_dir > 0 ? kSeq19367Down : kSeq19367Up, L - v.list_scroll_from, false, true);
        const bool is_part_ids = active == Parts::Page::kPartList || active == Parts::Page::kMufflerList ||
                                 (active == Parts::Page::kOptionList && v.cat != 5 && rc != 0x21) ||
                                 (active == Parts::Page::kColorList && rc == 0x20);
        const int n = is_part_ids ? static_cast<int>(v.list_ids.size()) : v.current_option_count();
        const int cur = is_part_ids ? v.list_cursor : (active == Parts::Page::kOptionList && v.cat == 5) ? v.list_cursor : v.opt_cursor[0];
        const int top = is_part_ids ? v.list_top : (active == Parts::Page::kOptionList && v.cat == 5) ? 0 : v.opt_top[0];
        cx.ov[{kTocList19367, 0u}][kPropAlpha] = (show_texts && top > 0) ? abl : 0.0;
        cx.ov[{kTocList19367, 1u}][kPropAlpha] = (show_texts && top + kListVisible < n) ? abl : 0.0;
        light_children(kit, cx, kTocList19367, 0x3Du, (show_texts && !under_dlg && n > 0) ? (cur - top) : -1, bl);
        const int fitted_opt = is_part_ids ? -1 : v.current_option_fitted();
        const auto at = [&](int c) { return entry_at(c, kListVisible, top, v.list_prev_top, scrolling); };
        for (int c = 0; c <= kListVisible; ++c) {
            const int idx = at(c);
            bool mark = false;
            if (idx < 0 || idx >= n) hide_child(kit, cx, kTocList19367, 62u, c);
            if (show_texts && idx >= 0 && idx < n) {
                if (is_part_ids) mark = game::is_installed_side(data.parts, v.rec.data(), rc, v.list_ids[static_cast<size_t>(idx)], v.side);
                else if (v.cat == 5 && active == Parts::Page::kOptionList) mark = false;
                else mark = (idx == fitted_opt);
            }
            cx.ov[{kTocList19367, 2u + static_cast<uint32_t>(c)}][kPropAlpha] = mark ? 1.0 : 0.0;
        }
        kit.walk(cx, kTocList19367, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (show_texts && data.valid) {
            for (int c = 0; c <= kListVisible; ++c) {
                const int idx = at(c);
                if (idx < 0 || idx >= n) continue;
                if (is_part_ids) {
                    const game::Part p = data.parts.part(v.list_ids[static_cast<size_t>(idx)]);
                    const Glyphs txt = (v.cat == 5 && active == Parts::Page::kPartList)
                                           ? CarPagesArt::part_level(kit, p.cat, p.level)
                                           : part_value_for_list(kit, data.parts, p);
                    put_glyphs(kit, cx, kTocList19367, 8u + static_cast<uint32_t>(c), txt);
                } else {
                    const int a = (v.cat == 5 && active == Parts::Page::kOptionList && ((v.tyre_type_mask >> idx) & 1u) == 0) ? kDimAlpha : 128;
                    put_glyphs(kit, cx, kTocList19367, 8u + static_cast<uint32_t>(c), option_row_text(kit, v, idx), a);
                }
            }
        }
    }

    // 5. Part picture 19353 (3D preview categories draw the 3D scene instead)
    if (!is_wheel && !is_dress_only && !Parts::is_3d_preview_cat(v.cat, rc)) {
        const int pic = part_picture_index(v, rc);
        if (pic >= 0) {
            kit.play_seq(cx, kTocPartPic, kSeqPartPicIn, L - v.back_from, false, true);
            cx.frame_ov[{kTocPartPic, 0u}] = static_cast<uint32_t>(pic);
            kit.walk(cx, kTocPartPic, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        }
    }

    // 6. Stats block for all lists except tyres and wheels
    if (!is_tyre && !is_wheel) {
        cx.car_pkid = kTocCarGarage;
        const game::CarStats* ov = hovered_car_stats(v, data, v.current_hovered_id());
        kit.car_block(cx, ov);
    }
}

void PartsArt::draw_help_overlay(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool is_turbo, int help_page,
                                 int help_prev, int64_t help_enter_from, int64_t help_out_from, int64_t help_turn_from,
                                 int64_t help_in_len, int64_t help_turn_len) {
    const int64_t L = cx.L;
    const uint32_t pk = is_turbo ? kTocHelpTurbo : kTocHelpEngine;
    const int seq_in = is_turbo ? 0x44 : 0x4A;
    const int seq_loop = is_turbo ? 0x45 : 0x4B;
    const int seq_out = is_turbo ? 0x49 : 0x4E;
    const int lines_per_page = is_turbo ? 10 : 9;
    const uint32_t msg_base = is_turbo ? 0xCACu : 0xCF2u;

    const bool closing = help_out_from >= 0;
    const bool turning = !closing && help_turn_from >= 0 && L >= help_turn_from && L < help_turn_from + help_turn_len;
    const int64_t et = L - help_enter_from;
    kit.play_seq(cx, pk, seq_in, et, false, true);
    kit.play_seq(cx, pk, seq_loop, et, true, true);
    // The picture: page 1 of ENGINE (it leaves with the first turn), page 2 of TURBO (FUN_002A01E0).
    const int64_t turn_t = help_turn_from >= 0 ? L - help_turn_from : 0;
    const int64_t gone = 1000;
    if (is_turbo) {
        if (help_page >= 1) kit.play_seq(cx, pk, kSeqHelpPicIn, help_page == 1 ? std::min<int64_t>(turn_t, 19) : 19, false, true);   // stops one label early
        if (help_page >= 2) kit.play_seq(cx, pk, kSeqHelpPicOut, help_page == 2 ? turn_t : gone, false, true);
    } else if (help_page >= 1) {
        kit.play_seq(cx, pk, kSeqHelpEnginePicOut, help_page == 1 ? turn_t : gone, false, true);
    }
    if (closing) kit.play_seq(cx, pk, seq_out, L - help_out_from, false, true);
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (closing || L < help_enter_from + help_in_len) return;

    // Turning: the old page and the next one move up by one screen.
    const double dy = turning ? kit.seqs_.at(kSeqHelpTurn).value(32u, kPropY, turn_t, 0.0) : 0.0;
    const auto draw_page_lines = [&](int p, uint32_t box0) {
        for (int i = 0; i < lines_per_page; ++i) {
            put_glyphs(kit, cx, pk, box0 + static_cast<uint32_t>(i),
                       InfoText::message(kit, msg_base + static_cast<uint32_t>(p * lines_per_page + i)), 128, dy);
        }
    };
    if (turning) {
        draw_page_lines(help_prev, 0u);
        draw_page_lines(help_page, 13u);
    } else {
        draw_page_lines(help_page, 0u);
    }
}

void PartsArt::help_overlay(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data) {
    const bool is_turbo = v.cat == 1;
    draw_help_overlay(kit, cx, is_turbo, v.help_page, v.help_prev, v.help_enter_from, v.help_out_from,
                      v.help_turn_from, data.len.help_in[is_turbo ? 1 : 0], data.len.help_turn);
}

void PartsArt::dialog_19306(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data) {
    const bool leaving = v.dlg_out >= 0;
    const int64_t c = cx.L - (leaving ? v.dlg_out : v.dlg_from);
    kit.play_seq(cx, kTocNotice, leaving ? kSeqNoticeOut : kSeqNoticeIn, c, false);
    kit.walk(cx, kTocNotice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (leaving || c < data.len.notice_in) return;

    Glyphs text;
    if (v.page == Parts::Page::kCannotFit) {
        text = InfoText::message(kit, kMsgCannotFit, {kit.msg(kMsgKindBase + static_cast<uint32_t>(v.cannot_fit_cat))});
    } else if (v.page == Parts::Page::kTurboTooLow) {
        text = InfoText::message(kit, kMsgTurboLow);
    } else if (v.page == Parts::Page::kEquipDone || v.page == Parts::Page::kEquipDone2) {
        text = concat(concat(full_part_name(kit, v, data), InfoText::message(kit, kMsgLineBreak)), InfoText::message(kit, kMsgDone));
    } else if (v.page == Parts::Page::kTakeOffWarn) {
        text = concat(full_part_name(kit, v, data), InfoText::message(kit, kMsgToWarn));
    } else if (v.page == Parts::Page::kTakeOffEmpty) {
        text = InfoText::message(kit, kMsgToEmpty);
    } else if (v.page == Parts::Page::kTakeOffDone) {
        text = concat(full_part_name(kit, v, data), InfoText::message(kit, v.take_off_all_flag ? kMsgToAllDone : kMsgToDone));
    }
    question(kit, cx, kTocNotice, kNoticeText, text);
}

void PartsArt::dialog_19307(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data) {
    const bool leaving = v.dlg_out >= 0;
    const int64_t c = cx.L - (leaving ? v.dlg_out : v.dlg_from);
    kit.play_seq(cx, kTocAsk, leaving ? kSeqAskOut : kSeqAskIn, c, false);
    const bool texts = !leaving && c >= data.len.ask_in;
    const double bl = blink(kit, kSeqBlink, 0, cx.L - v.blink_from);
    for (int i = 0; i < 2; ++i) {
        cx.ov[{kTocAsk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = (texts && v.ask == i) ? bl : 0.0;
    }
    kit.walk(cx, kTocAsk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;

    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocAsk, -1, 0.0, 0.0, boxes);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 0, kMsgYes, kLatin);
    TestRunArt::text_at(kit, cx, kTocAsk, boxes, 1, kMsgNo, kLatin);

    Glyphs text;
    if (v.page == Parts::Page::kTakeOffConfirm) {
        text = concat(full_part_name(kit, v, data), InfoText::message(kit, v.take_off_all_flag ? kMsgToAllAsk : kMsgToAsk));
    } else {
        const Glyphs name = full_part_name(kit, v, data);
        const int rc = v.selected_part >= 0 && data.valid ? data.parts.part(v.selected_part).cat : 0;
        if (rc == game::PartList::kTurboKit) {
            text = concat(name, InfoText::message(kit, kMsgTurboWarn));
        } else {
            text = concat(concat(name, InfoText::message(kit, kMsgLineBreak)), InfoText::message(kit, kMsgConfirm));
        }
    }
    question(kit, cx, kTocAsk, 35u, text);
}

}  // namespace partslib
