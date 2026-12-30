#pragma once
// The pages behind PLAYER'S CAR (screen 0x19, car_select.md): the list of the owned cars with its sort menu, and the pages of STATE CAR.
// They replace the 3D view, with a black fade both ways. All labels as in garage_state.h.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/part_list.h"
#include "scenes/garage_state.h"
#include "scenes/list_view.h"
#include "vfs/file_source.h"

namespace garage {

// One owned car as the list shows it.
struct OwnedCar {
    uint32_t car = 0;                       // car DB id
    int maker = 0, drive = 0;               // drive: FF, FR, MR, RR, 4WD
    int paint = -1;                         // -1 = none
    std::array<uint32_t, 2> colour{};       // 0xBBGGRR of the two paints
    float mileage = 0.0f;
    int price = 0;                          // in units of 1,000 CP
};
using OwnedCars = std::vector<OwnedCar>;

// What the pages of STATE CAR show.
struct CarSheet {
    int index = -1;                         // owned car, -1 = the rival car
    uint32_t car = 0;                       // car DB id
    int maker = 0, drive = 0;
    std::array<uint8_t, 0xD8> rec{};        // its record of the save
    int engine_match = 0, turbo_match = 0;  // game::parts_match
    std::vector<game::PartList::Spare> spares;
    bool in_shop = false;                   // opened in a CAR DEALER: no page of the spare parts
    // Two kinds of rival cars have no list of their parts.
    bool no_parts() const { return rec[0xC4] == 2 || rec[0xC4] == 3; }
};

// What the pages need of the car DB.
class CarCatalog {
public:
    enum Sort { kFf, kFr, kMr, k4wd, kRange, kPrice, kDefault, kSorts };
    bool load(const IFileSource& game, std::string& err);
    OwnedCars owned(const saveio::SaveData& s) const;
    CarSheet sheet(const saveio::SaveData& s, int index) const;
    CarSheet sheet(const saveio::SaveData& s, const uint8_t* rec) const;
    const game::PartList& parts() const { return parts_; }
    // FUN_00325D30: the places the cars have now, in their new order.
    std::vector<int> sorted(const OwnedCars& cars, int by) const;

private:
    struct Facts {
        uint8_t maker = 0, drive = 0;
        std::array<uint8_t, 16 * 16> paints{};   // rows of four colours: hue, saturation, value
    };
    std::vector<Facts> cars_;
    game::PartList parts_;
    std::array<uint8_t, 32> maker_rank_{};
};

// Black between the fade-out of one side and the first label of the other.
inline int64_t car_pages_open_delay() { return load_waits::frames(1, 1); }

struct CarPages {
    enum class Page { kList, kSort, kSpec, kParts, kSpare };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kChosen, kLeave };   // kChosen, kLeave: back to the cars or their menu
    static constexpr int kLines = 7, kSpareLines = 10, kPartPages = 4;
    static constexpr int64_t kListIn = 30, kSortIn = 32, kSortOut = 24;
    static constexpr int64_t kSpecIn = 30, kAside = 20, kTurn = 10;   // a page of STATE CAR grows, moves sideways, moves up or down

    void open_list(int64_t from, std::shared_ptr<const OwnedCars> owned, int current, int shown);
    void open_sheet(int64_t from, std::shared_ptr<const CarSheet> of, int current);
    // Call before the input and before drawing. true = the list is to be sorted by `by` now: see resorted().
    bool update(int64_t L);
    void resorted(std::shared_ptr<const OwnedCars> owned, int current);
    Event tick(int64_t L, uint16_t edges);
    void close(int64_t L) { leave = L; }

    bool active(int64_t L) const { return first >= 0 && L >= first && (leave < 0 || L < end()); }
    int64_t end() const { return leave + kCancelFade + car_pages_open_delay(); }   // first label of the cars or their menu
    int64_t length_in() const { return page == Page::kList ? still ? 0 : kListIn : page == Page::kSort ? kSortIn : aside_in == 0 ? kSpecIn : kAside; }
    int64_t length_out() const { return fading() ? kCancelFade : page == Page::kSort ? kSortOut : kAside; }
    int64_t next_from() const { return page_out + length_out() + 1; }
    bool open_at(int64_t L) const { return page_out < 0 && leave < 0 && L > steady_from(); }
    int64_t steady_from() const { return std::max(page_from + length_in(), turned >= 0 ? turned + kTurn : 0); }
    bool fading() const { return page_out >= 0 && sorted; }

    int64_t first = -1, leave = -1;
    Page page = Page::kList;
    int64_t page_from = 0;     // first label of the page
    int64_t page_out = -1;     // press that leaves the sort menu
    int64_t fade_from = 0;     // start of the last fade from black
    bool still = false;        // the list was under the sort menu: it is there without its entry animation
    bool sorted = false;       // the sort menu was left by OK
    ListView list, sorts;
    std::shared_ptr<const OwnedCars> cars;
    int current = -1;          // the car in use, -1 = the rival car
    // STATE CAR: SPEC, EQUIPMENT (four pages, one under the other) and PARTS stand side by side.
    std::shared_ptr<const CarSheet> sheet;
    Page next = Page::kSpec;   // the page that follows a move sideways
    int aside_in = 0;          // where the page came from: +1 = from the right, -1 = from the left, 0 = from the menu
    int aside_out = 0;         // and where the view goes: +1 = to the right
    int part = 0, part_before = 0;
    int64_t turned = -1;       // press that changed `part`
    ListView spare;

private:
    Event tick_sheet(int64_t L, uint16_t edges);
    void aside(int64_t L, Page to, int dir);
};

// The picture is some labels behind the input: the states of the last labels.
struct CarPagesView {
    CarPages now;
    std::array<CarPages, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const CarPages& at(int64_t L) const { return logged < 0 ? now : log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace garage
