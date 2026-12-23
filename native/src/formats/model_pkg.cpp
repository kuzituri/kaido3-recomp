#include "formats/model_pkg.h"

#include <array>
#include <cstring>
#include <utility>

#include "formats/tim2.h"

// Mirrors native/tools/kaido_model.py (parse_model, _decode_batches, parse_texbank). Where the Python reader
// does not bounds-check, this reader returns an error instead of raising.
namespace modelpkg {
namespace {

constexpr uint32_t kMaxPackageChunks = 64;  // kaido_model.py reads the chunk offsets only below this count

// VIF UNPACK codes used here: vn << 2 | vl (FORMATS 10.3).
constexpr uint8_t kFmtS8 = 2;
constexpr uint8_t kFmtV2_16 = 5;
constexpr uint8_t kFmtV3_32 = 8;
constexpr uint8_t kFmtV3_16 = 9;
constexpr uint8_t kFmtV3_8 = 10;
constexpr uint8_t kFmtV4_32 = 12;
constexpr uint8_t kFmtV4_16 = 13;
constexpr uint8_t kFmtV4_8 = 14;

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t le64(const uint8_t* p) { return le32(p) | (static_cast<uint64_t>(le32(p + 4)) << 32); }
int16_t le_s16(const uint8_t* p) { return static_cast<int16_t>(static_cast<uint16_t>(p[0] | (p[1] << 8))); }
float le_f32(const uint8_t* p) {
    const uint32_t u = le32(p);
    float f;
    std::memcpy(&f, &u, sizeof f);
    return f;
}
uint32_t float_bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, sizeof u);
    return u;
}

// True when [off, off + n) lies inside the data.
bool has(const std::vector<uint8_t>& d, size_t off, size_t n) { return off <= d.size() && n <= d.size() - off; }

bool fail_short(std::string& err) {
    err = "VIF data past the end of the file";
    return false;
}

