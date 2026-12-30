#pragma once
// KAIDO UI object-engine resources: container parser, font and message tables, picture decoder.
// Port of native/tools/kaido_ui.py (Package, Font, Messages) and of picture_tex() in
// native/tools/kaido_ui_scene.py. Layout: native/docs/ui_engine.md section 1.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// UV frame: picture index + rectangle (0..1).
struct UiFrame {
    uint32_t image = 0;
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
};

// t0 record (0x68 bytes): the common 0x48-byte header plus the texture part. Offsets as in kaido_ui.py.
struct UiSprite {
    uint32_t id = 0;          // UV frame index
    float x = 0, y = 0;       // +0x08 / +0x0C
    uint32_t w = 0, h = 0;    // +0x20 / +0x24 pixels
    float anchor_x = 0, anchor_y = 0;
    float sx = 1, sy = 1;     // +0x30 / +0x34 scale
    float rot = 0;            // +0x38 turn in degrees
    float alpha = 1;          // +0x3C (1.0 = opaque)
    uint32_t color = 0;       // +0x64 modulation colour 0x00BBGGRR
    uint32_t tw = 0, th = 0;  // +0x4C / +0x50 texture rectangle (0 = use w / h)
    uint32_t layer = 0;       // +0x40 draw layer (>= 0xC: full-resolution backdrop stage, mode select)
    uint32_t clut_sel = 0;    // +0x5C CLUT bank select (property 23)
};

// t1 record (0x48 bytes): group node (translation / scale / alpha) and the group id.
struct UiGroup {
    uint32_t id = 0;
    float x = 0, y = 0, sx = 1, sy = 1, alpha = 1;
    float rot = 0;            // +0x38 turn in degrees (only the news of HOME use it)
};

// comps row: {group id, first part, number of parts, w, h}.
struct UiComp {
    int32_t group = 0;
    uint32_t first = 0, n = 0, w = 0, h = 0;
};

struct UiPicture {
    size_t pos = 0;           // picture header offset in the entry
    size_t img_off = 0;       // first pixel byte
    size_t clut_off = 0;      // first CLUT byte
    uint32_t total = 0, clut_size = 0, img_size = 0;
    uint16_t hdr_size = 0, clut_colors = 0;
    uint16_t width = 0, height = 0;
    uint64_t tex0 = 0;
    uint8_t psm = 0;          // TEX0.PSM: 0x14 PSMT4, 0x13 PSMT8
    bool swizzled = false;    // header byte +0x10 bit 4: pixels in GS block order
    int banks = 0;            // CLUT banks (16 colours for T4, 256 for T8)
};

class UiPackage {
public:
    // Parses one container (a decompressed TOC entry). Returns false and sets err on a malformed entry.
    bool parse(std::vector<uint8_t> bytes, std::string& err);

    std::vector<uint8_t> data;
    std::vector<UiFrame> frames;
    std::vector<UiSprite> sprites;   // t0
    std::vector<UiGroup> groups;     // t1
    std::vector<size_t> shapes;      // t2: record offsets (raw, see the scene for the fields)
    std::vector<size_t> others;      // t3: record offsets
    std::vector<UiComp> comps;       // group parts table, last row = root (id -1)
    std::vector<UiPicture> pictures; // TIM2 stream
    std::vector<std::array<uint32_t, 3>> cmds;  // {cmd (= index), type 0..3, idx}

    // Object of part p: type (0 sprite, 1 group, 2 shape, 3 other) and index in that table.
    void part(uint32_t p, int& type, uint32_t& index) const;
    // Parts of group gid: part indices first..first+n-1 (empty if the group has no comps row).
    std::vector<uint32_t> group_parts(uint32_t gid) const;
    // Parts of group gid, see group_parts(); returns the comps row or nullptr.
    const UiComp* comp_of(int64_t gid) const;
};

// Font (TOC 19068): 352-byte glyph cells, 22x22 glyph in a 32x22 PSMT4 cell, row-major, low nibble first.
class UiFont {
public:
    static constexpr size_t kCell0 = 0x1B0;
    static constexpr size_t kCell = 352;

    bool load(std::vector<uint8_t> bytes, std::string& err);
    // RGBA8 of glyph `code` (22x22) with CLUT bank 0 (alpha raw GS value).
    void glyph_rgba(uint32_t code, std::vector<uint8_t>& rgba) const;
    int advance(uint32_t code) const { return code < 130 ? 11 : 22; }

private:
    std::vector<uint8_t> data_;
};

// Messages (TOC 19075): u16 code strings, each ending in 0xFFFF.
class UiMessages {
public:
    static constexpr uint16_t kEnd = 0xFFFF, kBreak = 0xFFFE, kPrefix = 0xFFFB, kSlot = 0xFFFA,
                              kColor = 0xFFFD, kAlpha = 0xFFFC;

    bool load(const std::vector<uint8_t>& bytes, std::string& err);
    size_t count() const { return msgs_.size(); }
    const std::vector<uint16_t>& message(size_t i) const { return msgs_[i]; }
    // Lines of message mid with control codes resolved (prefix inserted at 0xFFFB, slot digit 1 + slot).
    std::vector<std::vector<uint32_t>> lines(size_t mid, const std::vector<uint32_t>& prefix, int slot) const;

private:
    std::vector<std::vector<uint16_t>> msgs_;
};

// Decodes picture `pic` of `pkg` with CLUT bank `bank` to RGBA8 (raw GS alpha: 0x80 = opaque).
// Port of picture_tex(): swizzled pixel data is un-swizzled through GsMemory.
bool ui_decode_picture(const UiPackage& pkg, size_t pic, int bank, std::vector<uint8_t>& rgba, int& w, int& h,
                       std::string& err);
