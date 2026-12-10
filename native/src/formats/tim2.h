#pragma once
// TIM2 container as used by KAIDO. Port of tim2_pictures() / decode_tim2_picture() in
// native/tools/kaido_extract.py. Layout: native/docs/FORMATS.md section 4.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct Tim2Picture {
    size_t offset = 0;        // picture header offset inside the TIM2 file
    uint32_t total = 0;       // header + image + CLUT
    uint32_t clut_size = 0;   // bytes; CLUT is the LAST clut_size bytes of the picture
    uint32_t img_size = 0;
    uint16_t hdr_size = 0;
    uint16_t clut_colors = 0;
    uint8_t mips = 0;
    uint8_t clut_type = 0;
    uint8_t img_type = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint64_t tex0 = 0;
    uint8_t psm = 0;          // GS TEX0.PSM: 0x00 CT32, 0x13 T8, 0x14 T4
};

// Parses the picture headers of a TIM2 file (all pictures, in file order).
bool tim2_parse(const std::vector<uint8_t>& data, std::vector<Tim2Picture>& out, std::string& err);

// Reads one 48-byte picture header at `pos` (offset = pos). Does not reject total == 0 (reference-only entries)
// and does not check the picture body. Returns false when the header runs past the end of data.
bool tim2_read_picture_header(const std::vector<uint8_t>& data, size_t pos, Tim2Picture& out);

// Decodes the image of `pic` to RGBA8 (row-major, top row first, width*height*4 bytes).
// The CLUT is applied with CSM1 order for 256-colour palettes. GS alpha 0x80 maps to 255, as the
// reference: A_out = min(255, A * 255 / 128).
bool tim2_decode_rgba(const std::vector<uint8_t>& data, const Tim2Picture& pic, std::vector<uint8_t>& rgba,
                      std::string& err, std::vector<uint8_t>* alpha_raw = nullptr);
// alpha_raw (optional, paletted pictures): the GS alpha as stored in the CLUT (0..128 and above), one byte per texel.