// Decodes one VIF packet (the bytes between two DMA tag headers) into a batch. cl / wl are the STCYCL values in
// effect; they persist across packets of one sub-part, as in kaido_model.py.
bool decode_packet(const std::vector<uint8_t>& d, size_t po, size_t pe, uint32_t& cl, uint32_t& wl, Batch& b,
                   std::string& err) {
    struct Scratch {
        std::vector<std::array<float, 3>> pos, nrm;
        std::vector<std::array<float, 2>> uv, uv2;
        std::vector<std::array<int16_t, 3>> nrm16;
        std::vector<std::array<uint8_t, 4>> flag;
    } s;

    size_t cur = po;
    while (cur < pe) {
        if (!has(d, cur, 4)) {
            err = "VIF stream past the end of the file";
            return false;
        }
        const uint32_t v = le32(d.data() + cur);
        cur += 4;
        const uint32_t cmd = (v >> 24) & 0x7F;
        const uint32_t num = (v >> 16) & 0xFF;
        const uint32_t imm = v & 0xFFFF;
        if ((cmd & 0x60) == 0x60) {  // UNPACK
            const uint32_t fmt = cmd & 0xF;
            const uint32_t comps = ((cmd >> 2) & 3) + 1;
            static constexpr uint32_t kBits[4] = {32, 16, 8, 5};
            const uint32_t bits = kBits[cmd & 3];
            const size_t nb = bits == 5 ? ((num * 16 + 31) / 32) * 4 : ((num * comps * bits + 31) / 32) * 4;
            const uint32_t addr = imm & 0x3FF;
            b.slots.push_back(Slot{static_cast<uint8_t>(fmt), static_cast<uint8_t>(cl), static_cast<uint8_t>(wl), num,
                                   addr});
            const bool v4 = cl == 4 && wl == 1;
            if (fmt == kFmtV4_32 && addr == 0 && num == 2) {  // batch header: bbox min, bbox max + count
                if (!has(d, cur, 32)) {
                    err = "batch header past the end of the file";
                    return false;
                }
                b.has_header = true;
                for (int k = 0; k < 4; ++k) b.bmin[k] = le_f32(d.data() + cur + 4 * k);
                for (int k = 0; k < 3; ++k) b.bmax[k] = le_f32(d.data() + cur + 16 + 4 * k);
                b.bmax_w = le32(d.data() + cur + 28);
                b.count = b.bmax_w & 0x7FFF;
            } else if (fmt == kFmtV3_32 && v4 && addr % 4 == 2) {  // position
                if (!has(d, cur, 12 * size_t(num))) return fail_short(err);
                s.pos.clear();  // a repeated slot replaces the earlier one (kaido_model.py assigns)
                for (uint32_t i = 0; i < num; ++i) {
                    std::array<float, 3> p;
                    for (int k = 0; k < 3; ++k) p[k] = le_f32(d.data() + cur + 12 * i + 4 * k);
                    s.pos.push_back(p);
                }
                b.layout |= kSlotPos;
            } else if (fmt == kFmtV2_16 && v4) {  // uv
                if (!has(d, cur, 4 * size_t(num))) return fail_short(err);
                s.uv.clear();
                for (uint32_t i = 0; i < num; ++i) {
                    s.uv.push_back({le_s16(d.data() + cur + 4 * i) / 4096.0f, le_s16(d.data() + cur + 4 * i + 2) / 4096.0f});
                }
                b.layout |= kSlotUv2;
            } else if (fmt == kFmtV4_16 && v4 && addr % 4 == 3) {  // uv = first two of four s16
                if (!has(d, cur, 8 * size_t(num))) return fail_short(err);
                s.uv.clear();
                s.uv2.clear();
                for (uint32_t i = 0; i < num; ++i) {
                    s.uv2.push_back({le_s16(d.data() + cur + 8 * i + 4) / 4096.0f, le_s16(d.data() + cur + 8 * i + 6) / 4096.0f});
                    s.uv.push_back({le_s16(d.data() + cur + 8 * i) / 4096.0f, le_s16(d.data() + cur + 8 * i + 2) / 4096.0f});
                }
                b.layout |= kSlotUv4;
            } else if (fmt == kFmtV3_8 && v4) {  // normal, s8 / 127
                if (!has(d, cur, 3 * size_t(num))) return fail_short(err);
                s.nrm.clear();
                for (uint32_t i = 0; i < num; ++i) {
                    std::array<float, 3> n;
                    for (int k = 0; k < 3; ++k) n[k] = static_cast<int8_t>(d[cur + 3 * i + k]) / 127.0f;
                    s.nrm.push_back(n);
                }
                b.layout |= kSlotNrm8;
            } else if (fmt == kFmtV3_16 && v4) {  // room normal / colour (GUESS in FORMATS 10.3), kept raw
                if (!has(d, cur, 6 * size_t(num))) return fail_short(err);
                s.nrm16.clear();
                for (uint32_t i = 0; i < num; ++i) {
                    std::array<int16_t, 3> n;
                    for (int k = 0; k < 3; ++k) n[k] = le_s16(d.data() + cur + 6 * i + 2 * k);
                    s.nrm16.push_back(n);
                }
                b.layout |= kSlotNrm16;
            } else if (fmt == kFmtS8 && v4) {  // strip flag byte
                if (!has(d, cur, num)) return fail_short(err);
                s.flag.clear();
                for (uint32_t i = 0; i < num; ++i) {
                    const uint8_t f = d[cur + i];
                    s.flag.push_back({f, f, f, f});
                }
                b.layout |= kSlotFlagS8;
            } else if (fmt == kFmtV4_8 && v4) {  // 4 bytes per vertex (colour, or flag: see report)
                if (!has(d, cur, 4 * size_t(num))) return fail_short(err);
                s.flag.clear();
                for (uint32_t i = 0; i < num; ++i) {
                    std::array<uint8_t, 4> c;
                    for (int k = 0; k < 4; ++k) c[k] = d[cur + 4 * i + k];
                    s.flag.push_back(c);
                }
                b.layout |= kSlotColour4;
            } else {
                b.layout |= kSlotOther;
            }
            cur = (cur + nb + 3) & ~static_cast<size_t>(3);
        } else if (cmd == 1) {  // STCYCL: CL in bits 0..7, WL in bits 8..15
            cl = imm & 0xFF;
            wl = imm >> 8;
        } else if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17) {  // MSCAL / MSCALF / MSCNT
            b.has_mscal = true;
        } else if (cmd == 0x20) {  // STMASK: one data word
            cur += 4;
        } else if (cmd == 0x30 || cmd == 0x31) {  // STROW / STCOL: four data words
            cur += 16;
        } else if (cmd == 0x4A) {
            err = "MPG inside a model stream";
            return false;
        } else {
            ++b.unknown_cmds;
        }
    }

    // Merge the slots into vertices. Positions define the vertex count (kaido_model.py: len(b.pos)).
    const size_t n = s.pos.size();
    b.verts.resize(n);
    b.flag_slot = (b.layout & kSlotFlagS8) != 0;  // V4-8 is colour (FORMATS 10.6 note), never a strip flag
    for (size_t i = 0; i < n; ++i) {
        Vertex& vx = b.verts[i];
        for (int k = 0; k < 3; ++k) vx.pos[k] = s.pos[i][k];
        vx.pos_y_bits = float_bits(s.pos[i][1]);
        if (i < s.uv.size()) {
            vx.uv[0] = s.uv[i][0];
            vx.uv[1] = s.uv[i][1];
        }
        if (i < s.uv2.size()) {
            vx.uv2[0] = s.uv2[i][0];
            vx.uv2[1] = s.uv2[i][1];
        }
        if (i < s.nrm.size()) {
            for (int k = 0; k < 3; ++k) vx.nrm[k] = s.nrm[i][k];
        }
        if (i < s.nrm16.size()) {
            for (int k = 0; k < 3; ++k) vx.nrm16[k] = s.nrm16[i][k];
        }
        if (i < s.flag.size()) {
            for (int k = 0; k < 4; ++k) vx.flag[k] = s.flag[i][k];
        }
    }
    return true;
}

