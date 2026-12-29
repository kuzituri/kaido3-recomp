#include "scenes/option_art.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/toc.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace option {
namespace {

using garage::InfoText;
using garage::TestRunArt;

constexpr uint32_t kTocHelp = 19241, kTocBack = 19654, kTocMenu = 19655, kTocDevice = 19656, kTocCommon = 19657;
constexpr uint32_t kTocGame = 19658, kTocSound = 19659, kTocView = 19660, kTocCtrl = 19661, kTocWheel = 19662, kTocButtons = 19663, kTocHint = 19735;
constexpr uint32_t kTocNotice = 19306, kTocAsk = 19307, kTocCard = 19669;

constexpr int kSeqBlink = 0, kSeqPopupIn = 0xA, kSeqPopupOut = 0xB, kSeqNoticeIn = 8, kSeqNoticeOut = 9;
constexpr int kSeqCardIn = 0x2FA, kSeqCardOut = 0x2FB, kSeqSaveDots = 0x2FC, kSeqCardDots = 0x2FD, kSeqCardDotsIn = 0x396;
constexpr uint32_t kNoticeText = 17;   // text box of 19306
constexpr int kSeqBackIn = 0x2EB, kSeqBack = 0x2EC;
constexpr int kSeqMenuIn = 0x321, kSeqMenuTitle = 0x322, kSeqMenuOut = 0x323;
constexpr int kSeqGameIn = 0x324, kSeqGameOut = 0x325;
constexpr int kSeqSoundIn = 0x326, kSeqSoundOut = 0x327, kSeqSlider = 0x328;
constexpr int kSeqViewIn = 0x329, kSeqViewOut = 0x32A;
constexpr int kSeqDeviceIn = 0x32B, kSeqDeviceOut = 0x32C;
constexpr int kSeqCtrlIn = 0x32D, kSeqCtrlOut = 0x32E;
constexpr int kSeqWheelIn = 0x32F, kSeqWheelOut = 0x330;
constexpr int kSeqButtonsIn = 0x331, kSeqButtonsOut = 0x332;
constexpr int kSeqHint = 0x3A7;

constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int kBankSelected = 3;
constexpr int64_t kPopupTexts = 26, kNoticeTexts = 17;
constexpr int kHelpX = 24, kHelpY = 393, kHelpFont = 1, kLatin = 2;

// Messages
constexpr uint32_t kMsgNumber = 0x326, kMsgOn = 0x31E, kMsgOff = 0x31F, kMsgYes = 0x2C7, kMsgNo = 0x2C8, kMsgOk = 0x318;
constexpr uint32_t kMsgKaido = 0x432, kMsgCardCheck = 0x413, kMsgCardAsk = 0x41A, kMsgCardLoad = 0x420, kMsgCardDone = 0x421;
constexpr uint32_t kMsgSaveWrite = 0x425, kMsgSaveDone = 0x426, kMsgSaveFailed = 0x427;
constexpr uint32_t kMsgItem = 0xA9F, kMsgItemHelp = 0xAA6;
constexpr uint32_t kMsgGameLabel = 0xAAD, kMsgAt = 0xAB7, kMsgMt = 0xAB8, kMsgMan = 0xAB9, kMsgGameHelp = 0xABC;
constexpr uint32_t kMsgAsk = 0xAE5, kMsgDone = 0xAE6;
constexpr uint32_t kMsgViewLabel = 0xAC7, kMsgViewPoint = 0xAC8, kMsgViewHelp = 0xACA, kMsgDrivers = 0xACD, kMsgBehind = 0xACE;
constexpr uint32_t kMsgBgm = 0xACF, kMsgSe = 0xAD0, kMsgWindow = 0xAD1, kMsgClose = 0xAD2, kMsgOpen = 0xAD3, kMsgSoundHelp = 0xAD4;
constexpr uint32_t kMsgDevice = 0xAD8, kMsgDeviceHelp = 0xADB;
constexpr uint32_t kMsgCtrlLabel = 0xADE, kMsgCtrlHelp = 0xAE0;
constexpr uint32_t kMsgWheelLabel = 0xAE2, kMsgWheelHelp0 = 0xADC, kMsgWheelHelp1 = 0xAE4;
constexpr uint32_t kMsgBtnPad = 0xAE7, kMsgBtnWheel = 0xAE9, kMsgBtnHelp = 0xAF2, kMsgBtnDupHelp = 0xAF3;
constexpr int kDisabledAlpha = 38;   // round(0.3 * 128)

uint32_t help_of(const Option& v) {
    switch (v.page) {
    case Option::Page::kMenu: return kMsgItemHelp + static_cast<uint32_t>(v.item);
    case Option::Page::kGame: return kMsgGameHelp + static_cast<uint32_t>(v.game_row);
    case Option::Page::kSound: return kMsgSoundHelp + static_cast<uint32_t>(v.sound_row);
    case Option::Page::kDevice: return kMsgDeviceHelp + static_cast<uint32_t>(v.device);
    case Option::Page::kController: return kMsgCtrlHelp + static_cast<uint32_t>(v.ctrl_row);
    case Option::Page::kWheel: return v.wheel_row == 0 ? kMsgWheelHelp0 : kMsgWheelHelp1;
    case Option::Page::kButtons: return v.has_duplicate(0) ? kMsgBtnDupHelp : kMsgBtnHelp;
    case Option::Page::kView: return kMsgViewHelp + static_cast<uint32_t>(v.view_row);
    case Option::Page::kAsk:
    case Option::Page::kDone:
    case Option::Page::kLoadCard: return 0;
    }
    return 0;
}

uint32_t common_frame(Option::Page p) {
    switch (p) {
    case Option::Page::kGame: return 1;
    case Option::Page::kDevice:
    case Option::Page::kController:
    case Option::Page::kWheel:
    case Option::Page::kButtons: return 2;
    case Option::Page::kSound: return 3;
    case Option::Page::kView: return 4;
    default: return 0;
    }
}

bool has_hint(Option::Page p) {
    return p == Option::Page::kGame || p == Option::Page::kSound || p == Option::Page::kController || p == Option::Page::kView;
}

}  // namespace

