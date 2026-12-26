#include "scenes/option_state.h"

#include "formats/key_map.h"
#include "input/pad_state.h"

namespace option {
namespace {

// sys offsets of GAME CONFIG rows 0..8 (s32, stored 1 = ON/AT, 0 = OFF/MT). Row 9 (CA SIGN) is u8 at 0x21D48.
constexpr size_t kGameS32[9] = {0x21D64, 0x21D58, 0x21D54, 0x21D50, 0x21D60, 0x21D4C, 0x21D44, 0x21D5C, 0x21D40};
constexpr size_t kOffCaSign = 0x21D48;
constexpr size_t kOffView = 0x21D68, kOffViewPoint = 0x21D69;
constexpr size_t kOffBgm = 0x21D6C, kOffSe = 0x21D6D, kOffWindow = 0x21D70;
constexpr size_t kOffRightStick = 0x21DC8, kOffDaSetup = 0x21DC4, kPlayerStride = 0x58;

// Function ids of the button assignment rows (option.md 4.5).
constexpr int kPadFuncs[Option::kButtonRows] = {8, 9, 13, 11, 10, 7, 6, 15, 12, 14};
constexpr int kWheelFuncs[9] = {13, 11, 10, 7, 6, 15, 12, 14, 1};

int step_code(int device, int row, int code, int dir) {
    if (device == 1) {
        // GT FORCE: 10..16 (10 = none).
        return 10 + (code - 10 + dir + 7) % 7;
    }
    if (device == 2) {
        // GT FORCE PRO: 0..6.
        return (code + dir + 7) % 7;
    }
    // Controller: 0..9; ACCEL (0) and BRAKE (1) skip 6 and 9.
    int c = code;
    for (int i = 0; i < 10; ++i) {
        c = (c + dir + 10) % 10;
        if (row <= 1 && (c == 6 || c == 9)) continue;
        return c;
    }
    return code;
}

}  // namespace

int Option::button_rows(int device) {
    if (device == 1) return 9;
    if (device == 2) return 8;
    return kButtonRows;
}

int Option::button_func(int device, int row) {
    return device == 0 ? kPadFuncs[row] : kWheelFuncs[row];
}

bool Option::is_duplicate(int player, int row) const {
    const int rows = button_rows(device);
    if (row < 0 || row >= rows) return false;
    const int c = btn_code[static_cast<size_t>(player)][static_cast<size_t>(row)];
    if (c == keymap::kNoCode) return false;
    for (int r = 0; r < rows; ++r) {
        if (r != row && btn_code[static_cast<size_t>(player)][static_cast<size_t>(r)] == c) return true;
    }
    return false;
}

bool Option::has_duplicate(int player) const {
    const int rows = button_rows(device);
    for (int r = 0; r < rows; ++r) {
        if (is_duplicate(player, r)) return true;
    }
    return false;
}

int64_t Option::length_in() const {
    switch (page) {
    case Page::kMenu: return page_from == first ? kBackLen : 41;
    case Page::kGame: return 20;
    case Page::kSound: return 22;
    case Page::kView: return 22;
    case Page::kDevice: return 20;
    case Page::kController: return 20;
    case Page::kWheel: return 14;
    case Page::kButtons: return 20;
    case Page::kAsk: return kDlgIn;
    case Page::kDone: return kNoticeIn;
    case Page::kLoadCard: return kLoadIn;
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
    case Page::kWheel: return 14;
    case Page::kButtons: return 16;
    case Page::kAsk: return kDlgOut;
    case Page::kDone: return kNoticeOut;
    case Page::kLoadCard: return kLoadOut;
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

void Option::load_buttons(const saveio::SaveData* save) {
    const int rows = button_rows(device);
    for (int p = 0; p < kPlayers; ++p) {
        const keymap::Map m = (save && save->usable()) ? keymap::load(*save, device, p) : keymap::defaults(device);
        btn_code[static_cast<size_t>(p)].fill(keymap::kNoCode);
        for (int r = 0; r < rows; ++r) {
            btn_code[static_cast<size_t>(p)][static_cast<size_t>(r)] = keymap::code_of(m, device, button_func(device, r));
        }
    }
}

void Option::reset_buttons_p1() {
    const int rows = button_rows(device);
    const keymap::Map m = keymap::defaults(device);
    for (int r = 0; r < rows; ++r) {
        btn_code[0][static_cast<size_t>(r)] = keymap::code_of(m, device, button_func(device, r));
    }
}

void Option::write_buttons(saveio::SaveData* save) const {
    if (!save || !save->usable()) return;
    const int rows = button_rows(device);
    for (int p = 0; p < kPlayers; ++p) {
        keymap::Map m = keymap::load(*save, device, p);
        for (int r = 0; r < rows; ++r) {
            keymap::assign(m, device, button_func(device, r), btn_code[static_cast<size_t>(p)][static_cast<size_t>(r)]);
        }
        keymap::store(*save, device, p, m);
    }
}

void Option::write_ctrl(saveio::SaveData* save) const {
    if (!save || !save->usable()) return;
    for (size_t p = 0; p < kPlayers; ++p) {
        save->set_s32(kOffRightStick + p * kPlayerStride, ctrl[0] == 0 ? 1 : 0);
        save->set_s32(kOffDaSetup + p * kPlayerStride, ctrl[1] == 0 ? 1 : 0);
    }
}

void Option::load_page(Page p, const saveio::SaveData* save) {
    if (!save || !save->usable()) {
        if (p == Page::kButtons) load_buttons(save);
        return;
    }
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
    case Page::kButtons:
        load_buttons(save);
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
    write_ctrl(save);
    for (int d = 0; d < keymap::kDevices; ++d) {
        const keymap::Map def = keymap::defaults(d);
        for (int p = 0; p < kPlayers; ++p) keymap::store(*save, d, p, def);
    }
}

void Option::enter(int64_t from, Page from_page, const saveio::SaveData* save) {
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
        if (from_page == Page::kMenu) device = 0;
        break;
    case Page::kController:
        if (from_page == Page::kDevice) {
            ctrl_row = 0;
            load_page(page, save);
        }
        break;
    case Page::kWheel:
        wheel_row = 0;
        break;
    case Page::kButtons:
        btn_from = from_page;
        btn_row = {0, 0};
        load_page(page, save);
        break;
    case Page::kView:
        view_row = 0;
        load_page(page, save);
        break;
    case Page::kAsk:
    case Page::kDone:
        break;
    case Page::kLoadCard:
        load_state = LoadState::kChecking;
        load_state_from = from + kLoadIn;
        load_cursor = 1;
        load_error_msg = 0;
        card_msg = 0;
        load_need_check = false;
        load_check_done = false;
        load_need_read = false;
        save_write_started = false;
        save_need_write = false;
        load_read_done = false;
        load_read_result = saveio::ReloadResult::kOk;
        save_write_ok = false;
        save_saved = false;
        break;
    }
}

void Option::reload_from_save(const saveio::SaveData* save) {
    reset_defaults();
    load_page(Page::kGame, save);
    load_page(Page::kSound, save);
    load_page(Page::kController, save);
    load_page(Page::kView, save);
    load_buttons(save);
}

void Option::finish_check(int64_t L, bool exists) {
    load_need_check = false;
    load_check_done = true;
    load_state_from = L;
    blink_from = L;
    if (exists) {
        load_state = LoadState::kQuestion;
        load_cursor = 1;
    } else {
        load_state = LoadState::kError;
        load_error_msg = kMsgNoFile;
    }
}

void Option::finish_save_check(int64_t L, saveio::SlotState st) {
    load_need_check = false;
    load_check_done = true;
    load_state_from = L;
    blink_from = L;
    load_state = LoadState::kQuestion;
    load_cursor = 1;
    if (st == saveio::SlotState::kNew) card_msg = kMsgSaveNew;
    else if (st == saveio::SlotState::kValid) card_msg = kMsgSaveOverwrite;
    else card_msg = kMsgSaveBroken;
}

void Option::finish_read(saveio::ReloadResult res) {
    load_need_read = false;
    load_read_done = true;
    load_read_result = res;
}

void Option::finish_write(bool ok) {
    save_need_write = false;
    load_read_done = true;
    save_write_ok = ok;
}

void Option::open(int64_t from, const saveio::SaveData* save) {
    *this = Option{};
    first = back_from = from;
    reset_defaults();
    page = Page::kMenu;
    enter(from, Page::kMenu, save);
}

void Option::open_save(int64_t from, const saveio::SaveData* save) {
    *this = Option{};
    first = back_from = from;
    reset_defaults();
    card_mode = CardMode::kSave;
    card_from_home = true;
    page = Page::kLoadCard;
    enter(from, Page::kLoadCard, save);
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
    if (page_out < 0) {
        if (page == Page::kLoadCard) {
            const int64_t check_wait = load_waits::frames(card_mode == CardMode::kSave ? kSaveCheckWait : kLoadCheckWait, 1);
            if (load_state == LoadState::kChecking && !load_check_done && !load_need_check &&
                L >= load_state_from + check_wait) {
                load_need_check = true;
            } else if (load_state == LoadState::kLoading && card_mode == CardMode::kSave) {
                if (!save_write_started && L >= load_state_from + kSaveWriteDelay) {
                    save_write_started = true;
                    save_need_write = true;
                }
                if (load_read_done && L >= load_state_from + load_waits::frames(kSaveWriteWait, kSaveWriteShort)) {
                    load_state_from = L;
                    blink_from = L;
                    if (save_write_ok) {
                        load_state = LoadState::kDone;
                    } else {
                        load_state = LoadState::kError;
                        load_error_msg = kMsgSaveFailed;
                    }
                }
            } else if (load_state == LoadState::kLoading && load_read_done &&
                       L >= load_state_from + load_waits::frames(kLoadReadWait, 1)) {
                load_state_from = L;
                blink_from = L;
                if (load_read_result == saveio::ReloadResult::kOk) {
                    load_state = LoadState::kDone;
                } else {
                    load_state = LoadState::kError;
                    load_error_msg = load_read_result == saveio::ReloadResult::kNoFile ? kMsgNoFile : kMsgBadData;
                }
            }
        }
        return;
    }
    if (L < next_from()) return;
    const int64_t at = next_from();
    const Page from_page = page;
    page = next;
    enter(at, from_page, save);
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
                card_mode = CardMode::kLoad;
                card_from_home = false;
                turn(L, Page::kLoadCard);
                return Event::kOk;
            case kSave:
                card_mode = CardMode::kSave;
                card_from_home = false;
                turn(L, Page::kLoadCard);
                return Event::kOk;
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
            turn(L, device == 0 ? Page::kController : device == 1 ? Page::kWheel : Page::kButtons);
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
            turn(L, Page::kButtons);
            return Event::kOk;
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

    case Page::kWheel:
        if (cancel) {
            turn(L, Page::kDevice);
            return Event::kCancel;
        }
        if (ok) {
            if (wheel_row != 0) return Event::kBlocked;
            turn(L, Page::kButtons);
            return Event::kOk;
        }
        if (ud != 0) return Event::kBlocked;   // CALIBRATION is never available (no wheel)
        return Event::kNone;

    case Page::kButtons:
        if (cancel) {
            turn(L, btn_from);
            return Event::kCancel;
        }
        if (ok) {
            if (has_duplicate(0)) return Event::kBlocked;
            if (device == 0) write_ctrl(save);
            write_buttons(save);
            turn(L, device == 1 ? Page::kWheel : Page::kDevice);
            return Event::kOk;
        }
        if (def) {
            reset_buttons_p1();
            return Event::kDefault;
        }
        if (ud != 0) {
            const int rows = button_rows(device);
            btn_row[0] = (btn_row[0] + ud + rows) % rows;
            blink_from = L;
            return Event::kMove;
        }
        if (lr != 0) {
            int& c = btn_code[0][static_cast<size_t>(btn_row[0])];
            c = step_code(device, btn_row[0], c, lr);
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

    case Page::kLoadCard:
        if (load_state == LoadState::kQuestion) {
            if (ud != 0) {
                load_cursor ^= 1;
                blink_from = L;
                return Event::kMove;
            }
            if (ok) {
                if (load_cursor == 1) {
                    if (card_from_home) {
                        save_saved = false;
                        leave = L;
                    } else {
                        turn(L, Page::kMenu);
                    }
                } else {
                    load_state = LoadState::kLoading;
                    load_state_from = L + 1;
                    load_read_done = false;
                    if (card_mode == CardMode::kSave) {
                        // FUN_0036A4F0: sys+0xC14 = 1 is set on YES even if the save then fails.
                        if (save && save->usable()) save->set_s32(0xC14, 1);
                        save_write_started = false;
                        save_need_write = false;
                        save_write_ok = false;
                    } else {
                        load_need_read = true;
                    }
                }
                return Event::kOk;
            }
            if (cancel) {
                if (card_mode == CardMode::kSave) {
                    // save_system_data.md 2.3: CANCEL only moves the cursor to NO (cue 2).
                    if (load_cursor != 1) blink_from = L;
                    load_cursor = 1;
                } else {
                    turn(L, Page::kMenu);
                }
                return Event::kCancel;
            }
        } else if (load_state == LoadState::kDone || load_state == LoadState::kError) {
            if (ok) {
                if (card_from_home) {
                    save_saved = (load_state == LoadState::kDone);
                    leave = L;
                } else {
                    turn(L, Page::kMenu);
                }
                return Event::kOk;
            }
        }
        return Event::kNone;
    }
    return Event::kNone;
}

}  // namespace option
