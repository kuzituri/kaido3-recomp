#pragma once
// Messages with values in them, and the two glyph fonts that the information screens write with (info_screens.md 2).
// The control codes are those of FUN_002064F0.
#include <cstdint>
#include <vector>

#include "scenes/home_art.h"

namespace garage {

struct TextArg {
    TextArg(int v) : value(v) {}                                   // NOLINT: a number, or the CLUT bank of a colour code
    TextArg(double v) : value(v) {}                                // NOLINT
    TextArg(std::vector<uint32_t> s) : text(std::move(s)) {}       // NOLINT: a name put into the message
    double value = 0.0;
    std::vector<uint32_t> text;
};

class InfoText {
public:
    // A glyph: code | CLUT bank << 16. A line break is kBreak.
    using Glyphs = std::vector<uint32_t>;
    static constexpr uint32_t kBreak = 0xFFFE;

    // `bank` = colour until the first colour code.
    static Glyphs message(const home::HomeArt& kit, uint32_t mid, const std::vector<TextArg>& args = {}, int bank = 0);
    // FUN_002089A0: ASCII to glyph codes.
    static Glyphs ascii(const char* s, size_t max);
    // FUN_00221C80: an amount in units of 1,000 CP, written with points between the thousands.
    static Glyphs money(const home::HomeArt& kit, int k, int bank = 0, int unit_bank = -1);   // unit_bank: colour of CP, -1 = the same

    // FUN_00221930: a number with commas between the thousands.
    static Glyphs thousands(const home::HomeArt& kit, uint32_t v, int bank = 0);

    // kSmall: 19069 (16 lines); kBig: 19068 (22 lines); kLatin: digits and letters of the atlas 19072, all else as kSmall.
    // kNarrow: 19067, the font of the car blocks and of the lists of cars.
    enum Font { kSmall, kBig, kLatin, kNarrow };
    static Font font_of(const home::HomeArt& kit, uint32_t pkid, uint32_t part);   // the font that a text box of a package asks for
    static int width(const home::HomeArt& kit, const Glyphs& g, Font font);
    static const GpuTexture* cell(const home::HomeArt& kit, uint32_t glyph, Font font);   // its picture
    // Text box `part` of package pkid, whose group stands at (gx, gy).
    static void put(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part, double gx, double gy,
                    const Glyphs& g, Font font = kSmall, int alpha = 128);
    // Cuts the draws from index `from` on to the frame lines lo .. hi, or to these columns.
    static void cut(std::vector<GsDraw>& out, size_t from, double lo, double hi, bool columns = false);

private:
    static int advance(const home::HomeArt& kit, uint32_t code, Font font);
};

}  // namespace garage
