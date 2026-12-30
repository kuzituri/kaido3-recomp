#pragma once
// 2D art of the pages behind PLAYER'S CAR (car_pages.h). The packages are loaded by GarageArt.
#include <cstdint>
#include <vector>

#include "game/part_list.h"
#include "render/renderer.h"
#include "scenes/car_pages.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "ui/gs_draw.h"

namespace garage {

constexpr uint32_t kCarPagesPackages[] = {19433, 19434, 19429, 19430, 19431, 19432, 19580, 19552};

class CarPagesArt {
public:
    struct SparesDraw {
        const std::vector<game::PartList::Spare>* list = nullptr;
        const game::PartList* parts = nullptr;
        const ListView* view = nullptr;
        int64_t page_from = 0;      // label origin for seq 0x20E (CarPages passes page_from - 1)
        int64_t page_out = -1;
        int64_t steady_from = 0;
        int64_t thumb_from = -1;    // the thumb of the bar from this label on, -1 = after steady_from
        int seq_in = 0x20E;         // SCRAP PARTS: 0x20C
        int64_t texts_from = 0;     // names and badges from this label on
        bool active = true;         // light and arrows enabled (false under a popup)
        bool show_fitted = true;    // "Equip" badge column
        bool show_title = true;     // package 19432 title (CAR PARTS only)
        bool show_count = true;     // count column (false for PARTS SHOP sell list 5)
    };

    bool load(const IFileSource& game, std::string& err) { return catalog_.load(game, err); }
    const CarCatalog& catalog() const { return catalog_; }
    // The whole screen: backdrop, page, header, help bar and the fades.
    void draw(const home::HomeArt& kit, int64_t L, const CarPages& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    // Shared drawing of the 19580 parts list (CAR PARTS and SCRAP PARTS).
    static void draw_spares(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const SparesDraw& s);
    // Display name of a part row: name + space + maker/level.
    static InfoText::Glyphs part_name(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p);
    // Individual name/value helpers shared with PARTS LIBRARY (same rules as STATE CAR EQUIPMENT).
    static InfoText::Glyphs part_label(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p);
    static InfoText::Glyphs part_value(const home::HomeArt& kit, const game::PartList& parts, const game::Part& p);
    static InfoText::Glyphs part_level(const home::HomeArt& kit, int cat, int level);
    static InfoText::Glyphs part_maker(const home::HomeArt& kit, const game::Part& p);
    static InfoText::Glyphs engine_prefix(const home::HomeArt& kit, int eng_type);
    static InfoText::Glyphs engine_part_value(const home::HomeArt& kit, const game::PartList& parts, int cat, int maker, int level);
    static InfoText::Glyphs turbo_part_value(const home::HomeArt& kit, const game::PartList& parts, int cat, int maker, int level);
    static InfoText::Glyphs muffler_value(const home::HomeArt& kit, const game::PartList& parts, int kind, int level);
    static InfoText::Glyphs lsd_value(const home::HomeArt& kit, const game::PartList& parts, int type, int level);
    static InfoText::Glyphs tyre_value(const home::HomeArt& kit, const game::PartList& parts, int type, int level);
    static InfoText::Glyphs wheel_value(const home::HomeArt& kit, const game::PartList& parts, int wheel_id);

private:
    void list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    void sort_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    // The pages of STATE CAR (car_sheet_art.cpp).
    void sheet(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    void spec(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    void equipment(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    void spares(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CarPages& v) const;
    CarCatalog catalog_;
};

}  // namespace garage
