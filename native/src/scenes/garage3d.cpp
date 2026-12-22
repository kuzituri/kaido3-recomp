#include "scenes/garage3d.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

#include "formats/car_db.h"
#include "formats/car_material.h"
#include "formats/plate.h"
#include "formats/toc.h"
#include "formats/tyre_rewrite.h"
#include "game/ps2_ee.h"
#include "platform/log.h"
#include "render/model_xform.h"
#include "scenes/env_layer_b.h"
#include "ui/gs_memory.h"

namespace garage {
namespace {

constexpr double kPi = 3.14159265358979323846;

// Wheel / tyre / rim packages of the GARAGE car (garage.md section 3, audit 11.2: 2576 parts, tyre 2578 and 2579).
// TODO(oracle_3d_audit 13): selection from the car record (tyre / rim names at desc+0x4ac / +0x508).
constexpr uint32_t kTocParts = 2576;   // wheel parts: mesh 56 (brake disc quads) and 13 (rear) / 14 (front) on the z < 0 wheels
constexpr uint32_t kTocTyreA = 2578, kTocTyreB = 2579;
// Rim package by the game's rule: FUN_00176A60 requests TOC = rim id + 0xA16 (rim ids 0..0x111, TOC 2582..2855); the rim
// loader FUN_00176F60 / FUN_00176BB0 builds it. The rim id of each axle is set by FUN_00361BC0: (desc+0x2B == 0) ? car id
// : desc+0x58C + 0xDB (front), (desc+0x2F == 0) ? car id : desc+0x5B8 + 0xDB (rear). Stock wheels: rim id = car id.
constexpr uint32_t kTocRimBase = 0xA16, kRimIdMax = 0x111;
constexpr uint32_t kTocFloor = 19614;     // floor sheet (garage_render.md 10.2): image @448, CLUT @65984
constexpr size_t kFloorImage = 448, kFloorClut = 65984;

// Meshes of the car packages that are never drawn: 1, 2, 3 (vi09 0x851: no oracle run).
// Mesh 7 is the rear licence plate (bank 0 block 2, plate::compose): its strip flags (Y LSB) give 2 triangles that the GPU
// back-face cull removes in the front views and keeps in the rear view, as the VU does.
bool mesh_skipped(uint32_t mesh) { return mesh == 1 || mesh == 2 || mesh == 3; }

// Sub-part flags of the shell parts that the mirror pass takes from LOD0 (audit 11.2).
constexpr uint32_t kSubFlagLodZero = 0x100013;
constexpr uint32_t kTocLampFx = 18;

uint32_t le32(const std::vector<uint8_t>& d, size_t o) {
    return static_cast<uint32_t>(d[o]) | (static_cast<uint32_t>(d[o + 1]) << 8) | (static_cast<uint32_t>(d[o + 2]) << 16) |
           (static_cast<uint32_t>(d[o + 3]) << 24);
}

float f32(const std::vector<uint8_t>& d, size_t o) {
    const uint32_t v = le32(d, o);
    float f;
    std::memcpy(&f, &v, sizeof f);
    return f;
}

bool read_package(const BuildToc& toc, const IFileSource& game, uint32_t id, modelpkg::Package& pkg,
                  std::vector<uint8_t>* raw, std::string& err) {
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, id, data, err) || !modelpkg::parse_package(data, pkg, err)) {
        err = "package " + std::to_string(id) + ": " + err;
        return false;
    }
    if (raw) *raw = std::move(data);
    return true;
}

// The SubDraws of mesh `mesh` in plain sub index order (the oracle trace draws the alpha shell sub 3 between subs 2 and 4).
std::vector<const ModelGpu::SubDraw*> mesh_subs(const ModelGpu& g, uint32_t mesh) {
    std::vector<const ModelGpu::SubDraw*> out;
    for (const ModelGpu::SubDraw& s : g.subs())
        if (s.mesh == mesh) out.push_back(&s);
    std::stable_sort(out.begin(), out.end(), [](const ModelGpu::SubDraw* a, const ModelGpu::SubDraw* b) { return a->sub < b->sub; });
    return out;
}

const ModelGpu::SubDraw* find_sub(const ModelGpu& g, uint32_t mesh, uint32_t sub) {
    for (const ModelGpu::SubDraw& s : g.subs())
        if (s.mesh == mesh && s.sub == sub) return &s;
    return nullptr;
}

// Body mesh order = the game's slot rule. FUN_00181C00 walks the 28-entry slot table at ELF VA 0x3D42D0 (only slots >= 8 are
// body-package meshes); FUN_00179350 maps slot s to a mesh id (the Mesh::index, +0x04, which is SubDraw::mesh); FUN_001A2A30
// finds the mesh by id and an absent id is skipped. The gate bits are P+0x190 bits tested by FUN_00181C00 for slots 0xC, 0xD,
// 0xE, 0x18, 0x1A.
//
// Stock-car inputs (GUESS): the writers of the appearance bytes S and of the option bits were not found, so the stock car
// reads them as zero / clear. S[6], S[8], S[9], S[10], S[0xB] are the appearance bytes used by FUN_00179350 and the gate
// bits are kGateBits. Change these constants when a non-stock car (or an option) is wired in.
constexpr uint8_t kS6 = 0, kS8 = 0, kS9 = 0, kS10 = 0, kS11 = 0;   // S[6], S[8], S[9], S[10], S[0xB]
constexpr uint32_t kGateBits = 0;                                    // P+0x190 option bits (all clear for the stock car)
constexpr uint32_t kGate4 = 0x4, kGate40 = 0x40, kGate100 = 0x100, kGate200 = 0x200, kGate400 = 0x400;

// Mesh order of the body package (FUN_00181C00 walk, slots >= 8). mesh < 0: no mesh for this input. need: gate bits that must
// all be set (0: ungated).
struct BodySlot {
    uint32_t slot;
    uint32_t need;
    int mesh;
};
constexpr int kNoMesh = -1;
const BodySlot kBodySlots[] = {
    {0x08, 0, 0},
    {0x09, 0, kS6 != 0 ? 0x34 : kNoMesh},
    {0x0A, 0, 8},
    {0x0B, 0, 14},
    {0x13, 0, 7},
    {0x0C, kGate4, 1},
    {0x0D, kGate100, 2},
    {0x0E, kGate200, 3},
    {0x0F, 0, 0x37},
    {0x10, 0, 0x38},
    {0x11, 0, kS10 != 0 ? 0x33 : kNoMesh},
    {0x12, 0, kS9 != 0 ? kS9 + 3 : kNoMesh},
    {0x14, 0, kS11 != 0 ? 10 : kNoMesh},
    {0x15, 0, 12},
    {0x16, 0, 11},
    {0x17, 0, 13},
    {0x18, kGate400, 9},
    // FUN_001797C0: id 0xF for S[8] == 0, else ((S[8] - 1) / 0x18) * 5 + 0x1E.
    {0x19, 0, kS8 == 0 ? 0xF : static_cast<int>(((kS8 - 1) / 0x18) * 5 + 0x1E)},
    {0x1A, kGate40, kS8 == 0 ? 0x11 : kNoMesh},
    {0x1B, 0, 0x39},
};

