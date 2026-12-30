#pragma once
// 2D art for CATEGORY RACE (screen 2): event page, icons, CATEGORY HELP, shift assist and refusal popups.
// Spec: native/docs/scenes/category_race_layout.md.
#include <cstdint>
#include <string>
#include <vector>

#include "game/category.h"
#include "game/gymkhana.h"
#include "game/part_list.h"
#include "scenes/category_state.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "scenes/test_run_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace garage {

class CategoryArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Load logo (19462+c) and photo (19473+c) packages for the current course only.
    static bool load_course(home::HomeArt& kit, const IFileSource& game, int course, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, CategorySeqLens& out);
    static void draw(const home::HomeArt& kit, int64_t L, const CategoryState& st,
                     const game::CategoryTable& table, const CategorySeqLens& lens,
                     const game::PartList* parts, const std::vector<uint8_t>* car_db,
                     const GpuTexture& fb, std::vector<GsDraw>& out,
                     const game::GymkhanaTable* gym = nullptr);

    // Name of a prize (item type 1 prize, 2 part, 3 car, else none).
    static InfoText::Glyphs item_name(const home::HomeArt& kit, const game::PartList* parts, int item_type, int item_id);

private:
    static void put_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const TestRunArt::Boxes& boxes, uint32_t part,
                        const InfoText::Glyphs& g, InfoText::Font font = InfoText::Font::kSmall, bool use_box_font = true);
    static int64_t seq_len(const home::HomeArt& kit, int seq_id);
    static void draw_help_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t msg_id, bool dim_shortcuts);
    static void draw_event_base(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                const game::CategoryTable& table, const CategorySeqLens& lens,
                                const game::PartList* parts, bool hide_arrows, bool hide_rows_immediately);
    static void draw_icons(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                           const CategorySeqLens& lens, bool under_popup);
    static void draw_category_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                   const game::CategoryTable& table, const CategorySeqLens& lens,
                                   const game::PartList* parts, const std::vector<uint8_t>* car_db);
    static void draw_gymkhana_base(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                   const game::GymkhanaTable* gym, const CategorySeqLens& lens, bool hide_arrows);
    static void draw_gymkhana_icons(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                    const CategorySeqLens& lens, bool under_popup);
    static void draw_gymkhana_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const CategoryState& st,
                                   const game::GymkhanaTable* gym, const CategorySeqLens& lens);
};

}  // namespace garage
