#pragma once
// DRESS UP SHOP (screen 8, native/docs/scenes/dress_up_shop.md): cutting-sheet record layout, category / maker tables,
// ART unlock rules, preset loader, colour/badge rules, and sheet name lookup. Pure functions, no drawing.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "formats/save_data.h"
#include "vfs/file_source.h"

namespace game {

constexpr uint16_t kNoColour = 0x168;
constexpr int16_t kNoSheet = -1;
constexpr size_t kSheetBytes = 6;
constexpr size_t kSheetSideBytes = 0x20;
constexpr size_t kSheetBlockBytes = 0x40;
constexpr size_t kSheetBlockOff = 0x7C;
constexpr int kSheetSides = 2;
constexpr int kSheetLayers = 5;
constexpr int kSheetCategories = 13;
constexpr int kSheetMakers = 32;
constexpr int kSide0Presets = 41;
constexpr int kSide1Presets = 48;

struct Sheet {
    uint16_t hue = kNoColour;
    uint8_t sat = 0;
    uint8_t val = 0;
    int16_t id = kNoSheet;
};

struct SheetSide {
    Sheet layer[kSheetLayers];
    uint8_t luster = 0;
    uint8_t unused = 0;
};

struct DressUpPresets {
    bool valid = false;
    std::array<SheetSide, kSide0Presets> side0{};
    std::array<SheetSide, kSide1Presets> side1{};

    int count(int side) const { return side == 0 ? kSide0Presets : kSide1Presets; }
    const SheetSide& at(int side, int index) const {
        return side == 0 ? side0[static_cast<size_t>(index)] : side1[static_cast<size_t>(index)];
    }
};

struct SheetName {
    uint32_t msg = 0;
    int args = 0;
    int arg[2] = {0, 0};
};

// Cleared layer value: {hue 0x168, sat 0, val 0, id -1} (FUN_0035CCD0).
inline Sheet cleared_sheet() { return Sheet{kNoColour, 0, 0, kNoSheet}; }

// Explicit little-endian read / write for one side (0x20 bytes) or both sides (0x40 bytes at rec+0x7C).
void read_sheet_side(const uint8_t* src, SheetSide& out);
void write_sheet_side(uint8_t* dst, const SheetSide& in);
void read_sheet_block(const uint8_t* src, SheetSide out[kSheetSides]);
void write_sheet_block(uint8_t* dst, const SheetSide in[kSheetSides]);
void read_sheets(const uint8_t* rec, SheetSide out[kSheetSides]);
void write_sheets(uint8_t* rec, const SheetSide in[kSheetSides]);

// Loads cutting-sheet presets for side 0 (41 at 0x3D9240) and side 1 (48 at 0x3D93E0) from SLPM_660.22 (FUN_00263C80).
bool load_dress_up_presets(const IFileSource& game, DressUpPresets& out, std::string& err);

// Categories (table 0x3D9170) and makers (table 0x3D91B0).
int category_count(int layer, bool inspect);
std::pair<int, int> category_range(int side, int category);
std::pair<int, int> maker_range(int side, int maker);
int category_of(int side, int id);
int art_remap_index(int side, int id);
bool sheet_unlocked(const saveio::SaveData* save, int side, int id);

// Ascending list of unlocked sheet ids for (side, category, maker). For MAKER-1 (11) when !inspect,
// filters by car DB maker (+0x2F5); maker 0x11 or 0x20 yields an empty list.
std::vector<int> sheet_candidates(const saveio::SaveData* save, int side, int category, int maker, bool inspect);

// Colourability (FUN_00263910) and ART FACTORY badge rule (FUN_00263A20).
bool colourable(int side, int id);
bool badge_visible(int side, int id);
bool preset_badge_visible(int side, const SheetSide& preset);

// Sheet editing helpers.
void clear_layer(SheetSide& side, int layer);
void clear_side(SheetSide& side);
void clear_sheets(SheetSide sides[kSheetSides]);
void apply_preset(SheetSide& work, const SheetSide& placing, bool clear);  // FUN_00263200
bool layers_equal(const SheetSide a[kSheetSides], const SheetSide b[kSheetSides]);  // FUN_00263D60
bool side_has_sheet(const SheetSide& side);
bool any_sheet(const SheetSide sides[kSheetSides]);
bool luster_allowed(const SheetSide sides[kSheetSides]);
void set_luster(SheetSide sides[kSheetSides], bool on);

// Sponsor sticker ownership check (bits 0..0x27 at sys+0xCE54).
bool has_any_sticker(const saveio::SaveData* save);

// Sheet and preset display message id + up to two numeric arguments (FUN_0025A4D0).
SheetName sheet_name(int side, int id);
SheetName preset_name(int index);

}  // namespace game