bool OptionArt::load(home::HomeArt& kit, const IFileSource& game, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    for (uint32_t id : {kTocBack, kTocMenu, kTocCommon, kTocHint, kTocGame, kTocSound, kTocView, kTocDevice, kTocCtrl, kTocWheel, kTocButtons, kTocAsk, kTocNotice, kTocCard}) {
        if ((id == kTocAsk || id == kTocNotice || id == kTocCard) && kit.pk_.count(id) != 0) continue;
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, id, data, err) || !kit.pk_[id].parse(std::move(data), err)) {
            err = "OPTION package " + std::to_string(id) + ": " + err;
            return false;
        }
    }
    return true;
}

double OptionArt::blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t) {
    const modesel::MotionSeq& sq = kit.seqs_.at(seq);
    return sq.value(obj, kPropAlpha, std::max<int64_t>(t, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
}

// Origin of the group that holds `part`, from the root of the package.
bool OptionArt::origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y) {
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

void OptionArt::put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, int bank, int alpha) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, {}, bank), InfoText::font_of(kit, pk, part), alpha);
}

void OptionArt::put_number(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, int number, int bank) {
    double x = 0.0, y = 0.0;
    origin(kit, pk, part, -1, x, y);
    InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, number >= 0 ? std::vector<garage::TextArg>{number} : std::vector<garage::TextArg>{}, bank), InfoText::font_of(kit, pk, part));
}

