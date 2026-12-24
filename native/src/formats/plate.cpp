#include "formats/plate.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "formats/car_db.h"
#include "formats/tim2.h"
#include "platform/log.h"

namespace plate {
namespace {

// Font sheets: 240 px wide PSMT4, cells of 20 x 32 px, palettes of 16 colours (TOC 21: 240 x 160, four palettes).
constexpr int kBaseW = 128, kBaseH = 64;
constexpr uint8_t kPsmT4 = 0x14;
// Car record inputs: plate type and six glyph ids ("KAIDO" + blank for type 3).
constexpr size_t kSaveType = 0xBC, kSaveGlyphs = 0xBD;
constexpr int kChars = 6;
constexpr uint32_t kPlateTable = 0x397220, kPlateTypes = 18;   // rows of PlateRow in the game's ELF, indexed by the plate type

struct PlateRow {
    int32_t base_toc, font_toc;   // -1 = no plate of its own (type 0)
    uint32_t palette;   // font palette (0..3) whose entries min_idx..15 become the plate CLUT entries min_idx..15
    uint32_t min_idx;   // glyph pixels with index >= min_idx are copied to the plate
    int32_t x0, y0;         // top-left of the first character cell on the plate
    int32_t cell_w, cell_h; // character cell size
};
static_assert(sizeof(PlateRow) == 0x20);

uint32_t le32(const std::vector<uint8_t>& d, size_t o) {
    return static_cast<uint32_t>(d[o]) | (static_cast<uint32_t>(d[o + 1]) << 8) | (static_cast<uint32_t>(d[o + 2]) << 16) |
           (static_cast<uint32_t>(d[o + 3]) << 24);
}

// A PSMT4 TIM2 picture: indices (low nibble first, row-major) and its CLUT as CT32 words.
struct Indexed {
    int w = 0, h = 0;
    std::vector<uint8_t> idx;
    std::vector<uint32_t> clut;
};

bool read_psmt4(const std::vector<uint8_t>& data, Indexed& out, std::string& err) {
    std::vector<Tim2Picture> pics;
    if (!tim2_parse(data, pics, err) || pics.empty()) return false;
    const Tim2Picture& p = pics[0];
    if (p.psm != kPsmT4) {
        err = "unexpected picture format";
        return false;
    }
    const int w = out.w = p.width, h = out.h = p.height;
    const size_t npix = static_cast<size_t>(w) * h;
    const size_t img = p.offset + p.hdr_size;
    const size_t clut_off = p.offset + p.total - p.clut_size;
    if (img + (npix + 1) / 2 > data.size() || p.clut_size < 4 || clut_off + p.clut_size > data.size()) {
        err = "picture past the end of the entry";
        return false;
    }
    out.idx.resize(npix);
    for (size_t i = 0; i < npix; ++i) {
        const uint8_t byte = data[img + i / 2];
        out.idx[i] = static_cast<uint8_t>((i & 1) ? (byte >> 4) & 0xF : byte & 0xF);
    }
    out.clut.clear();
    for (size_t k = 0; k + 4 <= p.clut_size; k += 4) out.clut.push_back(le32(data, clut_off + k));
    return true;
}

}  // namespace

bool compose(const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save, modelpkg::TexBlock& block,
             std::string& err, bool flash) {
    uint8_t type = save.car_u8(kSaveType);
    if (!flash) {
        if (type == 5) type = 3;   // FUN_003617C0 replaces types 5 and 6
        if (type == 6) type = 4;
    }
    uint8_t glyph[kChars];
    for (int k = 0; k < kChars; ++k) glyph[k] = save.car_u8(kSaveGlyphs + static_cast<size_t>(k));
    PlateRow row;
    uint8_t raw[sizeof row];
    if (!cardb::elf_read(game, kPlateTable + 0x20u * (type < kPlateTypes ? type : 0u), raw, sizeof raw, err)) return false;
    std::memcpy(&row, raw, sizeof row);
    if (row.base_toc < 0) return true;   // no plate: the car shows the picture of its own package

    std::vector<uint8_t> base_data, font_data;
    if (!toc.read_entry(game, static_cast<uint32_t>(row.base_toc), base_data, err)) return false;
    Indexed base;
    if (!read_psmt4(base_data, base, err) || base.w != kBaseW || base.h != kBaseH || base.clut.size() < 16) {
        err = "plate base: " + err;
        return false;
    }
    if (!toc.read_entry(game, static_cast<uint32_t>(row.font_toc), font_data, err)) return false;
    Indexed font;
    if (!read_psmt4(font_data, font, err) || font.clut.size() < 16 * (row.palette + 1)) {
        err = "plate font: " + err;
        return false;
    }

    // Type 0x13 slot: the base picture (image of zeros, CLUT entry 0 grey, 1..15 black). Type 0x14 slot: the glyph blit.
    std::vector<uint32_t> clut(base.clut.begin(), base.clut.begin() + 16);
    for (uint32_t e = row.min_idx; e < 16; ++e) clut[e] = font.clut[16 * row.palette + e];
    std::vector<uint8_t> idx = base.idx;
    // FUN_0017C190: glyph c sits at sheet pixel x = (c * 20) % 240, y = 32 * ((c * 20) / 240); cells are 20 px wide.
    for (int k = 0; k < kChars; ++k) {
        const int c = glyph[k];
        const int sx0 = (c * row.cell_w) % font.w;
        const int sy0 = row.cell_h * ((c * row.cell_w) / font.w);
        for (int yy = 0; yy < row.cell_h; ++yy) {
            for (int xx = 0; xx < row.cell_w; ++xx) {
                const int sx = sx0 + xx, sy = sy0 + yy;
                if (sx >= font.w || sy >= font.h) continue;
                const uint8_t src = font.idx[static_cast<size_t>(sy) * font.w + sx];
                if (src < row.min_idx) continue;
                const int dx = row.x0 + row.cell_w * k + xx, dy = row.y0 + yy;
                if (dx >= kBaseW || dy >= kBaseH) continue;
                idx[static_cast<size_t>(dy) * kBaseW + dx] = src;
            }
        }
    }

    // GS to RGBA as the TIM2 decoder: A = min(255, a * 255 / 128); the raw alpha is kept for the GS alpha.
    const size_t npix = static_cast<size_t>(kBaseW) * kBaseH;
    block.width = kBaseW;
    block.height = kBaseH;
    block.psm = kPsmT4;
    block.rgba.assign(npix * 4, 0);
    block.alpha_raw.assign(npix, 0);
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < npix; ++i) {
        const uint32_t w = clut[idx[i]];
        const uint32_t a = w >> 24;
        const uint32_t scaled = a * 255 / 128;
        block.rgba[4 * i] = static_cast<uint8_t>(w & 0xFF);
        block.rgba[4 * i + 1] = static_cast<uint8_t>((w >> 8) & 0xFF);
        block.rgba[4 * i + 2] = static_cast<uint8_t>((w >> 16) & 0xFF);
        block.rgba[4 * i + 3] = static_cast<uint8_t>(scaled < 255 ? scaled : 255);
        block.alpha_raw[i] = static_cast<uint8_t>(a);
        hash = (hash ^ idx[i]) * 16777619u;
    }
    block.has_pixels = true;
    log_info("plate: type %u, glyphs %u %u %u %u %u %u, index fnv1a %08x", type, glyph[0], glyph[1], glyph[2], glyph[3],
             glyph[4], glyph[5], hash);
    return true;
}

}  // namespace plate
