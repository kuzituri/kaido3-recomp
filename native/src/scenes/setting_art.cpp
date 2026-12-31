#include "scenes/setting_art.h"

#include <algorithm>
#include <cstdlib>

#include "formats/toc.h"
#include "scenes/info_text.h"
#include "scenes/tour_art.h"

namespace setting {
namespace {

using garage::InfoText;
using garage::TextArg;

// Shared packages (already loaded by HomeArt)
constexpr uint32_t kTocHeader = 19301;
constexpr uint32_t kTocHelp = 19241;

// SETTING packages (setting.md 6.1)
constexpr uint32_t kTocBack = 19557;      // 0x152
constexpr uint32_t kTocIcons = 19558;     // 0x153
constexpr uint32_t kTocPower = 19559;     // 0x154
constexpr uint32_t kTocGear = 19560;      // 0x155
constexpr uint32_t kTocHint = 19561;      // 0x156 (R1 HELP)
constexpr uint32_t kTocTorque = 19562;    // 0x158
constexpr uint32_t kTocSusp = 19565;      // 0x15C
constexpr uint32_t kTocAlign = 19566;     // 0x15D
constexpr uint32_t kTocOthers = 19567;    // 0x15E
constexpr uint32_t kTocLsd = 19610;       // 0x159
constexpr uint32_t kTocHelpPage = 19727;  // 0x157

// Sequences
constexpr int kSeqBlink = 0;
constexpr int kSeqArrows = 0x2B;
constexpr int kSeqSwitchBlink = 0x149;

constexpr int kSeqBackIn = 0x1EA, kSeqBackLoop = 0x1EB;
constexpr int kSeqIconsIn = 0x1EC, kSeqIconsOut = 0x1EE, kSeqIconsTitleOut = 0x1EF;
constexpr int kSeqPowerIn = 0x1F0, kSeqPowerOut = 0x1F1;
constexpr int kSeqGearIn = 0x1F2, kSeqGearOut = 0x1F3;
constexpr int kSeqHintIn = 0x1F4, kSeqHintOut = 0x1F5, kSeqHintLoop = 0x1F6;
constexpr int kSeqTorqueIn = 0x1F7, kSeqTorqueOut = 0x1F8;
constexpr int kSeqSuspIn = 0x1FD, kSeqSuspOut = 0x1FE, kSeqSuspDown = 0x1FF, kSeqSuspUp = 0x200;
constexpr int kSeqAlignIn = 0x201, kSeqAlignOut = 0x202;
constexpr int kSeqOthersIn = 0x203, kSeqOthersOut = 0x204;
constexpr int kSeqOthers0to1 = 0x205, kSeqOthers1to0 = 0x206, kSeqOthers1to2 = 0x27F, kSeqOthers2to1 = 0x280;
constexpr int kSeqLsdIn = 0x281, kSeqLsdOut = 0x282;
constexpr int kSeqHelpIn = 0x398, kSeqHelpOut = 0x399, kSeqHelpLoop = 0x39A;

// Node properties
constexpr int kPropX = 2, kPropY = 3, kPropSx = 12, kPropAlpha = 15, kPropBank = 23;

// Text banks (setting.md 6.2)
constexpr int kBankButton = 1, kBankHeading = 3, kBankLabel = 4;

// Help bar (same as other GARAGE sub-screens)
constexpr int kHelpFont = 1, kHelpX = 24, kHelpY = 393;

// Common messages
constexpr uint32_t kMsgOk = 0x318, kMsgCancel = 0x319, kMsgDefault = 0x31A;
constexpr uint32_t kMsgFront = 0x31C, kMsgRear = 0x31D;
constexpr uint32_t kMsgOn = 0x31E, kMsgOff = 0x31F;
constexpr uint32_t kMsgNumber = 0x326, kMsgMm = 0x316, kMsgPercent = 0x315;
constexpr uint32_t kMsgCamber = 0x317, kMsgCamberNegZero = 0xBAE;
constexpr uint32_t kMsgGearRatio = 0xB8A, kMsgSpeed = 0x406;
constexpr uint32_t kMsgBalance = 0xB92;
constexpr uint32_t kMsgLsdType0 = 0x9AF, kMsgDrive0 = 0x349;

bool is_value_page(Setting::Page p) {
    return p == Setting::Page::kGear || p == Setting::Page::kTorque || p == Setting::Page::kLsd ||
           p == Setting::Page::kSusp || p == Setting::Page::kAlign || p == Setting::Page::kOthers;
}

}  // namespace

bool SettingArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocIcons, kTocPower, kTocGear, kTocHint, kTocTorque, kTocSusp, kTocAlign, kTocOthers, kTocLsd, kTocHelpPage}) {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "SETTING package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

double SettingArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

bool SettingArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

// The parts inside the group that part `part_no` stands for.
const UiComp* SettingArt::children(const home::HomeArt& kit, uint32_t pkid, uint32_t part_no) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part_no, type, idx);
    return type == 1 ? pk.comp_of(static_cast<int>(pk.groups[idx].id)) : nullptr;
}

void SettingArt::mask_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, uint32_t mask) {
    const UiComp* row = children(kit, pkid, part_no);
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        const uint32_t part = row->first + i;
        cx.ov[{pkid, part}][kPropAlpha] = ((mask >> i) & 1u) != 0 ? 1.0 : 0.3;
    }
}

