#pragma once
// OPTION / GAME OPTION (screen 0x16, native/docs/scenes/option.md): menu, GAME / SOUND / VIEW / KEY CONFIG pages
// and ALL DEFAULT dialogs as a function of the reference label L (home_state.h).
#include <algorithm>
#include <array>
#include <cstdint>

#include "formats/save_data.h"
#include "formats/save_writer.h"
#include "scenes/load_waits.h"

namespace option {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int64_t kBackLen = 60;   // the backdrop comes in; the menu waits for it the first time
// Load times of the original after the fade-out, by the screen that follows.
constexpr int64_t kWaitHome = 22, kWaitSelect = 12;
inline int64_t leave_delay(int64_t wait) { return kFadeOut + load_waits::frames(wait, 1); }

struct Option {
    enum class Page { kMenu, kGame, kSound, kDevice, kController, kWheel, kButtons, kView, kAsk, kDone, kLoadCard };
    enum class CardMode { kLoad, kSave };
    enum class LoadState { kChecking, kQuestion, kLoading, kDone, kError };
    enum Item { kGameConfig, kSoundConfig, kKeyConfig, kViewConfig, kLoad, kSave, kAllDefault, kItems };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave, kVolume, kDefault };

    static constexpr int kGameRows = 10, kSoundRows = 3, kDevices = 3, kCtrlRows = 2, kWheelRows = 2, kButtonRows = 10, kViewRows = 2, kPlayers = 2;
    static constexpr int kMaxVolume = 15, kViewPoints = 5, kCaSigns = 3;
    static constexpr int64_t kDlgIn = 28, kDlgOut = 26, kNoticeIn = 19, kNoticeOut = 17;
    static constexpr int64_t kLoadIn = 30, kLoadOut = 30;
    static constexpr int64_t kLoadCheckWait = 35, kLoadReadWait = 55;
    static constexpr int64_t kSaveCheckWait = 32, kSaveWriteDelay = 10, kSaveWriteWait = 151, kSaveWriteShort = 60;   // measured in PCSX2_ref (option.md 11.7)
    static constexpr uint32_t kMsgNoFile = 0x418, kMsgBadData = 0x429;
    static constexpr uint32_t kMsgSaveNew = 0x41D, kMsgSaveOverwrite = 0x41E, kMsgSaveBroken = 0x41F, kMsgSaveFailed = 0x427;

    void open(int64_t from, const saveio::SaveData* save);
    void open_save(int64_t from, const saveio::SaveData* save);
    void update(int64_t L, const saveio::SaveData* save);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save);
    void finish_check(int64_t L, bool exists);
    void finish_save_check(int64_t L, saveio::SlotState st);
    void finish_read(saveio::ReloadResult res);
    void finish_write(bool ok);
    void reload_from_save(const saveio::SaveData* save);

    int64_t length_in() const;
    int64_t length_out() const;
    int64_t next_from() const { return page_out + length_out() + 2; }
    int64_t steady_from() const { return is_dialog(page) ? dlg_from + length_in() : page_from + length_in(); }
    bool steady(int64_t L) const { return is_dialog(page) ? (dlg_out < 0 && L > dlg_from + length_in()) : (page_out < 0 && L > page_from + length_in()); }
    static bool is_dialog(Page p) { return p == Page::kAsk || p == Page::kDone; }
    static int button_rows(int device);
    static int button_func(int device, int row);
    bool has_duplicate(int player) const;
    bool is_duplicate(int player, int row) const;

    int64_t first = 0;
    Page page = Page::kMenu, next = Page::kMenu;
    int64_t page_from = 0, page_out = -1;
    int64_t back_from = 0;
    int64_t leave = -1;
    int64_t dlg_from = 0, dlg_out = -1;

    int item = 0;          // kept across subpages
    int game_row = 0;
    int sound_row = 0;
    int device = 0;
    int ctrl_row = 0;
    int wheel_row = 0;
    std::array<int, kPlayers> btn_row{};
    Page btn_from = Page::kDevice;
    int view_row = 0;
    int ask_cursor = 0;    // 0 YES, 1 NO

    std::array<int, kGameRows> game{};       // widget index: 0..1 (rows 0..8), 0..2 (row 9)
    int bgm = kMaxVolume, se = kMaxVolume;   // 0..15
    int old_bgm = kMaxVolume, old_se = kMaxVolume;
    int window = 0;                          // 0 CLOSE, 1 OPEN
    std::array<int, kCtrlRows> ctrl{1, 0};   // 0 ON, 1 OFF (defaults: OFF, ON)
    std::array<std::array<int, kButtonRows>, kPlayers> btn_code{};
    int view = 0;                            // 0 DRIVER'S, 1 BEHIND
    int view_point = 2;                      // 0..4 (shown as 1..5)

    CardMode card_mode = CardMode::kLoad;
    bool card_from_home = false;             // opened directly from END GAME (no OPTION list)
    bool save_saved = false;                 // END GAME save ended in state 0x18 (written)
    LoadState load_state = LoadState::kChecking;
    int64_t load_state_from = 0;
    int load_cursor = 1;                     // 0 YES, 1 NO (starts on NO)
    uint32_t load_error_msg = 0;             // 0x418, 0x429 or 0x427
    uint32_t card_msg = 0;                   // question message in save mode (0x41D / 0x41E / 0x41F)
    bool load_need_check = false;
    bool load_check_done = false;
    bool load_need_read = false;
    bool save_write_started = false;
    bool save_need_write = false;
    bool load_read_done = false;
    saveio::ReloadResult load_read_result = saveio::ReloadResult::kOk;
    bool save_write_ok = false;

    int64_t blink_from = 0;

private:
    void enter(int64_t from, Page from_page, const saveio::SaveData* save);
    void turn(int64_t L, Page to);
    void load_page(Page p, const saveio::SaveData* save);
    void reset_defaults();
    void load_buttons(const saveio::SaveData* save);
    void reset_buttons_p1();
    void write_buttons(saveio::SaveData* save) const;
    void write_game(saveio::SaveData* save) const;
    void write_view(saveio::SaveData* save) const;
    void write_sound(saveio::SaveData* save) const;
    void write_volumes(saveio::SaveData* save) const;
    void write_ctrl(saveio::SaveData* save) const;
    void apply_all_defaults(saveio::SaveData* save);
};

// The picture is some labels behind the input: the states of the last labels.
struct OptionLog {
    std::array<Option, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Option& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Option& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace option
