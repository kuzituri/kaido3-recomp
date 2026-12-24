#pragma once
// PARTS LIBRARY (screen 0x17, native/docs/scenes/parts_library.md): EQUIPMENT, SCRAP PARTS and TAKE OFF PARTS.
// Opened from TUNE UP sub menu (state 1). Writes to the save in memory only when leaving a done popup.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "game/part_list.h"
#include "scenes/list_view.h"
#include "scenes/load_waits.h"
#include "scenes/setting_state.h"
#include "vfs/file_source.h"

namespace partslib {

constexpr int64_t kFadeOut = setting::kFadeOut;
constexpr int64_t kFadeInLen = setting::kFadeInLen;
constexpr int64_t kScrapListInLen = 40;     // 19574 seq 0x21D; the rows come with 0x20C (30)
constexpr int64_t kScrapPopupInLen = 25;    // 19575 seq 0x21F
constexpr int64_t kScrapPopupOutLen = 24;   // 19575 seq 0x220
constexpr int64_t kNoticeInLen = 17;        // 19306 seq 0x8
constexpr int64_t kNoticeOutLen = 15;       // 19306 seq 0x9
constexpr int kScrapLines = 10;

inline int64_t parts_first_delay() { return kFadeOut + load_waits::frames(48, 1); }
inline int64_t inner_fade_delay() { return kFadeOut; }   // the new page follows at once
inline int64_t parts_back_delay() { return setting::setting_back_delay() - 2; }

struct PartsData {
    bool valid = false;
    game::PartList parts;
    const IFileSource* game = nullptr;
};

bool load_data(const IFileSource& game, const saveio::SaveData& save, PartsData& out, std::string& err);

struct Parts {
    enum class Page {
        kEquipIcons,
        kEquipRows,
        kCannotFit,
        kHelp,
        kPartList,
        kOptionList,
        kInstallPoint,
        kColorList,
        kDressPreview,
        kEquipConfirm,
        kEquipDone,
        kWheelSide,
        kWheelList,
        kWheelOffset,
        kMufflerList,
        kMufflerTip,
        kEquipConfirm2,
        kEquipDone2,
        kTurboTooLow,
        kScrapList,
        kScrapPopup,
        kScrapDone,
        kTakeOffIcons,
        kTakeOffRows,
        kTakeOffEmpty,
        kTakeOffWarn,
        kTakeOffConfirm,
        kTakeOffDone,
    };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    static bool is_dialog(Page p);
    static bool is_ok_only_dialog(Page p);

    void open(int64_t from, int entry_mode, const saveio::SaveData* save, const PartsData& data);
    void fade_to(int64_t L, Page to);
    void update(int64_t L, const saveio::SaveData* save, const PartsData& data);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const PartsData& data);

    int64_t length_in(Page p) const;
    int64_t length_out(Page p) const;
    int64_t steady_from() const;
    bool fading_inner(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at && L < fade_in_at; }
    bool dialog_steady(int64_t L) const;
    bool steady(int64_t L) const;
    bool active(int64_t L) const { return L >= first && (leave < 0 || L < leave + kFadeOut); }
    uint32_t help_bar_msg() const;

    // Timing and page state
    int64_t first = 0;
    int entry = 0;
    Page page = Page::kScrapList, under = Page::kScrapList;
    Page next = Page::kScrapList, prev = Page::kScrapList;
    int64_t page_from = 0, page_out = -1;
    int64_t dlg_from = 0, dlg_out = -1;
    int64_t back_from = 0;
    int64_t leave = -1;
    int64_t blink_from = 0;
    int64_t arrow_from = 0;

    // Inner fade transition (40 out, 1 black, 20 in)
    int64_t fade_out_at = -1;
    int64_t fade_in_at = -1;
    Page fade_target = Page::kScrapList;

    // Cursors and state
    int cat = 0;
    int row = 0;
    int list_cursor = 0;
    int list_top = 0;
    int side = 0;
    int ask = 0;   // 0 = YES, 1 = NO

    // Scrap state
    garage::ListView scrap_list;
    std::vector<game::PartList::Spare> spares;
    int scrap_part_id = -1;
    int scrap_qty = 1;
    int scrap_max = 1;
    int scrap_distinct_before = 0;

    std::array<uint8_t, game::kSaveCarBytes> rec = {};
    int written = 0;

private:
    void rebuild_spares(const saveio::SaveData* save, const PartsData& data, bool keep_pos);
    void open_dialog(int64_t L, Page dlg, int preset_ask);
    void close_dialog(int64_t L, Page back_to);
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct PartsLog {
    std::array<Parts, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Parts& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Parts& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace partslib