// Mesh numbers of a package in the game's slot order (see kBodySlots). Only meshes present in the package are returned.
std::vector<uint32_t> mesh_order(const ModelGpu& g) {
    std::vector<uint32_t> out;
    for (const BodySlot& s : kBodySlots) {
        if (s.mesh == kNoMesh) continue;
        if (s.need != 0 && (kGateBits & s.need) != s.need) continue;
        const uint32_t mesh = static_cast<uint32_t>(s.mesh);
        bool present = false;
        for (const ModelGpu::SubDraw& d : g.subs())
            if (d.mesh == mesh) { present = true; break; }
        if (present) out.push_back(mesh);
    }
    return out;
}

GsVertex gv(float x, float y, float u, float v, float r, float g, float b, float a, float flags) {
    return GsVertex{x, y, u, v, r, g, b, a, flags};
}

// One full-target quad textured with `tex` (uv flipped in v when `flip_v`), 0x48 add blend, GS colour (c, c, c, 128).
void env_quad(GsBatch& gs, const GpuTexture& target, const GpuTexture& tex, bool flip_v, float c) {
    const float W = static_cast<float>(target.w), H = static_cast<float>(target.h);
    const float v0 = flip_v ? 1.0f : 0.0f, v1 = flip_v ? 0.0f : 1.0f;
    const GsVertex a[3] = {gv(0, 0, 0, v0, c, c, c, 128, 1), gv(W, 0, 1, v0, c, c, c, 128, 1), gv(0, H, 0, v1, c, c, c, 128, 1)};
    const GsVertex b[3] = {gv(W, 0, 1, v0, c, c, c, 128, 1), gv(0, H, 0, v1, c, c, c, 128, 1), gv(W, H, 1, v1, c, c, c, 128, 1)};
    gs.add_triangle(target, &tex, GsBlend::kAdd, a);
    gs.add_triangle(target, &tex, GsBlend::kAdd, b);
}

}  // namespace

