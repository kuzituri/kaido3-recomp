#include "formats/tim2.h"

#include <cstring>

namespace {

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
uint64_t le64(const uint8_t* p) { return le32(p) | (static_cast<uint64_t>(le32(p + 4)) << 32); }

constexpr size_t kFileHeader = 16;
constexpr size_t kPictureHeader = 48;
constexpr uint8_t kPsmCT32 = 0x00;
constexpr uint8_t kPsmCT16 = 0x02;
constexpr uint8_t kPsmT8 = 0x13;
constexpr uint8_t kPsmT4 = 0x14;

// CSM1 order: within each group of 32 entries, entries 8..15 and 16..23 swap.
size_t csm1_index(size_t i) {
    return (i & ~static_cast<size_t>(0x18)) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);
}

struct Rgba {
    uint8_t r, g, b, a;
    uint8_t a_raw;  // GS alpha as stored (CT32), 0 for CT16
};

// gs_color_to_rgba() of the reference. Alpha: min(255, a * 255 / 128).
bool gs_color(uint32_t value, uint8_t psm, Rgba& out) {
    if (psm == kPsmCT32) {
        const uint32_t a = (value >> 24) & 0xFF;
        out.r = static_cast<uint8_t>(value & 0xFF);
        out.g = static_cast<uint8_t>((value >> 8) & 0xFF);
        out.b = static_cast<uint8_t>((value >> 16) & 0xFF);
        const uint32_t scaled = a * 255 / 128;
        out.a = static_cast<uint8_t>(scaled < 255 ? scaled : 255);
        out.a_raw = static_cast<uint8_t>(a);
        return true;
    }
    if (psm == kPsmCT16) {  // 1:5:5:5, the A bit is the MSB
        out.r = static_cast<uint8_t>((value & 0x1F) << 3);
        out.g = static_cast<uint8_t>(((value >> 5) & 0x1F) << 3);
        out.b = static_cast<uint8_t>(((value >> 10) & 0x1F) << 3);
        out.a = (value & 0x8000) ? 255 : 0;
        out.a_raw = 0;
        return true;
    }
    return false;
}

}  // namespace

bool tim2_parse(const std::vector<uint8_t>& data, std::vector<Tim2Picture>& out, std::string& err) {
    out.clear();
    if (data.size() < kFileHeader || std::memcmp(data.data(), "TIM2", 4) != 0) {
        err = "not a TIM2 file";
        return false;
    }
    const uint16_t count = le16(data.data() + 6);
    const bool wide = data[5] == 1;   // format 1: headers and pictures on 0x80-byte borders
    size_t pos = wide ? 0x80 : kFileHeader;
    for (uint16_t n = 0; n < count; ++n) {
        Tim2Picture p;
        if (!tim2_read_picture_header(data, pos, p)) {
            err = "TIM2 picture header past the end of the file";
            return false;
        }
        out.push_back(p);
        if (p.total == 0) {
            err = "TIM2 picture with zero size";
            return false;
        }
        pos += p.total;
        if (wide) pos = (pos + 0x7F) & ~static_cast<size_t>(0x7F);
    }
    return true;
}

bool tim2_read_picture_header(const std::vector<uint8_t>& data, size_t pos, Tim2Picture& p) {
    if (pos > data.size() || data.size() - pos < kPictureHeader) return false;
    const uint8_t* h = data.data() + pos;
    p = Tim2Picture();
    p.offset = pos;
    p.total = le32(h);
    p.clut_size = le32(h + 4);
    p.img_size = le32(h + 8);
    p.hdr_size = le16(h + 12);
    p.clut_colors = le16(h + 14);
    p.mips = h[17];
    p.clut_type = h[18];
    p.img_type = h[19];
    p.width = le16(h + 20);
    p.height = le16(h + 22);
    p.tex0 = le64(h + 24);
    p.psm = static_cast<uint8_t>((p.tex0 >> 20) & 0x3F);
    return true;
}