void SettingArt::light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a) {
    const UiComp* row = children(kit, pkid, part_no);
    if (row == nullptr) return;
    for (uint32_t i = 0; i < row->n; ++i) {
        cx.ov[{pkid, row->first + i}][kPropAlpha] = static_cast<int>(i) == active_idx ? a : 0.0;
    }
}

void SettingArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                         const std::vector<TextArg>& args, int bank, int alpha, double dy) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y + dy, InfoText::message(kit, mid, args, bank), InfoText::font_of(kit, pk, part), alpha);
}

void SettingArt::put_glyphs(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                            const std::vector<uint32_t>& glyphs, int alpha, double dy) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y + dy, glyphs, InfoText::font_of(kit, pk, part), alpha);
}

void SettingArt::draw(const home::HomeArt& kit, int64_t L, const Setting& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                      int tour_stage, int tour_weather) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;

    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    const bool on_help = v.page == Setting::Page::kHelp;
    const bool help_fading = on_help && (v.help_out >= 0 || L - v.page_from < v.length_in(Setting::Page::kHelp));
    const bool help_steady = on_help && !help_fading;
    const Setting::Page active_page = on_help ? v.help_from : v.page;

    // 19557 backdrop (not drawn when help overlay is steady)
    if (!help_steady) {
        const int64_t bt = L - v.back_from;
        kit.play_seq(cx, kTocBack, kSeqBackIn, bt, false, true);
        kit.play_seq(cx, kTocBack, kSeqBackLoop, bt, true, true);
        kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    // Active page packages
    if (!help_steady) {
        if (active_page == Setting::Page::kIcons) {
            const bool leaving_to_power = v.page_out >= 0 && v.next == Setting::Page::kPower;
            const bool leaving_to_val = v.page_out >= 0 && is_value_page(v.next);
            icons_page(kit, cx, v, true, leaving_to_power || leaving_to_val, leaving_to_val);
        } else if (active_page == Setting::Page::kPower) {
            icons_page(kit, cx, v, false, false, false);
            power_page(kit, cx, v);
        } else if (active_page == Setting::Page::kGear) {
            gear_page(kit, cx, v, on_help);
        } else if (active_page == Setting::Page::kTorque) {
            torque_lsd_page(kit, cx, v, false, on_help);
        } else if (active_page == Setting::Page::kLsd) {
            torque_lsd_page(kit, cx, v, true, on_help);
        } else if (active_page == Setting::Page::kSusp) {
            susp_page(kit, cx, v, on_help);
        } else if (active_page == Setting::Page::kAlign) {
            align_page(kit, cx, v, on_help);
        } else if (active_page == Setting::Page::kOthers) {
            others_page(kit, cx, v, on_help);
        }
    }

    // 19561 R1 HELP sprite (on value pages when steady, cursor on a value row, not editing)
    if (!help_steady && is_value_page(active_page)) {
        const bool show_hint = !on_help && v.page_out < 0 && (v.scrolling(L) ? v.hint_kept : v.can_open_help());
        const bool out_hint = !on_help && v.page_out >= 0 && (v.next == Setting::Page::kIcons || v.next == Setting::Page::kPower);
        if (show_hint) {
            const int64_t ht = L - v.page_from;
            kit.play_seq(cx, kTocHint, kSeqHintIn, ht, false, true);
            kit.play_seq(cx, kTocHint, kSeqHintLoop, ht, true, true);
            kit.walk(cx, kTocHint, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        } else if (out_hint) {
            kit.play_seq(cx, kTocHint, kSeqHintOut, L - v.page_out, false, true);
            kit.walk(cx, kTocHint, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        }
    }

    // 19727 help overlay
    if (on_help) {
        help_page(kit, cx, v);
    }

    // Top status header (19301) and help bar (19241) as in other GARAGE sub-screens.
    if (tour_stage >= 0) {
        tour::TourArt::stage_head(kit, cx, tour_stage, tour_weather);
    } else {
        kit.walk(cx, kTocHeader, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.cp_text(cx);
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off (grey)
    kit.help_panel(cx, help_steady ? home::HomeArt::HelpBar::kClosed : help_fading ? home::HomeArt::HelpBar::kTwoShadows : home::HomeArt::HelpBar::kOpen);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);

    // Help bar text (empty while transitioning, scrolling, or on help overlay)
    uint32_t help_msg = 0;
    if (!on_help && (v.steady(L) || !is_value_page(v.page))) {
        help_msg = v.help_bar_msg();
    }
    if (help_msg != 0) {
        int pen = kHelpX;
        for (uint32_t code : kit.msg(help_msg)) {
            kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
            pen += code < 130 ? 11 : 22;
        }
    }

    // Screen fade-out on leave (40 labels)
    if (L - v.first < kFadeInLen) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - (L - v.first)) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

void SettingArt::icons_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v,
                            bool show_icons, bool out_icons, bool out_title) {
    const int64_t L = cx.L;
    if (show_icons) {
        const int64_t in_t = L - v.page_from;
        kit.play_seq(cx, kTocIcons, kSeqIconsIn, in_t, false, true);
        // The title sequence 0x1ED is not seen in the pictures: title and name bar are there at once.
        if (out_icons && v.page_out >= 0) kit.play_seq(cx, kTocIcons, kSeqIconsOut, L - v.page_out, false, true);
        if (out_title && v.page_out >= 0) kit.play_seq(cx, kTocIcons, kSeqIconsTitleOut, L - v.page_out, false, true);
    } else {
        // POWERTRAIN submenu: title and name bar stay, icons are gone.
        kit.play_seq(cx, kTocIcons, kSeqIconsIn, kit.seqs_.at(kSeqIconsIn).length, false, true);
        kit.play_seq(cx, kTocIcons, kSeqIconsOut, kit.seqs_.at(kSeqIconsOut).length, false, true);
        light_children(kit, cx, kTocIcons, 18, -1, 0.0);
    }

    if (show_icons) {
        mask_children(kit, cx, kTocIcons, 17, v.icon_mask);
        const bool open = v.page == Setting::Page::kIcons && v.steady(L) && v.leave < 0;
        const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
        light_children(kit, cx, kTocIcons, 18, open ? v.icon : -1, bl);
    }
    kit.walk(cx, kTocIcons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (v.steady(L) && (v.page == Setting::Page::kIcons || v.page == Setting::Page::kPower)) {
        put_msg(kit, cx, kTocIcons, 14, 0xB4Cu + static_cast<uint32_t>(v.icon));
    }
}

void SettingArt::power_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocPower, kSeqPowerIn, L - v.page_from, false, true);
    if (v.page_out >= 0) kit.play_seq(cx, kTocPower, kSeqPowerOut, L - v.page_out, false, true);

    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    light_children(kit, cx, kTocPower, 28, open ? v.power_row : -1, bl);
    kit.walk(cx, kTocPower, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    if (!open) return;
    for (uint32_t i = 0; i < 3; ++i) put_msg(kit, cx, kTocPower, i, 0xB54u + i);
}

void SettingArt::gear_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady) {
    const int64_t L = cx.L;
    const bool open = force_steady || v.steady(L);
    if (!force_steady) {
        kit.play_seq(cx, kTocGear, kSeqGearIn, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocGear, kSeqGearOut, L - v.page_out, false, true);
    } else {
        kit.play_seq(cx, kTocGear, kSeqGearIn, kit.seqs_.at(kSeqGearIn).length, false, true);
    }

    const uint32_t mask = (v.gearbox_lv != 0 ? 0xFFu : 0x80u) | 0x700u;
    mask_children(kit, cx, kTocGear, 130, mask);

    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const int active = !open ? -1 : (v.gear_row == 7 ? 7 + v.button : v.gear_row);
    light_children(kit, cx, kTocGear, 132, active, v.edit ? 1.0 : bl);

    for (int i = 0; i < 7; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        const bool exists = (i == 6) || (i < v.car.gear_count);
        const bool editing_row = open && v.edit && v.gear_row == i;
        if (!exists) {
            cx.ov[{kTocGear, 35u + ui}][kPropAlpha] = 0.0;
            cx.ov[{kTocGear, 42u + ui}][kPropAlpha] = 0.0;
            cx.ov[{kTocGear, 49u + ui}][kPropAlpha] = 0.0;
            continue;
        }
        const double x_work = static_cast<double>(v.gear_work[ui]) / 1000.0 * 44.5 - 4.0;
        const double x_saved = static_cast<double>(v.gear_saved[ui]) / 1000.0 * 44.5 - 4.0;
        const double x_min = static_cast<double>(v.gear_min[ui]) / 1000.0 * 44.5 - 4.0;
        const double sx_range = static_cast<double>(v.gear_max[ui] - v.gear_min[ui]) / 1000.0 * 356.0 / 64.0 + 1.0;

        cx.ov[{kTocGear, 35u + ui}][kPropX] = x_work;
        cx.ov[{kTocGear, 35u + ui}][kPropAlpha] = editing_row ? bl : 1.0;

        cx.ov[{kTocGear, 42u + ui}][kPropX] = x_saved;
        cx.ov[{kTocGear, 42u + ui}][kPropAlpha] = (v.gear_work[ui] != v.gear_saved[ui]) ? 1.0 : 0.0;

        cx.ov[{kTocGear, 49u + ui}][kPropX] = x_min;
        cx.ov[{kTocGear, 49u + ui}][kPropSx] = sx_range;
        cx.ov[{kTocGear, 49u + ui}][kPropAlpha] = editing_row ? bl : 0.0;
    }

    kit.walk(cx, kTocGear, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    const int text_a = v.gearbox_lv != 0 ? 128 : 38;
    for (int i = 0; i < 7; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        if (i < 6 && i >= v.car.gear_count) continue;
        put_msg(kit, cx, kTocGear, 2u * ui, 0xB8Bu + ui, {}, kBankLabel, text_a);
        put_msg(kit, cx, kTocGear, 2u * ui + 1u, kMsgGearRatio, {static_cast<double>(v.gear_work[ui]) / 1000.0}, 0, text_a);
        if (i < 6) {
            const int kmh = gear_speed_kmh(v.car.tyre_radius, v.car.redline_rpm, v.gear_work[ui], v.gear_work[6]);
            put_msg(kit, cx, kTocGear, 17u + ui, kMsgSpeed, {0, kmh, kBankLabel}, 0, text_a);
        }
    }
    put_msg(kit, cx, kTocGear, 14, kMsgOk, {}, kBankButton);
    put_msg(kit, cx, kTocGear, 15, kMsgCancel, {}, kBankButton);
    put_msg(kit, cx, kTocGear, 16, kMsgDefault, {}, kBankButton);
}

void SettingArt::torque_lsd_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool is_lsd, bool force_steady) {
    const int64_t L = cx.L;
    const uint32_t pk = is_lsd ? kTocLsd : kTocTorque;
    const int seq_in = is_lsd ? kSeqLsdIn : kSeqTorqueIn;
    const int seq_out = is_lsd ? kSeqLsdOut : kSeqTorqueOut;
    const uint32_t mask_bits = (is_lsd ? v.lsd_mask : v.torque_mask) & 3u;
    const int row = is_lsd ? v.lsd_row : v.torque_row;
    const auto& work = is_lsd ? v.lsd_work : v.torque_work;
    const auto& saved = is_lsd ? v.lsd_saved : v.torque_saved;

    const bool open = force_steady || v.steady(L);
    if (!force_steady) {
        kit.play_seq(cx, pk, seq_in, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, pk, seq_out, L - v.page_out, false, true);
    } else {
        kit.play_seq(cx, pk, seq_in, kit.seqs_.at(seq_in).length, false, true);
    }

    mask_children(kit, cx, pk, is_lsd ? 69 : 71, mask_bits | 0x18u);
    mask_children(kit, cx, pk, 23, mask_bits);

    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const int active = !open ? -1 : (row == 2 ? 2 + v.button : row);
    light_children(kit, cx, pk, 73, active, v.edit ? 1.0 : bl);

    const int n = v.lsd_max - v.lsd_min + 1;
    const double x_min = 36.0 * v.lsd_min - 4.0;
    const double sx_range = static_cast<double>(n - 1) * 4.5 + 1.0;

    for (int i = 0; i < 2; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        const bool editing_row = open && v.edit && row == i;
        const bool enabled = (mask_bits & (1u << i)) != 0;
        const double alpha = enabled ? 1.0 : 0.3;
        cx.ov[{pk, 16u + ui}][kPropX] = 36.0 * work[ui] - 4.0;
        cx.ov[{pk, 16u + ui}][kPropAlpha] = editing_row ? bl : alpha;

        cx.ov[{pk, 18u + ui}][kPropX] = 36.0 * saved[ui] - 4.0;
        cx.ov[{pk, 18u + ui}][kPropAlpha] = (enabled && work[ui] != saved[ui]) ? 1.0 : 0.0;

        cx.ov[{pk, 20u + ui}][kPropX] = x_min;
        cx.ov[{pk, 20u + ui}][kPropSx] = sx_range;
        cx.ov[{pk, 20u + ui}][kPropAlpha] = editing_row ? bl : 0.0;
    }

    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    if (is_lsd) {
        put_msg(kit, cx, pk, 15, 0xB56, {}, kBankHeading);
        put_msg(kit, cx, pk, 0, kMsgFront, {}, kBankLabel, (mask_bits & 1u) ? 128 : 38);
        put_msg(kit, cx, pk, 1, kMsgNumber, {work[0]}, 0, (mask_bits & 1u) ? 128 : 38);
        put_msg(kit, cx, pk, 2, kMsgRear, {}, kBankLabel, (mask_bits & 2u) ? 128 : 38);
        put_msg(kit, cx, pk, 3, kMsgNumber, {work[1]}, 0, (mask_bits & 2u) ? 128 : 38);
        put_msg(kit, cx, pk, 4, kMsgOk, {}, kBankButton);
        put_msg(kit, cx, pk, 5, kMsgCancel, {}, kBankButton);
        put_msg(kit, cx, pk, 6, kMsgDefault, {}, kBankButton);
    } else {
        put_msg(kit, cx, pk, 3, 0xB55, {}, kBankHeading);
        put_msg(kit, cx, pk, 4, kMsgFront, {}, kBankLabel, (mask_bits & 1u) ? 128 : 38);
        put_msg(kit, cx, pk, 5, kMsgNumber, {work[0]}, 0, (mask_bits & 1u) ? 128 : 38);
        put_msg(kit, cx, pk, 6, kMsgRear, {}, kBankLabel, (mask_bits & 2u) ? 128 : 38);
        put_msg(kit, cx, pk, 7, kMsgNumber, {work[1]}, 0, (mask_bits & 2u) ? 128 : 38);
        put_msg(kit, cx, pk, 8, kMsgOk, {}, kBankButton);
        put_msg(kit, cx, pk, 9, kMsgCancel, {}, kBankButton);
        put_msg(kit, cx, pk, 10, kMsgDefault, {}, kBankButton);
    }
    put_msg(kit, cx, pk, 62, kMsgLsdType0 + static_cast<uint32_t>(std::clamp(v.lsd_type, 0, 2)), {}, kBankLabel);
    put_msg(kit, cx, pk, 63, kMsgDrive0 + static_cast<uint32_t>(std::clamp<int>(v.car.drive_type, 0, 4)), {}, kBankLabel);
}

void SettingArt::susp_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady) {
    const int64_t L = cx.L;
    const bool scrolling = !force_steady && v.scrolling(L);
    const bool open = force_steady || v.steady(L);
    if (!force_steady) {
        kit.play_seq(cx, kTocSusp, kSeqSuspIn, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocSusp, kSeqSuspOut, L - v.page_out, false, true);
        if (scrolling) {
            kit.play_seq(cx, kTocSusp, v.scroll_dir > 0 ? kSeqSuspDown : kSeqSuspUp, L - v.scroll_from, false, true);
        } else {
            cx.ov[{kTocSusp, 186}][kPropY] = v.window == 0 ? 0.0 : -344.0;
        }
    } else {
        kit.play_seq(cx, kTocSusp, kSeqSuspIn, kit.seqs_.at(kSeqSuspIn).length, false, true);
        cx.ov[{kTocSusp, 186}][kPropY] = v.window == 0 ? 0.0 : -344.0;
    }

    const uint32_t full_mask = v.susp_mask[0] | (v.susp_mask[1] << 4) | 0x700u;
    mask_children(kit, cx, kTocSusp, 180, full_mask);

    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const int active = !open ? -1 : (v.window == 0 ? v.susp_row[0] : (v.susp_row[1] == 4 ? 8 + v.button : 4 + v.susp_row[1]));
    light_children(kit, cx, kTocSusp, 182, active, v.edit ? 1.0 : bl);

    // Window arrows (p185): hidden during page in/out and edit states
    if (open && !v.edit) {
        const double abl = blink(kit, kSeqArrows, 2, L - v.arrow_from);
        cx.ov[{kTocSusp, 185}][kPropAlpha] = abl;
        cx.ov[{kTocSusp, 0}][kPropAlpha] = v.window == 1 ? 1.0 : 0.0;
        cx.ov[{kTocSusp, 1}][kPropAlpha] = v.window == 0 ? 1.0 : 0.0;
    } else {
        cx.ov[{kTocSusp, 185}][kPropAlpha] = 0.0;
    }

    const int n = v.susp_max - v.susp_min + 1;
    const double x_min = 36.0 * (v.susp_min + 5) - 4.0;
    const double sx_range = static_cast<double>(n - 1) * 4.5 + 1.0;

    for (int i = 0; i < 8; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        const int w = i < 4 ? 0 : 1, r = i % 4;
        const bool enabled = (v.susp_mask[w] & (1u << r)) != 0;
        const bool editing_row = open && v.edit && v.window == w && v.susp_row[w] == r;
        cx.ov[{kTocSusp, 48u + ui}][kPropX] = 36.0 * (v.susp_work[i] + 5) - 4.0;
        cx.ov[{kTocSusp, 48u + ui}][kPropAlpha] = editing_row ? bl : (enabled ? 1.0 : 0.3);

        cx.ov[{kTocSusp, 56u + ui}][kPropX] = 36.0 * (v.susp_saved[i] + 5) - 4.0;
        cx.ov[{kTocSusp, 56u + ui}][kPropAlpha] = (enabled && v.susp_work[i] != v.susp_saved[i]) ? 1.0 : 0.0;

        cx.ov[{kTocSusp, 64u + ui}][kPropX] = x_min;
        cx.ov[{kTocSusp, 64u + ui}][kPropSx] = sx_range;
        cx.ov[{kTocSusp, 64u + ui}][kPropAlpha] = editing_row ? bl : 0.0;
    }

    double dy = 0.0;
    if (cx.ov[{kTocSusp, 186}].count(kPropY)) dy = cx.ov[{kTocSusp, 186}][kPropY];
    kit.walk(cx, kTocSusp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open && !scrolling) return;

    const int text_a = v.susp_lv != 0 ? 128 : 38;
    for (uint32_t h = 0; h < 4; ++h) put_msg(kit, cx, kTocSusp, 14u + h, 0xB66u + h, {}, kBankHeading, text_a, dy);
    for (int i = 0; i < 8; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        put_msg(kit, cx, kTocSusp, 18u + 2u * ui, (i % 2 == 0) ? kMsgFront : kMsgRear, {}, kBankLabel, text_a, dy);
        if (i >= 6) put_msg(kit, cx, kTocSusp, 19u + 2u * ui, kMsgMm, {v.susp_work[i] * 6}, 0, text_a, dy);
        else put_msg(kit, cx, kTocSusp, 19u + 2u * ui, kMsgNumber, {v.susp_work[i]}, 0, text_a, dy);
    }
    put_msg(kit, cx, kTocSusp, 34, kMsgOk, {}, kBankButton, 128, dy);
    put_msg(kit, cx, kTocSusp, 35, kMsgCancel, {}, kBankButton, 128, dy);
    put_msg(kit, cx, kTocSusp, 36, kMsgDefault, {}, kBankButton, 128, dy);
}