bool Garage3D::load(Renderer& r, const IFileSource& game, const saveio::SaveData& save, std::string& err) {
    const uint32_t car_id = static_cast<uint32_t>(static_cast<uint16_t>(save.car_model()));
    uint16_t model_id = 0;
    if (!cardb::model_id_of_car(game, car_id, 0, model_id, err)) return false;
    const cardb::CarTocIds ids = cardb::toc_ids_of_model(model_id);
    log_info("garage3d: car %u, model %u, LOD0 TOC %u, LOD1 TOC %u, shared TOC %u", car_id, ids.model_id, ids.lod[0],
             ids.lod[1], ids.shared);
    if (!carsetup::load_car_setup(game, car_id, save, setup_, err)) return false;
    paint_ = carmat::PaintTable::from_setup(setup_);
    log_info("garage3d: toe (game sin/cos) axle 0 %.6f deg, axle 1 %.6f deg", std::atan2(setup_.wheel[0].toe_sin, setup_.wheel[0].toe_cos) * 180.0 / kPi,
             std::atan2(setup_.wheel[2].toe_sin, setup_.wheel[2].toe_cos) * 180.0 / kPi);
    if (std::fabs(setup_.body_pitch_deg) > 1e-4f) {
        log_info("garage3d: ride height not level (pitch %.4f deg): body pitch not applied (TODO(placement))",
                 setup_.body_pitch_deg);
    }

    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> shared_raw;
    if (!read_package(toc, game, ids.lod[0], lod0_pkg_, nullptr, err) || !read_package(toc, game, ids.lod[1], lod1_pkg_, nullptr, err) ||
        !read_package(toc, game, ids.shared, shared_pkg_, &shared_raw, err)) {
        return false;
    }
    toc_lod0_ = ids.lod[0];
    toc_lod1_ = ids.lod[1];
    toc_shared_ = ids.shared;
    // Rear licence plate (FUN_0017A720): the game rewrites car bank 0 block 2 every frame from the disc and the system save;
    // those inputs do not change in the GARAGE, so the picture is composed once here.
    if (shared_pkg_.textures.blocks.size() > 2) {
        if (!plate::compose(toc, game, save, shared_pkg_.textures.blocks[2], err)) return false;
    } else {
        log_info("garage3d: WARNING car bank 0 has no block 2: no licence plate");
    }

    // Body Y offset (FUN_0017AD80): minus the mean of the y translations (mesh +0x24) of the four hub-node meshes 2..5 of
    // the shared package; added to every vertex of the body packages.
    float y_offset = 0.0f;
    {
        float sum = 0.0f;
        int n = 0;
        for (size_t k = 2; k <= 5 && k < shared_pkg_.model.meshes.size(); ++k) {
            const size_t o = shared_pkg_.model.meshes[k].offset + 0x24;
            if (o + 4 <= shared_raw.size()) {
                sum += f32(shared_raw, o);
                ++n;
            }
        }
        if (n == 4) y_offset = -sum / 4.0f;
        log_info("garage3d: body y offset %.8f (4 hub nodes: %d)", y_offset, n);
        // Exhaust pipes (FUN_0017A308): nodes 7..10 of the shared package. TODO: an aftermarket exhaust has its own nodes.
        for (const auto& m : shared_pkg_.model.meshes) {
            if (m.index < 7 || m.index > 10 || m.offset + 0x2C > shared_raw.size()) continue;
            const int k = static_cast<int>(m.index) - 7;
            exhaust_[k] = true;
            for (int i = 0; i < 3; ++i) exhaust_local_[k][i] = f32(shared_raw, m.offset + 0x20 + 4 * i);
            exhaust_local_[k][1] += y_offset;
        }
        lamp_points_.clear();
        for (const auto& m : shared_pkg_.model.meshes) {
            const uint32_t k = m.index;
            const char kind = k == 77 || k == 78 ? 'h' : k >= 85 && k <= 88 ? 't' : k >= 91 && k <= 94 ? 'b' : '\0';
            if (!kind || m.has_geometry || m.offset + 0x2C > shared_raw.size()) continue;
            LampPoint p;
            p.kind = kind;
            for (int i = 0; i < 3; ++i) p.pos[i] = f32(shared_raw, m.offset + 0x20 + 4 * i);
            p.pos[1] += y_offset;
            lamp_points_.push_back(p);
        }
    }

    carmat::Runtime rt;
    carmat::Runtime rt_mirror_lod = rt;
    rt_mirror_lod.mirror_lod_alpha = true;
    if (!lod0_.build(r, lod0_pkg_, toc_lod0_, y_offset, paint_, rt, err) ||
        !lod1_.build(r, lod1_pkg_, toc_lod1_, y_offset, paint_, rt_mirror_lod, err) ||
        !lod1r_.build(r, lod1_pkg_, toc_lod1_, y_offset, paint_, rt, err) ||
        !shared_.build(r, shared_pkg_, toc_shared_, y_offset, paint_, rt, err)) {
        return false;
    }
    banks_.bank[0] = &shared_;
    banks_.bank[1] = &lod0_;
    banks_.bank[2] = &lod1_;

    // Lamp effects (FUN_00182BE0, FUN_001833C4); the car also works without them.
    {
        modelpkg::Package fx;
        std::string e;
        if (!read_package(toc, game, kTocLampFx, fx, nullptr, e) || !lamp_fx_.build(r, fx, kTocLampFx, 0.0f, paint_, rt, e))
            log_info("garage3d: no lamp effects: %s", e.c_str());
        const auto raw_picture = [&](const modelpkg::Package& p, size_t block, GpuTexture& out) {
            if (block >= p.textures.blocks.size()) return;
            const modelpkg::TexBlock& b = p.textures.blocks[block];
            if (!b.has_pixels || b.alpha_raw.size() * 4 != b.rgba.size()) return;
            std::vector<uint8_t> px = b.rgba;
            for (size_t i = 0; i < b.alpha_raw.size(); ++i) px[4 * i + 3] = b.alpha_raw[i];
            if (!r.create_texture(b.width, b.height, px.data(), out, e)) log_info("garage3d: lamp picture: %s", e.c_str());
        };
        raw_picture(lod0_pkg_, 3, lamp_pics_[kPicLens]);
        raw_picture(fx, 0, lamp_pics_[kPicGlow]);
        raw_picture(fx, 4, lamp_pics_[kPicRoad]);
    }

    // Wheels: one rewritten set per distinct axle parameter set (the tyre rewrite depends on the tyre record).
    const carsetup::TyreParams* P[2] = {&setup_.front, &setup_.rear};   // record "front" = axle 0, "rear" = axle 1
    // Rim id per axle (FUN_00361BC0, see kTocRimBase). desc+0x2B / +0x2F are read from the save car record at these offsets
    // (GUESS of the layout). Non-zero means an aftermarket rim (desc+0x58C / +0x5B8), not supported yet: fall back to the
    // car id and log a warning.
    uint32_t rim_toc_of_axle[2] = {0, 0};
    for (int ax = 0; ax < 2; ++ax) {
        const uint8_t sel = save.car_u8(ax == 0 ? 0x2B : 0x2F);
        if (sel != 0) {
            log_info("garage3d: WARNING axle %d rim selector %u (aftermarket rim, desc+0x%X): not supported, using the car id",
                     ax, sel, ax == 0 ? 0x2B : 0x2F);
        }
        const uint32_t rim_id = car_id;
        if (rim_id > kRimIdMax) {
            err = "rim id outside the rim range";
            return false;
        }
        rim_toc_of_axle[ax] = kTocRimBase + rim_id;
        log_info("garage3d: axle %d rim id %u -> TOC %u", ax, rim_id, rim_toc_of_axle[ax]);
    }
    for (int ax = 0; ax < 2; ++ax) {
        wheel_set_of_axle_[ax] = ax;
        if (ax == 1 && P[1]->rim_in == P[0]->rim_in && P[1]->width_m == P[0]->width_m &&
            P[1]->rim_width_in == P[0]->rim_width_in && P[1]->aspect == P[0]->aspect &&
            rim_toc_of_axle[1] == rim_toc_of_axle[0]) {
            wheel_set_of_axle_[1] = 0;
            continue;
        }
        const uint32_t kTocRim = rim_toc_of_axle[ax];
        auto ws = std::make_unique<WheelSet>();
        std::vector<uint8_t> parts_raw, rim_raw;
        if (!read_package(toc, game, kTocTyreA, ws->tyre_a_pkg, nullptr, err) ||
            !read_package(toc, game, kTocTyreB, ws->tyre_b_pkg, nullptr, err) ||
            !read_package(toc, game, kTocRim, ws->rim_pkg, &rim_raw, err) ||
            !read_package(toc, game, kTocParts, ws->parts_pkg, &parts_raw, err)) {
            return false;
        }
        // Chunk 2 of 2576 is the texture bank of the wheel parts (the brake disc, TBP 15648 in the oracle trace).
        if (ws->parts_pkg.chunks.size() > 2) {
            std::vector<uint8_t> d = parts_raw;
            const uint32_t off2 = le32(d, 12);
            d[0] = 2; d[1] = d[2] = d[3] = 0;                                              // two chunks: model + texture bank
            for (int k = 0; k < 4; ++k) d[8 + k] = static_cast<uint8_t>(off2 >> (8 * k));   // offs[1] = offs[2]
            // The bank is a TIM2 file of format 1 (128-byte alignment: the first picture is at +0x80); the bank parser reads
            // the format 0 layout (picture at +0x10), so the header is closed up.
            if (d.size() > off2 + 0x80 && std::memcmp(d.data() + off2, "TIM2", 4) == 0 && d[off2 + 5] == 1) {
                d[off2 + 5] = 0;
                d.erase(d.begin() + off2 + 0x10, d.begin() + off2 + 0x80);
                // Picture 0 carries 5 palettes of 256 colours (clut_colors 1280); the decoder only de-swizzles a 256 colour CLUT.
                const size_t ph = off2 + 0x10;
                if (le32(d, ph + 4) == 5120 && d[ph + 14] == 0 && d[ph + 15] == 5) {
                    d[ph + 4] = 0x00; d[ph + 5] = 0x04; d[ph + 6] = d[ph + 7] = 0;   // clut_size 1024
                    d[ph + 14] = 0x00; d[ph + 15] = 0x01;                              // 256 colours
                }
            }
            modelpkg::Package tp;
            std::string e2;
            if (modelpkg::parse_package(d, tp, e2)) ws->parts_pkg.textures = tp.textures;
            else log_info("garage3d: 2576 chunk 2: %s", e2.c_str());
        }
        // Chunk 1 of 2576 is a second model chunk (audit 12.3): re-parse the package with chunk 1 as its only (model) chunk.
        if (ws->parts_pkg.chunks.size() > 1) {
            std::vector<uint8_t> d = parts_raw;
            const uint32_t off1 = le32(d, 8);
            for (int k = 0; k < 4; ++k) d[4 + k] = static_cast<uint8_t>(off1 >> (8 * k));   // offs[0] = offs[1]
            d[0] = 1; d[1] = d[2] = d[3] = 0;                                              // one chunk
            std::string e2;
            if (!modelpkg::parse_package(d, ws->parts_r_pkg, e2)) log_info("garage3d: 2576 chunk 1: %s", e2.c_str());
            ws->parts_r_pkg.textures = ws->parts_pkg.textures;
        }
        for (modelpkg::Package* tp : {&ws->tyre_a_pkg, &ws->tyre_b_pkg}) {
            tyre::rewrite_tyre_mesh(*tp, 0, *P[ax], 0);
            tyre::rewrite_tyre_mesh(*tp, 1, *P[ax], 1);
            tyre::rewrite_tyre_mesh(*tp, 8, *P[ax], 0);
        }
        // The rim package's chunk 1 is its own texture bank: one 128 x 128 PSMT4 picture (16 colours, TOC 2582; the oracle
        // draws the hub sub with TBP 15808 / CBP 15776). It is a format 1 TIM2 like the 2576 bank, so the header is closed up
        // the same way before the bank parser reads it; without this the picture parses empty.
        if (ws->rim_pkg.chunks.size() > 1 && rim_raw.size() > 0) {
            std::vector<uint8_t> d = rim_raw;
            const uint32_t offb = le32(d, 8);
            if (d.size() > offb + 0x80 && std::memcmp(d.data() + offb, "TIM2", 4) == 0 && d[offb + 5] == 1) {
                d[offb + 5] = 0;
                d.erase(d.begin() + offb + 0x10, d.begin() + offb + 0x80);
            }
            modelpkg::Package tp;
            std::string e2;
            if (modelpkg::parse_package(d, tp, e2)) ws->rim_pkg.textures = tp.textures;
            else log_info("garage3d: 2582 rim bank: %s", e2.c_str());
        }
        tyre::rewrite_rim(ws->rim_pkg, *P[ax]);
        // Wheels carry only the body slot 1: the wheel record of the car DB (car_setup.h wheel_paint), not the body colour.
        carmat::PaintTable wp;
        wp.bit[0] = 0x1;
        wp.rec[0] = setup_.wheel_paint[ax];
        const carmat::PaintTable& none = wp;
        carmat::Runtime wrt;
        if (!ws->tyre_a.build(r, ws->tyre_a_pkg, kTocTyreA, 0.0f, none, wrt, err) ||
            !ws->tyre_b.build(r, ws->tyre_b_pkg, kTocTyreB, 0.0f, none, wrt, err) ||
            !ws->rim.build(r, ws->rim_pkg, kTocRim, 0.0f, none, wrt, err) ||
            !ws->parts.build(r, ws->parts_pkg, kTocParts, 0.0f, none, wrt, err)) {
            return false;
        }
        if (!ws->parts_r_pkg.model.meshes.empty()) {
            std::string e2;
            if (!ws->parts_r.build(r, ws->parts_r_pkg, kTocParts, 0.0f, none, wrt, e2)) log_info("garage3d: 2576 chunk 1 build: %s", e2.c_str());
        }
        wheels_[ax] = std::move(ws);
    }

    // Environment layer A: the room picture (TOC 0xB28 + env, env 1 day / 2 night), 256 x 256 PSMT8 + CLUT.
    {
        modelpkg::Package room;
        if (!read_package(toc, game, cardb::room_toc(save.night() ? 2 : 1), room, nullptr, err)) return false;
        if (room.textures.blocks.empty() || !room.textures.blocks[0].has_pixels) {
            err = "room package has no texture";
            return false;
        }
        const modelpkg::TexBlock& tb = room.textures.blocks[0];
        // The GS reads the CLUT alpha as stored (As = A / 128, up to 178 here); the TIM2 decoder scales it to 0..255 and
        // clamps, which doubled As for this layer.
        std::vector<uint8_t> px = tb.rgba;
        if (tb.alpha_raw.size() == static_cast<size_t>(tb.width) * tb.height) {
            for (size_t i = 0; i < tb.alpha_raw.size(); ++i) px[4 * i + 3] = tb.alpha_raw[i];
        }
        if (!r.create_texture(tb.width, tb.height, px.data(), env_a_, err)) return false;
    }
    // Environment layer B: the Phong sphere map (FUN_001a22e0), 128 x 128 RGBA.
    {
        std::vector<uint8_t> px;
        if (!make_env_layer_b(game, px, err)) return false;
        if (!r.create_texture(kEnvBSize, kEnvBSize, px.data(), env_b_, err)) return false;
    }
    // Floor sheet: TOC 19614 holds a 128 x 128 CT32 word stream (dbw 2) the game samples as 256 x 256 PSMT8 (tbw 4) with a
    // CSM1 CLUT (garage_render.md 10.2, 10.3).
    {
        std::vector<uint8_t> data;
        if (!toc.read_entry(game, kTocFloor, data, err)) return false;
        if (data.size() < kFloorClut + 1024) {
            err = "floor package too short";
            return false;
        }
        GsMemory vram;
        vram.host_write(0, 2, 0, 128, 128, data.data() + kFloorImage);
        std::vector<uint8_t> rgba(256 * 256 * 4);
        for (uint32_t y = 0; y < 256; ++y) {
            for (uint32_t x = 0; x < 256; ++x) {
                const uint32_t e = vram.read_t8(0, 4, x, y);
                const uint32_t s = (e & ~0x18u) | ((e & 8u) << 1) | ((e & 0x10u) >> 1);   // CSM1 entry swizzle
                const uint32_t raw = le32(data, kFloorClut + 4 * s);
                uint8_t* p = &rgba[(y * 256 + x) * 4];
                p[0] = static_cast<uint8_t>(raw & 255);
                p[1] = static_cast<uint8_t>((raw >> 8) & 255);
                p[2] = static_cast<uint8_t>((raw >> 16) & 255);
                p[3] = static_cast<uint8_t>(std::min<uint32_t>(255, (raw >> 24) * 255 / 128));   // GS alpha 0x80 -> 255
            }
        }
        if (!r.create_texture(256, 256, rgba.data(), floor_tex_, err)) return false;
    }

    // Targets: T3, its depth, the two environment maps (256 x 256).
    if (!r.create_render_target(Renderer::kTargetW, Renderer::kTargetH, t3_, err) ||
        !r.create_depth_target(Renderer::kTargetW, Renderer::kTargetH, depth_, err) ||
        !r.create_render_target(256, 256, e_mirror_, err) || !r.create_render_target(256, 256, e_real_, err)) {
        return false;
    }

    // Floor quad: GS sprite (-0.5, 223) .. (639.5, 415) (G9), uv 0..1, vertex colour 255 (scale 128.01 = 1.0), z = 0.
    {
        auto mv = [](float x, float y, float u, float v) {
            ModelVertex m{};
            m.pos[0] = x;
            m.pos[1] = y;
            m.pos[2] = 0.0f;
            m.uv[0] = u;
            m.uv[1] = v;
            m.col[0] = m.col[1] = m.col[2] = m.col[3] = 255;
            m.spare = 1.0f;
            return m;
        };
        const ModelVertex v[4] = {mv(-0.5f, 223.0f, 0, 0), mv(639.5f, 223.0f, 1, 0), mv(-0.5f, 415.0f, 0, 1), mv(639.5f, 415.0f, 1, 1)};
        const uint32_t idx[6] = {0, 1, 2, 1, 3, 2};
        if (!r.create_static_buffer(v, sizeof v, BufferUsage::kVertex, quad_vb_, err) ||
            !r.create_static_buffer(idx, sizeof idx, BufferUsage::kIndex, quad_ib_, err)) {
            return false;
        }
    }
    log_info("garage3d: LOD0 %zu draws %u vertices, LOD1 %zu / %u, shared %zu / %u", lod0_.subs().size(), lod0_.vertex_count(),
             lod1_.subs().size(), lod1_.vertex_count(), shared_.subs().size(), shared_.vertex_count());
    loaded_ = true;
    return true;
}

