#pragma once
// The pages after a won rival race (screen 9, states 0x12..0x15, 0x19, 0x1A; go_pass.md 6.5): the part, the car, the prize or the data
// of the rival that the win brought, or the higher C-Lv after a CATEGORY RACE (screen 2, state 0x10; category_race.md 7.4), one after the other, each with OK. Then the map of the parking area.
#include <climits>
#include <cstdint>
#include <vector>

#include "game/dealer.h"
#include "game/part_list.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/load_waits.h"
#include "ui/gs_draw.h"

namespace garage {

struct WonItem {
    enum class Kind { kPart, kCar, kPrize, kRival, kLevel };
    Kind kind = Kind::kPart;
    int value = 0;   // part id, owned car, prize, rival, C-Lv
};

struct BattleNotice {
    enum class Event { kNone, kBox, kOk };
    static constexpr int64_t kNoticeAfterRace = 167;   // OK on the result -> first label, in the original
    static constexpr int64_t kCarRead = 49, kTurnLead = 3, kPrizeRead = 14, kPrizeHold = 14;
    static constexpr int64_t kFadeIn = 20, kFadeOut = 40, kPageIn = 20;

    void open(int64_t first, std::vector<WonItem> items);
    // Call before the input. true = another page has begun.
    bool update(int64_t L);
    Event tick(int64_t L, uint16_t edges);

    const WonItem& item() const { return items[static_cast<size_t>(index)]; }
    bool last() const { return index + 1 >= static_cast<int>(items.size()); }
    bool last_shown(int64_t L) const { return !items.empty() && !reads() && last() && out >= 0 && L < end(); }
    int64_t end() const { return out + kFadeOut; }               // first black label after the last page
    int64_t next_from() const { return end() + load_waits::frames(gap, 1); }
    bool reads() const { return item().kind == WonItem::Kind::kCar || item().kind == WonItem::Kind::kPrize; }   // a model comes from the disc
    int64_t input_from() const { return ready < 0 ? INT64_MAX : ready + kPageIn; }
    int black(int64_t L) const;                                   // 0 .. 128

    static constexpr int64_t kGap = 100, kGapLevel = 1;   // black after a page; hardly any after the C-Lv, which stays on screen 2
    int64_t gap = kGap;
    std::vector<WonItem> items;
    int index = 0;
    int64_t from = 0;     // first label of the page
    int64_t ready = -1;   // the car or the prize is there
    int64_t box = -1;     // the box over the car
    int64_t out = -1;     // OK
};

class BattleNoticeArt {
public:
    // The packages of the pages, added to the kit.
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // What lies under the 3D layer; `cover` = weight of the picture that hides the prize while it is read.
    static void backdrop(const home::HomeArt& kit, int64_t L, const BattleNotice& v, const GpuTexture& target, std::vector<GsDraw>& out, double title);
    // The texts, plates, header, help bar and the fades.
    static void draw(const home::HomeArt& kit, int64_t L, const BattleNotice& v, const game::PartList& parts, const game::DealerData& prices,
                     const GpuTexture& fb, std::vector<GsDraw>& out);
};

}  // namespace garage