void OptionArt::draw(const home::HomeArt& kit, int64_t L, const Option& v, const GpuTexture& fb, std::vector<GsDraw>& out) {
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;

    // 19654 backdrop: 0x2EB once, 0x2EC (arrows) in a loop.
    const int64_t bt = L - v.back_from;
    kit.play_seq(cx, kTocBack, kSeqBackIn, bt + 1, false, true);
    kit.play_seq(cx, kTocBack, kSeqBack, bt, true, true);
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // 19657 common layer (not on the menu, its dialogs, or the memory card panel).
    const bool on_menu = v.page == Option::Page::kMenu || Option::is_dialog(v.page) || v.page == Option::Page::kLoadCard;
    if (!on_menu) {
        cx.frame_ov[{kTocCommon, 1}] = common_frame(v.page);
        kit.walk(cx, kTocCommon, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    // 19735 R1 DEFAULT hint.
    if (has_hint(v.page) && v.steady(L)) {
        kit.play_seq(cx, kTocHint, kSeqHint, L - v.steady_from(), true, true);
        kit.walk(cx, kTocHint, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }

    switch (v.page) {
    case Option::Page::kMenu:
    case Option::Page::kAsk:
    case Option::Page::kDone: menu(kit, cx, v); break;
    case Option::Page::kGame: game_cfg(kit, cx, v); break;
    case Option::Page::kSound: sound_cfg(kit, cx, v); break;
    case Option::Page::kView: view_cfg(kit, cx, v); break;
    case Option::Page::kDevice: device_cfg(kit, cx, v); break;
    case Option::Page::kController: ctrl_cfg(kit, cx, v); break;
    case Option::Page::kWheel: wheel_cfg(kit, cx, v); break;
    case Option::Page::kButtons: buttons_cfg(kit, cx, v); break;
    case Option::Page::kLoadCard: load_card(kit, cx, v); break;
    }

    if (Option::is_dialog(v.page)) dialog(kit, cx, v);

    if (v.page != Option::Page::kLoadCard) {
        cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;   // SELECT / SHORT CUT MENU is off
        const uint32_t help = help_of(v);   // 0 in the dialogs
        kit.help_panel(cx);   // the bar stays open all the time
        kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
        if (help != 0) {
            int pen = kHelpX;
            for (uint32_t code : kit.msg(help)) {
                kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, 0), pen, kHelpY, 128);
                pen += code < 130 ? 11 : 22;
            }
        }
    }

    const int64_t c = L - v.first + 1;
    if (c < kFadeInLen - 1) kit.emit_black(cx, static_cast<int>(128 * (kFadeInLen - c) / kFadeInLen));
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / kFadeOut));
}

void OptionArt::menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L, in = L - v.page_from;
    kit.play_seq(cx, kTocMenu, kSeqMenuIn, in, false, true);
    kit.play_seq(cx, kTocMenu, kSeqMenuTitle, in, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocMenu, kSeqMenuOut, L - v.page_out - 1, false, true);
    const bool open = v.page == Option::Page::kMenu && v.steady(L);
    const bool marked = open && (v.leave < 0 || L <= v.leave);
    for (uint32_t i = 0; i < Option::kItems; ++i)
        cx.ov[{kTocMenu, 9 + i}][kPropAlpha] = marked && static_cast<int>(i) == v.item ? blink(kit, kSeqBlink, 0, L - v.blink_from) : 0.0;
    kit.walk(cx, kTocMenu, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (open || Option::is_dialog(v.page)) put_msg(kit, cx, kTocMenu, 24, kMsgItem + static_cast<uint32_t>(v.item));
}

