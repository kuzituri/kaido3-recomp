#include "game/dress_up.h"

#include <algorithm>
#include <cstring>

#include "formats/car_db.h"

namespace game {
namespace {

constexpr uint32_t kSide0PresetsVa = 0x3D9240;
constexpr uint32_t kSide1PresetsVa = 0x3D93E0;

// Category bounds (table 0x3D9170, 14 u16 per side; category c = [B[c], B[c+1])).
constexpr uint16_t kCatBounds[kSheetSides][kSheetCategories + 1] = {
    {0, 14, 46, 94, 126, 137, 154, 166, 174, 179, 181, 305, 367, 385},
    {0, 14, 46, 94, 142, 153, 173, 187, 195, 201, 203, 335, 397, 415},
};

// Maker bounds (table 0x3D91B0, 33 u16 per side; maker m = [t[m], t[m+1])).
constexpr uint16_t kMakerBounds[kSheetSides][kSheetMakers + 1] = {
    {305, 315, 318, 323, 327, 337, 338, 345, 352, 353, 355, 358, 359, 361, 362, 363, 365,
     367, 369, 370, 371, 372, 373, 375, 376, 377, 378, 379, 380, 381, 383, 384, 385},
    {335, 345, 348, 353, 357, 367, 368, 375, 382, 383, 385, 388, 389, 391, 392, 393, 395,
     397, 399, 400, 401, 402, 403, 405, 406, 407, 408, 409, 410, 411, 413, 414, 415},
};

// Unlock key index for remapped ART indices 0x11..0x3D (table 0x3D957C).
constexpr int kArtUnlockFirst = 0x11;
constexpr int kArtUnlockLast = 0x3D;
constexpr uint16_t kArtUnlockKey[kArtUnlockLast - kArtUnlockFirst + 1] = {
    0,   16,  49,  239, 320, 321, 12,  31,  66,  90,  90,  115, 163, 193, 223, 265, 290, 324,
    70,  98,  123, 134, 173, 203, 230, 248, 273, 340, 71,  99,  124, 144, 174, 204, 231, 249,
    274, 299, 323, 332, 349, 350, 350, 351, 352,
};

// ART group sizes (table 0x3D8D90, 20 groups summing to 132).
constexpr int kArtGroupCount = 20;
constexpr int kArtGroupSizes[kArtGroupCount] = {
    11, 6, 1, 5, 9, 1, 1, 1, 10, 13, 4, 1, 27, 1, 1, 1, 1, 6, 4, 28,
};

uint16_t rd_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

int16_t rd_s16(const uint8_t* p) {
    return static_cast<int16_t>(rd_u16(p));
}

void wr_u16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void wr_s16(uint8_t* p, int16_t v) {
    wr_u16(p, static_cast<uint16_t>(v));
}

int clamp_side(int side) { return side == 1 ? 1 : 0; }

bool preset_array_read(const IFileSource& game, uint32_t va, SheetSide* out, int count, std::string& err) {
    const size_t bytes = static_cast<size_t>(count) * kSheetLayers * 2u;
    std::vector<uint8_t> raw(bytes);
    if (!cardb::elf_read(game, va, raw.data(), bytes, err)) return false;
    for (int i = 0; i < count; ++i) {
        SheetSide s;
        for (int l = 0; l < kSheetLayers; ++l) {
            const size_t off = (static_cast<size_t>(i) * kSheetLayers + static_cast<size_t>(l)) * 2u;
            const int16_t id = rd_s16(&raw[off]);
            s.layer[l] = Sheet{kNoColour, 0, 0, id};
        }
        s.luster = 0;
        s.unused = 0;
        out[i] = s;
    }
    return true;
}

}  // namespace

void read_sheet_side(const uint8_t* src, SheetSide& out) {
    if (!src) {
        clear_side(out);
        out.luster = 0;
        out.unused = 0;
        return;
    }
    for (int l = 0; l < kSheetLayers; ++l) {
        const uint8_t* p = src + static_cast<size_t>(l) * kSheetBytes;
        out.layer[l].hue = rd_u16(p);
        out.layer[l].sat = p[2];
        out.layer[l].val = p[3];
        out.layer[l].id = rd_s16(p + 4);
    }
    out.luster = src[0x1E];
    out.unused = src[0x1F];
}

void write_sheet_side(uint8_t* dst, const SheetSide& in) {
    if (!dst) return;
    for (int l = 0; l < kSheetLayers; ++l) {
        uint8_t* p = dst + static_cast<size_t>(l) * kSheetBytes;
        wr_u16(p, in.layer[l].hue);
        p[2] = in.layer[l].sat;
        p[3] = in.layer[l].val;
        wr_s16(p + 4, in.layer[l].id);
    }
    dst[0x1E] = in.luster;
    dst[0x1F] = in.unused;
}

void read_sheet_block(const uint8_t* src, SheetSide out[kSheetSides]) {
    if (!src) {
        clear_sheets(out);
        out[0].luster = out[0].unused = 0;
        out[1].luster = out[1].unused = 0;
        return;
    }
    read_sheet_side(src, out[0]);
    read_sheet_side(src + kSheetSideBytes, out[1]);
}

void write_sheet_block(uint8_t* dst, const SheetSide in[kSheetSides]) {
    if (!dst) return;
    write_sheet_side(dst, in[0]);
    write_sheet_side(dst + kSheetSideBytes, in[1]);
}

void read_sheets(const uint8_t* rec, SheetSide out[kSheetSides]) {
    read_sheet_block(rec ? rec + kSheetBlockOff : nullptr, out);
}

void write_sheets(uint8_t* rec, const SheetSide in[kSheetSides]) {
    if (!rec) return;
    write_sheet_block(rec + kSheetBlockOff, in);
}

bool load_dress_up_presets(const IFileSource& game, DressUpPresets& out, std::string& err) {
    out = DressUpPresets{};
    if (!preset_array_read(game, kSide0PresetsVa, out.side0.data(), kSide0Presets, err)) return false;
    if (!preset_array_read(game, kSide1PresetsVa, out.side1.data(), kSide1Presets, err)) return false;
    out.valid = true;
    return true;
}

int category_count(int layer, bool inspect) {
    return (inspect || layer == 4) ? kSheetCategories : 11;
}

std::pair<int, int> category_range(int side, int category) {
    if (category < 0 || category >= kSheetCategories) return {0, 0};
    const int s = clamp_side(side);
    return {kCatBounds[s][category], kCatBounds[s][category + 1]};
}

std::pair<int, int> maker_range(int side, int maker) {
    if (maker < 0 || maker >= kSheetMakers) return {0, 0};
    const int s = clamp_side(side);
    return {kMakerBounds[s][maker], kMakerBounds[s][maker + 1]};
}

int category_of(int side, int id) {
    if (id < 0) return -1;
    const int s = clamp_side(side);
    for (int c = 0; c < kSheetCategories; ++c) {
        if (id >= kCatBounds[s][c] && id < kCatBounds[s][c + 1]) return c;
    }
    return -1;
}

int art_remap_index(int side, int id) {
    const int s = clamp_side(side);
    int i = id - kCatBounds[s][10];
    if (s == 0) {
        if (i > 10) i += 6;
        if (i > 0x1A) i += 1;
        if (i > 0x39) i += 1;
    }
    return i;
}

bool sheet_unlocked(const saveio::SaveData* save, int side, int id) {
    const int cat = category_of(side, id);
    if (cat < 0) return false;
    if (cat != 10) return true;
    const int ri = art_remap_index(side, id);
    if (ri < kArtUnlockFirst || ri > kArtUnlockLast) return true;
    if (!save || !save->usable()) return false;
    const size_t off = 0x49CEu + 6u * static_cast<size_t>(kArtUnlockKey[ri - kArtUnlockFirst]);
    const uint16_t v = static_cast<uint16_t>(save->u8(off) | (static_cast<uint16_t>(save->u8(off + 1)) << 8));
    return v != 0;
}

std::vector<int> sheet_candidates(const saveio::SaveData* save, int side, int category, int maker, bool inspect) {
    std::vector<int> out;
    if (category < 0 || category >= kSheetCategories) return out;
    std::pair<int, int> range;
    if (category == 11 && !inspect) {
        if (maker == 0x11 || maker == 0x20 || maker < 0 || maker >= 17) return out;
        range = maker_range(side, maker);
    } else {
        range = category_range(side, category);
    }
    for (int id = range.first; id < range.second; ++id) {
        if (category == 10 && !sheet_unlocked(save, side, id)) continue;
        out.push_back(id);
    }
    return out;
}

bool colourable(int side, int id) {
    const int cat = category_of(side, id);
    if (cat < 0) return false;
    if (cat <= 9) return true;
    if (cat == 10) return (id - kCatBounds[clamp_side(side)][10]) > 10;
    return false;
}

bool badge_visible(int side, int id) {
    const int cat = category_of(side, id);
    if (cat < 0) return false;
    if (cat <= 9) return true;
    if (cat == 10) {
        const int ri = art_remap_index(side, id);
        return (ri >= 11 && ri <= 16) || ri == 0x3E;
    }
    return false;
}

bool preset_badge_visible(int side, const SheetSide& preset) {
    for (int l = 0; l < kSheetLayers; ++l) {
        if (preset.layer[l].id >= 0 && badge_visible(side, preset.layer[l].id)) return true;
    }
    return false;
}

void clear_layer(SheetSide& side, int layer) {
    if (layer < 0 || layer >= kSheetLayers) return;
    side.layer[layer] = cleared_sheet();
}

void clear_side(SheetSide& side) {
    for (int l = 0; l < kSheetLayers; ++l) side.layer[l] = cleared_sheet();
}

void clear_sheets(SheetSide sides[kSheetSides]) {
    clear_side(sides[0]);
    clear_side(sides[1]);
}

void apply_preset(SheetSide& work, const SheetSide& placing, bool clear) {
    for (int l = 0; l < kSheetLayers; ++l) {
        if (placing.layer[l].id >= 0) {
            work.layer[l] = placing.layer[l];
        } else if (clear) {
            work.layer[l] = cleared_sheet();
        }
    }
}

bool layers_equal(const SheetSide a[kSheetSides], const SheetSide b[kSheetSides]) {
    for (int s = 0; s < kSheetSides; ++s) {
        for (int l = 0; l < kSheetLayers; ++l) {
            const Sheet& x = a[s].layer[l];
            const Sheet& y = b[s].layer[l];
            if (x.hue != y.hue || x.sat != y.sat || x.val != y.val || x.id != y.id) return false;
        }
    }
    return true;
}

bool side_has_sheet(const SheetSide& side) {
    for (int l = 0; l < kSheetLayers; ++l) {
        if (side.layer[l].id >= 0) return true;
    }
    return false;
}

bool any_sheet(const SheetSide sides[kSheetSides]) {
    return side_has_sheet(sides[0]) || side_has_sheet(sides[1]);
}

bool luster_allowed(const SheetSide sides[kSheetSides]) {
    if (!any_sheet(sides)) return false;
    for (int s = 0; s < kSheetSides; ++s) {
        for (int l = 0; l < kSheetLayers; ++l) {
            const int id = sides[s].layer[l].id;
            if (id >= 0 && category_of(s, id) == 11) return false;
        }
    }
    return true;
}

void set_luster(SheetSide sides[kSheetSides], bool on) {
    for (int s = 0; s < kSheetSides; ++s) {
        if (on) sides[s].luster |= 0x1Fu;
        else sides[s].luster &= static_cast<uint8_t>(~0x1Fu);
    }
}

bool has_any_sticker(const saveio::SaveData* save) {
    if (!save || !save->usable()) return false;
    for (size_t i = 0; i < 5; ++i) {
        if (save->u8(0xCE54u + i) != 0) return true;
    }
    return false;
}

SheetName sheet_name(int side, int id) {
    if (id < 0) return SheetName{0xC61u, 0, {0, 0}};
    const int s = clamp_side(side);
    const int cat = category_of(s, id);
    if (cat < 0) return SheetName{0xC61u, 0, {0, 0}};

    if (cat <= 9) {
        return SheetName{0xC1Cu + static_cast<uint32_t>(cat), 1, {id - kCatBounds[s][cat] + 1, 0}};
    }

    // The numbers a (and b) of the game count from 0 here; -1 = none.
    const auto name = [](uint32_t msg, int a, int b = -1) {
        SheetName n{msg, 0, {0, 0}};
        if (a >= 0) n.arg[n.args++] = a + 1;
        if (b >= 0) n.arg[n.args++] = b + 1;
        return n;
    };

    if (cat == 10) {   // FUN_0025A4D0, case 10
        const int ri = art_remap_index(s, id);
        int g = 0, j = ri;
        while (g < kArtGroupCount && j >= kArtGroupSizes[g]) j -= kArtGroupSizes[g++];
        switch (g) {
        case 0: return name(0xC2Au + static_cast<uint32_t>(j), -1);
        case 1: return name(0xC26u, j);
        case 2: return name(0xC35u, j);
        case 3: return name(0xC36u, j);
        case 4: {
            const int k = j > 3 ? j - 1 : j;
            return k == 3 && s == 1 ? name(0xC62u, k, j - 3) : name(0xC37u, k);
        }
        case 5: return name(0xC38u, j);
        case 6: return name(0xC39u, j);
        case 7: return name(0xC3Au, j);
        case 8: {
            int k = j;
            if (k > 8) ++k;
            if (k > 10) ++k;
            return name(0xC3Bu, k);
        }
        case 9: return name(0xC3Cu, j);
        case 10: {
            const int k = j > 0 ? j - 1 : j;
            return k == 0 && s == 1 ? name(0xC63u, k, j) : name(0xC3Du, k);
        }
        case 12: return j < 9 ? name(0xC6Eu, 0, j) : name(0xC6Eu, 1, j - 9);
        default: return g < kArtGroupCount ? name(0xC6Du + static_cast<uint32_t>(g - 11), j) : name(0xC61u, -1);
        }
    }

    // MAKER-1 (11) / MAKER-2 (12): FUN_0025A4D0, cases 11 and 12.
    int m = 0;
    while (m < kSheetMakers && id >= kMakerBounds[s][m + 1]) ++m;
    if (m >= kSheetMakers || id < kMakerBounds[s][m]) return name(0xC61u, -1);
    int j = id - kMakerBounds[s][m];
    if (m == 22) return name(j == 1 ? 0xC5Eu : 0xC54u, -1);   // two tuners share this entry
    if (m >= 17) return name(0xC3Eu + static_cast<uint32_t>(m), j);
    // Lengths of the series of each car maker (tables 0x3D8DE0..0x3D8E98); a = series, b = sheet of the series.
    static constexpr int kSeries[17][6] = {{3, 3, 2, 2}, {3}, {3, 2}, {2, 2}, {2, 2, 2, 4}, {1}, {1, 1, 2, 1, 1, 1},
                                           {3, 3, 1}, {1}, {2}, {3}, {1}, {2}, {1}, {1}, {2}, {2}};
    int k = 0;
    while (k < 6 && kSeries[m][k] > 0 && j >= kSeries[m][k]) j -= kSeries[m][k++];
    const uint32_t own = 0xC3Eu + static_cast<uint32_t>(m);
    switch (m) {
    case 2: return k == 1 ? name(0xC66u, 0, j) : name(own, k, j);
    case 3: return k == 1 ? name(0xC67u, 0, j) : name(own, k, j);
    case 4: return k == 3 ? name(own, 1, j) : k > 0 ? name(0xC68u, k - 1, j) : name(own, 0, j);
    case 5: return name(0xC69u, 0, j);
    case 6: return k == 2 ? name(0xC6Au, 0, j) : k == 3 ? name(0xC5Fu, 1, j) : name(own, k > 3 ? k - 2 : k, j);
    case 7: return k == 2 ? name(0xC6Bu, 0, j) : name(own, k, j);
    case 8: return name(0xC6Cu, 0, j);
    default: return name(own, k, j);
    }
}

SheetName preset_name(int index) {
    return SheetName{0xC29u, 1, {index + 1, 0}};
}

}  // namespace game
