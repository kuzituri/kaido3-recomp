#include "scenes/info_text.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace garage {
namespace {

constexpr int kFontSmall = 0, kFontBig = 1;   // HomeArt::cell_texture: 19069, 19068
constexpr uint32_t kMinus = 22, kPoint = 23;

void digits(std::vector<uint32_t>& out, int64_t v, int width, char fill, uint32_t bank) {
    if (v < 0) out.push_back(kMinus | bank);
    std::string s = std::to_string(v < 0 ? -v : v);
    if (static_cast<int>(s.size()) < width) s.insert(0, static_cast<size_t>(width) - s.size(), fill);
    for (char c : s) out.push_back((c == ' ' ? 0u : 1u + static_cast<uint32_t>(c - '0')) | bank);
}

}  // namespace

InfoText::Glyphs InfoText::message(const home::HomeArt& kit, uint32_t mid, const std::vector<TextArg>& args, int bank0) {
    Glyphs out;
    size_t n = 0;
    uint32_t bank = static_cast<uint32_t>(bank0) << 16;
    static const TextArg kNone(0);
    const auto next = [&]() -> const TextArg& { return n < args.size() ? args[n++] : kNone; };
    const std::vector<uint16_t> m = kit.raw_msg(mid);
    for (uint16_t c : m) {
        if (c == 0xFFFF) break;
        if (c == 0xFFFE) out.push_back(kBreak);
        else if (c == 0xFFFD) bank = static_cast<uint32_t>(next().value) << 16;
        else if (c == 0xFFFC) next();   // alpha of the text
        else if (c == 0xFFFB) for (uint32_t g : next().text) out.push_back(g | bank);
        else if (c <= 0xFFFA && c > 0xFFF0) digits(out, static_cast<int64_t>(next().value), 0xFFFA - c, ' ', bank);
        else if (c <= 0xFFF0 && c > 0xFFE6) {
            const int dec = 0xFFF0 - c;
            const std::string s = std::to_string(std::llround(std::abs(next().value) * std::pow(10.0, dec)));
            const size_t len = std::max(s.size(), static_cast<size_t>(dec) + 1);
            for (size_t i = 0; i < len; ++i) {
                if (dec > 0 && i == len - static_cast<size_t>(dec)) out.push_back(kPoint | bank);
                out.push_back((i + s.size() < len ? 1u : 1u + static_cast<uint32_t>(s[i + s.size() - len] - '0')) | bank);
            }
        } else if (c <= 0xFFE6 && c > 0xFFDC) digits(out, static_cast<int64_t>(next().value), 0xFFE6 - c, '0', bank);
        else if (c <= 0xFFDC && c > 0xFFD6) bank = static_cast<uint32_t>(0xFFDC - c) << 16;
        else out.push_back(c | bank);
    }
    return out;
}

InfoText::Glyphs InfoText::ascii(const char* s, size_t max) {
    Glyphs out;
    for (size_t i = 0; i < max && s[i] != '\0'; ++i) {
        const uint32_t c = static_cast<uint8_t>(s[i]);
        if (c >= '0' && c <= '9') out.push_back(c - 0x2F);
        else if (c >= 'a' && c <= 'z') out.push_back(c - 0x22);
        else if (c >= 'A' && c <= 'Z') out.push_back(c - 0x1C);
        else out.push_back(c == ' ' ? 0u : c == '.' ? kPoint : c == '@' ? 0x1Fu : c == '_' ? 0x23u : c == '-' ? kMinus : c);
    }
    return out;
}

InfoText::Glyphs InfoText::money(const home::HomeArt& kit, int k, int bank) {
    if (k == 0) return message(kit, 0x320, {bank, bank}, bank);
    const int t = k / 1000, m = t / 1000;
    if (t == 0) return message(kit, 0x322, {bank, k, 0, bank}, bank);
    if (m == 0) return message(kit, 0x323, {bank, t, std::abs(k % 1000), 0, bank}, bank);
    return message(kit, 0x324, {bank, m, std::abs(t % 1000), std::abs(k % 1000), 0, bank}, bank);
}

int InfoText::width(const home::HomeArt& kit, const Glyphs& g, bool big) {
    int w = 0;
    for (uint32_t c : g) w += kit.glyph_adv(c & 0xFFFF, big);
    return w;
}

void InfoText::put(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part, double gx, double gy,
                   const Glyphs& g, bool big) {
    constexpr uint32_t kCentre = 18, kRight = 20;
    const home::HomeArt::Box b = kit.box(pkid, part);
    const int line_height = big ? 22 : 16;
    double y = gy + b.y;
    for (size_t i = 0; i <= g.size(); ++i) {
        size_t e = i;
        while (e < g.size() && g[e] != kBreak) ++e;
        const Glyphs line(g.begin() + static_cast<std::ptrdiff_t>(i), g.begin() + static_cast<std::ptrdiff_t>(e));
        const int w = width(kit, line, big);
        double pen = gx + b.x + (b.kind == kRight ? b.w - w : b.kind == kCentre ? std::floor((b.w - w) / 2.0) : 0.0);
        for (uint32_t c : line) {
            const uint32_t code = c & 0xFFFF;
            if (code != 0) kit.emit_glyph(cx, kit.cell_texture(big ? kFontBig : kFontSmall, code, static_cast<int>(c >> 16)), pen, y, 128);
            pen += kit.glyph_adv(code, big);
        }
        y += line_height;
        i = e;
    }
}

}  // namespace garage
