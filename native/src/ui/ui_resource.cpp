#include "ui/ui_resource.h"

#include <cstring>

#include "ui/gs_memory.h"

namespace {

constexpr size_t kSpriteSize = 0x68, kGroupSize = 0x48, kShapeSize = 0x10C, kOtherSize = 0x4C;

uint32_t u32(const std::vector<uint8_t>& d, size_t o) {
    uint32_t v = 0;
    std::memcpy(&v, d.data() + o, 4);
    return v;
}
int32_t i32(const std::vector<uint8_t>& d, size_t o) { return static_cast<int32_t>(u32(d, o)); }
uint16_t u16(const std::vector<uint8_t>& d, size_t o) {
    uint16_t v = 0;
    std::memcpy(&v, d.data() + o, 2);
    return v;
}
float f32(const std::vector<uint8_t>& d, size_t o) {
    float v = 0;
    std::memcpy(&v, d.data() + o, 4);
    return v;
}
uint64_t u64(const std::vector<uint8_t>& d, size_t o) {
    uint64_t v = 0;
    std::memcpy(&v, d.data() + o, 8);
    return v;
}

// GS CSM1 order of 256 palette entries (compose_load.py swizzle_csm1).
uint32_t swizzle_csm1(uint32_t i) { return (i & ~0x18u) | ((i & 0x08u) << 1) | ((i & 0x10u) >> 1); }

// Smallest power of two number of 64-texel units covering w, at least `minimum` (picture_tex _pow2_units).
uint32_t pow2_units(uint32_t w, uint32_t minimum) {
    uint32_t n = 1;
    while (n * 64 < w) n <<= 1;
    return n > minimum ? n : minimum;
}

}  // namespace

bool UiPackage::parse(std::vector<uint8_t> bytes, std::string& err) {
    data = std::move(bytes);
    const auto& d = data;
    if (d.size() < 0x20 || u32(d, 0) != 0x0C) {
        err = "UI package: bad header";
        return false;
    }
    const size_t meta_end = 0x0C + u32(d, 4);
    const uint32_t n_frames = u32(d, 0x0C), n_t0 = u32(d, 0x10), n_t1 = u32(d, 0x14), n_t2 = u32(d, 0x18),
                   n_t3 = u32(d, 0x1C);
    const size_t ncmd = size_t(n_t0) + n_t1 + n_t2 + n_t3;
    size_t o = 0x20;
    const size_t need = o + 20 * size_t(n_frames) + 12 * ncmd + kSpriteSize * n_t0 + kGroupSize * n_t1 +
                        kShapeSize * n_t2 + kOtherSize * n_t3 + 20 * (size_t(n_t1) + 1);
    if (need > d.size()) {
        err = "UI package: tables run past the entry";
        return false;
    }
    frames.resize(n_frames);
    for (uint32_t i = 0; i < n_frames; ++i) {
        const size_t p = o + 20 * size_t(i);
        frames[i] = UiFrame{u32(d, p), f32(d, p + 4), f32(d, p + 8), f32(d, p + 12), f32(d, p + 16)};
    }
    o += 20 * size_t(n_frames);
    cmds.resize(ncmd);
    for (size_t i = 0; i < ncmd; ++i) {
        const size_t p = o + 12 * i;
        cmds[i] = {u32(d, p), u32(d, p + 4), u32(d, p + 8)};
    }
    o += 12 * ncmd;
    sprites.resize(n_t0);
    for (uint32_t i = 0; i < n_t0; ++i) {
        const size_t p = o + kSpriteSize * i;
        UiSprite& s = sprites[i];
        s.id = u32(d, p);
        s.x = f32(d, p + 8);
        s.y = f32(d, p + 12);
        s.w = u32(d, p + 0x20);
        s.h = u32(d, p + 0x24);
        s.anchor_x = f32(d, p + 0x28);
        s.anchor_y = f32(d, p + 0x2C);
        s.sx = f32(d, p + 0x30);
        s.sy = f32(d, p + 0x34);
        s.rot = f32(d, p + 0x38);
        s.alpha = f32(d, p + 0x3C);
        s.color = u32(d, p + 0x64);
        s.tw = u32(d, p + 0x4C);
        s.th = u32(d, p + 0x50);
        s.layer = u32(d, p + 0x40);
        s.clut_sel = u32(d, p + 0x5C);
    }
    o += kSpriteSize * n_t0;
    groups.resize(n_t1);
    for (uint32_t i = 0; i < n_t1; ++i) {
        const size_t p = o + kGroupSize * i;
        UiGroup& g = groups[i];
        g.id = u32(d, p);
        g.x = f32(d, p + 8);
        g.y = f32(d, p + 12);
        g.sx = f32(d, p + 0x30);
        g.sy = f32(d, p + 0x34);
        g.rot = f32(d, p + 0x38);
        g.alpha = f32(d, p + 0x3C);
    }
    o += kGroupSize * n_t1;
    shapes.resize(n_t2);
    for (uint32_t i = 0; i < n_t2; ++i) shapes[i] = o + kShapeSize * i;
    o += kShapeSize * n_t2;
    others.resize(n_t3);
    for (uint32_t i = 0; i < n_t3; ++i) others[i] = o + kOtherSize * i;
    o += kOtherSize * n_t3;
    const size_t comps_at = o;
    comps.resize(n_t1 + 1);
    for (uint32_t i = 0; i <= n_t1; ++i) {
        const size_t p = comps_at + 20 * size_t(i);
        comps[i] = UiComp{i32(d, p), u32(d, p + 4), u32(d, p + 8), u32(d, p + 12), u32(d, p + 16)};
    }

    size_t tim2 = meta_end;
    if (!(meta_end + 4 <= d.size() && std::memcmp(d.data() + meta_end, "TIM2", 4) == 0)) {
        tim2 = std::string::npos;
        for (size_t p = comps_at; p + 4 <= d.size(); ++p) {
            if (std::memcmp(d.data() + p, "TIM2", 4) == 0) {
                tim2 = p;
                break;
            }
        }
        if (tim2 == std::string::npos) {
            pictures.clear();   // only text boxes (19553, 19554)
            return true;
        }
    }
    const uint16_t n_pics = u16(d, tim2 + 6);
    size_t pos = tim2 + (d[tim2 + 5] == 1 ? 0x80 : 0x10);
    pictures.clear();
    for (uint16_t i = 0; i < n_pics; ++i) {
        UiPicture p;
        p.pos = pos;
        p.total = u32(d, pos);
        p.clut_size = u32(d, pos + 4);
        p.img_size = u32(d, pos + 8);
        p.hdr_size = u16(d, pos + 12);
        p.clut_colors = u16(d, pos + 14);
        p.width = u16(d, pos + 20);
        p.height = u16(d, pos + 22);
        p.tex0 = u64(d, pos + 24);
        p.psm = static_cast<uint8_t>((p.tex0 >> 20) & 0x3F);
        p.swizzled = (d[pos + 16] & 0x10) != 0;
        p.img_off = pos + p.hdr_size;
        p.clut_off = p.img_off + p.img_size;
        p.banks = p.clut_colors / (p.psm == 0x14 ? 16 : 256);
        if (p.total == 0 || pos + p.total > d.size()) {
            err = "UI package: picture past the entry";
            return false;
        }
        pictures.push_back(p);
        pos += p.total;
    }
    return true;
}