void OptionArt::game_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocGame, kSeqGameIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocGame, kSeqGameOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int r = 0; r < Option::kGameRows; ++r) {
        cx.ov[{kTocGame, 111 + static_cast<uint32_t>(r)}][kPropAlpha] = open && r == v.game_row ? 1.0 : 0.0;
        const int n = r == 9 ? Option::kCaSigns : 2;
        const uint32_t base = r == 9 ? 59u : 41u + 2u * static_cast<uint32_t>(r);
        for (int i = 0; i < n; ++i)
            cx.ov[{kTocGame, base + static_cast<uint32_t>(i)}][kPropAlpha] = open && r == v.game_row && i == v.game[static_cast<size_t>(r)] ? bl : 0.0;
    }
    kit.walk(cx, kTocGame, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    for (int r = 0; r < Option::kGameRows; ++r) {
        const uint32_t ur = static_cast<uint32_t>(r);
        const int val = v.game[static_cast<size_t>(r)];
        if (r < 9) {
            const uint32_t m0 = r == 8 ? kMsgAt : kMsgOn, m1 = r == 8 ? kMsgMt : kMsgOff;
            put_msg(kit, cx, kTocGame, 3 * ur, m0, val == 0 ? kBankSelected : 0);
            put_msg(kit, cx, kTocGame, 3 * ur + 1, m1, val == 1 ? kBankSelected : 0);
            put_msg(kit, cx, kTocGame, 3 * ur + 2, kMsgGameLabel + ur);
        } else {
            for (int i = 0; i < Option::kCaSigns; ++i)
                put_msg(kit, cx, kTocGame, 27u + static_cast<uint32_t>(i), kMsgMan + static_cast<uint32_t>(i), val == i ? kBankSelected : 0);
            put_msg(kit, cx, kTocGame, 30, kMsgGameLabel + ur);
        }
    }
}

void OptionArt::sound_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocSound, kSeqSoundIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocSound, kSeqSoundOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    const double seg_bl = blink(kit, kSeqSlider, 55, L - v.blink_from);

    for (int r = 0; r < Option::kSoundRows; ++r)
        cx.ov[{kTocSound, 70u + static_cast<uint32_t>(r)}][kPropAlpha] = open && r == v.sound_row ? 1.0 : 0.0;
    cx.ov[{kTocSound, 18}][kPropAlpha] = open && v.sound_row == 0 ? bl : 0.0;
    cx.ov[{kTocSound, 19}][kPropAlpha] = open && v.sound_row == 1 ? bl : 0.0;
    cx.ov[{kTocSound, 16}][kPropAlpha] = open && v.sound_row == 2 && v.window == 0 ? bl : 0.0;
    cx.ov[{kTocSound, 17}][kPropAlpha] = open && v.sound_row == 2 && v.window == 1 ? bl : 0.0;

    cx.ov[{kTocSound, 51}][kPropBank] = static_cast<double>(v.bgm);
    cx.ov[{kTocSound, 53}][kPropBank] = static_cast<double>(v.se);
    for (int i = 0; i < Option::kMaxVolume; ++i) {
        cx.ov[{kTocSound, 21u + static_cast<uint32_t>(i)}][kPropAlpha] = open && v.sound_row == 0 && v.bgm > 0 && i == v.bgm - 1 ? seg_bl : 0.0;
        cx.ov[{kTocSound, 36u + static_cast<uint32_t>(i)}][kPropAlpha] = open && v.sound_row == 1 && v.se > 0 && i == v.se - 1 ? seg_bl : 0.0;
    }

    kit.walk(cx, kTocSound, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    put_number(kit, cx, kTocSound, 0, kMsgNumber, v.bgm);
    put_msg(kit, cx, kTocSound, 1, kMsgBgm);
    put_number(kit, cx, kTocSound, 2, kMsgNumber, v.se);
    put_msg(kit, cx, kTocSound, 3, kMsgSe);
    put_msg(kit, cx, kTocSound, 4, kMsgClose, v.window == 0 ? kBankSelected : 0);
    put_msg(kit, cx, kTocSound, 5, kMsgOpen, v.window == 1 ? kBankSelected : 0);
    put_msg(kit, cx, kTocSound, 6, kMsgWindow);
}

