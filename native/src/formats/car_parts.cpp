#include "formats/car_parts.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/cutting_sheet.h"
#include "formats/tim2.h"
#include "platform/log.h"

namespace carparts {
namespace {

constexpr uint32_t kTocStickers = 19;
constexpr uint32_t kMudFlapColours = 0x397520;   // float[4] per colour

const modelpkg::Mesh* find(const modelpkg::Package& p, uint32_t index) {
    for (const modelpkg::Mesh& m : p.model.meshes)
        if (m.index == index) return &m;
    return nullptr;
}

const modelpkg::Mesh* find_geometry(const modelpkg::Package& p, uint32_t index) {
    const modelpkg::Mesh* m = find(p, index);
    return m && m->has_geometry ? m : nullptr;
}

void put_f32(std::vector<uint8_t>& h, size_t o, float v) { std::memcpy(&h[o], &v, sizeof v); }

float top_of(const modelpkg::Mesh& m) {
    float top = -1e9f;
    for (const modelpkg::SubPart& s : m.subs)
        for (const modelpkg::Batch& b : s.batches)
            for (const modelpkg::Vertex& v : b.verts) top = std::max(top, v.pos[1]);
    return top;
}

// FUN_0017DCB0: positions and normals of `a` move towards `b`. The game blends the normal bytes as unsigned numbers.
void blend_meshes(modelpkg::Mesh& a, const modelpkg::Mesh& b, float f) {
    const auto byte_of = [](float n) { return static_cast<uint8_t>(static_cast<int8_t>(std::lround(n * 127.0f))); };
    for (size_t s = 0; s < a.subs.size() && s < b.subs.size(); ++s)
        for (size_t k = 0; k < a.subs[s].batches.size() && k < b.subs[s].batches.size(); ++k) {
            modelpkg::Batch& ba = a.subs[s].batches[k];
            const modelpkg::Batch& bb = b.subs[s].batches[k];
            for (size_t i = 0; i < ba.verts.size() && i < bb.verts.size(); ++i) {
                for (int c = 0; c < 3; ++c) {
                    ba.verts[i].pos[c] = ba.verts[i].pos[c] * (1.0f - f) + bb.verts[i].pos[c] * f;
                    const float n = byte_of(ba.verts[i].nrm[c]) * (1.0f - f) + byte_of(bb.verts[i].nrm[c]) * f;
                    ba.verts[i].nrm[c] = static_cast<int8_t>(static_cast<uint8_t>(n)) / 127.0f;
                }
            }
        }
}

void add_subs(modelpkg::Mesh& to, const modelpkg::Mesh* from, float dy = 0.0f) {
    if (!from) return;
    for (modelpkg::SubPart s : from->subs) {
        for (modelpkg::Batch& b : s.batches)
            for (modelpkg::Vertex& v : b.verts) v.pos[1] += dy;
        to.subs.push_back(std::move(s));
    }
}

// The opaque sub-parts of an object are drawn before the transparent ones.
void finish(modelpkg::Package& pkg, modelpkg::Mesh& m, uint32_t index) {
    if (m.subs.empty()) return;
    std::stable_partition(m.subs.begin(), m.subs.end(), [](const modelpkg::SubPart& s) {
        return (s.flags & 0x2000000) != 0 || (s.flags & 0x4100000) == 0;
    });
    m.index = index;
    m.has_geometry = true;
    pkg.model.meshes.push_back(std::move(m));
}

// Reads pictures of a TIM2 file whose headers are aligned to 128 bytes (format 1): the parser wants the pictures at +0x10.
bool parse_tim2(std::vector<uint8_t>& d, std::vector<Tim2Picture>& pics, std::string& err) {
    if (d.size() > 0x80 && std::memcmp(d.data(), "TIM2", 4) == 0 && d[5] == 1) {
        d[5] = 0;
        d.erase(d.begin() + 0x10, d.begin() + 0x80);
    }
    return tim2_parse(d, pics, err);
}

}  // namespace

bool Look::has_stickers() const {
    return std::any_of(std::begin(sticker), std::end(sticker), [](uint8_t t) { return t != 0xFF; });
}

uint32_t Look::exhaust_node() const { return exhaust == 0 ? 7u : (exhaust - 1u) / 2u * 7u + 14u; }

Look look_of(const saveio::SaveData& save) {
    const auto r = [&](size_t o) { return save.car_u8(o); };
    Look k;
    k.wide_body = r(0x38) != 0;
    k.s6 = r(0x37);
    k.exhaust = r(0x1B) == 0 ? 0 : static_cast<uint8_t>(r(0x1D) * 6 + 1 + r(0x1C) * 2 + (r(0x1B) > 3 ? 1 : 0));
    k.wing = r(0x39) == 0 ? 0 : static_cast<uint8_t>((r(0x39) - 1) * 24 + r(0x3A) * 12 + r(0x3B) * 3 + r(0x3C) + 1);
    k.s9 = r(0x35) == 0 ? 0 : static_cast<uint8_t>(r(0x36) + 1);
    k.s10 = r(0x31);
    k.mud_flap = r(0x34);
    k.carbon_bonnet = r(0x32) == 1;
    k.carbon_boot = r(0x33) == 1;
    game::read_sheets(save.car_record(), k.sheets);
    for (size_t i = 0; i < 16; ++i) k.sticker[i] = r(0x6C + i);
    return k;
}

void add_wing(modelpkg::Package& pkg, const std::vector<uint8_t>& raw, const Look& look) {
    modelpkg::Mesh out;
    if (look.wing == 0) {
        const modelpkg::Mesh* stock = find_geometry(pkg, 0xF);
        add_subs(out, stock);
        if (stock) add_subs(out, find_geometry(pkg, 0x10));
        finish(pkg, out, kWingMesh);
        return;
    }
    const uint32_t w = look.wing - 1u;
    const uint32_t base = w / 24 * 5 + 0x1E;          // blade; base + 1..3 = end plates; base + 4 = its mounting point
    const bool second = w % 24 / 12 != 0;              // kind of the stays
    const float height = static_cast<float>(w % 12 / 3) / 3.0f;
    const modelpkg::Mesh* blade = find_geometry(pkg, base);
    const modelpkg::Mesh* low = find_geometry(pkg, second ? 0x18 : 0x12);
    const modelpkg::Mesh* high = find_geometry(pkg, second ? 0x19 : 0x13);
    if (!low || !high) {
        add_subs(out, blade);
        finish(pkg, out, kWingMesh);
        return;
    }
    modelpkg::Mesh stays = *low;
    blend_meshes(stays, *high, height);
    add_subs(out, &stays);
    if (const modelpkg::Mesh* foot = find_geometry(pkg, 0x32)) {
        const size_t first = out.subs.size();
        add_subs(out, foot);
        for (size_t i = first; i < out.subs.size(); ++i) put_f32(out.subs[i].header, 0x2C, height * 0.35f + 0.65f);
    }
    float dy = top_of(stays) - low->bmax[1];
    const modelpkg::Mesh* mount = find(pkg, base + 4);
    if (look.wing > 0x30 && second && blade && mount && mount->offset + 0x28 <= raw.size()) {
        float y;
        std::memcpy(&y, &raw[mount->offset + 0x24], sizeof y);
        dy += blade->bmin[1] - y;
    }
    add_subs(out, blade, dy);
    add_subs(out, find_geometry(pkg, base + 1 + w % 3), dy);
    finish(pkg, out, kWingMesh);
}

void add_exhaust(modelpkg::Package& pkg, const Look& look) {
    modelpkg::Mesh out;
    const uint32_t base = look.exhaust == 0 ? 6u : look.exhaust_node() - 1u;
    const modelpkg::Mesh* pipe = find_geometry(pkg, base);
    add_subs(out, pipe);
    if (pipe && look.exhaust != 0) add_subs(out, find_geometry(pkg, base + ((look.exhaust - 1) % 2 == 0 ? 5u : 6u)));
    finish(pkg, out, kExhaustMesh);
}

bool set_mud_flaps(const IFileSource& game, modelpkg::Package& pkg, const Look& look, std::string& err) {
    if (look.mud_flap == 0) return true;
    uint8_t colour[16];
    if (!cardb::elf_read(game, kMudFlapColours + 16u * (look.mud_flap - 1u), colour, sizeof colour, err)) return false;
    for (modelpkg::Mesh& m : pkg.model.meshes)
        if (m.index == 10 && !m.subs.empty() && m.subs[0].header.size() >= 0x30) {
            std::memcpy(&m.subs[0].header[0x20], colour, sizeof colour);
            std::memset(&m.subs[0].header[4], 0, 4);   // no body paint, whatever the paint mask says
        }
    return true;
}

bool compose_stickers(const BuildToc& toc, const IFileSource& game, const uint8_t sticker[16],
                      int& w, int& h, std::vector<uint8_t>& rgba, std::vector<uint8_t>& alpha_raw,
                      std::string& err) {
    std::vector<uint8_t> d;
    std::vector<Tim2Picture> pics;
    constexpr int kTileW = 128, kTileH = 32, kW = 256, kH = 256;
    if (!toc.read_entry(game, kTocStickers, d, err) || !parse_tim2(d, pics, err)) return false;
    w = kW;
    h = kH;
    rgba.assign(static_cast<size_t>(kW) * kH * 4, 0);
    alpha_raw.assign(static_cast<size_t>(kW) * kH, 0);
    for (int i = 0; i < 16; ++i) {
        const uint8_t id = sticker[i];
        if (id >= pics.size()) continue;
        std::vector<uint8_t> px;
        if (pics[id].width != kTileW || pics[id].height != kTileH || !tim2_decode_rgba(d, pics[id], px, err)) {
            log_info("car: sticker %u: unexpected picture", id);
            continue;
        }
        for (int y = 0; y < kTileH; ++y)
            std::memcpy(&rgba[((static_cast<size_t>(i / 2) * kTileH + y) * kW + static_cast<size_t>(i % 2) * kTileW) * 4],
                        &px[static_cast<size_t>(y) * kTileW * 4], kTileW * 4);
    }
    return true;
}

bool fill_pictures(const BuildToc& toc, const IFileSource& game, modelpkg::Package& pkg, const Look& look,
                   std::string& err, int lod) {
    std::vector<modelpkg::TexBlock>& blocks = pkg.textures.blocks;
    // LOD0 and LOD1 use pic 0 (256x256 bonnet, 512x256 sides); LOD2 uses pic 1; LOD3 uses pic 2.
    const int lod_pic = lod >= 2 ? (lod - 1) : 0;

    // Block 1 (bonnet): carbon fibre (rec+0x32 == 1) underneath, then side 0 cutting sheet layers.
    const bool want_bonnet = look.carbon_bonnet || game::side_has_sheet(look.sheets[0]);
    if (want_bonnet && blocks.size() > 1) {
        sheets::Picture carbon;
        const sheets::Picture* carbon_ptr = nullptr;
        if (look.carbon_bonnet) {
            if (!sheets::load_carbon_picture(game, toc, lod_pic, carbon, err)) return false;
            carbon_ptr = &carbon;
        }
        sheets::Picture layer_pics[game::kSheetLayers];
        std::array<const sheets::Picture*, game::kSheetLayers> ptrs{};
        for (int l = 0; l < game::kSheetLayers; ++l) {
            const int id = look.sheets[0].layer[l].id;
            if (id < 0) continue;
            if (!sheets::load_picture(game, toc, 0, id, lod_pic, layer_pics[l], err)) {
                log_info("car: bonnet sheet %d: %s", id, err.c_str());
                err.clear();
                continue;
            }
            ptrs[l] = &layer_pics[l];
        }
        modelpkg::TexBlock& b = blocks[1];
        int w = 0, h = 0;
        if (sheets::compose(0, look.sheets[0], ptrs, carbon_ptr, w, h, b.rgba, b.alpha_raw)) {
            b.width = static_cast<uint16_t>(w);
            b.height = static_cast<uint16_t>(h);
            b.has_pixels = true;
        }
    }

    // Block 2 (sides): side 1 cutting sheet layers (no carbon underneath).
    if (game::side_has_sheet(look.sheets[1]) && blocks.size() > 2) {
        sheets::Picture layer_pics[game::kSheetLayers];
        std::array<const sheets::Picture*, game::kSheetLayers> ptrs{};
        for (int l = 0; l < game::kSheetLayers; ++l) {
            const int id = look.sheets[1].layer[l].id;
            if (id < 0) continue;
            if (!sheets::load_picture(game, toc, 1, id, lod_pic, layer_pics[l], err)) {
                log_info("car: side sheet %d: %s", id, err.c_str());
                err.clear();
                continue;
            }
            ptrs[l] = &layer_pics[l];
        }
        modelpkg::TexBlock& b = blocks[2];
        int w = 0, h = 0;
        if (sheets::compose(1, look.sheets[1], ptrs, nullptr, w, h, b.rgba, b.alpha_raw)) {
            b.width = static_cast<uint16_t>(w);
            b.height = static_cast<uint16_t>(h);
            b.has_pixels = true;
        }
    }

    if (lod == 0 && look.has_stickers() && blocks.size() > 5) {
        modelpkg::TexBlock& b = blocks[5];
        int w = 0, h = 0;
        if (!compose_stickers(toc, game, look.sticker, w, h, b.rgba, b.alpha_raw, err)) return false;
        b.width = static_cast<uint16_t>(w);
        b.height = static_cast<uint16_t>(h);
        b.has_pixels = true;
    }
    return true;
}

}  // namespace carparts
