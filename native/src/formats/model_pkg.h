#pragma once
// 3D model package decoder (cars, rooms, wheels): container, model chunk (meshes, sub-parts, VIF batches) and the
// texture bank. Pure data, no GPU. Layout: native/docs/FORMATS.md section 10. Reference decoder (must agree):
// native/tools/kaido_model.py (parse_model, parse_texbank); self-check: native/tools/check_model_pkg.py.
//
// Triangle convention (strip_to_list, FORMATS 10.6):
//  - the output is a list of index triples into Batch::verts (local to the batch, no base offset);
//  - for vertex i >= 2 the triangle (i-2, i-1, i) is emitted unless vertex i is a strip start (ADC): the strip flag of
//    vertex i is bit 0 of Vertex::flag[0] when Batch::flag_slot is set (S-8 slot, values 254 / 255 only), otherwise
//    bit 0 of Vertex::pos_y_bits (FORMATS 10.6). A V4-8 slot is RGBA colour in this data, not a flag;
//  - odd i emits (i-1, i-2, i), even i emits (i-2, i-1, i), i.e. the strip winding alternates;
//  - when Batch::winding is -1 each emitted triple is reversed (a, c, b). The sign is also kept in Batch::winding, so
//    the GPU cull state can be chosen from data. Clip and back-face tests of the microcode are NOT applied.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace modelpkg {

// Layout bits of Batch::layout (one bit per VIF UNPACK slot kind that was decoded).
enum : uint32_t {
    kSlotPos = 1u << 0,       // V3-32 at addr % 4 == 2 under STCYCL 4:1 (position)
    kSlotUv2 = 1u << 1,       // V2-16 under 4:1 (uv)
    kSlotUv4 = 1u << 2,       // V4-16 at addr % 4 == 3 under 4:1 (uv = first two s16)
    kSlotNrm8 = 1u << 3,      // V3-8 under 4:1 (normal, s8)
    kSlotNrm16 = 1u << 4,     // V3-16 under 4:1 (room batches; raw int16 kept, no scale)
    kSlotFlagS8 = 1u << 5,    // S-8 under 4:1 (strip flag byte per vertex)
    kSlotColour4 = 1u << 6,   // V4-8 under 4:1 (RGBA colour, 4 bytes per vertex; not a strip flag, see report)
    kSlotOther = 1u << 7,     // any other UNPACK group (not decoded)
};

// One VIF UNPACK group of a batch, in stream order.
struct Slot {
    uint8_t fmt = 0;   // VIF code vn<<2|vl (0..15), see unpack_name()
    uint8_t cl = 0;    // STCYCL CL in effect (4 for the vertex layouts)
    uint8_t wl = 0;    // STCYCL WL in effect (1)
    uint32_t num = 0;  // vertices in the group
    uint32_t addr = 0; // VU1 destination address (low 10 bits of the UNPACK immediate)
};

struct Vertex {
    float pos[3] = {0, 0, 0};
    float uv[2] = {0, 0};      // s16 / 4096
    float uv2[2] = {0, 0};     // second pair of a V4-16 slot: the carbon weave
    float nrm[3] = {0, 0, 0};  // s8 / 127
    int16_t nrm16[3] = {0, 0, 0};  // V3-16 raw (room batches)
    uint8_t flag[4] = {0, 0, 0, 0}; // S-8 byte replicated to 4 lanes; V4-8 RGBA colour bytes
    uint32_t pos_y_bits = 0;   // raw bits of pos[1] (LSB = strip flag when there is no flag slot)
};