void OptionArt::view_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocView, kSeqViewIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocView, kSeqViewOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    cx.ov[{kTocView, 37}][kPropAlpha] = open && v.view_row == 0 ? 1.0 : 0.0;
    cx.ov[{kTocView, 38}][kPropAlpha] = open && v.view_row == 1 ? 1.0 : 0.0;
    for (int i = 0; i < 2; ++i)
        cx.ov[{kTocView, 11u + static_cast<uint32_t>(i)}][kPropAlpha] = open && v.view_row == 0 && i == v.view ? bl : 0.0;
    for (int i = 0; i < Option::kViewPoints; ++i)
        cx.ov[{kTocView, 13u + static_cast<uint32_t>(i)}][kPropAlpha] = open && v.view_row == 1 && i == v.view_point ? bl : 0.0;
    cx.frame_ov[{kTocView, 30}] = 8u + static_cast<uint32_t>(v.view_point);
    kit.walk(cx, kTocView, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    put_msg(kit, cx, kTocView, 0, kMsgViewLabel);
    put_msg(kit, cx, kTocView, 1, kMsgDrivers, v.view == 0 ? kBankSelected : 0);
    put_msg(kit, cx, kTocView, 2, kMsgBehind, v.view == 1 ? kBankSelected : 0);
    put_msg(kit, cx, kTocView, 3, kMsgViewPoint);
    for (int i = 0; i < Option::kViewPoints; ++i) {
        const uint32_t part = 4u + static_cast<uint32_t>(i);
        put_number(kit, cx, kTocView, part, kMsgNumber, i + 1, v.view_point == i ? kBankSelected : 0);
    }
}

void OptionArt::device_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocDevice, kSeqDeviceIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocDevice, kSeqDeviceOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int i = 0; i < Option::kDevices; ++i)
        cx.ov[{kTocDevice, 12u + static_cast<uint32_t>(i)}][kPropAlpha] = open && i == v.device ? bl : 0.0;
    cx.frame_ov[{kTocDevice, 30}] = 6u + static_cast<uint32_t>(v.device);
    kit.walk(cx, kTocDevice, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    for (uint32_t i = 0; i < Option::kDevices; ++i) put_msg(kit, cx, kTocDevice, i, kMsgDevice + i);
}

void OptionArt::ctrl_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocCtrl, kSeqCtrlIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocCtrl, kSeqCtrlOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int r = 0; r < Option::kCtrlRows; ++r) {
        cx.ov[{kTocCtrl, 28u + static_cast<uint32_t>(r)}][kPropAlpha] = open && r == v.ctrl_row ? 1.0 : 0.0;
        for (int i = 0; i < 2; ++i)
            cx.ov[{kTocCtrl, 8u + 2u * static_cast<uint32_t>(r) + static_cast<uint32_t>(i)}][kPropAlpha] =
                open && r == v.ctrl_row && i == v.ctrl[static_cast<size_t>(r)] ? bl : 0.0;
    }
    kit.walk(cx, kTocCtrl, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    for (int r = 0; r < Option::kCtrlRows; ++r) {
        const uint32_t ur = static_cast<uint32_t>(r);
        const int val = v.ctrl[static_cast<size_t>(r)];
        put_msg(kit, cx, kTocCtrl, 3 * ur, kMsgOn, val == 0 ? kBankSelected : 0);
        put_msg(kit, cx, kTocCtrl, 3 * ur + 1, kMsgOff, val == 1 ? kBankSelected : 0);
        put_msg(kit, cx, kTocCtrl, 3 * ur + 2, kMsgCtrlLabel + ur);
    }
}

void OptionArt::wheel_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocWheel, kSeqWheelIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocWheel, kSeqWheelOut, L - v.page_out - 1, false, true);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);
    for (int r = 0; r < Option::kWheelRows; ++r) {
        cx.ov[{kTocWheel, 8u + static_cast<uint32_t>(r)}][kPropAlpha] = open && r == v.wheel_row ? bl : 0.0;
        cx.ov[{kTocWheel, 16u + static_cast<uint32_t>(r)}][kPropAlpha] = open && r == v.wheel_row ? 1.0 : 0.0;
    }
    kit.walk(cx, kTocWheel, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    put_msg(kit, cx, kTocWheel, 0, kMsgWheelLabel, 0, 128);
    put_msg(kit, cx, kTocWheel, 1, kMsgWheelLabel + 1, 0, kDisabledAlpha);
}