void Garage3D::unload(Renderer& r) {
    loaded_ = false;
    pass_a_ = ModelPass{};
    pass_b_ = ModelPass{};
    lod0_.release(r);
    lod1_.release(r);
    lod1r_.release(r);
    shared_.release(r);
    lamp_fx_.release(r);
    for (GpuTexture& t : lamp_pics_) r.release_texture(t);
    for (auto& w : wheels_) {
        if (!w) continue;
        w->parts.release(r);
        w->parts_r.release(r);
        w->tyre_a.release(r);
        w->tyre_b.release(r);
        w->rim.release(r);
        w.reset();
    }
    for (GpuTexture* t : {&t3_, &depth_, &e_mirror_, &e_real_, &env_a_, &env_b_, &floor_tex_}) r.release_texture(*t);
    r.release_buffer(quad_vb_);
    r.release_buffer(quad_ib_);
}

void Garage3D::append_body_mirror(ModelPass& pass, const ModelDrawSpec& spec) const {
    // Reflection pass (audit 11.2): LOD1 for the lit sub-meshes (meshes 0, 11, 13, 14, 15 except the 0x100013 shell parts),
    // LOD0 for the unlit alpha / glass ones (mesh 8, the 0x100013 parts), mesh 12 and the shadow are not drawn.
    for (uint32_t mesh : mesh_order(lod0_)) {
        if (mesh_skipped(mesh) || mesh == 12) continue;
        const bool lit_mesh = mesh == 0 || mesh == 11 || mesh == 13 || mesh == 14 || mesh == 15;
        for (const ModelGpu::SubDraw* s0 : mesh_subs(lod0_, mesh)) {
            const bool shell = (s0->mat.flags & 0xFFFFFFu) == kSubFlagLodZero;
            const bool from_lod1 = lit_mesh && !shell;
            if (from_lod1) {
                if (const ModelGpu::SubDraw* s1 = find_sub(lod1_, mesh, s0->sub)) lod1_.append(pass, spec, *s1, banks_);
            } else if (mesh == 8 || shell) {
                lod0_.append(pass, spec, *s0, banks_);
            }
        }
    }
    for (const ModelGpu::SubDraw* s : mesh_subs(shared_, 6)) shared_.append(pass, spec, *s, banks_);
}

