#include "formats/cutting_sheet.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>

#include "formats/tim2.h"

namespace sheets {
namespace {

constexpr size_t kTocSide0 = 16;
constexpr size_t kTocSide1 = 17;
constexpr uint64_t kStrideSide0 = 0x17800;
constexpr uint64_t kStrideSide1 = 0x2C800;
constexpr int kChunksSide0 = 386;   // chunk 0 = carbon, chunks 1..385 = sheet ids 0..384
constexpr int kChunksSide1 = 415;   // chunks 0..414 = sheet ids 0..414
constexpr size_t kCacheLimit = 16;

constexpr uint64_t kLodOff0[4] = {0, 0x10800, 0x15000, 0x16800};
constexpr uint64_t kLodSize0[4] = {0x10800, 0x4800, 0x1800, 0x1000};
constexpr uint64_t kLodOff1[4] = {0, 0x20800, 0x29000, 0x2B800};
constexpr uint64_t kLodSize1[4] = {0x20800, 0x8800, 0x2800, 0x1000};

size_t csm1_index(size_t i) {
    return (i & ~static_cast<size_t>(0x18)) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);
}

uint8_t scale_alpha(uint8_t a_raw) {
    const int scaled = static_cast<int>(a_raw) * 255 / 128;
    return static_cast<uint8_t>(scaled < 255 ? scaled : 255);
}

// Integer RGB -> HSV matching FUN_00176320 / FUN_0017FFD0 (all divisions truncate).
void rgb_to_hsv(uint8_t r, uint8_t g, uint8_t b, int& h, int& s, int& v) {
    const int ri = r, gi = g, bi = b;
    v = std::max(ri, std::max(gi, bi));
    const int d = v - std::min(ri, std::min(gi, bi));
    s = (d == 0) ? 0 : (d * 255 / v);
    if (s == 0) {
        h = 0;
        return;
    }
    const int rp = v - ri * 60 / d;
    const int gp = v - gi * 60 / d;
    const int bp = v - bi * 60 / d;
    if (ri == v) h = bp - gp;
    else if (gi == v) h = (rp + 120) - bp;
    else h = (gp + 240) - rp;
    if (h < 0) h += 360;
}

// Integer HSV -> RGB matching FUN_001CB1F0.
void hsv_to_rgb(int h, int s, int v, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (s == 0) {
        r = g = b = static_cast<uint8_t>(v);
        return;
    }
    const int h6 = h * 6;
    const int f = h6 % 360;
    const int sector = h6 / 360;
    const int p = v * (255 - s) / 255;
    const int q = v * (255 - s * f / 360) / 255;
    const int t = v * (255 - s * (360 - f) / 360) / 255;
    switch (sector) {
    case 0: r = static_cast<uint8_t>(v); g = static_cast<uint8_t>(t); b = static_cast<uint8_t>(p); break;
    case 1: r = static_cast<uint8_t>(q); g = static_cast<uint8_t>(v); b = static_cast<uint8_t>(p); break;
    case 2: r = static_cast<uint8_t>(p); g = static_cast<uint8_t>(v); b = static_cast<uint8_t>(t); break;
    case 3: r = static_cast<uint8_t>(p); g = static_cast<uint8_t>(q); b = static_cast<uint8_t>(v); break;
    case 4: r = static_cast<uint8_t>(t); g = static_cast<uint8_t>(p); b = static_cast<uint8_t>(v); break;
    default: r = static_cast<uint8_t>(v); g = static_cast<uint8_t>(p); b = static_cast<uint8_t>(q); break;
    }
}

struct Stats {
    bool any = false;
    int hmax = 0;
    int smax = 0, smin = 255;
    int vmax = 0, vmin = 255;
    int hb = 0;
    int rs = 1, rv = 1;
    int h[48] = {};
    int s[48] = {};
    int v[48] = {};
};

Stats compute_stats(const Picture& pic) {
    Stats st;
    for (int i = 1; i < 48; ++i) {
        int h = 0, s = 0, v = 0;
        rgb_to_hsv(pic.clut[4 * i], pic.clut[4 * i + 1], pic.clut[4 * i + 2], h, s, v);
        st.h[i] = h;
        st.s[i] = s;
        st.v[i] = v;
        if (pic.clut[4 * i + 3] == 0) continue;
        if (!st.any) {
            st.any = true;
            st.hmax = h;
            st.smax = st.smin = s;
            st.vmax = st.vmin = v;
            if (s != 0) st.hb = h;
        } else {
            if (h > st.hmax) st.hmax = h;
            if (s > st.smax) st.smax = s;
            if (s < st.smin) st.smin = s;
            if (v > st.vmax) {
                st.vmax = v;
                if (s != 0) st.hb = h;
            }
            if (v < st.vmin) st.vmin = v;
        }
    }
    if (st.any) {
        st.rs = std::max(1, st.smax + 255 - st.smin);
        st.rv = std::max(1, st.vmax + 255 - st.vmin);
    }
    return st;
}

bool decode_tim2_psmt8(const std::vector<uint8_t>& buf, Picture& out, std::string& err) {
    if (buf.size() < 0x10 || std::memcmp(buf.data(), "TIM2", 4) != 0) {
        err = "cutting sheet: not a TIM2 picture";
        return false;
    }
    const size_t pos = buf[5] == 1 ? 0x80 : 0x10;
    Tim2Picture p;
    if (!tim2_read_picture_header(buf, pos, p)) {
        err = "cutting sheet: truncated TIM2 header";
        return false;
    }
    if (p.psm != 0x13 || p.clut_colors != 256 || p.clut_size < 256 * 4) {
        err = "cutting sheet: expected PSMT8 with 256-entry CT32 CLUT";
        return false;
    }
    if (p.offset + p.total > buf.size() || p.clut_size > p.total) {
        err = "cutting sheet: TIM2 picture extends past chunk";
        return false;
    }
    const size_t img_off = p.offset + p.hdr_size;
    const size_t clut_off = p.offset + p.total - p.clut_size;
    const size_t npix = static_cast<size_t>(p.width) * static_cast<size_t>(p.height);
    if (img_off + npix > buf.size()) {
        err = "cutting sheet: TIM2 image extends past chunk";
        return false;
    }
    out.w = p.width;
    out.h = p.height;
    out.index.assign(buf.begin() + static_cast<std::ptrdiff_t>(img_off),
                     buf.begin() + static_cast<std::ptrdiff_t>(img_off + npix));
    for (size_t i = 0; i < 256; ++i) {
        const size_t src = clut_off + 4 * csm1_index(i);
        std::memcpy(&out.clut[4 * i], &buf[src], 4);
    }
    return true;
}

struct CacheKey {
    int side = 0;
    int chunk = 0;
    int lod = 0;
    bool operator==(const CacheKey& o) const { return side == o.side && chunk == o.chunk && lod == o.lod; }
};

struct CacheEntry {
    CacheKey key;
    Picture pic;
};

std::list<CacheEntry>& pic_cache() {
    static std::list<CacheEntry> cache;
    return cache;
}

bool load_chunk_pic(const IFileSource& game, const BuildToc& toc, int side, int chunk, int lod_pic, Picture& out,
                    std::string& err) {
    if ((side != 0 && side != 1) || lod_pic < 0 || lod_pic > 3) {
        err = "cutting sheet: invalid side or lod";
        return false;
    }
    const int max_chunks = side == 0 ? kChunksSide0 : kChunksSide1;
    if (chunk < 0 || chunk >= max_chunks) {
        err = "cutting sheet: chunk out of range";
        return false;
    }
    const CacheKey key{side, chunk, lod_pic};
    auto& cache = pic_cache();
    for (auto it = cache.begin(); it != cache.end(); ++it) {
        if (it->key == key) {
            out = it->pic;
            cache.splice(cache.begin(), cache, it);
            return true;
        }
    }

    const size_t toc_id = side == 0 ? kTocSide0 : kTocSide1;
    if (toc_id >= toc.count()) {
        err = "cutting sheet: TOC index out of range";
        return false;
    }
    const uint64_t stride = side == 0 ? kStrideSide0 : kStrideSide1;
    const uint64_t pic_off = side == 0 ? kLodOff0[lod_pic] : kLodOff1[lod_pic];
    const uint64_t pic_len = side == 0 ? kLodSize0[lod_pic] : kLodSize1[lod_pic];
    const uint64_t off = static_cast<uint64_t>(chunk) * stride + pic_off;

    std::vector<uint8_t> buf;
    if (toc.record(toc_id).unpacked == 0) {
        if (!toc.read_stored(game, toc_id, off, pic_len, buf, err)) return false;
    } else {
        std::vector<uint8_t> whole;
        if (!toc.read_entry(game, toc_id, whole, err)) return false;
        if (off + pic_len > whole.size()) {
            err = "cutting sheet: picture past end of TOC entry";
            return false;
        }
        buf.assign(whole.begin() + static_cast<std::ptrdiff_t>(off),
                   whole.begin() + static_cast<std::ptrdiff_t>(off + pic_len));
    }

    if (!decode_tim2_psmt8(buf, out, err)) return false;

    cache.push_front(CacheEntry{key, out});
    while (cache.size() > kCacheLimit) cache.pop_back();
    return true;
}

}  // namespace