void OptionArt::buttons_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    kit.play_seq(cx, kTocButtons, kSeqButtonsIn, L - v.page_from, false, true);
    if (v.page_out >= 0 && L > v.page_out) kit.play_seq(cx, kTocButtons, kSeqButtonsOut, L - v.page_out - 1, false, true);
    const int rows = Option::button_rows(v.device);
    const bool open = v.steady(L);
    const double bl = blink(kit, kSeqBlink, 0, L - v.blink_from);

    // Hints (parts 0 and 1): bank follows sequence 0x3A7 object 0, looped from when the page is steady.
    const modesel::MotionSeq& hseq = kit.seqs_.at(kSeqHint);
    const double hint_bank = open ? hseq.value(0, kPropBank, (L - v.steady_from()) % (static_cast<int64_t>(hseq.length) + 1), 0.0) : 0.0;
    for (uint32_t p = 0; p < 2; ++p) {
        cx.ov[{kTocButtons, p}][kPropAlpha] = open ? 1.0 : 0.0;
        if (open) cx.ov[{kTocButtons, p}][kPropBank] = hint_bank;
    }

    cx.frame_ov[{kTocButtons, 223}] = 15u + static_cast<uint32_t>(v.device);
    for (int r = 0; r < Option::kButtonRows; ++r) {
        const uint32_t ur = static_cast<uint32_t>(r);
        if (r >= rows) {
            cx.ov[{kTocButtons, 2u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 12u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 22u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 32u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 72u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 102u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 132u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 162u + ur}][kPropAlpha] = 0.0;
            cx.ov[{kTocButtons, 202u + ur}][kPropAlpha] = 0.0;
            continue;
        }
        cx.frame_ov[{kTocButtons, 2u + ur}] = 18u + static_cast<uint32_t>(v.btn_code[0][static_cast<size_t>(r)]);
        cx.frame_ov[{kTocButtons, 12u + ur}] = 18u + static_cast<uint32_t>(v.btn_code[1][static_cast<size_t>(r)]);
        cx.ov[{kTocButtons, 22u + ur}][kPropAlpha] = open && r == v.btn_row[0] ? bl : 0.0;
        cx.ov[{kTocButtons, 32u + ur}][kPropAlpha] = open && r == v.btn_row[1] ? bl : 0.0;
        cx.ov[{kTocButtons, 132u + ur}][kPropAlpha] = open && r == v.btn_row[0] ? 1.0 : 0.0;
        cx.ov[{kTocButtons, 162u + ur}][kPropAlpha] = open && r == v.btn_row[1] ? 1.0 : 0.0;
        cx.ov[{kTocButtons, 72u + ur}][kPropAlpha] = open && v.is_duplicate(0, r) ? 1.0 : 0.0;
        cx.ov[{kTocButtons, 102u + ur}][kPropAlpha] = open && v.is_duplicate(1, r) ? 1.0 : 0.0;
    }

    kit.walk(cx, kTocButtons, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;
    const uint32_t base_msg = v.device == 0 ? kMsgBtnPad : kMsgBtnWheel;
    for (int r = 0; r < rows; ++r) {
        put_msg(kit, cx, kTocButtons, 42u + static_cast<uint32_t>(r), base_msg + static_cast<uint32_t>(r));
    }
}