// Walks the DMA chain of one sub-part (kaido_model.py _decode_batches). One batch per DMA tag, also for tags
// without UNPACK. The walk stops after a REFE / RET / END tag (ids 0, 6, 7).
bool decode_chain(const std::vector<uint8_t>& d, SubPart& sp, std::string& err) {
    size_t o = sp.data_offset + 0x30;
    const size_t end = o + size_t(sp.qwc) * 16;
    uint32_t cl = 1, wl = 1;
    while (o < end) {
        if (!has(d, o, 16)) {
            err = "DMA tag past the end of the file";
            return false;
        }
        const uint64_t tag = le64(d.data() + o);
        const uint32_t qwc = static_cast<uint32_t>(tag & 0xFFFF);
        const uint32_t tid = static_cast<uint32_t>((tag >> 28) & 7);
        const size_t po = o + 16;
        const size_t pe = po + size_t(qwc) * 16;
        if (!has(d, po, pe - po)) {
            err = "DMA packet past the end of the file";
            return false;
        }
        Batch b;
        if (!decode_packet(d, po, pe, cl, wl, b, err)) return false;
        sp.batches.push_back(std::move(b));
        o = pe;
        if (tid == 0 || tid == 6 || tid == 7) break;
    }
    return true;
}

// parse_model of kaido_model.py (FUN_001A26B0 / FUN_001A2C40 layout).
bool parse_model(const std::vector<uint8_t>& d, size_t c0, ModelChunk& out, std::string& err) {
    if (!has(d, c0, 0x30)) {
        err = "model chunk header past the end of the file";
        return false;
    }
    out.nrec = le32(d.data() + c0 + 0x20);
    out.nmesh = le32(d.data() + c0 + 0x24);
    out.slot_bytes = le32(d.data() + c0 + 0x2C);
    size_t p = c0 + 0x30 + out.slot_bytes + size_t(out.nrec) * 0x30;
    for (uint32_t mi = 0; mi < out.nmesh; ++mi) {
        if (!has(d, p, 0x50)) {
            err = "mesh record past the end of the file";
            return false;
        }
        Mesh m;
        m.offset = static_cast<uint32_t>(p);
        m.flags = le32(d.data() + p);
        m.index = le32(d.data() + p + 4);
        m.has_geometry = (m.flags & 0x10) != 0;
        size_t size = 0x50;
        if (m.has_geometry) {
            if (!has(d, p, 0x80)) {
                err = "mesh geometry header past the end of the file";
                return false;
            }
            for (int k = 0; k < 3; ++k) {
                m.bmin[k] = le_f32(d.data() + p + 0x60 + 4 * k);
                m.bmax[k] = le_f32(d.data() + p + 0x70 + 4 * k);
            }
            const uint32_t nsub = le32(d.data() + p + 0x5C);
            size_t q = p + 0x80;
            for (uint32_t si = 0; si < nsub; ++si) {
                if (!has(d, q, 0xA4)) {
                    err = "sub-part header past the end of the file";
                    return false;
                }
                SubPart sp;
                sp.offset = static_cast<uint32_t>(q);
                sp.flags = le32(d.data() + q);
                size_t dd = q + 0xA0;
                if (sp.flags & 0x10000) {  // extended header: u32 at +0xA0 gives its length
                    dd = q + le32(d.data() + q + 0xA0) + 0xB0;
                }
                if (!has(d, dd, 0x10)) {
                    err = "sub-part DMA chain past the end of the file";
                    return false;
                }
                const uint32_t n = le32(d.data() + dd + 8);
                sp.data_offset = static_cast<uint32_t>(dd);
                sp.qwc = n + 1;
                sp.header.assign(d.begin() + static_cast<std::ptrdiff_t>(q), d.begin() + static_cast<std::ptrdiff_t>(dd));
                if (!decode_chain(d, sp, err)) return false;
                size += (dd - q) + size_t(n + 1) * 0x10 + 0x30;
                q = dd + size_t(n + 1) * 0x10 + 0x30;
                m.subs.push_back(std::move(sp));
            }
            size += 0x30;
        }
        out.meshes.push_back(std::move(m));
        p += size;
    }
    out.end = p;
    return true;
}

