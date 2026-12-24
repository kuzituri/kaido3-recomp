#include "scenes/option_state.h"

#include "input/pad_state.h"

namespace option {
namespace {

// sys offsets of GAME CONFIG rows 0..8 (s32, stored 1 = ON/AT, 0 = OFF/MT). Row 9 (CA SIGN) is u8 at 0x21D48.
constexpr size_t kGameS32[9] = {0x21D64, 0x21D58, 0x21D54, 0x21D50, 0x21D60, 0x21D4C, 0x21D44, 0x21D5C, 0x21D40};
constexpr size_t kOffCaSign = 0x21D48;
constexpr size_t kOffView = 0x21D68, kOffViewPoint = 0x21D69;
constexpr size_t kOffBgm = 0x21D6C, kOffSe = 0x21D6D, kOffWindow = 0x21D70;
constexpr size_t kOffRightStick = 0x21DC8, kOffDaSetup = 0x21DC4, kPlayerStride = 0x58;

}  // namespace

bool later(Option::Page page, int device) {
    return page == Option::Page::kController || (page == Option::Page::kDevice && device > 0);
}

int64_t Option::length_in() const {
    switch (page) {
    case Page::kMenu: return page_from == first ? kBackLen : 41;
    case Page::kGame: return 20;
    case Page::kSound: return 22;
    case Page::kView: return 22;
    case Page::kDevice: return 20;
    case Page::kController: return 20;
    case Page::kAsk: return kDlgIn;
    case Page::kDone: return kNoticeIn;
    }
    return 0;
}

int64_t Option::length_out() const {
    switch (page) {
    case Page::kMenu: return 17;
    case Page::kGame: return 16;
    case Page::kSound: return 12;
    case Page::kView: return 14;
    case Page::kDevice: return 14;
    case Page::kController: return 14;
    case Page::kAsk: return kDlgOut;
    case Page::kDone: return kNoticeOut;
    }
    return 0;
}

void Option::reset_defaults() {
    game.fill(0);
    bgm = se = kMaxVolume;
    old_bgm = old_se = kMaxVolume;
    window = 0;
    ctrl = {1, 0};
    view = 0;
    view_point = 2;
}

void Option::load_page(Page p, const saveio::SaveData* save) {
    if (!save || !save->usable()) return;
    switch (p) {
    case Page::kGame:
        for (int r = 0; r < 9; ++r) game[static_cast<size_t>(r)] = save->s32(kGameS32[r]) != 0 ? 0 : 1;
        game[9] = std::clamp<int>(save->u8(kOffCaSign), 0, kCaSigns - 1);
        break;
    case Page::kSound:
        bgm = std::clamp<int>(save->u8(kOffBgm), 0, kMaxVolume);
        se = std::clamp<int>(save->u8(kOffSe), 0, kMaxVolume);
        old_bgm = bgm;
        old_se = se;
        window = save->s32(kOffWindow) != 0 ? 1 : 0;
        break;
    case Page::kController:
        ctrl[0] = save->s32(kOffRightStick) != 0 ? 0 : 1;
        ctrl[1] = save->s32(kOffDaSetup) != 0 ? 0 : 1;
        break;
    case Page::kView:
        view = save->u8(kOffView) != 0 ? 1 : 0;
        view_point = std::clamp<int>(save->u8(kOffViewPoint), 0, kViewPoints - 1);
        break;
    default: break;
    }
}

void Option::write_game(saveio::SaveData* save) const {
    if (!save || !save->usable()) return;
    for (int r = 0; r < 9; ++r) save->set_s32(kGameS32[r], game[static_cast<size_t>(r)] == 0 ? 1 : 0);
    save->set_u8(kOffCaSign, static_cast<uint8_t>(game[9]));
}

void Option::write_view(saveio::SaveData* save) const {
    if (!save || !save->usable()) return;
    save->set_u8(kOffView, static_cast<uint8_t>(view));
    save->set_u8(kOffViewPoint, static_cast<uint8_t>(view_point));
}

void Option::write_volumes(saveio::SaveData* save) const {
    if (!save || !save->usable()) return;
    save->set_u8(kOffBgm, static_cast<uint8_t>(bgm));
    save->set_u8(kOffSe, static_cast<uint8_t>(se));
}

void Option::write_sound(saveio::SaveData* save) const {
    if (!save || !save->usable()) return;
    write_volumes(save);
    save->set_s32(kOffWindow, window);
}

// FUN_00157230 / FUN_001571D0 / 1F0 / 200 / 160: ALL DEFAULT writes every value for both players.
void Option::apply_all_defaults(saveio::SaveData* save) {
    reset_defaults();
    if (!save || !save->usable()) return;
    write_game(save);
    write_view(save);
    write_sound(save);
    for (size_t p = 0; p < 2; ++p) {
        save->set_s32(kOffRightStick + p * kPlayerStride, 0);
        save->set_s32(kOffDaSetup + p * kPlayerStride, 1);
    }
}

void Option::enter(int64_t from, const saveio::SaveData* save) {
    page_from = from;
    page_out = -1;
    dlg_out = -1;
    blink_from = from + length_in();
    switch (page) {
    case Page::kMenu:
        break;
    case Page::kGame:
        game_row = 0;
        load_page(page, save);
        break;
    case Page::kSound:
        sound_row = 0;
        load_page(page, save);
        break;
    case Page::kDevice:
        device = 0;
        break;
    case Page::kController:
        ctrl_row = 0;
        load_page(page, save);
        break;
    case Page::kView:
        view_row = 0;
        load_page(page, save);
        break;
    case Page::kAsk:
    case Page::kDone:
        break;
    }
}

void Option::open(int64_t from, const saveio::SaveData* save) {
    *this = Option{};
    first = back_from = from;
    reset_defaults();
    page = Page::kMenu;
    enter(from, save);
}

void Option::turn(int64_t L, Page to) {
    next = to;
    page_out = L;
}

void Option::update(int64_t L, const saveio::SaveData* save) {
    if (is_dialog(page)) {
        if (dlg_out < 0 || L < dlg_out + length_out()) return;
        const int64_t at = dlg_out + length_out();
        page = next;
        dlg_out = -1;
        if (page == Page::kDone) {
            dlg_from = at;
            blink_from = at + kNoticeIn;
        } else {
            blink_from = at;
        }
        return;
    }
    if (page_out < 0 || L < next_from()) return;
    const int64_t at = next_from();
    page = next;
    enter(at, save);
}

Option::Event Option::tick(int64_t L, uint16_t edges, saveio::SaveData* save) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const bool def = pressed(pad::kR1);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    switch (page) {
    case Page::kMenu:
        if (cancel) {
            leave = L;
            return Event::kLeave;
        }
        if (ok) {
            switch (item) {
            case kGameConfig: turn(L, Page::kGame); return Event::kOk;
            case kSoundConfig: turn(L, Page::kSound); return Event::kOk;
            case kKeyConfig: turn(L, Page::kDevice); return Event::kOk;
            case kViewConfig: turn(L, Page::kView); return Event::kOk;
            case kLoad:
            case kSave: return Event::kBlocked;
            case kAllDefault:
                page = Page::kAsk;
                ask_cursor = 0;
                dlg_from = L + 1;
                dlg_out = -1;
                blink_from = dlg_from + kDlgIn;
                return Event::kOk;
            default: return Event::kNone;
            }
        }
        if (lr != 0) {
            item = (item + lr + kItems) % kItems;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;

    case Page::kGame:
        if (cancel) {
            turn(L, Page::kMenu);
            return Event::kCancel;
        }
        if (ok) {
            write_game(save);
            turn(L, Page::kMenu);
            return Event::kOk;
        }
        if (def) {
            game.fill(0);
            return Event::kDefault;
        }
        if (ud != 0) {
            game_row = (game_row + ud + kGameRows) % kGameRows;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0) {
            const int n = game_row == 9 ? kCaSigns : 2;
            game[static_cast<size_t>(game_row)] = (game[static_cast<size_t>(game_row)] + lr + n) % n;
            return Event::kMove;
        }
        return Event::kNone;

    case Page::kSound:
        if (cancel) {
            bgm = old_bgm;
            se = old_se;
            write_volumes(save);
            turn(L, Page::kMenu);
            return Event::kCancel;
        }
        if (ok) {
            write_sound(save);
            turn(L, Page::kMenu);
            return Event::kOk;
        }
        if (def) {
            bgm = se = kMaxVolume;
            window = 0;
            write_volumes(save);
            return Event::kDefault;
        }
        if (ud != 0) {
            sound_row = (sound_row + ud + kSoundRows) % kSoundRows;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0) {
            if (sound_row == 2) {
                window ^= 1;
                return Event::kMove;
            }
            int& v = sound_row == 0 ? bgm : se;
            const int nv = v + lr;
            if (nv < 0 || nv > kMaxVolume) return Event::kBlocked;
            v = nv;
            write_volumes(save);
            return Event::kVolume;
        }
        return Event::kNone;

    case Page::kDevice:
        if (cancel) {
            turn(L, Page::kMenu);
            return Event::kCancel;
        }
        if (ok) {
            if (later(page, device)) return Event::kBlocked;
            turn(L, Page::kController);
            return Event::kOk;
        }
        if (ud != 0) {
            device = (device + ud + kDevices) % kDevices;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;

    case Page::kController:
        if (cancel) {
            turn(L, Page::kDevice);
            return Event::kCancel;
        }
        if (ok) {
            if (later(page, device)) return Event::kBlocked;
            return Event::kNone;
        }
        if (def) {
            ctrl = {1, 0};
            return Event::kDefault;
        }
        if (ud != 0) {
            ctrl_row = (ctrl_row + ud + kCtrlRows) % kCtrlRows;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0) {
            ctrl[static_cast<size_t>(ctrl_row)] ^= 1;
            return Event::kMove;
        }
        return Event::kNone;

    case Page::kView:
        if (cancel) {
            turn(L, Page::kMenu);
            return Event::kCancel;
        }
        if (ok) {
            write_view(save);
            turn(L, Page::kMenu);
            return Event::kOk;
        }
        if (def) {
            view = 0;
            view_point = 2;
            return Event::kDefault;
        }
        if (ud != 0) {
            view_row = (view_row + ud + kViewRows) % kViewRows;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0) {
            if (view_row == 0) view ^= 1;
            else view_point = (view_point + lr + kViewPoints) % kViewPoints;
            return Event::kMove;
        }
        return Event::kNone;

    case Page::kAsk:
        if (ud != 0) {
            ask_cursor ^= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (ok) {
            dlg_out = L + 1;
            next = ask_cursor == 0 ? Page::kDone : Page::kMenu;
            return Event::kOk;
        }
        if (cancel) {
            if (ask_cursor == 0) {
                ask_cursor = 1;
                blink_from = L;
                return Event::kCancel;
            }
            dlg_out = L + 1;
            next = Page::kMenu;
            return Event::kCancel;
        }
        return Event::kNone;

    case Page::kDone:
        if (ok) {
            apply_all_defaults(save);
            dlg_out = L + 1;
            next = Page::kMenu;
            return Event::kOk;
        }
        if (cancel) return Event::kCancel;
        return Event::kNone;
    }
    return Event::kNone;
}

}  // namespace option