void OptionArt::dialog(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const bool ask = v.page == Option::Page::kAsk;
    const uint32_t pk = ask ? kTocAsk : kTocNotice;
    const bool leaving = v.dlg_out >= 0;
    const int64_t c = cx.L - (leaving ? v.dlg_out : v.dlg_from);
    kit.play_seq(cx, pk, ask ? (leaving ? kSeqPopupOut : kSeqPopupIn) : (leaving ? kSeqNoticeOut : kSeqNoticeIn), c, false);
    const bool texts = !leaving && c >= (ask ? kPopupTexts : kNoticeTexts);
    if (ask) {
        const double bl = blink(kit, kSeqBlink, 0, cx.L - v.blink_from);
        for (int i = 0; i < 2; ++i) cx.ov[{pk, 8u + static_cast<uint32_t>(i)}][kPropAlpha] = texts && v.ask_cursor == i ? bl : 0.0;
    }
    kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!texts) return;
    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, pk, -1, 0.0, 0.0, boxes);
    if (ask) {
        TestRunArt::text_at(kit, cx, pk, boxes, 0, kMsgYes, kLatin);
        TestRunArt::text_at(kit, cx, pk, boxes, 1, kMsgNo, kLatin);
        TestRunArt::question(kit, cx, pk, boxes, kMsgAsk);
    } else {
        TestRunArt::question(kit, cx, pk, boxes, kMsgDone, kNoticeText);
    }
}

// The panel of the memory card with its buttons; the message is drawn by the caller.
void OptionArt::card(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CardPanel& p) {
    kit.play_seq(cx, kTocCard, p.out ? kSeqCardOut : kSeqCardIn, p.t, false, true);
    cx.frame_ov[{kTocCard, 61}] = p.title;
    cx.ov[{kTocCard, 60}][kPropAlpha] = p.dots >= 0 ? 1.0 : 0.0;
    if (p.dots >= 0) {
        const int64_t dt = p.dots;
        kit.play_seq(cx, kTocCard, kSeqCardDotsIn, dt, false, true);
        kit.play_seq(cx, kTocCard, p.dots_save ? kSeqSaveDots : kSeqCardDots, dt, true, true);
        // Properties 76, 92, 108 of the dot shapes (28, 30, 32, 34, 36, 38) set R, G, B (0..255).
        const UiPackage& pk = kit.pkg(kTocCard);
        for (uint32_t dp : {28u, 30u, 32u, 34u, 36u, 38u}) {
            const auto it = cx.ov.find({kTocCard, dp});
            if (it == cx.ov.end()) continue;
            const auto& props = it->second;
            const auto ir = props.find(76), ig = props.find(92), ib = props.find(108);
            if (ir == props.end() && ig == props.end() && ib == props.end()) continue;
            uint32_t def_col = 0;
            int type = 0;
            uint32_t idx = 0;
            pk.part(dp, type, idx);
            if (type == 2 && idx < pk.shapes.size() && pk.shapes[idx] + 0x58 <= pk.data.size()) {
                std::memcpy(&def_col, &pk.data[pk.shapes[idx] + 0x54], 4);
            }
            const auto chan = [](const std::map<int, double>::const_iterator& ci,
                                 const std::map<int, double>& m, uint32_t def) -> uint32_t {
                return ci != m.end() ? static_cast<uint32_t>(std::clamp(std::lround(ci->second), 0l, 255l)) : (def & 0xFFu);
            };
            const uint32_t r = chan(ir, props, def_col >> 16);
            const uint32_t g = chan(ig, props, def_col >> 8);
            const uint32_t b = chan(ib, props, def_col);
            cx.shape_rgb_ov[{kTocCard, dp}] = (r << 16) | (g << 8) | b;
        }
    }

    const double bl = blink(kit, kSeqBlink, 0, p.blink);
    cx.ov[{kTocCard, 24}][kPropAlpha] = p.yes_no ? 1.0 : 0.0;
    cx.ov[{kTocCard, 25}][kPropAlpha] = p.yes_no ? 1.0 : 0.0;
    cx.ov[{kTocCard, 26}][kPropAlpha] = p.ok ? 1.0 : 0.0;
    cx.ov[{kTocCard, 12}][kPropAlpha] = p.yes_no && p.cursor == 0 ? bl : 0.0;
    cx.ov[{kTocCard, 13}][kPropAlpha] = p.yes_no && p.cursor == 1 ? bl : 0.0;
    cx.ov[{kTocCard, 14}][kPropAlpha] = p.ok ? bl : 0.0;

    kit.walk(cx, kTocCard, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);

    // Button texts (Latin font, centred in boxes 0 YES, 1 NO, 2 OK).
    TestRunArt::Boxes boxes;
    TestRunArt::collect_boxes(kit, kTocCard, -1, 0.0, 0.0, boxes);
    if (p.yes_no) {
        TestRunArt::text_at(kit, cx, kTocCard, boxes, 0, kMsgYes, kLatin);
        TestRunArt::text_at(kit, cx, kTocCard, boxes, 1, kMsgNo, kLatin);
    } else if (p.ok) {
        TestRunArt::text_at(kit, cx, kTocCard, boxes, 2, kMsgOk, kLatin);
    }
}

