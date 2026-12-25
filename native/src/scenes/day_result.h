#pragma once
// TODAY'S RESULT (night HOME state 1, packages 0x55 = TOC 19578 and 0x56 = TOC 19579, native/docs/scenes/home.md 4.7).
// Opened from night HOME icon 4 (GO DAY TIME) with no fade; OK starts a 40-label fade to black followed by the day HOME.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/load_waits.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace dayres {

constexpr int64_t kFadeOut = 40;
constexpr int kVisibleRows = 5;   // the sixth row of the package is only used while the list moves

// Delay from OK on TODAY'S RESULT to the first draw label of the day HOME (40-label fade + load wait).
inline int64_t fade_delay() { return kFadeOut + load_waits::frames(22, 1); }

struct BattleRow {
    int rival_id = -1;
    int wins = 0;
    int losses = 0;
};

struct TodayResults {
    int today_wins = 0;
    int today_losses = 0;
    int total_wins = 0;
    int total_losses = 0;
    int entry_count = 0;          // rivals raced today
    std::vector<BattleRow> rows;
};

// The statistics of the save that FUN_00245A30 writes on the screen (home.md, "TODAY.S RESULT data").
TodayResults today_results(const saveio::SaveData* save);

// Sequence lengths read from the motion bank (19297); defaults match home.md 4.7.
struct SeqLens {
    int64_t bg_in = 40;     // 0x208 (19578 slot 0)
    int64_t bg_loop = 140;  // 0x2C5 (19578 slot 1)
    int64_t panel_in = 50;  // 0x209 (19579 slot 0)
};

struct DayResult {
    enum class Event { kNone, kMove, kOk };

    void open(int64_t from, const saveio::SaveData* save);
    Event tick(int64_t L, uint16_t edges, const SeqLens& lens);

    bool texts_ready(int64_t L, const SeqLens& lens) const { return L >= first + lens.panel_in; }
    bool steady(int64_t L, const SeqLens& lens) const { return leave_at < 0 && texts_ready(L, lens); }
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + fade_delay() : -1; }

    int64_t first = 0;
    int64_t leave_at = -1;
    int scroll = 0;       // scr+0xD4
    int max_scroll = 0;   // scr+0xDC: entry_count < 6 ? 0 : entry_count - 5
    int64_t arrows_from = 0;
    TodayResults data;
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct DayResultLog {
    std::array<DayResult, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const DayResult& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const DayResult& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

class DayResultArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    static void draw(const home::HomeArt& kit, int64_t L, const DayResult& v, const SeqLens& lens,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static double pulse(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
    static void put_percent(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int wins, int losses);
};

}  // namespace dayres