bool load_picture(const IFileSource& game, const BuildToc& toc, int side, int id, int lod_pic, Picture& out,
                  std::string& err) {
    if (id < 0) {
        err = "cutting sheet: empty sheet id";
        return false;
    }
    const int chunk = (side == 0) ? (id + 1) : id;
    return load_chunk_pic(game, toc, side, chunk, lod_pic, out, err);
}

bool load_carbon_picture(const IFileSource& game, const BuildToc& toc, int lod_pic, Picture& out, std::string& err) {
    return load_chunk_pic(game, toc, 0, 0, lod_pic, out, err);
}

Hsv default_colour(const Picture& pic) {
    const Stats st = compute_stats(pic);
    if (!st.any) return Hsv{game::kNoColour, 0, 0};
    return Hsv{static_cast<uint16_t>(st.hmax), static_cast<uint8_t>(st.smax * 255 / st.rs),
               static_cast<uint8_t>(st.vmax * 255 / st.rv)};
}

void recolour(Picture& pic, int H, int S, int V) {
    if (H < 0 || H >= 360) return;
    const Stats st = compute_stats(pic);
    if (!st.any) return;
    const int s0 = (st.smax * 255 / st.rs) & 0xFF;
    const int v0 = (st.vmax * 255 / st.rv) & 0xFF;
    for (int i = 1; i < 48; ++i) {
        const int h0 = (st.s[i] == 0) ? st.hb : st.h[i];
        int hp = (H - st.hmax + h0 + 360) % 360;
        if (hp < 0) hp += 360;
        const int sp = std::clamp(st.rs * (S - s0) / 255 + st.s[i], 0, 255);
        const int vp = std::clamp(st.rv * (V - v0) / 255 + st.v[i], 0, 255);
        hsv_to_rgb(hp, sp, vp, pic.clut[4 * i], pic.clut[4 * i + 1], pic.clut[4 * i + 2]);
    }
}