void Garage3D::append_body_race(ModelPass& pass, const ModelDrawSpec& spec, const std::function<void(uint32_t)>& after_mesh) const {
    for (uint32_t mesh : mesh_order(lod0_)) {
        if (mesh_skipped(mesh)) continue;
        for (const ModelGpu::SubDraw* s : mesh_subs(lod0_, mesh)) {
            const ModelGpu::SubDraw* s1 = find_sub(lod1r_, mesh, s->sub);
            if (s1) lod1r_.append(pass, spec, *s1, banks_);
            else lod0_.append(pass, spec, *s, banks_);
        }
        if (after_mesh) after_mesh(mesh);
    }
    for (const ModelGpu::SubDraw* s : mesh_subs(shared_, 6)) shared_.append(pass, spec, *s, banks_);
}

void Garage3D::append_body_upright(ModelPass& pass, const ModelDrawSpec& spec, const std::function<void(uint32_t)>& after_mesh) const {
    for (uint32_t mesh : mesh_order(lod0_)) {
        if (mesh_skipped(mesh)) continue;
        for (const ModelGpu::SubDraw* s : mesh_subs(lod0_, mesh)) lod0_.append(pass, spec, *s, banks_);
        if (after_mesh) after_mesh(mesh);
    }
    for (const ModelGpu::SubDraw* s : mesh_subs(shared_, 6)) shared_.append(pass, spec, *s, banks_);
}

void Garage3D::append_wheels(ModelPass& pass, double theta_deg, bool mirror, ModelCull cull, const GpuTexture* env,
                             const modelxf::Mat4* race_car, const modelxf::Mat4* race_view, const modelxf::Mat4* race_proj,
                             const float* wheel_spin, float race_steer, const float* wheel_susp,
                             const float* wheel_omega) const {
    const float theta = static_cast<float>(theta_deg * kPi / 180.0);
    const modelxf::Mat4 view = race_view ? *race_view : modelxf::view_matrix();
    for (int w = 0; w < 4; ++w) {
        const carsetup::Wheel& wh = setup_.wheel[w];
        const WheelSet& ws = *wheels_[wheel_set_of_axle_[wh.front ? 1 : 0]];
        const int side = wh.right ? 1 : 0;
        const float cam = static_cast<float>(wh.camber_deg * kPi / 180.0);
        // In race mode, +X is the front of the car (cam.car rows = F, U, R) and physics wheels are ordered
        // 0=FR (+X,+Z), 1=FL (+X,-Z), 2=RR (-X,+Z), 3=RL (-X,-Z). Front wheels steer by +race_steer about Y.
        const bool is_race_front = wh.hub[0] > 0.0f;
        const int phys_w = (is_race_front ? 0 : 2) + (wh.right ? 0 : 1);
        const float spin = wheel_spin ? wheel_spin[race_car ? phys_w : w] : 0.0f;
        float hub[3] = {wh.hub[0], wh.hub[1], wh.hub[2]};
        if (race_car && wheel_susp) hub[1] += wheel_susp[phys_w];
        float toe_sin = wh.toe_sin;
        float toe_cos = wh.toe_cos;
        if (race_car && is_race_front && race_steer != 0.0f) {
            const float yaw_w = static_cast<float>(wh.toe_deg * kPi / 180.0) + race_steer;
            toe_sin = std::sin(yaw_w);
            toe_cos = std::cos(yaw_w);
        }
        auto spec_for = [&](bool flip, float sp) {
            modelxf::Mat4 up = modelxf::wheel_obj(theta, hub, cam, toe_sin, toe_cos, flip, sp);
            if (race_car) up = modelxf::mul(up, *race_car);
            const modelxf::Mat4 obj = mirror ? modelxf::mirror_of(up) : up;
            ModelDrawSpec s;
            s.screen = race_car ? modelxf::mul(modelxf::mul(obj, view), *race_proj) : modelxf::screen_matrix(obj, mirror);
            s.mv = modelxf::mul(obj, view);
            s.rot = up;
            s.cull = cull;
            if (race_car) s.race_light = &race_light_;
            s.env_tex = env;
            return s;
        };
        // Tyres use side specific meshes (0 for z < 0, 1 for z > 0); the rim draws mesh 0 with F for the z > 0 wheels.
        const ModelDrawSpec caliper_spec = spec_for(false, 0.0f);
        const ModelDrawSpec tyre_spec = spec_for(false, spin);
        {   // the oracle draws the 2576 parts for all four wheels (z > 0: chunk 1; audit order: before the tyres)
            const ModelGpu& pg = wh.right ? ws.parts_r : ws.parts;
            TextureBanks pb;
            pb.bank[0] = pb.bank[1] = pb.bank[2] = &pg;
            // FUN_00181290 (port) with the part record pb of the axle (FUN_00361530, car_setup.cpp). The axle index a is the
            // wheel set ax: a = 0 selects mesh 13 (rear wheels), a = 1 mesh 14 (front), as the oracle draws them.
            const int a = wh.front ? 1 : 0;
            const uint8_t* prt = setup_.part[a].pb;   // pb[0..4] of FUN_00361530
            const uint32_t mesh_a = 8u * prt[0] + (prt[1] == 5 ? 4u : 0u) + 2u * static_cast<uint32_t>(a) + prt[2];
            const uint32_t mesh_b = 0x20u + 4u * prt[3] + prt[4];
            // Draw order: A (caliper, non-spinning, only when pb[4] != 2), then B (brake disc, spinning).
            for (uint32_t mesh : {mesh_a, mesh_b}) {
                if (mesh == mesh_a && prt[4] == 2) continue;
                const ModelDrawSpec& pspec = (mesh == mesh_a) ? caliper_spec : tyre_spec;
                for (const ModelGpu::SubDraw* s : mesh_subs(pg, mesh)) {
                    ModelGpu::SubDraw sd = *s;
                    sd.mat.qw56 = sd.mat.disc_qw56;   // the disc value of the sub-part (+0x10), see car_material.cpp
                    pg.append(pass, pspec, sd, pb);
                }
            }
        }
        const ModelDrawSpec rim_spec = spec_for(wh.right, spin);
        if (race_car) {
            // Race main view: TOC 2578 mesh 8 with the flipped object matrix for the right wheels, no 2579 (race_start.md 25.3).
            TextureBanks tb;
            tb.bank[0] = tb.bank[1] = tb.bank[2] = &ws.tyre_a;
            for (const ModelGpu::SubDraw* s : mesh_subs(ws.tyre_a, 8)) ws.tyre_a.append(pass, rim_spec, *s, tb);
        }
        // GARAGE: full 3D tyres (TOC 2578/2579 meshes 0/1 with the non-flipped tyre_spec).
        for (const ModelGpu* g : {&ws.tyre_a, &ws.tyre_b}) {
            if (race_car) break;
            TextureBanks tb;
            tb.bank[0] = tb.bank[1] = tb.bank[2] = g;
            for (const ModelGpu::SubDraw* s : mesh_subs(*g, static_cast<uint32_t>(side))) {
                // The oracle never draws the lit textured sub of tyre 2578 (programs 2065 / 2128 only).
                if (g == &ws.tyre_a && s->mat.vi09 == 0xc50) continue;
                g->append(pass, tyre_spec, *s, tb);
            }
        }
        // Race mode uses the textured wheel face meshes (2 = stopped/slow, 3 = medium spin blur, 4 = fast spin blur;
        // matches PS2 oracle race_start.md 25.3). GARAGE mode keeps the high-detail 3D rim (mesh 0).
        uint32_t rim_mesh = race_car ? 2u : 0u;
        if (race_car && wheel_omega) {
            const float w_abs = std::fabs(wheel_omega[phys_w]);
            if (w_abs >= 45.0f) rim_mesh = 4u;
            else if (w_abs >= 20.0f) rim_mesh = 3u;
        }
        TextureBanks rim_tb;
        rim_tb.bank[0] = &ws.rim;
        rim_tb.bank[1] = rim_tb.bank[2] = &ws.parts;
        const auto subs = mesh_subs(ws.rim, rim_mesh);
        const auto& draw_subs = subs.empty() ? mesh_subs(ws.rim, 0) : subs;
        for (const ModelGpu::SubDraw* s : draw_subs) {
            ws.rim.append(pass, rim_spec, *s, rim_tb);
        }
    }
}

