#pragma once
// News of the day HOME (states 3 / 4, FUN_00240500; native/docs/scenes/day_night.md 4.7): after GO DAY TIME one page for
// every used car worth a look (event type 6) and for every category race that opens (type 7), before the menu.
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/day_tables.h"
#include "game/dealer.h"
#include "game/part_list.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/garage3d.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace homenews {

struct News {
    int type = 0;      // 6 = used car, 7 = category race, 0 = none
    int kind = 0;      // word 1 of the event: kind of the listing, or 1 ADVANCE / 2 cup
    int slot = 0;      // word 3: position in the list of used cars, or number of the race
    int picture[2] = {0, 0};   // the two random pictures of a used car (words of the seller)
    int64_t from = 0;      // first label
    int64_t leave_at = -1; // label of OK
    bool active() const { return type != 0; }
    // First label of the next page or of the menu, or -1.
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + kFade : -1; }
    static constexpr int kFade = 40;
};

class NewsArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Finds the next event (type 6 before type 7); `rng` = the random numbers of the game. False = no news left.
    static bool next(const saveio::SaveData& save, uint32_t& rng, News& out);
    // Removes the event of `n` from the queue of the save.
    static void remove(saveio::SaveData& save, const News& n);

    // Prepares the page: price, texts and, for a used car, the 3D car. Without the car the page still works.
    void open(Renderer& r, const IFileSource& game, const saveio::SaveData& save, const News& n);
    void close(Renderer& r);
    // Draws the label L into `fb`.
    void draw(const home::HomeArt& kit, GsBatch& gs, const GpuTexture& fb, int64_t L, const News& n);

private:
    void used_car(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const News& n) const;
    void race(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const News& n) const;

    game::DealerData dealer_;
    bool dealer_ok_ = false;
    game::PartList parts_;
    bool parts_ok_ = false;
    const game::DayTables* tables_ = nullptr;
    garage::Garage3D g3d_;
    bool car_ok_ = false;
    int32_t price_ = 0;    // 1,000 CP
    int model_ = 0;
    int maker_ = 0;        // message
};

}  // namespace homenews