void UiPackage::part(uint32_t p, int& type, uint32_t& index) const {
    type = static_cast<int>(cmds[p][1]);
    index = cmds[p][2];
}

const UiComp* UiPackage::comp_of(int64_t gid) const {
    for (const UiComp& c : comps) {
        if (c.group == gid) return &c;
    }
    return nullptr;
}

std::vector<uint32_t> UiPackage::group_parts(uint32_t gid) const {
    std::vector<uint32_t> out;
    const UiComp* c = comp_of(gid);
    if (!c) return out;
    for (uint32_t p = c->first; p < c->first + c->n; ++p) out.push_back(p);
    return out;
}

// ------------------------------------------------------------------ font
bool UiFont::load(std::vector<uint8_t> bytes, std::string& err) {
    if (bytes.size() < kCell0) {
        err = "font: entry too short";
        return false;
    }
    data_ = std::move(bytes);
    return true;
}

void UiFont::glyph_rgba(uint32_t code, std::vector<uint8_t>& rgba) const {
    rgba.assign(22 * 22 * 4, 0);
    const size_t cell = kCell0 + kCell * code;
    if (cell + kCell > data_.size()) return;
    const size_t pal = 0x30;  // bank 0: 16 RGBA entries
    for (int y = 0; y < 22; ++y) {
        for (int x = 0; x < 22; ++x) {
            const uint8_t byte = data_[cell + size_t(y) * 16 + size_t(x) / 2];
            const uint32_t idx = (x & 1) ? (byte >> 4) : (byte & 15);
            std::memcpy(&rgba[(size_t(y) * 22 + x) * 4], &data_[pal + idx * 4], 4);
        }
    }
}