// parse_texbank of kaido_model.py. `start` is the chunk offset; blocks are numbered from it.
bool parse_texbank(const std::vector<uint8_t>& d, size_t start, TextureBank& out, std::string& err) {
    if (has(d, start, 4) && std::memcmp(d.data() + start, "TIM2", 4) == 0) {  // room / wheel: a TIM2 file
        out.kind = BankKind::kTim2;
        const std::vector<uint8_t> tim(d.begin() + static_cast<std::ptrdiff_t>(start), d.end());
        const uint16_t count = static_cast<uint16_t>(tim.size() >= 8 ? tim[6] | (tim[7] << 8) : 0);
        size_t pos = tim.size() > 5 && tim[5] == 1 ? 0x80 : 16;   // +5 = 1: headers aligned to 128 bytes
        for (uint16_t i = 0; i < count; ++i) {
            Tim2Picture pic;
            if (!tim2_read_picture_header(tim, pos, pic)) {
                err = "TIM2 picture header past the end of the texture bank";
                return false;
            }
            TexBlock blk;
            blk.offset = pos;
            blk.total = pic.total;
            blk.clut_size = pic.clut_size;
            blk.img_size = pic.img_size;
            blk.hdr_size = pic.hdr_size;
            blk.clut_colors = pic.clut_colors;
            blk.mips = pic.mips;
            blk.clut_type = pic.clut_type;
            blk.img_type = pic.img_type;
            blk.width = pic.width;
            blk.height = pic.height;
            blk.tex0 = pic.tex0;
            blk.psm = pic.psm;
            if (pic.img_size != 0) {
                if (!tim2_decode_rgba(tim, pic, blk.rgba, err, &blk.alpha_raw)) return false;
                blk.has_pixels = true;
            }
            out.blocks.push_back(std::move(blk));
            pos += pic.total;  // a zero-size entry repeats the same header, as in tim2_pictures()
        }
        return true;
    }

    // Car: a headerless sequence of TIM2 picture blocks (kaido_model.py loops until the package end).
    out.kind = BankKind::kRaw;
    size_t o = start;
    while (o + 0x30 <= d.size()) {
        const uint32_t tot = le32(d.data() + o);
        if (tot == 0 || o + tot > d.size() + 0x10) break;
        Tim2Picture pic;
        if (!tim2_read_picture_header(d, o, pic)) break;
        TexBlock blk;
        blk.offset = o - start;
        blk.total = pic.total;
        blk.clut_size = pic.clut_size;
        blk.img_size = pic.img_size;
        blk.hdr_size = pic.hdr_size;
        blk.clut_colors = pic.clut_colors;
        blk.mips = pic.mips;
        blk.clut_type = pic.clut_type;
        blk.img_type = pic.img_type;
        blk.width = pic.width;
        blk.height = pic.height;
        blk.tex0 = pic.tex0;
        blk.psm = pic.psm;
        if (pic.img_size != 0) {  // TEX0-only blocks (img_size 0) are references, no pixels
            if (!tim2_decode_rgba(d, pic, blk.rgba, err, &blk.alpha_raw)) return false;
            blk.has_pixels = true;
        }
        out.blocks.push_back(std::move(blk));
        o += tot;
    }
    return true;
}

}  // namespace