void Garage3D::floor_quad(ModelPass& pass) const {
    ModelDraw d;
    d.vb = quad_vb_;
    d.ib = quad_ib_;
    d.first_index = 0;
    d.index_count = 6;
    d.tex = floor_tex_.tex;
    d.blend = ModelBlend::kNormal;
    d.depth = ModelDepth::kAlwaysWrite;
    d.cull = ModelCull::kNone;
    d.sampler = 1;
    // Screen-space transform: X = (x + 1728, y + 1824, 0, 1), so the VS maps the quad back to the pixel position with z = 0.
    modelxf::Mat4 s{};
    s.m[0][0] = 1.0f;
    s.m[1][1] = 1.0f;
    s.m[3][0] = modelxf::kOffsetX;
    s.m[3][1] = modelxf::kOffsetY;
    s.m[3][3] = 1.0f;
    ModelDrawSpec spec;
    spec.screen = s;
    spec.mv = modelxf::identity();
    spec.rot = modelxf::identity();
    const float mat[4] = {1, 1, 1, 1};
    fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 128.01f, false, 0.0f);
    d.ps.flags[0] = 1.0f;
    d.ps.flags[1] = 0.0f;
    pass.draws.push_back(d);
}

void Garage3D::build_passes(double yaw_deg) {
    const float theta = static_cast<float>(yaw_deg * kPi / 180.0);
    const modelxf::Mat4 view = modelxf::view_matrix();
    const modelxf::Mat4 rot = modelxf::ry(theta);
    const modelxf::Mat4 obj_up = modelxf::body_obj(theta, setup_.body_y);
    const modelxf::Mat4 obj_mirror = modelxf::mirror_of(obj_up);

    // Pass A: mirrored car (G7), then the floor sprite (G9).
    pass_a_.color = &t3_;
    pass_a_.depth = &depth_;
    pass_a_.clear_color = false;
    pass_a_.clear_depth = true;
    pass_a_.draws.clear();
    {
        ModelDrawSpec m;
        m.screen = modelxf::screen_matrix(obj_mirror, true);
        m.mv = modelxf::mul(obj_mirror, view);
        m.rot = rot;
        m.cull = ModelCull::kFront;   // opposite winding (audit 11.7)
        m.env_tex = &e_mirror_;
        append_body_mirror(pass_a_, m);
        append_wheels(pass_a_, yaw_deg, true, ModelCull::kFront, &e_mirror_);
        floor_quad(pass_a_);
    }

    // Pass B: shadow (G11), upright car (G12).
    pass_b_.color = &t3_;
    pass_b_.depth = &depth_;
    pass_b_.clear_color = false;
    pass_b_.clear_depth = false;
    pass_b_.draws.clear();
    {
        ModelDrawSpec sh;
        const modelxf::Mat4 obj_shadow = modelxf::shadow_obj(theta);
        sh.screen = modelxf::screen_matrix(obj_shadow, false);
        sh.mv = modelxf::mul(obj_shadow, view);
        sh.rot = rot;
        sh.cull = ModelCull::kBack;
        sh.force_shadow = true;
        sh.env = false;
        for (const ModelGpu::SubDraw* s : mesh_subs(shared_, 0)) shared_.append(pass_b_, sh, *s, banks_);

        ModelDrawSpec u;
        u.screen = modelxf::screen_matrix(obj_up, false);
        u.mv = modelxf::mul(obj_up, view);
        u.rot = rot;
        u.cull = ModelCull::kBack;
        u.env_tex = &e_real_;
        append_body_upright(pass_b_, u);
        append_wheels(pass_b_, yaw_deg, false, ModelCull::kBack, &e_real_);
    }
    built_yaw_ = yaw_deg;
}

void Garage3D::build_env(GsBatch& gs, const GpuTexture& target, bool flip_a) {
    // G5 / G6 (and G8 / G10): clear E, add layer A (v flipped when flip_a) and layer B x 2 (flipped when not flip_a).
    gs.clear_target(target, 0, 0, 0, 0);
    env_quad(gs, target, env_a_, flip_a, 128.0f);
    env_quad(gs, target, env_b_, !flip_a, 255.0f);
}

void Garage3D::ensure_env(GsBatch& gs) {
    if (!loaded_ || env_built_) return;
    // Static maps: layer A is a picture and layer B is generated once. The mirror pass takes layer A flipped, the real
    // car layer B flipped (garage_render.md 2.1 G6 / G10).
    build_env(gs, e_mirror_, true);
    build_env(gs, e_real_, false);
    env_built_ = true;
}