bool tim2_decode_rgba(const std::vector<uint8_t>& data, const Tim2Picture& pic, std::vector<uint8_t>& rgba,
                      std::string& err, std::vector<uint8_t>* alpha_raw) {
    // Data order (verified on TOC 1 against the GS VRAM upload): image right after the picture
    // header, CLUT as the last clut_size bytes of the picture (16x16 linear block).
    const size_t img_off = pic.offset + pic.hdr_size;
    const size_t clut_off = pic.offset + pic.total - pic.clut_size;
    const size_t w = pic.width, h = pic.height;
    const size_t npix = w * h;
    if (pic.offset + pic.total > data.size() || pic.clut_size > pic.total) {
        err = "TIM2 picture extends past the end of the file";
        return false;
    }

    std::vector<Rgba> clut;
    if (pic.clut_size) {
        if (pic.clut_colors == 0) {
            err = "TIM2 CLUT with zero colours";
            return false;
        }
        uint32_t bpp = pic.clut_size / pic.clut_colors;  // 4 = CT32, otherwise read as CT16
        // A CLUT block padded past its colours (format 1 pictures are 128-byte aligned: 16 RGBA32 colours in a 0x80 block,
        // TOC 2582 chunk 1): the size ratio is not an entry size, so the CLUT type gives the entry format (0x03 = 32-bit).
        if (bpp != 2 && bpp != 4 && (pic.clut_type & 0x07) == 0x03) bpp = 4;
        // CLUT type 2 = 24-bit entries (sun pictures of TOC 14191): no alpha, read as 0x80 (1.0).
        const bool ct24 = bpp == 3 && (pic.clut_type & 0x07) == 0x02;
        const uint8_t clut_psm = bpp == 4 || ct24 ? kPsmCT32 : kPsmCT16;
        const size_t step = bpp == 4 ? 4 : (ct24 ? 3 : 2);
        clut.resize(pic.clut_colors);
        for (size_t i = 0; i < pic.clut_colors; ++i) {
            const uint8_t* p = data.data() + clut_off + step * i;
            const uint32_t value = step == 4 ? le32(p) : (ct24 ? (le16(p) | static_cast<uint32_t>(p[2]) << 16 | 0x80000000u) : le16(p));
            if (!gs_color(value, clut_psm, clut[i])) {
                err = "unsupported CLUT format";
                return false;
            }
        }
        if (pic.clut_colors == 256) {
            std::vector<Rgba> sw(256);
            for (size_t i = 0; i < 256; ++i) sw[i] = clut[csm1_index(i)];
            clut.swap(sw);
        }
    }

    rgba.assign(npix * 4, 0);
    if (alpha_raw) alpha_raw->assign(npix, 0);
    auto put = [&](size_t i, size_t idx) {
        if (idx < clut.size()) {
            const Rgba& c = clut[idx];
            rgba[4 * i] = c.r;
            rgba[4 * i + 1] = c.g;
            rgba[4 * i + 2] = c.b;
            rgba[4 * i + 3] = c.a;
            if (alpha_raw) (*alpha_raw)[i] = c.a_raw;
        }  // else (0,0,0,0), as the reference
    };

    if (pic.psm == kPsmT8) {  // 1 byte per texel
        if (img_off + npix > data.size()) {
            err = "TIM2 PSMT8 image past the end of the file";
            return false;
        }
        for (size_t i = 0; i < npix; ++i) put(i, data[img_off + i]);
    } else if (pic.psm == kPsmT4) {  // low nibble first
        if (img_off + (npix + 1) / 2 > data.size()) {
            err = "TIM2 PSMT4 image past the end of the file";
            return false;
        }
        for (size_t i = 0; i < npix; ++i) {
            const uint8_t byte = data[img_off + i / 2];
            put(i, (i & 1) ? ((byte >> 4) & 0xF) : (byte & 0xF));
        }
    } else if (pic.psm == kPsmCT32) {
        if (img_off + 4 * npix > data.size()) {
            err = "TIM2 CT32 image past the end of the file";
            return false;
        }
        for (size_t i = 0; i < npix; ++i) {
            Rgba c{};
            gs_color(le32(data.data() + img_off + 4 * i), kPsmCT32, c);
            rgba[4 * i] = c.r;
            rgba[4 * i + 1] = c.g;
            rgba[4 * i + 2] = c.b;
            rgba[4 * i + 3] = c.a;
        }
    } else {
        err = "unsupported image PSM";
        return false;
    }
    return true;
}