bool parse_package(const std::vector<uint8_t>& data, Package& out, std::string& err) {
    out = Package();
    if (!has(data, 0, 4)) {
        err = "package is empty";
        return false;
    }
    const uint32_t count = le32(data.data());
    if (count == 0 || count >= kMaxPackageChunks || !has(data, 4, 4 * size_t(count))) {
        err = "package chunk count out of range";
        return false;
    }
    std::vector<uint32_t> offs(count);
    for (uint32_t i = 0; i < count; ++i) offs[i] = le32(data.data() + 4 + 4 * i);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t end = i + 1 < count ? offs[i + 1] : data.size();
        if (end < offs[i] || end > data.size()) {
            err = "chunk offsets out of order";
            return false;
        }
        out.chunks.push_back(Chunk{offs[i], static_cast<uint32_t>(end - offs[i])});
    }
    if (!parse_model(data, offs[0], out.model, err)) return false;
    if (count > 1 && !parse_texbank(data, offs[1], out.textures, err)) return false;
    return true;
}

bool parse_model_chunk(const std::vector<uint8_t>& data, size_t chunk, Package& out, std::string& err) {
    out = Package();
    if (!has(data, 4 + 4 * chunk, 4) || chunk >= le32(data.data())) {
        err = "no such chunk";
        return false;
    }
    return parse_model(data, le32(data.data() + 4 + 4 * chunk), out.model, err);
}

void strip_to_list(const Batch& batch, std::vector<uint32_t>& tris, bool s8_is_flag) {
    tris.clear();
    const size_t n = batch.verts.size();
    for (size_t i = 2; i < n; ++i) {
        // Strip flag = bit 0 of the S-8 byte (values 254 / 255) or of the position Y bits (no S-8 slot).
        const uint32_t strip_bit = (batch.flag_slot && s8_is_flag) ? (batch.verts[i].flag[0] & 1u) : (batch.verts[i].pos_y_bits & 1u);
        if (strip_bit) continue;  // ADC: vertex i starts a new strip, no triangle is kicked
        uint32_t a = static_cast<uint32_t>(i - 2), b = static_cast<uint32_t>(i - 1), c = static_cast<uint32_t>(i);
        if (i & 1) std::swap(a, b);       // odd vertex: alternate winding
        if (batch.winding < 0) std::swap(b, c);  // flipped batch: reverse each triangle
        tris.push_back(a);
        tris.push_back(b);
        tris.push_back(c);
    }
}

const char* unpack_name(uint8_t fmt) {
    switch (fmt) {
        case 0: return "S-32";
        case 1: return "S-16";
        case 2: return "S-8";
        case 4: return "V2-32";
        case 5: return "V2-16";
        case 6: return "V2-8";
        case 8: return "V3-32";
        case 9: return "V3-16";
        case 10: return "V3-8";
        case 12: return "V4-32";
        case 13: return "V4-16";
        case 14: return "V4-8";
        case 15: return "V4-5";
        default: return "?";
    }
}

}  // namespace modelpkg
