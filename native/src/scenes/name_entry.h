#pragma once
// NEW GAME / ADVANCE NEW GAME name entry screen (screen 0x00, packages 19376..19378, native/docs/scenes/new_game.md 2).
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game/new_game.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/load_waits.h"
#include "scenes/scene.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"

namespace nameentry {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int64_t kMaxLen = 10;

// Delay from sub menu OK (NEW GAME / ADVANCE NEW GAME) to the first draw label of name entry.
inline int64_t entry_delay_from_select() { return kFadeOut + load_waits::frames(6, 1); }

struct SeqLens {
    int64_t bg_in = 30;       // 0x5F (19376)
    int64_t kb_in = 30;       // 0x60 (19377 slot 0)
    int64_t kb_to_q = 30;     // 0x62 (keyboard -> question)
    int64_t q_to_kb = 30;     // 0x61 (question -> keyboard)
    int64_t q_open = 19;      // 0x64 (19378 open)
    int64_t q_close = 19;     // 0x65 (19378 close)
};

struct NameEntryState {
    enum class Phase {
        kOpening,
        kKeyboard,
        kToQuestionKb,   // seq 0x62 running
        kToQuestionAsk,  // seq 0x64 running
        kQuestion,
        kToKeyboardAsk,  // seq 0x65 running
        kToKeyboardKb,   // seq 0x61 running
        kFadeCancel,     // leaving to mode select
        kFadeYes,        // starting new game
    };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };

    void open(int64_t from, bool advance_mode);
    void update(int64_t L, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges);

    bool draw_question() const {
        return phase == Phase::kToQuestionAsk || phase == Phase::kQuestion || phase == Phase::kToKeyboardAsk;
    }
    bool kb_hl_visible() const { return phase == Phase::kKeyboard; }
    bool q_texts_visible() const { return phase == Phase::kQuestion; }
    int64_t cancel_exit_label() const { return phase == Phase::kFadeCancel ? leave_at + kFadeOut + load_waits::frames(19, 1) : -1; }
    int64_t yes_exit_label() const { return phase == Phase::kFadeYes ? leave_at + kFadeOut : -1; }
    int cursor_index() const { return row == 5 ? 65 : row * 13 + col; }

    int64_t first = 0;
    bool advance = false;
    Phase phase = Phase::kOpening;
    int64_t phase_from = 0;
    int64_t blink_from = 0;
    int64_t leave_at = -1;

    int row = 0;
    int col = 0;
    int kept_col = 0;
    int q_cursor = 0;      // 0 = YES, 1 = NO
    int length = 0;
    game::NameCells name{};
};

struct NameEntryLog {
    std::array<NameEntryState, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const NameEntryState& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const NameEntryState& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

class NameEntryArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    static void draw(const home::HomeArt& kit, int64_t L, const NameEntryState& v, const SeqLens& lens,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static double blink_alpha(const home::HomeArt& kit, int seq_id, int64_t t);
    static void draw_question_text(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, const garage::TestRunArt::Boxes& boxes, uint32_t mid);
};

class NameEntryScene : public Scene {
public:
    NameEntryScene(bool log_events, const IFileSource& game, home::HomeArt& kit)
        : log_(log_events), game_(&game), kit_(&kit) {}

    bool load(Renderer& r, std::string& err) override;
    void unload(Renderer& r) override;
    void tick() override;
    void draw(SpriteBatch& batch) override { (void)batch; }
    void draw_gs(GsBatch& gs, uint64_t frame);

    void set_clock(uint64_t t) { clock_ = t; }
    void start(int64_t first_label, bool advance_mode);

    int64_t cancel_exit_label() const { return now_.cancel_exit_label(); }
    int64_t yes_exit_label() const { return now_.yes_exit_label(); }
    const game::NameCells& name() const { return now_.name; }
    bool advance() const { return now_.advance; }

private:
    bool log_;
    const IFileSource* game_;
    home::HomeArt* kit_;
    SeqLens lens_;
    NameEntryState now_;
    NameEntryLog log_of_;
    uint64_t clock_ = 0;
    GpuTexture fb_, out_;
};

}  // namespace nameentry