bool compose(int side, const game::SheetSide& sheet, const std::array<const Picture*, game::kSheetLayers>& pictures,
             const Picture* carbon, int& w, int& h, std::vector<uint8_t>& rgba, std::vector<uint8_t>& alpha_raw) {
    (void)side;
    w = 0;
    h = 0;
    if (carbon && carbon->w > 0 && carbon->h > 0) {
        w = carbon->w;
        h = carbon->h;
    } else {
        for (int l = 0; l < game::kSheetLayers; ++l) {
            if (sheet.layer[l].id >= 0 && pictures[l] && pictures[l]->w > 0 && pictures[l]->h > 0) {
                w = pictures[l]->w;
                h = pictures[l]->h;
                break;
            }
        }
    }
    if (w <= 0 || h <= 0) return false;
    const size_t npix = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<uint8_t> dst(npix, 0);
    rgba.assign(npix * 4, 0);
    alpha_raw.assign(npix, 0);

    // Carbon bonnet picture occupies CLUT entries 240..255; sheets replace it only where alpha >= 0x40.
    if (carbon && carbon->w == w && carbon->h == h && carbon->index.size() == npix) {
        for (size_t i = 0; i < npix; ++i) {
            const uint8_t k = carbon->index[i];
            dst[i] = static_cast<uint8_t>(240 + (k & 15));
            rgba[4 * i + 0] = carbon->clut[4 * k + 0];
            rgba[4 * i + 1] = carbon->clut[4 * k + 1];
            rgba[4 * i + 2] = carbon->clut[4 * k + 2];
            const uint8_t a = carbon->clut[4 * k + 3];
            alpha_raw[i] = a;
            rgba[4 * i + 3] = scale_alpha(a);
        }
    }

    for (int l = 0; l < game::kSheetLayers; ++l) {
        const game::Sheet& sl = sheet.layer[l];
        if (sl.id < 0 || !pictures[l] || pictures[l]->w != w || pictures[l]->h != h ||
            pictures[l]->index.size() != npix) {
            continue;
        }
        Picture p = *pictures[l];
        // Map indices >= 48 (seen in a few LOD1..3 pictures) to the first entry 0..47 with the identical raw colour.
        uint8_t remap[256];
        for (int i = 0; i < 48; ++i) remap[i] = static_cast<uint8_t>(i);
        for (int i = 48; i < 256; ++i) {
            remap[i] = 0;
            for (int j = 0; j < 48; ++j) {
                if (std::memcmp(&p.clut[4 * i], &p.clut[4 * j], 4) == 0) {
                    remap[i] = static_cast<uint8_t>(j);
                    break;
                }
            }
        }
        if (sl.hue < game::kNoColour) {
            recolour(p, sl.hue, sl.sat, sl.val);
        }
        for (size_t i = 0; i < npix; ++i) {
            const uint8_t k = remap[p.index[i]];
            if (k == 0) continue;
            const uint8_t a = p.clut[4 * k + 3];
            if (dst[i] == 0 || a >= 0x40) {
                dst[i] = static_cast<uint8_t>(48 * l + k);
                rgba[4 * i + 0] = p.clut[4 * k + 0];
                rgba[4 * i + 1] = p.clut[4 * k + 1];
                rgba[4 * i + 2] = p.clut[4 * k + 2];
                alpha_raw[i] = a;
                rgba[4 * i + 3] = scale_alpha(a);
            }
        }
    }
    return true;
}