struct Batch {
    bool has_header = false;   // V4-32 at addr 0, two quadwords: bbox min / max
    float bmin[4] = {0, 0, 0, 0};  // xyz + w; bmin[3] == -1.0 flips the winding
    float bmax[3] = {0, 0, 0};
    uint32_t bmax_w = 0;       // raw u32 of the max quadword's w lane (kaido_model.py reads it as the count)
    uint32_t count = 0;        // bmax_w & 0x7FFF (header vertex count)
    int winding = 1;           // +1, or -1 when bmin[3] == -1.0
    uint32_t layout = 0;       // kSlot* bits
    bool flag_slot = false;    // an S-8 slot exists: strip flag = Vertex::flag[0] bit 0, else pos_y_bits bit 0
    std::vector<Slot> slots;   // all UNPACK groups in stream order
    std::vector<Vertex> verts; // one entry per position (V3-32) vertex
    uint32_t unknown_cmds = 0; // VIF commands not handled (ignored, counted)
    bool has_mscal = false;    // MSCAL / MSCALF / MSCNT present
};

struct SubPart {
    uint32_t offset = 0;       // start of the sub-part record in the chunk
    uint32_t flags = 0;        // +0x00; bit 0x10000 = extended header
    uint32_t data_offset = 0;  // start of the DMA chain (q + 0xA0, or the extended position)
    uint32_t qwc = 0;          // DMA chain length in quadwords (n + 1)
    std::vector<uint8_t> header;   // raw bytes [offset, data_offset): 0xA0 bytes, longer when extended
    std::vector<Batch> batches;    // one per DMA tag (also for tags without UNPACK)
};

struct Mesh {
    uint32_t offset = 0;
    uint32_t flags = 0;
    uint32_t index = 0;        // +0x04 (not contiguous: use list position as the key)
    bool has_geometry = false; // flags & 0x10
    float bmin[3] = {0, 0, 0};
    float bmax[3] = {0, 0, 0};
    std::vector<SubPart> subs;
};

struct ModelChunk {
    uint32_t nrec = 0, nmesh = 0, slot_bytes = 0;
    size_t end = 0;            // offset just after the last mesh
    std::vector<Mesh> meshes;
};

struct TexBlock {
    size_t offset = 0;         // relative to the start of the texture bank
    uint32_t total = 0, clut_size = 0, img_size = 0;
    uint16_t hdr_size = 0, clut_colors = 0;
    uint8_t mips = 0, clut_type = 0, img_type = 0;
    uint16_t width = 0, height = 0;
    uint64_t tex0 = 0;
    uint8_t psm = 0;           // TEX0.PSM
    bool has_pixels = false;   // img_size != 0 and decoded
    std::vector<uint8_t> alpha_raw; // GS alpha as stored in the CLUT, one byte per texel (paletted pictures)
    std::vector<uint8_t> rgba; // RGBA8, top row first, width*height*4 (only when has_pixels)
};

enum class BankKind { kNone, kRaw, kTim2 };

struct TextureBank {
    BankKind kind = BankKind::kNone;
    std::vector<TexBlock> blocks;
};

struct Chunk {
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct Package {
    std::vector<Chunk> chunks;  // every chunk of the package container (chunk 0 = model, 1 = texture bank)
    ModelChunk model;
    TextureBank textures;       // chunk 1 (empty when the package has one chunk)
};

// Parses a whole package (the bytes of one BUILD.TOC entry). Returns false with err set on malformed input.
bool parse_package(const std::vector<uint8_t>& data, Package& out, std::string& err);
// Packages with several models and no textures (course maps): the model in chunk `chunk`.
bool parse_model_chunk(const std::vector<uint8_t>& data, size_t chunk, Package& out, std::string& err);

// Triangle index list of one batch (convention in the header comment). Clears `tris` first.
// s8_is_flag: the S-8 slot holds the strip flag (unlit vertex-colour family, vi09 bit 0). In the lit families the S-8
// byte is vertex colour (255 on every vertex), and the strip flag is the position Y LSB (oracle_3d_audit 11.3).
void strip_to_list(const Batch& batch, std::vector<uint32_t>& tris, bool s8_is_flag = true);

// Name of a VIF UNPACK code, e.g. "V3-32" (returns "?" for unknown codes).
const char* unpack_name(uint8_t fmt);

}  // namespace modelpkg