void SettingArt::align_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady) {
    const int64_t L = cx.L;
    const bool open = force_steady || v.steady(L);
    if (!force_steady) {
        kit.play_seq(cx, kTocAlign, kSeqAlignIn, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocAlign, kSeqAlignOut, L - v.page_out, false, true);
    } else {
        kit.play_seq(cx, kTocAlign, kSeqAlignIn, kit.seqs_.at(kSeqAlignIn).length, false, true);
    }

    mask_children(kit, cx, kTocAlign, 101, (v.align_mask & 0xFu) | 0x60u);

    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const int active = !open ? -1 : (v.align_row == 4 ? 4 + v.button : v.align_row);
    light_children(kit, cx, kTocAlign, 103, active, v.edit ? 1.0 : bl);

    const int n_toe = v.toe_max - v.toe_min + 1;
    const int n_cam = v.camber_max - v.camber_min + 1;

    for (int i = 0; i < 4; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        const bool is_toe = i < 2;
        const bool enabled = v.susp_lv != 0;
        const bool editing_row = open && v.edit && v.align_row == i;
        const double x_work = (is_toe ? 18.0 : 36.0) * (v.align_work[i] + 10) - 4.0;
        const double x_saved = (is_toe ? 18.0 : 36.0) * (v.align_saved[i] + 10) - 4.0;
        const double x_min = (is_toe ? 18.0 : 36.0) * ((is_toe ? v.toe_min : v.camber_min) + 10) - 4.0;
        const double sx_range = (is_toe ? 2.25 * (n_toe - 1) : 4.5 * (n_cam - 1)) + 1.0;

        cx.ov[{kTocAlign, 25u + ui}][kPropX] = x_work;
        cx.ov[{kTocAlign, 25u + ui}][kPropAlpha] = editing_row ? bl : (enabled ? 1.0 : 0.3);

        cx.ov[{kTocAlign, 29u + ui}][kPropX] = x_saved;
        cx.ov[{kTocAlign, 29u + ui}][kPropAlpha] = (enabled && v.align_work[i] != v.align_saved[i]) ? 1.0 : 0.0;

        cx.ov[{kTocAlign, 33u + ui}][kPropX] = x_min;
        cx.ov[{kTocAlign, 33u + ui}][kPropSx] = sx_range;
        cx.ov[{kTocAlign, 33u + ui}][kPropAlpha] = editing_row ? bl : 0.0;
    }

    kit.walk(cx, kTocAlign, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    const int text_a = v.susp_lv != 0 ? 128 : 38;
    put_msg(kit, cx, kTocAlign, 5, 0xB6C, {}, kBankHeading, text_a);
    put_msg(kit, cx, kTocAlign, 6, 0xB6D, {}, kBankHeading, text_a);
    for (int i = 0; i < 4; ++i) {
        const uint32_t ui = static_cast<uint32_t>(i);
        put_msg(kit, cx, kTocAlign, 7u + 2u * ui, (i % 2 == 0) ? kMsgFront : kMsgRear, {}, kBankLabel, text_a);
        if (i < 2) {
            put_msg(kit, cx, kTocAlign, 8u + 2u * ui, kMsgMm, {v.align_work[i]}, 0, text_a);
        } else {
            const int val = v.align_work[i];
            const int deg = val / 4;
            const int min = (std::abs(val) % 4) * 15;
            if (deg == 0 && min != 0) put_msg(kit, cx, kTocAlign, 8u + 2u * ui, kMsgCamberNegZero, {min}, 0, text_a);
            else put_msg(kit, cx, kTocAlign, 8u + 2u * ui, kMsgCamber, {deg, min}, 0, text_a);
        }
    }
    put_msg(kit, cx, kTocAlign, 15, kMsgOk, {}, kBankButton);
    put_msg(kit, cx, kTocAlign, 16, kMsgCancel, {}, kBankButton);
    put_msg(kit, cx, kTocAlign, 17, kMsgDefault, {}, kBankButton);
}

void SettingArt::others_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady) {
    const int64_t L = cx.L;
    const bool scrolling = !force_steady && v.scrolling(L);
    const bool open = force_steady || v.steady(L);
    if (!force_steady) {
        kit.play_seq(cx, kTocOthers, kSeqOthersIn, L - v.page_from, false, true);
        if (v.page_out >= 0) kit.play_seq(cx, kTocOthers, kSeqOthersOut, L - v.page_out, false, true);
        if (scrolling) {
            int seq = kSeqOthers0to1;
            if (v.scroll_prev == 0 && v.window == 1) seq = kSeqOthers0to1;
            else if (v.scroll_prev == 1 && v.window == 0) seq = kSeqOthers1to0;
            else if (v.scroll_prev == 1 && v.window == 2) seq = kSeqOthers1to2;
            else if (v.scroll_prev == 2 && v.window == 1) seq = kSeqOthers2to1;
            else if (v.scroll_dir > 0) seq = kSeqOthers1to2;
            else seq = kSeqOthers1to0;
            kit.play_seq(cx, kTocOthers, seq, L - v.scroll_from, false, true);
        } else {
            cx.ov[{kTocOthers, 204}][kPropY] = v.window == 0 ? 0.0 : v.window == 1 ? -320.0 : -624.0;
        }
    } else {
        kit.play_seq(cx, kTocOthers, kSeqOthersIn, kit.seqs_.at(kSeqOthersIn).length, false, true);
        cx.ov[{kTocOthers, 204}][kPropY] = v.window == 0 ? 0.0 : v.window == 1 ? -320.0 : -624.0;
    }

    const uint32_t full_mask = v.others_mask[0] | (v.others_mask[1] << 4) | (v.others_mask[2] << 7) | 0xE00u;
    mask_children(kit, cx, kTocOthers, 198, full_mask);

    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const int base = v.window == 0 ? 0 : v.window == 1 ? 4 : 7;
    const int active = !open || (v.edit && v.window == 1 && v.others_row[1] == 1) ? -1 : (v.window == 2 && v.others_row[2] == 2 ? 9 + v.button : base + v.others_row[v.window]);
    light_children(kit, cx, kTocOthers, 200, active, v.edit ? 1.0 : bl);

    // Window arrows (p203): hidden during page in/out; unchanged in edit states
    if (open || (v.edit && !scrolling)) {
        const double abl = blink(kit, kSeqArrows, 2, L - v.arrow_from);
        cx.ov[{kTocOthers, 203}][kPropAlpha] = abl;
        if (v.window == 0) {
            cx.ov[{kTocOthers, 0}][kPropAlpha] = 0.0;
            cx.ov[{kTocOthers, 1}][kPropAlpha] = 1.0;
        } else if (v.window == 2) {
            cx.ov[{kTocOthers, 0}][kPropAlpha] = 1.0;
            cx.ov[{kTocOthers, 1}][kPropAlpha] = 0.0;
        } else {
            cx.ov[{kTocOthers, 0}][kPropAlpha] = v.arrows_up_seen ? 1.0 : 0.0;
            cx.ov[{kTocOthers, 1}][kPropAlpha] = 1.0;
        }
    } else {
        cx.ov[{kTocOthers, 203}][kPropAlpha] = 0.0;
    }

    auto set_bar = [&](uint32_t knob, uint32_t saved_p, uint32_t range_p, int row_idx, int val, int sav, double x_val, double x_sav,
                       bool has_range_x, double rx, double rsx, bool enabled) {
        const bool editing_row = open && v.edit && (base + v.others_row[v.window]) == row_idx;
        cx.ov[{kTocOthers, knob}][kPropX] = x_val;
        cx.ov[{kTocOthers, knob}][kPropAlpha] = editing_row ? bl : (enabled ? 1.0 : 0.3);
        cx.ov[{kTocOthers, saved_p}][kPropX] = x_sav;
        cx.ov[{kTocOthers, saved_p}][kPropAlpha] = (enabled && val != sav) ? 1.0 : 0.0;
        if (has_range_x) cx.ov[{kTocOthers, range_p}][kPropX] = rx;
        cx.ov[{kTocOthers, range_p}][kPropSx] = rsx;
        cx.ov[{kTocOthers, range_p}][kPropAlpha] = editing_row ? bl : 0.0;
    };

    const bool b_en = (v.others_mask[0] & 1u) != 0;
    const bool br_en = (v.others_mask[0] & 2u) != 0;
    const bool hb_en = (v.others_mask[0] & 4u) != 0;
    const bool wg_en = (v.others_mask[0] & 8u) != 0;
    const bool st_en = (v.others_mask[1] & 1u) != 0;
    const bool sw_en = (v.others_mask[1] & 2u) != 0;
    const bool sh_en = (v.others_mask[1] & 4u) != 0;
    const bool tc_en = (v.others_mask[2] & 1u) != 0;
    const bool ab_en = (v.others_mask[2] & 2u) != 0;

    set_bar(56, 65, 75, 0, v.others_work[0], v.others_saved[0], 36.0 * v.others_work[0] - 4.0, 36.0 * v.others_saved[0] - 4.0, true, -4.0, 46.0, b_en);
    // Brake-rear saved knob p66 uses front saved byte (setting.md 6.9).
    set_bar(57, 66, 76, 1, v.others_work[1], v.brake_front_saved, 36.0 * v.others_work[1] - 4.0, 36.0 * v.brake_front_saved - 4.0, true, -4.0, 46.0, br_en);
    set_bar(58, 67, 77, 2, v.others_work[2], v.others_saved[2], 36.0 * (v.others_work[2] + 5) - 4.0, 36.0 * (v.others_saved[2] + 5) - 4.0, false, 0.0, 45.0, hb_en);
    set_bar(59, 68, 78, 3, v.others_work[3], v.others_saved[3], 36.0 * v.others_work[3] - 4.0, 36.0 * v.others_saved[3] - 4.0, false, 0.0, 45.0, wg_en || !v.is_rival);
    set_bar(60, 69, 79, 4, v.others_work[4], v.others_saved[4], 36.0 * (v.others_work[4] + 5) - 4.0, 36.0 * (v.others_saved[4] + 5) - 4.0, false, 0.0, 45.0, st_en);
    // Balance share bar: x = 9v
    set_bar(62, 72, 80, 6, v.others_work[6], v.others_saved[6], 9.0 * v.others_work[6], 9.0 * v.others_saved[6], false, 0.0, 45.0, sw_en);
    set_bar(63, 73, 81, 7, v.others_work[7], v.others_saved[7], 36.0 * v.others_work[7] - 4.0, 36.0 * v.others_saved[7] - 4.0, false, 0.0, 45.0, tc_en);
    set_bar(64, 74, 82, 8, v.others_work[8], v.others_saved[8], 36.0 * v.others_work[8] - 4.0, 36.0 * v.others_saved[8] - 4.0, false, 0.0, 45.0, ab_en);

    // Balance switch marks (p70 ON, p71 OFF in group p84)
    const bool show_sw = (v.window == 1 || scrolling) && sw_en;
    cx.ov[{kTocOthers, 70}][kPropAlpha] = (show_sw && v.others_work[5] == 0) ? 1.0 : 0.0;
    cx.ov[{kTocOthers, 71}][kPropAlpha] = (show_sw && v.others_work[5] == 1) ? 1.0 : 0.0;

    // Balance switch edit highlight (group p61, children p54 ON, p55 OFF, seq 0x149)
    const bool editing_sw = open && v.edit && v.window == 1 && v.others_row[1] == 1;
    const double sw_bl = blink(kit, kSeqSwitchBlink, 0, L - v.blink_from);
    cx.ov[{kTocOthers, 54}][kPropAlpha] = (editing_sw && v.others_work[5] == 0) ? sw_bl : 0.0;
    cx.ov[{kTocOthers, 55}][kPropAlpha] = (editing_sw && v.others_work[5] == 1) ? sw_bl : 0.0;

    double dy = 0.0;
    if (cx.ov[{kTocOthers, 204}].count(kPropY)) dy = cx.ov[{kTocOthers, 204}][kPropY];
    kit.walk(cx, kTocOthers, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open && !scrolling) return;

    auto a_of = [](bool on) { return on ? 128 : 38; };
    put_msg(kit, cx, kTocOthers, 20, 0xB76, {}, kBankHeading, a_of(b_en), dy);
    put_msg(kit, cx, kTocOthers, 21, 0xB77, {}, kBankHeading, a_of(hb_en), dy);
    put_msg(kit, cx, kTocOthers, 22, 0xB78, {}, kBankHeading, a_of(wg_en || !v.is_rival), dy);
    put_msg(kit, cx, kTocOthers, 23, 0xB79, {}, kBankHeading, a_of(st_en), dy);
    put_msg(kit, cx, kTocOthers, 24, 0xB7B, {}, kBankHeading, a_of(sw_en), dy);
    put_msg(kit, cx, kTocOthers, 25, 0xB7C, {}, kBankHeading, a_of(tc_en), dy);
    put_msg(kit, cx, kTocOthers, 26, 0xB7D, {}, kBankHeading, a_of(ab_en), dy);

    put_msg(kit, cx, kTocOthers, 27, kMsgFront, {}, kBankLabel, a_of(b_en), dy);
    put_msg(kit, cx, kTocOthers, 28, kMsgNumber, {v.others_work[0]}, 0, a_of(b_en), dy);
    put_msg(kit, cx, kTocOthers, 29, kMsgRear, {}, kBankLabel, a_of(br_en), dy);
    put_msg(kit, cx, kTocOthers, 30, kMsgNumber, {v.others_work[1]}, 0, a_of(br_en), dy);
    put_msg(kit, cx, kTocOthers, 31, kMsgPercent, {v.others_work[2] * 10 + 100}, 0, a_of(hb_en), dy);
    put_msg(kit, cx, kTocOthers, 32, kMsgNumber, {v.others_work[3]}, 0, a_of(wg_en), dy);
    put_msg(kit, cx, kTocOthers, 33, kMsgNumber, {v.others_work[4]}, 0, a_of(st_en), dy);
    put_msg(kit, cx, kTocOthers, 34, kMsgOn, {}, 0, a_of(sw_en), dy);
    put_msg(kit, cx, kTocOthers, 35, kMsgOff, {}, 0, a_of(sw_en), dy);
    put_msg(kit, cx, kTocOthers, 36, kMsgBalance, {100 - 5 * v.others_work[6], 5 * v.others_work[6]}, 0, a_of(sh_en), dy);
    put_msg(kit, cx, kTocOthers, 37, kMsgNumber, {v.others_work[7]}, 0, a_of(tc_en), dy);
    put_msg(kit, cx, kTocOthers, 38, kMsgNumber, {v.others_work[8]}, 0, a_of(ab_en), dy);

    put_msg(kit, cx, kTocOthers, 39, kMsgOk, {}, kBankButton, 128, dy);
    put_msg(kit, cx, kTocOthers, 40, kMsgCancel, {}, kBankButton, 128, dy);
    put_msg(kit, cx, kTocOthers, 41, kMsgDefault, {}, kBankButton, 128, dy);
}