void OptionArt::load_card(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v) {
    const int64_t L = cx.L;
    const bool open = v.steady(L);
    const bool show_yn = open && v.load_state == Option::LoadState::kQuestion;
    const bool show_ok = open && (v.load_state == Option::LoadState::kDone || v.load_state == Option::LoadState::kError);
    const bool show_dots = open && v.load_state == Option::LoadState::kLoading;

    const bool save = v.card_mode == Option::CardMode::kSave;
    CardPanel p;
    p.out = v.page_out >= 0;
    p.t = p.out ? L - v.page_out : L - v.page_from;
    p.title = save ? 21u : 20u;   // title picture: 20 = LOAD, 21 = SAVE
    p.dots = show_dots ? std::max<int64_t>(L - v.load_state_from, 0) : -1;
    p.dots_save = save;
    p.yes_no = show_yn;
    p.ok = show_ok;
    p.cursor = v.load_cursor;
    p.blink = L - v.blink_from;
    card(kit, cx, p);
    if (!open) return;

    // Message box: x 56, y 142, 528 x 132; font 19068 (22 px lines), centred per line and vertically.
    uint32_t mid = kMsgCardCheck;
    switch (v.load_state) {
    case Option::LoadState::kChecking: mid = kMsgCardCheck; break;
    case Option::LoadState::kQuestion: mid = save ? v.card_msg : kMsgCardAsk; break;
    case Option::LoadState::kLoading: mid = save ? kMsgSaveWrite : kMsgCardLoad; break;
    case Option::LoadState::kDone: mid = save ? kMsgSaveDone : kMsgCardDone; break;
    case Option::LoadState::kError: mid = save ? kMsgSaveFailed : v.load_error_msg; break;
    }
    const InfoText::Glyphs prefix = InfoText::message(kit, kMsgKaido);
    std::vector<garage::TextArg> args;
    for (uint16_t c : kit.raw_msg(mid)) {
        if (c == 0xFFFF) break;
        if (c == 0xFFFB) args.emplace_back(prefix);
        else if (c <= 0xFFFA && c > 0xFFF0) args.emplace_back(1);
        else if (c == 0xFFFD) args.emplace_back(0);
        else if (c == 0xFFFC) args.emplace_back(128);
    }
    const InfoText::Glyphs g = InfoText::message(kit, mid, args);
    std::vector<InfoText::Glyphs> lines;
    size_t i = 0;
    while (i <= g.size()) {
        size_t e = i;
        while (e < g.size() && g[e] != InfoText::kBreak) ++e;
        lines.emplace_back(g.begin() + static_cast<std::ptrdiff_t>(i), g.begin() + static_cast<std::ptrdiff_t>(e));
        i = e + 1;
    }
    constexpr int kBx = 56, kBy = 142, kBw = 528, kBh = 132, kLineH = 22;
    int y = kBy + (kBh - static_cast<int>(lines.size()) * kLineH) / 2;
    for (const InfoText::Glyphs& line : lines) {
        int pen = kBx + (kBw - InfoText::width(kit, line, InfoText::kBig)) / 2;
        for (uint32_t c : line) {
            const uint32_t code = c & 0xFFFF;
            if (code != 0) kit.emit_glyph(cx, kit.cell_texture(kHelpFont, code, static_cast<int>(c >> 16)), pen, y, 128);
            pen += kit.glyph_adv(code, true);
        }
        y += kLineH;
    }
}

}  // namespace option