namespace {

// Object matrix of a ground shadow (FUN_001808A0): the car, moved over the origin, is projected along `dir` onto the plane through the
// four road points under the wheels; the result lies 0.01 above their centre.
modelxf::Mat4 shadow_matrix(const modelxf::Mat4& car, const float g[4][3], const float dir[3]) {
    using game::ee::V3;
    namespace ee = game::ee;
    const V3 p[4] = {{g[0][0], g[0][1], g[0][2]}, {g[1][0], g[1][1], g[1][2]}, {g[2][0], g[2][1], g[2][2]}, {g[3][0], g[3][1], g[3][2]}};
    const V3 left = ee::sub(p[3], p[1]), across = ee::sub(p[0], p[3]), right = ee::sub(p[2], p[0]);
    V3 n = ee::normalize(ee::add(ee::normalize(ee::cross(left, across)), ee::normalize(ee::cross(right, across))));
    if (n.y.v < 0.0f) n = ee::neg(n);
    V3 l = ee::normalize({dir[0], dir[1], dir[2]});
    l = ee::normalize({l.x, l.y - 1.0f, l.z});
    const V3 centre = ee::scale(ee::add(ee::add(p[0], p[1]), ee::add(p[2], p[3])), 0.25f);
    const float height = ee::dot(n, ee::sub({car.m[3][0], car.m[3][1], car.m[3][2]}, p[1])).v;
    const float ln = ee::dot(l, n).v;
    modelxf::Mat4 o = car;
    for (int r = 0; r < 4; ++r) {
        const V3 v = r < 3 ? V3{car.m[r][0], car.m[r][1], car.m[r][2]} : V3{0.0f, height, 0.0f};
        V3 q = ee::sub(v, ee::scale(l, ee::dot(v, n).v / ln));
        if (r == 3) q = ee::add(ee::add(q, ee::scale(n, 0.01f)), centre);
        o.m[r][0] = q.x.v; o.m[r][1] = q.y.v; o.m[r][2] = q.z.v;
    }
    return o;
}

void view_eye(const modelxf::Mat4& view, float eye[3]) {
    for (int i = 0; i < 3; ++i) eye[i] = -(view.m[3][0] * view.m[i][0] + view.m[3][1] * view.m[i][1] + view.m[3][2] * view.m[i][2]);
}

// The alpha of the lamp pictures goes above 128 (= 1.0): shader path for a raw alpha, Cs As + Cd.
void lamp_draw(ModelDraw& d, const GpuTexture& pic, float level) {
    d.tex = pic.tex;
    d.blend = ModelBlend::kPremul;
    d.depth = ModelDepth::kTestOnly;
    d.sampler = 1;
    d.vs.mat[3] *= level;
    d.ps.flags[0] = 1.0f;
    d.ps.flags[1] = 0.0f;
    d.ps.flags[2] = 2.0f;
}

// One mesh of the lamp effects: unlit, additive, depth test without depth write.
void append_lamp_fx(ModelPass& pass, const ModelGpu& fx, const TextureBanks& banks, uint32_t mesh, const GpuTexture& pic, const modelxf::Mat4& obj,
                    const modelxf::Mat4& view, const modelxf::Mat4& proj, const float mat[4]) {
    ModelDrawSpec spec;
    spec.mv = modelxf::mul(obj, view);
    spec.screen = modelxf::mul(spec.mv, proj);
    spec.rot = modelxf::identity();
    spec.env = false;
    for (const ModelGpu::SubDraw* s : mesh_subs(fx, mesh)) {
        const size_t first = pass.draws.size();
        fx.append(pass, spec, *s, banks);
        for (size_t i = first; i < pass.draws.size(); ++i) {
            ModelDraw& d = pass.draws[i];
            d.cull = ModelCull::kNone;
            fill_model_uniforms(d.vs, spec, 1.0f, mat, modelxf::kFamUnlitVcol, 128.01f, false, 0.0f);
            lamp_draw(d, pic, 1.0f);
        }
    }
}

}  // namespace

bool Garage3D::wheel_contact_local(int w, float radius, float out[3]) const {
    if (!loaded_) return false;
    // Physics wheel index order (car_physics.cpp kHubLocal): 0=FR (+X,+Z), 1=FL (+X,-Z), 2=RR (-X,+Z), 3=RL (-X,-Z).
    const bool want_front = (w < 2);
    const bool want_right = ((w & 1) == 0);
    for (const carsetup::Wheel& wh : setup_.wheel) {
        if ((wh.hub[0] > 0.0f) != want_front || wh.right != want_right) continue;
        out[0] = wh.hub[0];
        out[1] = wh.hub[1] - setup_.body_y - radius;
        out[2] = wh.hub[2];
        return true;
    }
    return false;
}

bool Garage3D::exhaust_local(int pipe, float out[3]) const {
    if (!loaded_ || pipe < 0 || pipe > 3 || !exhaust_[pipe]) return false;
    for (int i = 0; i < 3; ++i) out[i] = exhaust_local_[pipe][i];
    return true;
}

// Light of the headlights on the road (FUN_001833C4): a flat picture in front of the car, projected straight down onto the plane under the
// wheels like the shadow. It is drawn with a nearer near plane, so that bumps of the road do not hide it.
void Garage3D::append_headlight_road(ModelPass& pass, const RaceView& v, const float ground[4][3], const modelxf::Mat4& proj) const {
    if (!lamp_pics_[kPicRoad].tex) return;
    float eye[3], d2 = 0.0f;
    view_eye(v.view, eye);
    for (int i = 0; i < 3; ++i) d2 += (eye[i] - v.car.m[3][i]) * (eye[i] - v.car.m[3][i]);
    const float far = (std::clamp(std::sqrt(d2), 8.0f, 100.0f) - 8.0f) / 92.0f;
    modelxf::Mat4 near_proj = proj;
    near_proj.m[3][2] *= 1.5f * (1.0f - far) + 1.00543475f * far;
    // Length and width of the low beam. The game scales both by 0.7..1.0 for the kind of headlight; GUESS: 1.0.
    modelxf::Mat4 local = modelxf::identity();
    local.m[0][0] = 200.0f;
    local.m[2][2] = 200.0f * 0.6f;
    local.m[3][0] = 1.9975f;
    const float down[3] = {0.0f, -1.0f, 0.0f};
    const modelxf::Mat4 obj = modelxf::mul(local, shadow_matrix(v.car, ground, down));
    const float mat[4] = {0.3f, 0.3f, 0.3f, 0.4f * v.lamps.head};
    append_lamp_fx(pass, lamp_fx_, banks_, 5, lamp_pics_[kPicRoad], obj, v.view, near_proj, mat);
}

// Glows of the lamps (FUN_00182BE0, FUN_00180420): pictures that face the camera, half a metre in front of the lamp. They shrink as the lamp
// turns away and grow with the distance.
void Garage3D::append_lamp_glows(ModelPass& pass, const RaceView& v, const modelxf::Mat4& proj) const {
    float eye[3];
    view_eye(v.view, eye);
    float ahead = 0.0f;   // cosine between the car and the view
    for (int i = 0; i < 3; ++i) ahead += v.car.m[0][i] * v.view.m[i][2];
    for (const LampPoint& p : lamp_points_) {
        const float level = p.kind == 'h' ? v.lamps.head : p.kind == 't' ? v.lamps.tail * (v.lamps.night ? 0.6f : 0.5f)
                                                                         : v.lamps.brake * (v.lamps.night ? 0.6f : v.lamps.tail > 0.0f ? 0.5f : 0.25f);   // FIT: 0.25, TEST COURSE
        const float face = p.kind == 'h' ? -ahead * ahead * ahead : ahead;
        if (!lamp_pics_[kPicGlow].tex || level <= 0.0f || face <= 0.0f) continue;
        float at[3], to[3], len = 0.0f, depth = v.view.m[3][2];
        for (int i = 0; i < 3; ++i) {
            at[i] = p.pos[0] * v.car.m[0][i] + p.pos[1] * v.car.m[1][i] + p.pos[2] * v.car.m[2][i] + v.car.m[3][i];
            to[i] = eye[i] - at[i];
            len += to[i] * to[i];
            depth += at[i] * v.view.m[i][2];
        }
        len = std::sqrt(len);
        if (len < 1.0f || depth < v.near) continue;
        const float size = face * std::max(1.0f, 1.0f + depth / 15.0f);
        modelxf::Mat4 obj = modelxf::identity();
        for (int i = 0; i < 3; ++i) {
            obj.m[0][i] = -v.view.m[i][2] * face;
            obj.m[1][i] = -v.view.m[i][1] * size;
            obj.m[2][i] = v.view.m[i][0] * size;
            obj.m[3][i] = at[i] + 0.5f * to[i] / len;
        }
        // Mesh 6 = tail and brake lamps; meshes 0..3 = kinds of headlights (GUESS: 0).
        const float red[4] = {0.5f, 0.0f, 0.0f, level}, white[4] = {0.5f, 0.5f, 0.5f, level};
        append_lamp_fx(pass, lamp_fx_, banks_, p.kind == 'h' ? 0 : 6, lamp_pics_[kPicGlow], obj, v.view, proj, p.kind == 'h' ? white : red);
    }
}