void SettingArt::help_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v) {
    const int64_t L = cx.L;
    const int64_t in_t = L - v.page_from;
    kit.play_seq(cx, kTocHelpPage, kSeqHelpIn, in_t, false, true);
    kit.play_seq(cx, kTocHelpPage, kSeqHelpLoop, in_t, true, true);
    if (v.help_out >= 0) kit.play_seq(cx, kTocHelpPage, kSeqHelpOut, L - v.help_out, false, true);
    kit.walk(cx, kTocHelpPage, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    const bool steady = v.help_out < 0 && in_t >= v.length_in(Setting::Page::kHelp);
    if (!steady) return;

    const uint32_t title = v.help_title_msg();
    if (title != 0) put_msg(kit, cx, kTocHelpPage, 7, title, {}, kBankLabel);

    const uint32_t part = v.help_part_msg();
    if (part != 0) {
        if (part == 0x260u) {
            put_msg(kit, cx, kTocHelpPage, 6, 0xBB0u);
        } else {
            auto g = InfoText::message(kit, 0xBA8u, {kit.msg(title)});
            const auto p = InfoText::message(kit, part);
            const auto tail = InfoText::message(kit, 0xBA9u);
            g.insert(g.end(), p.begin(), p.end());
            g.insert(g.end(), tail.begin(), tail.end());
            put_glyphs(kit, cx, kTocHelpPage, 6, g);
        }
        return;
    }
    const uint32_t body = v.help_body_msg();
    if (body != 0) put_msg(kit, cx, kTocHelpPage, 6, body);
}

}  // namespace setting
