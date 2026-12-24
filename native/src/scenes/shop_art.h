#pragma once
// 2D art of HOME: MYSTERIOUS SHOP (screen 0x10, shop_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "scenes/shop_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace shop {

class ShopArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    // Draw order from back to front: 19582, 19583, header, help bar, popup, fade overlays.
    static void draw(const home::HomeArt& kit, int64_t L, const Shop& v, const SeqLens& lens,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        const std::vector<garage::TextArg>& args = {}, int bank = 0, int alpha = 128);
    static void put_price(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int32_t cp_k);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                         const garage::InfoText::Glyphs& text);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
};

}  // namespace shop