// ------------------------------------------------------------------ messages
bool UiMessages::load(const std::vector<uint8_t>& bytes, std::string& err) {
    msgs_.clear();
    const size_t n = bytes.size() / 2;
    std::vector<uint16_t> cur;
    for (size_t i = 0; i < n; ++i) {
        const uint16_t c = u16(bytes, 2 * i);
        cur.push_back(c);
        if (c == kEnd) {
            msgs_.push_back(cur);
            cur.clear();
        }
    }
    if (msgs_.empty()) {
        err = "messages: empty table";
        return false;
    }
    return true;
}

std::vector<std::vector<uint32_t>> UiMessages::lines(size_t mid, const std::vector<uint32_t>& prefix,
                                                     int slot) const {
    std::vector<std::vector<uint32_t>> out(1);
    const auto& m = msgs_[mid];
    for (size_t i = 0; i < m.size();) {
        const uint16_t c = m[i++];
        if (c == kEnd) break;
        if (c == kBreak) {
            out.emplace_back();
        } else if (c == kPrefix) {
            out.back().insert(out.back().end(), prefix.begin(), prefix.end());
        } else if (c == kSlot) {
            out.back().push_back(static_cast<uint32_t>(1 + slot));
        } else if (c == kColor || c == kAlpha) {
            ++i;  // operand skipped
        } else if (c >= 0xFFF0) {
            // other control codes are ignored
        } else {
            out.back().push_back(c);
        }
    }
    return out;
}

// ------------------------------------------------------------------ picture decoder
bool ui_decode_picture(const UiPackage& pkg, size_t pic_index, int bank, std::vector<uint8_t>& rgba, int& w,
                       int& h, std::string& err) {
    if (pic_index >= pkg.pictures.size()) {
        err = "picture index out of range";
        return false;
    }
    const UiPicture& pic = pkg.pictures[pic_index];
    const auto& d = pkg.data;
    w = pic.width;
    h = pic.height;
    const size_t n = size_t(w) * h;
    const bool t4 = pic.psm == 0x14;
    const size_t clut_bytes = t4 ? 64 : 1024;
    const size_t clut_at = pic.clut_off + clut_bytes * size_t(bank < 0 ? 0 : bank);
    if (bank < 0 || clut_at + clut_bytes > d.size()) {
        err = "CLUT bank past the entry";
        return false;
    }
    const size_t raw_bytes = t4 ? (size_t(w) / 2) * h : n;
    if (pic.img_off + raw_bytes > d.size()) {
        err = "picture pixels past the entry";
        return false;
    }
    const uint8_t* raw = d.data() + pic.img_off;

    std::vector<uint8_t> idx(n, 0);
    if (t4) {
        if (pic.swizzled) {
            const uint32_t tbw = pow2_units(w, 2);
            GsMemory vram;
            vram.host_write(0, tbw / 2, 2, w / 2, h / 2, raw);       // uploaded as CT16
            for (uint32_t y = 0; y < uint32_t(h); ++y)
                for (uint32_t x = 0; x < uint32_t(w); ++x) idx[size_t(y) * w + x] = vram.read_t4(0, tbw, x, y);
        } else {
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const uint8_t byte = raw[size_t(y) * (w / 2) + x / 2];
                    idx[size_t(y) * w + x] = (x & 1) ? (byte >> 4) : (byte & 15);
                }
            }
        }
    } else {
        if (pic.swizzled) {
            const uint32_t tbw = pow2_units(w, 2);
            GsMemory vram;
            vram.host_write(0, tbw / 2, 0, w / 2, h / 2, raw);       // uploaded as CT32
            for (uint32_t y = 0; y < uint32_t(h); ++y)
                for (uint32_t x = 0; x < uint32_t(w); ++x) idx[size_t(y) * w + x] = vram.read_t8(0, tbw, x, y);
        } else {
            std::memcpy(idx.data(), raw, n);
        }
    }

    // Palette: T4 bank = 16 entries; T8 bank = 256 entries in CSM1 order.
    uint8_t pal[256][4] = {};
    if (t4) {
        const size_t base = pic.clut_off + 64 * size_t(bank);
        for (int e = 0; e < 16; ++e) std::memcpy(pal[e], &d[base + 4 * e], 4);
    } else {
        const size_t base = pic.clut_off + 1024 * size_t(bank);
        for (uint32_t e = 0; e < 256; ++e) std::memcpy(pal[e], &d[base + 4 * swizzle_csm1(e)], 4);
    }
    rgba.resize(n * 4);
    for (size_t k = 0; k < n; ++k) std::memcpy(&rgba[k * 4], pal[idx[k] & (t4 ? 15 : 255)], 4);
    return true;
}
