#include "scenes/info_text.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace garage {
namespace {

constexpr int kFontSmall = 0, kFontBig = 1, kFontAtlas = 2, kFontNarrow = 3;   // HomeArt::cell_texture: 19069, 19068, 19072
constexpr uint32_t kAtlasCells = 128;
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

InfoText::Glyphs InfoText::money(const home::HomeArt& kit, int k, int bank, int unit_bank) {
    const int u = unit_bank < 0 ? bank : unit_bank;
    if (k == 0) return message(kit, 0x320, {bank, u}, bank);
    const int t = k / 1000, m = t / 1000;
    if (t == 0) return message(kit, 0x322, {bank, k, 0, u}, bank);
    if (m == 0) return message(kit, 0x323, {bank, t, std::abs(k % 1000), 0, u}, bank);
    return message(kit, 0x324, {bank, m, std::abs(t % 1000), std::abs(k % 1000), 0, u}, bank);
}

InfoText::Glyphs InfoText::thousands(const home::HomeArt& kit, uint32_t v, int bank) {
    if (v < 1000) return message(kit, 0x326, {static_cast<int>(v)}, bank);
    Glyphs out = thousands(kit, v / 1000, bank);
    for (const Glyphs& g : {message(kit, 0x402), message(kit, 0x3F1, {static_cast<int>(v % 1000)}, bank)}) out.insert(out.end(), g.begin(), g.end());
    return out;
}

int InfoText::advance(const home::HomeArt& kit, uint32_t code, Font font) {
    if (font == kNarrow) return code < 100 ? 10 : 24;
    return font == kLatin && code < kAtlasCells ? kit.adv(code) : kit.glyph_adv(code, font == kBig);
}

const GpuTexture* InfoText::cell(const home::HomeArt& kit, uint32_t glyph, Font font) {
    const uint32_t code = glyph & 0xFFFF;
    return kit.cell_texture(font == kBig ? kFontBig : font == kNarrow ? kFontNarrow : font == kLatin && code < kAtlasCells ? kFontAtlas : kFontSmall, code, static_cast<int>(glyph >> 16));
}

int InfoText::width(const home::HomeArt& kit, const Glyphs& g, Font font) {
    int w = 0;
    for (uint32_t c : g) w += advance(kit, c & 0xFFFF, font);
    return w;
}

InfoText::Font InfoText::font_of(const home::HomeArt& kit, uint32_t pkid, uint32_t part) {
    const UiPackage& pk = kit.pkg(pkid);
    int type = 0;
    uint32_t idx = 0;
    pk.part(part, type, idx);
    const uint32_t font = pk.data[pk.others[idx]];
    return font == 0 ? kLatin : font == 3 ? kBig : kSmall;   // 1 = the narrow font, asked for by name
}

void InfoText::put(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part, double gx, double gy,
                   const Glyphs& g, Font font, int alpha) {
    constexpr uint32_t kCentre = 18, kRight = 20;
    const home::HomeArt::Box b = kit.box(pkid, part);
    if (gx + b.x < 0.0 || gx + b.x >= 640.0) return;   // a text that begins outside of the screen is left out as a whole
    const int line_height = font == kBig ? 22 : 16;
    double y = std::floor(gy + b.y + 0.5);   // whole pixels
    for (size_t i = 0; i <= g.size(); ++i) {
        size_t e = i;
        while (e < g.size() && g[e] != kBreak) ++e;
        const Glyphs line(g.begin() + static_cast<std::ptrdiff_t>(i), g.begin() + static_cast<std::ptrdiff_t>(e));
        const int w = width(kit, line, font);
        double pen = std::floor(gx + b.x + 0.5) + (b.kind == kRight ? b.w - w : b.kind == kCentre ? std::floor((b.w - w) / 2.0) : 0.0);
        const bool outside = pen < 0.0;   // so is a line that is wider than its box
        for (uint32_t c : line) {
            const uint32_t code = c & 0xFFFF;
            if (code != 0 && !outside) kit.emit_glyph(cx, cell(kit, c, font), pen, y, alpha);
            pen += advance(kit, code, font);
        }
        y += line_height;
        i = e;
    }
}

void InfoText::cut(std::vector<GsDraw>& out, size_t from, double y0, double y1, bool columns) {
    std::vector<GsDraw> kept;
    const auto mix = [](const GsVtx& a, const GsVtx& b, double t) {
        const auto m = [t](int32_t p, int32_t q) { return static_cast<int32_t>(std::lround(p + (q - p) * t)); };
        return GsVtx{m(a.x, b.x), m(a.y, b.y), m(a.u, b.u), m(a.v, b.v), m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
    };
    for (size_t k = from; k < out.size(); ++k) {
        GsDraw& d = out[k];
        int32_t GsVtx::* const at_ = columns ? &GsVtx::x : &GsVtx::y;
        int32_t GsVtx::* const tex_ = columns ? &GsVtx::u : &GsVtx::v;
        const int32_t lo = columns ? d.ofx + gs_q16(y0 - 0.5) : d.ofy + gs_q16(y0 + prog_dy(false));
        const int32_t hi = columns ? d.ofx + gs_q16(y1 - 0.5) : d.ofy + gs_q16(y1 + prog_dy(false));
        std::vector<GsVtx> p = d.verts;
        for (int side = 0; side < 2; ++side) {
            const int32_t at = side == 0 ? lo : hi;
            const auto in = [&](const GsVtx& v) { return side == 0 ? v.*at_ >= at : v.*at_ <= at; };
            const auto cross = [&](const GsVtx& a, const GsVtx& b) { return mix(a, b, static_cast<double>(at - a.*at_) / (b.*at_ - a.*at_)); };
            if (d.prim == 6) {   // two corners
                if (p.size() != 2) break;
                const GsVtx a = p[0], b = p[1];
                if (!in(a) && !in(b)) p.clear();
                else for (GsVtx* v : {&p[0], &p[1]}) {
                    if (in(*v)) continue;
                    v->*tex_ = cross(a, b).*tex_;
                    v->*at_ = at;
                }
                continue;
            }
            std::vector<GsVtx> q;
            for (size_t i = 0; i < p.size(); ++i) {
                const GsVtx &a = p[i], &b = p[(i + 1) % p.size()];
                if (in(a)) q.push_back(a);
                if (in(a) != in(b)) q.push_back(cross(a, b));
            }
            p = std::move(q);
        }
        if (d.prim == 6) {
            if (p.size() == 2 && p[0].*at_ != p[1].*at_) {
                d.verts = p;
                kept.push_back(d);
            }
        } else {
            for (size_t i = 2; i < p.size(); ++i) {
                d.verts = {p[0], p[i - 1], p[i]};
                kept.push_back(d);
            }
        }
    }
    out.resize(from);
    for (GsDraw& d : kept) out.push_back(std::move(d));
}

}  // namespace garage
