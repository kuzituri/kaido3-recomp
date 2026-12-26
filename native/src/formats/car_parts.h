#pragma once
// Parts of a tuned car: which meshes of the car packages it uses, the wing and the exhaust that the game assembles from several
// meshes, the carbon bonnet and the window stickers. Port of the description builder FUN_003617C0 and of FUN_00179350 (slots),
// FUN_001797C0 (wing), FUN_0017DCB0 (blend of two meshes), FUN_0017A310 (exhaust) and FUN_0017A860 / FUN_0017AC70 (pictures).
// Rules: native/docs/scenes/car_select.md. Everything is read from the save record and the disc at run time.
#include <cstdint>
#include <string>

#include "formats/model_pkg.h"
#include "formats/save_data.h"
#include "formats/toc.h"
#include "game/dress_up.h"

namespace carparts {

// Mesh numbers of the assembled meshes (the packages use numbers below 0x60).
constexpr uint32_t kWingMesh = 0x100, kExhaustMesh = 0x101;

struct Look {
    bool wide_body = false;       // record +0x38: the car uses its second model
    uint8_t s6 = 0;               // mesh 0x34
    uint8_t exhaust = 0;          // 0 = stock
    uint8_t wing = 0;             // 0 = stock
    uint8_t s9 = 0;               // mesh s9 + 3
    uint8_t s10 = 0;              // mesh 0x33 (roof)
    uint8_t mud_flap = 0;         // colour of mesh 10
    bool carbon_bonnet = false, carbon_boot = false;
    game::SheetSide sheets[game::kSheetSides]{};  // rec+0x7C..0xBB (side 0 bonnet, side 1 sides)
    uint8_t sticker[16] = {};     // window sticker tiles, 0xFF = none
    bool has_stickers() const;
    uint32_t exhaust_node() const;   // first of the pipe nodes of the shared package
};

Look look_of(const saveio::SaveData& save);

// Adds the assembled wing (LOD packages) / exhaust (shared package) as kWingMesh / kExhaustMesh.
void add_wing(modelpkg::Package& pkg, const std::vector<uint8_t>& raw, const Look& look);
void add_exhaust(modelpkg::Package& pkg, const Look& look);
// Colour of the mud flaps (mesh 10), from the game's table.
bool set_mud_flaps(const IFileSource& game, modelpkg::Package& pkg, const Look& look, std::string& err);
// Pictures of a car LOD package that the game fills in: block 1 = bonnet (carbon + side 0 sheets),
// block 2 = sides (side 1 sheets), block 5 = window stickers (LOD0 only).
bool fill_pictures(const BuildToc& toc, const IFileSource& game, modelpkg::Package& pkg, const Look& look,
                   std::string& err, int lod = 0);
// Composes the 256x256 sticker atlas (16 tiles of 128x32 from TOC 19) for LOD0 block 5.
bool compose_stickers(const BuildToc& toc, const IFileSource& game, const uint8_t sticker[16],
                      int& w, int& h, std::vector<uint8_t>& rgba, std::vector<uint8_t>& alpha_raw,
                      std::string& err);

}  // namespace carparts
