#pragma once
// Cutting sheets (vinyls): picture loader (BUILD.TOC 16 / 17), integer HSV colouring (FUN_00176320 / FUN_0017FFD0)
// and car texture composition (FUN_0017A860 -> FUN_0017C540). Spec: native/docs/scenes/cutting_sheets.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/toc.h"
#include "game/dress_up.h"
#include "vfs/file_source.h"

namespace sheets {

struct Picture {
    int w = 0;
    int h = 0;
    std::vector<uint8_t> index;
    std::array<uint8_t, 256 * 4> clut{};   // un-swizzled (CSM1), alpha raw 0..255
};

struct Hsv {
    uint16_t h = 0;   // 0..359, or 360 when no visible colour exists
    uint8_t s = 0;
    uint8_t v = 0;
};

// Loads cutting-sheet picture (side 0 = bonnet TOC 16 chunk id+1, side 1 = sides TOC 17 chunk id; lod_pic 0..3).
// Reads only the requested picture slice for stored TOC entries; keeps a small cache of recent pictures.
bool load_picture(const IFileSource& game, const BuildToc& toc, int side, int id, int lod_pic, Picture& out,
                  std::string& err);

// Loads the carbon-fibre bonnet picture (TOC 16 chunk 0, lod_pic 0..3).
bool load_carbon_picture(const IFileSource& game, const BuildToc& toc, int lod_pic, Picture& out, std::string& err);

// Integer default colour and CLUT recolouring of entries 1..47 (cutting_sheets.md section 3).
Hsv default_colour(const Picture& pic);
void recolour(Picture& pic, int h, int s, int v);

// Composes up to 5 layers of one side (and optional carbon picture for side 0) into RGBA8 (GS alpha 0x80 -> 255)
// plus raw GS alpha (0..255) per texel (cutting_sheets.md section 5.1).
bool compose(int side, const game::SheetSide& sheet, const std::array<const Picture*, game::kSheetLayers>& pictures,
             const Picture* carbon, int& w, int& h, std::vector<uint8_t>& rgba, std::vector<uint8_t>& alpha_raw);

// Checks that recolouring sample pictures with their default colour changes no visible entry by more than 3 per channel.
bool selftest(const IFileSource& game, const BuildToc& toc, std::string& report, std::string& err);

}  // namespace sheets