bool selftest(const IFileSource& game, const BuildToc& toc, std::string& report, std::string& err) {
    static constexpr int kSampleIds[] = {0, 1, 2, 6, 7, 14, 50, 100};
    int tested = 0;
    int max_diff = 0;
    for (int side = 0; side < 2; ++side) {
        for (int id : kSampleIds) {
            Picture orig;
            if (!load_picture(game, toc, side, id, 0, orig, err)) return false;
            const Hsv def = default_colour(orig);
            if (def.h >= 360) continue;
            Picture copy = orig;
            recolour(copy, def.h, def.s, def.v);
            for (int i = 1; i < 48; ++i) {
                if (orig.clut[4 * i + 3] == 0) continue;
                for (int c = 0; c < 3; ++c) {
                    const int d = std::abs(int(orig.clut[4 * i + c]) - int(copy.clut[4 * i + c]));
                    if (d > max_diff) max_diff = d;
                    if (d > 3) {
                        char buf[160];
                        std::snprintf(buf, sizeof buf, "side %d id %d entry %d ch %d diff %d (orig %u got %u)",
                                      side, id, i, c, d, orig.clut[4 * i + c], copy.clut[4 * i + c]);
                        err = buf;
                        return false;
                    }
                }
            }
            ++tested;
        }
    }
    char buf[96];
    std::snprintf(buf, sizeof buf, "cutting_sheet selftest: %d pictures ok, max channel diff %d", tested, max_diff);
    report = buf;
    return true;
}

}  // namespace sheets