void Garage3D::race_draws(const RaceView& v, std::vector<ModelDraw>& out) {
    if (!loaded_) return;
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = modelxf::kCentreGs;
    proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][2] = 0.0f;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;   // 2^20: depth = trunc(16 * Zo / w) / 2^24 = near / w
    const modelxf::Mat4 view = v.view;
    // The race car matrix is the BODY matrix (garage: Ry + (0, body_y, 0)); the wheels and the shadow are placed relative
    // to the ground, body_y below it (GUESS, fitted on the oracle frame F4580: the body at C, wheel hubs at C.y + hub.y - body_y).
    modelxf::Mat4 drop = modelxf::identity();
    drop.m[3][1] = -setup_.body_y;
    const modelxf::Mat4 ground = modelxf::mul(drop, v.car);
    ModelPass pass;
    {
        ModelDrawSpec sh;
        sh.rot = v.car;
        sh.cull = ModelCull::kBack;
        sh.force_shadow = true;
        sh.env = false;
        // Two layers = TOC 2479 meshes 0 (projected straight down) and 1 (projected away from the sun).
        float g[4][3];
        for (int w = 0; w < 4; ++w)
            for (int i = 0; i < 3; ++i) {
                const float lx = w < 2 ? 1.2f : -1.2f, lz = (w & 1) ? -0.73f : 0.73f;
                const float flat = i == 1 ? 0.05f : v.car.m[3][i] + lx * v.car.m[0][i] + lz * v.car.m[2][i];
                g[w][i] = v.have_ground ? v.ground[w][i] : flat;
            }
        if (v.lamps.head > 0.0f) append_headlight_road(pass, v, g, proj);
        const float down[3] = {0.0f, -1.0f, 0.0f};
        const float sun[3] = {-race_light_.dir[0][0], -race_light_.dir[0][1], -race_light_.dir[0][2]};
        // The game draws the shadow with its near plane 1.1 times further out: the depth is as if the shadow were 10 % closer to the
        // camera, so a kerb or bump that rises above the plane does not hide it.
        modelxf::Mat4 near_proj = proj;
        near_proj.m[3][2] *= 1.1f;
        for (int layer = 0; layer < 2; ++layer) {
            const modelxf::Mat4 obj = shadow_matrix(v.car, g, layer == 0 ? down : sun);
            ModelDrawSpec sl = sh;
            sl.screen = modelxf::mul(modelxf::mul(obj, view), near_proj);
            sl.mv = modelxf::mul(obj, view);
            for (const ModelGpu::SubDraw* s : mesh_subs(shared_, static_cast<uint32_t>(layer))) {
                if (s->sub != 0) continue;   // the trace draws sub 0 of both meshes only
                const size_t first = pass.draws.size();
                shared_.append(pass, sl, *s, banks_);
                for (size_t i = first; i < pass.draws.size(); ++i) pass.draws[i].vs.mat[3] = v.shadow_alpha;
            }
        }

        ModelDrawSpec u;
        const modelxf::Mat4 bodyw = v.car;
        u.screen = modelxf::mul(modelxf::mul(bodyw, view), proj);
        u.mv = modelxf::mul(bodyw, view);
        u.rot = v.car;
        u.cull = ModelCull::kBack;
        u.race_light = &race_light_;
        u.env_tex = v.env ? v.env : &e_real_;
        u.window_tint = v.window_tint;
        // Tail-lamp lens decals (race_start.md 23): TOC 2479 mesh 90 (traced runs 1278 / 1279, vi09 0x851, additive 0x48), drawn by the game
        // between the tinted glass (mesh 11) and the black rear glass (mesh 13). Its sub header names bank 0 block 1, a TEX0-only reference;
        // the picture the oracle samples (PSMT8 128 x 128, TBP 12256) is block 3 of the LOD0 package.
        const std::function<void(uint32_t)> lamps = [&](uint32_t mesh) {
            if (mesh == 7 && v.lamps.tail > 0.0f) {   // slot 0x0C: the licence-plate lamp
                for (const ModelGpu::SubDraw* s : mesh_subs(lod0_, 1)) {
                    const size_t first = pass.draws.size();
                    lod0_.append(pass, u, *s, banks_);
                    for (size_t i = first; i < pass.draws.size(); ++i) lamp_draw(pass.draws[i], lamp_pics_[kPicLens], v.lamps.tail);
                }
            }
            if (mesh != 11) return;
            // FUN_00181C00 slots 3, 5, 6, 7: headlight, tail, reversing and brake lens; alpha = intensity.
            const struct { uint32_t mesh; float level; } lenses[] = {{90, v.lamps.brake}, {89, v.lamps.reverse}, {84, v.lamps.tail}, {76, v.lamps.head}};
            for (const auto& lens : lenses) {
                if (lens.level <= 0.0f) continue;
                for (const ModelGpu::SubDraw* s : mesh_subs(shared_, lens.mesh)) {
                    const size_t first = pass.draws.size();
                    shared_.append(pass, u, *s, banks_);
                    for (size_t i = first; i < pass.draws.size(); ++i) lamp_draw(pass.draws[i], lamp_pics_[kPicLens], lens.level);
                }
            }
        };
        append_body_race(pass, u, lamps);
        append_wheels(pass, 0.0, false, ModelCull::kBack, v.env ? v.env : &e_real_, &ground, &view, &proj,
                      v.wheel_spin, v.steer_angle, v.wheel_susp, v.wheel_omega);
        append_lamp_glows(pass, v, proj);
    }
    for (ModelDraw& d : pass.draws) {
        if (d.fogged && v.fog_far > v.fog_near) {
            d.vs.fog[0] = v.fog_far;
            d.vs.fog[1] = 255.0f / (v.fog_far - v.fog_near);
            d.vs.fog[2] = 1.0f;
            // The fog only dims what is added to the picture.
            const bool adds = d.blend == ModelBlend::kAdd || d.blend == ModelBlend::kEnvDstAlpha || d.blend == ModelBlend::kPremul;
            for (int c = 0; c < 3; ++c) d.ps.fogc[c] = adds ? 0.0f : v.fog_col[c];
        }
        out.push_back(d);
    }
}

void Garage3D::emit(GsBatch& gs, double yaw_deg, unsigned stages, const std::function<void()>& backdrop) {
    if (!loaded_) return;
    ensure_env(gs);
    if (built_yaw_ != yaw_deg || pass_a_.draws.empty()) build_passes(yaw_deg);

    // G0 / G1: colour (17, 16, 15, 128), depth 0. G2..G4: the 2D backdrop (the scene's draws, into T3).
    gs.clear_target(t3_, 17.0f / 255.0f, 16.0f / 255.0f, 15.0f / 255.0f, 128.0f / 255.0f);
    if ((stages & kStageBackdrop) && backdrop) backdrop();
    if (stages & kStageMirror) gs.add_model(pass_a_);
    if (stages & kStageUpright) gs.add_model(pass_b_);
}

bool Garage3D::dump_xform(const std::string&, double, std::string& err) const {
    err = "dump-xform: not implemented yet";
    return false;
}

}  // namespace garage
