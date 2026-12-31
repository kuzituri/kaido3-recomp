#include "scenes/garage3d.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

#include "formats/car_db.h"
#include "formats/car_material.h"
#include "formats/plate.h"
#include "formats/tyre_rewrite.h"
#include "game/ps2_ee.h"
#include "platform/log.h"
#include "render/model_xform.h"
#include "scenes/env_layer_b.h"
#include "ui/gs_memory.h"

namespace garage {
namespace {

constexpr double kPi = 3.14159265358979323846;

// Wheel packages of a car (garage.md section 3, audit 11.2).
constexpr uint32_t kTocParts = 2576;   // wheel parts: brake discs and calipers
constexpr uint32_t kTocTyreBase = 0xA12, kTyreIdMax = 3;   // FUN_00177110: TOC 2578..2581
constexpr uint32_t kTocRimBase = 0xA16, kRimIdMax = 0x111;   // FUN_00176A60: TOC 2582..2855
constexpr uint32_t kTocFloor = 19614;     // floor sheet (garage_render.md 10.2): image @448, CLUT @65984
constexpr size_t kFloorImage = 448, kFloorClut = 65984;

// Sub-part flags of the shell parts that the mirror pass takes from LOD0 (audit 11.2).
constexpr uint32_t kSubFlagLodZero = 0x100013;
constexpr uint32_t kTocLampFx = 18;
constexpr uint32_t kTocMuffler = 2871;
constexpr uint32_t kTocMufflerRoom = 0xB28 + 6;   // room 6 (TOC 2862) as muffler env layer A

modelxf::Mat4 view_projection(const Garage3D::View& v, bool mirror) {
    modelxf::Mat4 p{};
    p.m[0][0] = v.fx;
    p.m[1][1] = v.fy;
    p.m[2][0] = modelxf::kCentreGs + v.shift;
    p.m[2][1] = modelxf::kCentreGs;
    p.m[2][2] = mirror ? modelxf::kZsMirror : modelxf::kZsUpright;
    p.m[2][3] = 1.0f;
    p.m[3][2] = mirror ? modelxf::kZoMirror : modelxf::kZoUpright;
    return p;
}

bool views_equal(const Garage3D::View& a, const Garage3D::View& b) {
    return std::memcmp(a.view.m, b.view.m, sizeof(a.view.m)) == 0 && a.fx == b.fx && a.fy == b.fy && a.shift == b.shift && a.head == b.head && a.side == b.side;
}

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
// finds the mesh by id and an absent id is skipped. Slots 0xC, 0xD and 0xE (meshes 1..3) are lamps, drawn by the race view.
// Mesh numbers of a package in this order; only meshes present in the package are returned.
std::vector<uint32_t> mesh_order(const ModelGpu& g, const carparts::Look& k) {
    constexpr int kNone = -1;
    const int slots[] = {0,
                         k.s6 != 0 ? 0x34 : kNone,
                         8,
                         14,
                         7,
                         0x37,
                         0x38,
                         k.s10 != 0 ? 0x33 : kNone,
                         k.s9 != 0 ? k.s9 + 3 : kNone,
                         k.mud_flap != 0 ? 10 : kNone,
                         12,
                         11,
                         13,
                         k.has_stickers() ? 9 : kNone,
                         static_cast<int>(carparts::kWingMesh),
                         k.wing == 0 ? 0x11 : kNone,
                         0x39};
    std::vector<uint32_t> out;
    for (const int m : slots) {
        if (m == kNone) continue;
        const uint32_t mesh = static_cast<uint32_t>(m);
        if (std::any_of(g.subs().begin(), g.subs().end(), [&](const ModelGpu::SubDraw& d) { return d.mesh == mesh; })) out.push_back(mesh);
    }
    return out;
}

// The package `raw` with its texture chunk `chunk` as the bank. These banks are TIM2 files of format 1 (128-byte alignment: the first
// picture is at +0x80) and the bank parser reads the format 0 layout (picture at +0x10), so the header is closed up.
// `palette`: the brake picture carries 5 palettes of 256 colours, one per colour of the caliper.
bool texture_chunk(const std::vector<uint8_t>& raw, uint32_t chunk, uint32_t palette, modelpkg::TextureBank& out, std::string& err) {
    if (raw.size() < 8 + 4 * (chunk + 1) || le32(raw, 0) <= chunk) {
        err = "no texture chunk";
        return false;
    }
    std::vector<uint8_t> d = raw;
    const uint32_t off = le32(raw, 4 + 4 * chunk);
    d[0] = 2; d[1] = d[2] = d[3] = 0;                                              // two chunks: model + texture bank
    for (int k = 0; k < 4; ++k) d[8 + k] = static_cast<uint8_t>(off >> (8 * k));   // offs[1]
    if (d.size() > off + 0x80 && std::memcmp(d.data() + off, "TIM2", 4) == 0 && d[off + 5] == 1) {
        d[off + 5] = 0;
        d.erase(d.begin() + off + 0x10, d.begin() + off + 0x80);
        // The decoder takes one palette of 256 colours, the last one of the picture.
        const size_t ph = off + 0x10;
        if (le32(d, ph + 4) == 5120 && d[ph + 14] == 0 && d[ph + 15] == 5) {
            d[ph + 4] = 0x00; d[ph + 5] = 0x04; d[ph + 6] = d[ph + 7] = 0;   // clut_size 1024
            d[ph + 14] = 0x00; d[ph + 15] = 0x01;                              // 256 colours
            const size_t end = ph + le32(d, ph);
            if (palette < 4 && end <= d.size()) std::memcpy(&d[end - 1024], &d[end - 1024 * (5 - palette)], 1024);
        }
    }
    modelpkg::Package p;
    if (!modelpkg::parse_package(d, p, err)) return false;
    out = std::move(p.textures);
    return true;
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

// Everything of one car that is read from the disc and worked out on the CPU (read_car may run on another thread).
struct CarFiles {
    carsetup::CarSetup setup;
    carparts::Look look;
    cardb::CarTocIds ids;
    modelpkg::Package lod[2], shared;
    modelpkg::Package race_textures;   // the pictures of LOD2 (half size), without meshes
    modelpkg::Package far;             // LOD4
    float y_offset = 0.0f;
    bool has_wing = false;
    float wing_x = 0.0f, wing_y = 0.0f;
    bool exhaust[4] = {};
    float exhaust_local[4][3] = {};
    std::vector<Garage3D::LampPoint> lamp_points;
    int head_kind = 0;              // the headlight glow (record +0x3D .. +0x3F)
    bool side_lamps = false;
    int head_w = 0, head_h = 0;
    std::vector<uint8_t> head_px;
    Garage3D::Hinge hinge[2];
    struct Wheel {
        modelpkg::Package tyre, rim, parts, parts_r;
    };
    Wheel wheel[2];
};

std::shared_ptr<CarFiles> Garage3D::read_car(const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save, std::string& err) {
    auto out = std::make_shared<CarFiles>();
    CarFiles& c = *out;
    const uint32_t car_id = static_cast<uint32_t>(static_cast<uint16_t>(save.car_model()));
    c.look = carparts::look_of(save);
    uint16_t model_id = 0;
    if (!cardb::model_id_of_car(game, car_id, c.look.wide_body ? 1 : 0, model_id, err)) return nullptr;
    c.ids = cardb::toc_ids_of_model(model_id);
    log_info("garage3d: car %u, model %u, LOD0 TOC %u, LOD1 TOC %u, shared TOC %u", car_id, c.ids.model_id, c.ids.lod[0], c.ids.lod[1], c.ids.shared);
    if (!carsetup::load_car_setup(game, car_id, save, c.setup, err)) return nullptr;

    // Headlights: mesh and picture 0..3 by the level of the HEAD LIGHT part, one of 4 palettes by its colour (record +0x3D, +0x3E).
    {
        const uint8_t* rec = save.usable() ? save.car_record() : nullptr;
        c.head_kind = rec ? std::min<int>(rec[0x3D], 3) : 0;
        c.side_lamps = rec && rec[0x3F] == 1;
        const size_t kind = static_cast<size_t>(c.head_kind), bank = rec && rec[0x3D] ? (rec[0x3E] + 1u) & 3u : 0u;   // bank 0 = the lamps of the maker (FUN_003617C0)
        modelpkg::Package fx;
        std::vector<uint8_t> raw;
        std::string e2;
        if (!read_package(toc, game, kTocLampFx, fx, &raw, e2)) log_info("garage3d: headlight picture: %s", e2.c_str());
        else if (kind < fx.textures.blocks.size() && fx.chunks.size() > 1) {
            const modelpkg::TexBlock& b = fx.textures.blocks[kind];
            const size_t at = fx.chunks[1].offset + b.offset, n = static_cast<size_t>(b.width) * b.height, pal = at + b.total - b.clut_size + 1024 * bank;
            if (n != 0 && b.clut_size >= 1024 * (bank + 1) && b.img_size == n && at + b.total <= raw.size()) {
                c.head_w = b.width;
                c.head_h = b.height;
                c.head_px.resize(4 * n);
                for (size_t i = 0; i < n; ++i) {
                    const uint32_t v = raw[at + b.hdr_size + i];
                    std::memcpy(&c.head_px[4 * i], &raw[pal + 4 * ((v & 0xE7u) | (v & 8u) << 1 | (v & 16u) >> 1)], 4);
                }
            }
        }
    }

    std::vector<uint8_t> lod_raw[2], shared_raw;
    for (int i = 0; i < 2; ++i) {
        if (!read_package(toc, game, c.ids.lod[i], c.lod[i], &lod_raw[i], err)) return nullptr;
        carparts::add_wing(c.lod[i], lod_raw[i], c.look);
        if (!carparts::set_mud_flaps(game, c.lod[i], c.look, err)) return nullptr;
    }
    if (!read_package(toc, game, c.ids.lod[2], c.race_textures, nullptr, err)) return nullptr;
    c.race_textures.model.meshes.clear();
    if (!read_package(toc, game, c.ids.lod[4], c.far, nullptr, err)) return nullptr;
    if (!read_package(toc, game, c.ids.shared, c.shared, &shared_raw, err)) return nullptr;
    carparts::add_exhaust(c.shared, c.look);
    if (!carparts::fill_pictures(toc, game, c.lod[0], c.look, err, 0)) return nullptr;
    if (!carparts::fill_pictures(toc, game, c.lod[1], c.look, err, 1)) return nullptr;
    // Rear licence plate (FUN_0017A720): the game rewrites car bank 0 block 2 every frame from the disc and the car record;
    // those inputs do not change, so the picture is composed once here.
    if (c.shared.textures.blocks.size() > 2) {
        if (!plate::compose(toc, game, save, c.shared.textures.blocks[2], err)) return nullptr;
    } else {
        log_info("garage3d: WARNING car bank 0 has no block 2: no licence plate");
    }

    // Body Y offset (FUN_0017AD80): minus the mean of the y translations (mesh +0x24) of the four hub-node meshes 2..5 of
    // the shared package; added to every vertex of the body packages.
    {
        float sum = 0.0f;
        int n = 0;
        for (const modelpkg::Mesh& m : c.shared.model.meshes) {
            const size_t o = m.offset + 0x24;
            if (m.index >= 2 && m.index <= 5 && o + 4 <= shared_raw.size()) {
                sum += f32(shared_raw, o);
                ++n;
            }
        }
        if (n == 4) c.y_offset = -sum / 4.0f;
        // Exhaust pipes (FUN_0017A308): four nodes of the shared package.
        const uint32_t pipe0 = c.look.exhaust_node();
        for (const auto& m : c.shared.model.meshes) {
            if (m.index < pipe0 || m.index > pipe0 + 3 || m.offset + 0x2C > shared_raw.size()) continue;
            const uint32_t k = m.index - pipe0;
            c.exhaust[k] = true;
            for (int i = 0; i < 3; ++i) c.exhaust_local[k][i] = f32(shared_raw, m.offset + 0x20 + 4 * i);
            c.exhaust_local[k][1] += c.y_offset;
        }
        for (const auto& m : c.shared.model.meshes) {
            const uint32_t k = m.index;
            const char kind = k == 77 || k == 78 ? 'h' : k >= 85 && k <= 88 ? 't' : k >= 91 && k <= 94 ? 'b' : '\0';
            if (!kind || m.has_geometry || m.offset + 0x2C > shared_raw.size()) continue;
            LampPoint p;
            p.kind = kind;
            for (int i = 0; i < 3; ++i) p.pos[i] = f32(shared_raw, m.offset + 0x20 + 4 * i);
            p.pos[1] += c.y_offset;
            c.lamp_points.push_back(p);
        }
        // Meshes 0x37 and 0x38 (retractable headlights, the rear flap of car 219) turn about the nodes 0x35 and 0x36.
        for (const modelpkg::Mesh& m : c.lod[0].model.meshes) {
            if ((m.index != 0x35 && m.index != 0x36) || m.offset + 0x40 > lod_raw[0].size()) continue;
            Garage3D::Hinge& h = c.hinge[m.index - 0x35];
            h.valid = true;
            for (int i = 0; i < 3; ++i) h.pos[i] = f32(lod_raw[0], m.offset + 0x20 + 4 * i), h.rot[i] = f32(lod_raw[0], m.offset + 0x30 + 4 * i);
            h.pos[1] += c.y_offset;
        }
        // The camera of the GT wing pages looks at the mounting point of the blade (header +0x20 of mesh base + 4).
        if (c.look.wing != 0) {
            const uint32_t mount = (c.look.wing - 1u) / 24 * 5 + 0x1E + 4;
            for (const modelpkg::Mesh& m : c.lod[0].model.meshes) {
                if (m.index != mount || m.offset + 0x30 > lod_raw[0].size()) continue;
                c.has_wing = true;
                std::memcpy(&c.wing_x, &lod_raw[0][m.offset + 0x20], sizeof c.wing_x);
                std::memcpy(&c.wing_y, &lod_raw[0][m.offset + 0x24], sizeof c.wing_y);
                c.wing_y += c.y_offset;
                break;
            }
        }
    }

    // Wheels: the rim and tyre meshes are rewritten for the size of the tyre.
    std::vector<uint8_t> parts_raw;
    modelpkg::Package parts, parts_r;
    if (!read_package(toc, game, kTocParts, parts, &parts_raw, err)) return nullptr;
    std::string e;
    // Chunk 1 of 2576 is a second model chunk (audit 12.3): the package again with chunk 1 as its only (model) chunk.
    if (parts.chunks.size() > 1) {
        std::vector<uint8_t> d = parts_raw;
        const uint32_t off1 = le32(d, 8);
        for (int k = 0; k < 4; ++k) d[4 + k] = static_cast<uint8_t>(off1 >> (8 * k));   // offs[0] = offs[1]
        d[0] = 1; d[1] = d[2] = d[3] = 0;                                              // one chunk
        if (!modelpkg::parse_package(d, parts_r, e)) log_info("garage3d: 2576 chunk 1: %s", e.c_str());
    }
    for (int ax = 0; ax < 2; ++ax) {
        const carsetup::CarSetup::WheelKind& kind = c.setup.kind[ax];
        const carsetup::TyreParams& P = ax == 0 ? c.setup.front : c.setup.rear;
        CarFiles::Wheel& w = c.wheel[ax];
        if (kind.rim_id > kRimIdMax || kind.tyre_id > kTyreIdMax) {
            err = "rim or tyre id outside the range";
            return nullptr;
        }
        std::vector<uint8_t> tyre_raw, rim_raw;
        if (!read_package(toc, game, kTocTyreBase + kind.tyre_id, w.tyre, &tyre_raw, err) || !read_package(toc, game, kTocRimBase + kind.rim_id, w.rim, &rim_raw, err)) return nullptr;
        if (!texture_chunk(tyre_raw, kind.pattern + 1u, 0, w.tyre.textures, e)) log_info("garage3d: tyre picture: %s", e.c_str());
        if (!texture_chunk(rim_raw, 1, 0, w.rim.textures, e)) log_info("garage3d: rim picture: %s", e.c_str());
        // The chunk of the sidewall holds one picture: the game sets the block number of all sub-parts to 0 (FUN_00177280).
        for (modelpkg::Mesh& m : w.tyre.model.meshes)
            for (modelpkg::SubPart& sp : m.subs)
                if (sp.header.size() > 0x47) sp.header[0x46] = sp.header[0x47] = 0;
        tyre::rewrite_tyre_mesh(w.tyre, kind.pattern * 2u, P, 0);
        tyre::rewrite_tyre_mesh(w.tyre, kind.pattern * 2u + 1u, P, 1);
        tyre::rewrite_tyre_mesh(w.tyre, 8, P, 0);
        tyre::rewrite_rim(w.rim, P);
        w.parts = parts;
        w.parts_r = parts_r;
        if (!texture_chunk(parts_raw, 2, c.setup.part[ax].pb[1], w.parts.textures, e)) log_info("garage3d: brake picture: %s", e.c_str());
        w.parts_r.textures = w.parts.textures;
    }
    return out;
}

bool Garage3D::use_car(Renderer& r, const CarFiles& c, std::string& err) {
    release_car(r);
    setup_ = c.setup;
    look_ = c.look;
    model_id_ = c.ids.model_id;
    night_plate_ = false;
    for (int k = 0; k < 4; ++k) {
        exhaust_[k] = c.exhaust[k];
        for (int i = 0; i < 3; ++i) exhaust_local_[k][i] = c.exhaust_local[k][i];
    }
    has_wing_ = c.has_wing;
    wing_x_ = c.wing_x;
    wing_y_ = c.wing_y;
    lamp_points_ = c.lamp_points;
    head_kind_ = c.head_kind;
    side_lamps_ = c.side_lamps;
    if (std::string e; !c.head_px.empty() && !r.create_texture(c.head_w, c.head_h, c.head_px.data(), lamp_pics_[kPicHead], e))
        log_info("garage3d: headlight picture: %s", e.c_str());
    for (int i = 0; i < 2; ++i) hinge_[i] = c.hinge[i];
    const carmat::PaintTable paint = carmat::PaintTable::from_setup(setup_);
    carmat::Runtime rt;
    rt.body = true;
    carmat::Runtime rt_mirror_lod = rt;
    rt_mirror_lod.mirror_lod_alpha = true;
    carmat::Runtime rt_shared;
    rt_shared.shared = true;
    if (!lod0_.build(r, c.lod[0], c.y_offset, paint, rt, err) || !lod1_.build(r, c.lod[1], c.y_offset, paint, rt_mirror_lod, err) ||
        !lod1r_.build(r, c.lod[1], c.y_offset, paint, rt, err) || !shared_.build(r, c.shared, c.y_offset, paint, rt_shared, err) ||
        !race_textures_.build(r, c.race_textures, 0.0f, paint, rt, err) || !lod4_.build(r, c.far, c.y_offset, paint, rt, err)) {
        return false;
    }
    banks_.bank[0] = &shared_;
    banks_.bank[1] = &lod0_;
    banks_.bank[2] = &lod1_;
    race_banks_ = banks_;
    race_banks_.bank[2] = &race_textures_;
    raw_picture(r, c.lod[0], 3, lamp_pics_[kPicLens]);

    for (int ax = 0; ax < 2; ++ax) {
        // Wheels carry the paints of the wheel record in slots 1 and 2.
        const carsetup::CarSetup::WheelKind& kind = setup_.kind[ax];
        carmat::PaintTable rim_paint, tyre_paint;
        for (int k = 0; k < 2; ++k) {
            rim_paint.bit[k] = tyre_paint.bit[k] = 1u << k;
            rim_paint.rec[k] = kind.rim[k];
            tyre_paint.rec[k] = kind.tyre[k];
        }
        const CarFiles::Wheel& w = c.wheel[ax];
        auto ws = std::make_unique<WheelSet>();
        if (!ws->tyre.build(r, w.tyre, 0.0f, tyre_paint, carmat::Runtime{}, err) || !ws->rim.build(r, w.rim, 0.0f, rim_paint, carmat::Runtime{}, err) ||
            !ws->parts.build(r, w.parts, 0.0f, rim_paint, carmat::Runtime{}, err)) {
            return false;
        }
        std::string e;
        if (!w.parts_r.model.meshes.empty() && !ws->parts_r.build(r, w.parts_r, 0.0f, rim_paint, carmat::Runtime{}, e))
            log_info("garage3d: 2576 chunk 1 build: %s", e.c_str());
        wheels_[ax] = std::move(ws);
    }
    built_yaw_ = -1e9;
    car_ready_ = true;
    return true;
}

void Garage3D::repaint(const carmat::PaintTable& paint) {
    if (!car_ready_) return;
    lod0_.repaint(paint, true);
    lod1_.repaint(paint, true);
    lod1r_.repaint(paint, true);
    shared_.repaint(paint, false);
    lod4_.repaint(paint, true);
    built_yaw_ = -1e9;
}

bool Garage3D::set_stickers(Renderer& r, const BuildToc& toc, const IFileSource& game, const uint8_t sticker[16],
                            std::string& err) {
    if (!car_ready_) return false;
    std::memcpy(look_.sticker, sticker, sizeof(look_.sticker));
    if (look_.has_stickers() && lod0_.block_count() > 5) {
        int w = 0, h = 0;
        std::vector<uint8_t> rgba, alpha_raw;
        if (!carparts::compose_stickers(toc, game, look_.sticker, w, h, rgba, alpha_raw, err)) return false;
        if (!lod0_.set_block_texture(r, 5, w, h, rgba.data(), err)) return false;
    }
    built_yaw_ = -1e9;
    return true;
}

void Garage3D::set_night_plate(Renderer& r, const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save, bool night) {
    if (!car_ready_ || night_plate_ == night || !save.usable()) return;
    const uint8_t type = save.car_u8(0xBC);
    if (type != 5 && type != 6) return;
    modelpkg::TexBlock b;
    std::string err;
    if (plate::compose(toc, game, save, b, err, night) && b.has_pixels && shared_.set_block_texture(r, 2, b.width, b.height, b.rgba.data(), err)) night_plate_ = night;
    else log_info("garage3d: licence plate: %s", err.c_str());
}

// A picture with the alpha of the disc (128 = 1.0) instead of the scaled one.
void Garage3D::raw_picture(Renderer& r, const modelpkg::Package& p, size_t block, GpuTexture& out) {
    if (block >= p.textures.blocks.size()) return;
    const modelpkg::TexBlock& b = p.textures.blocks[block];
    if (!b.has_pixels || b.alpha_raw.size() * 4 != b.rgba.size()) return;
    std::vector<uint8_t> px = b.rgba;
    for (size_t i = 0; i < b.alpha_raw.size(); ++i) px[4 * i + 3] = b.alpha_raw[i];
    std::string e;
    if (!r.create_texture(b.width, b.height, px.data(), out, e)) log_info("garage3d: lamp picture: %s", e.c_str());
}

bool Garage3D::load(Renderer& r, const IFileSource& game, const saveio::SaveData& save, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    const std::shared_ptr<CarFiles> car = read_car(toc, game, save, err);
    if (!car || !use_car(r, *car, err)) return false;

    // Lamp effects (FUN_00182BE0, FUN_001833C4); the car also works without them.
    {
        modelpkg::Package fx;
        std::string e;
        std::vector<uint8_t> raw;
        if (!read_package(toc, game, kTocLampFx, fx, &raw, e) || !lamp_fx_.build(r, fx, 0.0f, carmat::PaintTable{}, carmat::Runtime{}, e))
            log_info("garage3d: no lamp effects: %s", e.c_str());
        raw_picture(r, fx, 0, lamp_pics_[kPicGlow]);
        raw_picture(r, fx, 4, lamp_pics_[kPicPool]);
    }

    if (!use_room(r, toc, game, save.night() ? kRoomNight : kRoomDay, err)) return false;
    // Environment layer B: the Phong sphere map (FUN_001a22e0), 128 x 128 RGBA.
    {
        std::vector<uint8_t> px;
        if (!make_env_layer_b(game, px, err)) return false;
        if (!r.create_texture(kEnvBSize, kEnvBSize, px.data(), env_b_, err)) return false;
        r_ = &r;
        game_ = &game;
        env_has_view_ = env_muffler_ = false;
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
    loaded_ = true;
    return true;
}

void Garage3D::release_car(Renderer& r) {
    car_ready_ = false;
    pass_a_ = ModelPass{};
    pass_b_ = ModelPass{};
    lod0_.release(r);
    lod1_.release(r);
    lod1r_.release(r);
    race_textures_.release(r);
    lod4_.release(r);
    shared_.release(r);
    r.release_texture(lamp_pics_[kPicLens]);
    r.release_texture(lamp_pics_[kPicHead]);
    for (auto& w : wheels_) {
        if (!w) continue;
        w->parts.release(r);
        w->parts_r.release(r);
        w->tyre.release(r);
        w->rim.release(r);
        w.reset();
    }
}

void Garage3D::unload(Renderer& r) {
    loaded_ = false;
    env_built_ = false;
    room_ = 0;
    muffler_loaded_ = false;
    muffler_env_built_ = false;
    muffler_pass_ = ModelPass{};
    muffler_[0].release(r);
    muffler_[1].release(r);
    r.release_texture(muffler_env_a_);
    r.release_texture(muffler_env_);
    release_car(r);
    lamp_fx_.release(r);
    for (GpuTexture& t : lamp_pics_) r.release_texture(t);
    for (GpuTexture* t : {&t3_, &depth_, &e_mirror_, &e_real_, &env_a_, &env_b_, &floor_tex_}) r.release_texture(*t);
    r.release_buffer(quad_vb_);
    r.release_buffer(quad_ib_);
}

void Garage3D::append_body_mirror(ModelPass& pass, const ModelDrawSpec& spec) const {
    // Reflection pass (audit 11.2): LOD1 for the lit sub-meshes (meshes 0, 11, 13, 14, 15 except the 0x100013 shell parts),
    // LOD0 for the unlit alpha / glass ones (mesh 8, the 0x100013 parts), mesh 12 and the shadow are not drawn.
    for (uint32_t mesh : mesh_order(lod0_, look_)) {
        if (mesh == 12) continue;
        const std::vector<const ModelGpu::SubDraw*> near = mesh_subs(lod0_, mesh), far = mesh_subs(lod1_, mesh);
        // Parts that are put together from several meshes can differ in the number of sub-parts.
        const bool same = near.size() == far.size();
        for (size_t i = 0; i < near.size(); ++i) {
            const bool shell = (near[i]->mat.flags & 0xFFFFFFu) == kSubFlagLodZero;
            if (mesh == 8 || shell || far.empty()) lod0_.append(pass, spec, *near[i], banks_);
            else if (same) lod1_.append(pass, spec, *far[i], banks_);
        }
        if (same || mesh == 8) continue;
        for (const ModelGpu::SubDraw* s : far)
            if ((s->mat.flags & 0xFFFFFFu) != kSubFlagLodZero) lod1_.append(pass, spec, *s, banks_);
    }
    for (const ModelGpu::SubDraw* s : mesh_subs(shared_, carparts::kExhaustMesh)) shared_.append(pass, spec, *s, banks_);
}

void Garage3D::append_body_race(ModelPass& pass, const ModelDrawSpec& spec, float lights_up,
                                const std::function<void(uint32_t)>& after_mesh) const {
    bool plate = false;   // some special cars have no mesh 7 (licence plate), but the lamps that follow it
    for (uint32_t mesh : mesh_order(lod0_, look_)) {
        if (mesh == 7) plate = true;
        else if (!plate && mesh != 0 && mesh != 0x34 && mesh != 8 && mesh != 14) {
            plate = true;
            if (after_mesh) after_mesh(7);
        }
        ModelDrawSpec at = spec;
        if ((mesh == 0x37 || mesh == 0x38) && lights_up > 0.0f && hinge_[mesh - 0x37].valid) {
            // FUN_00181C00 slots 0xF and 0x10. FUN_00141870 turns the other way round than ry().
            const Hinge& h = hinge_[mesh - 0x37];
            const float k = static_cast<float>(kPi / 180.0);
            modelxf::Mat4 m = modelxf::identity(), back = modelxf::identity();
            for (int i = 0; i < 3; ++i) m.m[3][i] = -h.pos[i], back.m[3][i] = h.pos[i];
            for (const modelxf::Mat4& r : {modelxf::ry(h.rot[1] * k), modelxf::rx(-h.rot[0] * k), modelxf::rz(h.rot[2] * k * lights_up), modelxf::ry(-h.rot[1] * k),
                                           modelxf::rx(h.rot[0] * k), back})
                m = modelxf::mul(m, r);
            at.screen = modelxf::mul(m, spec.screen);
            at.mv = modelxf::mul(m, spec.mv);
            at.rot = modelxf::mul(m, spec.rot);
        }
        const std::vector<const ModelGpu::SubDraw*> far = mesh_subs(lod1r_, mesh);
        // The mesh of LOD1 with all its sub-parts: their number differs from LOD0 (badges of car 107, mesh 8).
        for (const ModelGpu::SubDraw* s : far) lod1r_.append(pass, at, *s, race_banks_);
        if (far.empty())
            for (const ModelGpu::SubDraw* s : mesh_subs(lod0_, mesh)) lod0_.append(pass, at, *s, banks_);
        if (after_mesh) after_mesh(mesh);
    }
    for (const ModelGpu::SubDraw* s : mesh_subs(shared_, carparts::kExhaustMesh)) shared_.append(pass, spec, *s, banks_);
}

void Garage3D::append_body_upright(ModelPass& pass, const ModelDrawSpec& spec, const std::function<void(uint32_t)>& after_mesh) const {
    for (uint32_t mesh : mesh_order(lod0_, look_)) {
        for (const ModelGpu::SubDraw* s : mesh_subs(lod0_, mesh)) lod0_.append(pass, spec, *s, banks_);
        if (after_mesh) after_mesh(mesh);
    }
    for (const ModelGpu::SubDraw* s : mesh_subs(shared_, carparts::kExhaustMesh)) shared_.append(pass, spec, *s, banks_);
}

void Garage3D::append_wheels(ModelPass& pass, double theta_deg, bool mirror, ModelCull cull, const GpuTexture* env,
                             const modelxf::Mat4* race_car, const modelxf::Mat4* race_view, const modelxf::Mat4* race_proj,
                             const float* wheel_spin, float race_steer, const float* wheel_susp,
                             const float* wheel_omega, const View* cam) const {
    const float theta = static_cast<float>(theta_deg * kPi / 180.0);
    const modelxf::Mat4 view = race_view ? *race_view : (cam ? cam->view : modelxf::view_matrix());
    const modelxf::Mat4 cam_proj = cam ? view_projection(*cam, mirror) : modelxf::identity();
    for (int w = 0; w < 4; ++w) {
        const carsetup::Wheel& wh = setup_.wheel[w];
        const WheelSet& ws = *wheels_[wh.front ? 1 : 0];
        const int side = wh.right ? 1 : 0;
        const float camber = static_cast<float>(wh.camber_deg * kPi / 180.0);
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
            modelxf::Mat4 up = modelxf::wheel_obj(theta, hub, camber, toe_sin, toe_cos, flip, sp);
            if (race_car) up = modelxf::mul(up, *race_car);
            const modelxf::Mat4 obj = mirror ? modelxf::mirror_of(up) : up;
            ModelDrawSpec s;
            s.screen = race_car ? modelxf::mul(modelxf::mul(obj, view), *race_proj)
                     : cam      ? modelxf::mul(modelxf::mul(obj, view), cam_proj)
                                : modelxf::screen_matrix(obj, mirror);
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
            // Race main view: the coarse tyre (mesh 8) with the flipped object matrix for the right wheels (race_start.md 25.3).
            TextureBanks tb;
            tb.bank[0] = tb.bank[1] = tb.bank[2] = &ws.tyre;
            for (const ModelGpu::SubDraw* s : mesh_subs(ws.tyre, 8)) ws.tyre.append(pass, rim_spec, *s, tb);
        } else {
            // GARAGE: the full tyre, one mesh per side.
            TextureBanks tb;
            tb.bank[0] = tb.bank[1] = tb.bank[2] = &ws.tyre;
            const uint32_t mesh = setup_.kind[wh.front ? 1 : 0].pattern * 2u + static_cast<uint32_t>(side);
            for (const ModelGpu::SubDraw* s : mesh_subs(ws.tyre, mesh)) ws.tyre.append(pass, tyre_spec, *s, tb);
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

namespace {
void lamp_draw(ModelDraw& d, const GpuTexture& pic, float level);
}

void Garage3D::build_passes(double yaw_deg, bool car, const View* cam) {
    const float theta = static_cast<float>(yaw_deg * kPi / 180.0);
    const modelxf::Mat4 view = cam ? cam->view : modelxf::view_matrix();
    const modelxf::Mat4 proj_m = cam ? view_projection(*cam, true) : modelxf::identity();
    const modelxf::Mat4 proj_u = cam ? view_projection(*cam, false) : modelxf::identity();
    const modelxf::Mat4 rot = modelxf::ry(theta);
    const modelxf::Mat4 obj_up = modelxf::body_obj(theta, setup_.body_y, static_cast<float>(setup_.body_pitch_deg * kPi / 180.0));
    const modelxf::Mat4 obj_mirror = modelxf::mirror_of(obj_up);

    // Pass A: mirrored car (G7), then the floor sprite (G9).
    pass_a_.color = &t3_;
    pass_a_.depth = &depth_;
    pass_a_.clear_color = false;
    pass_a_.clear_depth = true;
    pass_a_.draws.clear();
    {
        ModelDrawSpec m;
        m.mv = modelxf::mul(obj_mirror, view);
        m.screen = cam ? modelxf::mul(m.mv, proj_m) : modelxf::screen_matrix(obj_mirror, true);
        m.rot = obj_up;
        m.cull = ModelCull::kFront;   // opposite winding (audit 11.7)
        m.env_tex = &e_mirror_;
        if (car) {
            append_body_mirror(pass_a_, m);
            append_wheels(pass_a_, yaw_deg, true, ModelCull::kFront, &e_mirror_, nullptr, nullptr, nullptr, nullptr, 0.0f, nullptr, nullptr, cam);
        }
        floor_quad(pass_a_);
    }

    // Pass B: shadow (G11), upright car (G12).
    pass_b_.color = &t3_;
    pass_b_.depth = &depth_;
    pass_b_.clear_color = false;
    pass_b_.clear_depth = false;
    pass_b_.draws.clear();
    if (car) {
        ModelDrawSpec sh;
        const modelxf::Mat4 obj_shadow = modelxf::shadow_obj(theta);
        sh.mv = modelxf::mul(obj_shadow, view);
        sh.screen = cam ? modelxf::mul(sh.mv, proj_u) : modelxf::screen_matrix(obj_shadow, false);
        sh.rot = rot;
        sh.cull = ModelCull::kBack;
        sh.force_shadow = true;
        sh.env = false;
        for (const ModelGpu::SubDraw* s : mesh_subs(shared_, 0)) shared_.append(pass_b_, sh, *s, banks_);

        ModelDrawSpec u;
        u.mv = modelxf::mul(obj_up, view);
        u.screen = cam ? modelxf::mul(u.mv, proj_u) : modelxf::screen_matrix(obj_up, false);
        u.rot = obj_up;
        u.cull = ModelCull::kBack;
        u.env_tex = &e_real_;
        const std::function<void(uint32_t)> lamps = [&](uint32_t mesh) {
            const auto lit = [&](const ModelGpu& from, uint32_t lens) {
                for (const ModelGpu::SubDraw* s : mesh_subs(from, lens)) {
                    if (&from == &lod0_ && (s->mat.flags & 0xFFu) == 0x50) continue;
                    const size_t first = pass_b_.draws.size();
                    from.append(pass_b_, u, *s, banks_);
                    for (size_t i = first; i < pass_b_.draws.size(); ++i) lamp_draw(pass_b_.draws[i], lamp_pics_[kPicLens], 1.0f);
                }
            };
            if (cam && cam->side && mesh == 7) {
                lit(lod0_, 2);
                lit(lod0_, 3);
            }
            if (cam && cam->head && mesh == 11) lit(shared_, 76);
        };
        append_body_upright(pass_b_, u, lamps);
        append_wheels(pass_b_, yaw_deg, false, ModelCull::kBack, &e_real_, nullptr, nullptr, nullptr, nullptr, 0.0f, nullptr, nullptr, cam);
        if (cam && cam->head) {
            RaceView v;
            v.car = obj_up;
            v.view = view;
            v.fx = cam->fx;
            v.fy = cam->fy;
            v.lamps.head = 1.0f;
            append_lamp_glows(pass_b_, v, proj_u);
        }
    }
    built_yaw_ = yaw_deg;
    built_has_view_ = (cam != nullptr);
    if (cam) built_view_ = *cam;
    else built_view_ = View{};
}

bool Garage3D::use_room(Renderer& r, const BuildToc& toc, const IFileSource& game, int room_id, std::string& err) {
    if (room_id == room_) return true;
    // Environment layer A: the room picture (TOC 0xB28 + room), 256 x 256 PSMT8 + CLUT.
    modelpkg::Package room;
    if (!read_package(toc, game, cardb::room_toc(room_id), room, nullptr, err)) return false;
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
    GpuTexture t;
    if (!r.create_texture(tb.width, tb.height, px.data(), t, err)) return false;
    if (room_ != 0) r.release_texture(env_a_);
    env_a_ = t;
    room_ = room_id;
    room_gain_ = room_id == kRoomShop ? 0.5f : 1.0f;   // third column of 0x3CAAC0
    env_built_ = false;
    return true;
}

void Garage3D::build_env(GsBatch& gs, const GpuTexture& target, bool flip_a) {
    // G5 / G6 (and G8 / G10): clear E, add layer A (v flipped when flip_a) and layer B x 2 (flipped when not flip_a).
    gs.clear_target(target, 0, 0, 0, 0);
    env_quad(gs, target, env_a_, flip_a, 128.0f * room_gain_);
    env_quad(gs, target, env_b_, !flip_a, 255.0f * room_gain_);
}

void Garage3D::env_for_view(const View* view, bool muffler) {
    if (!r_ || muffler == env_muffler_ && (view != nullptr) == env_has_view_ && (!view || std::memcmp(env_view_.m, view->view.m, sizeof env_view_.m) == 0)) return;
    std::vector<uint8_t> px;
    std::string err;
    if (!make_env_layer_b(*game_, px, err, view ? &view->view : nullptr, muffler)) return;
    r_->release_texture(env_b_);
    r_->create_texture(kEnvBSize, kEnvBSize, px.data(), env_b_, err);
    env_has_view_ = view != nullptr;
    env_muffler_ = muffler;
    if (view) env_view_ = view->view;
    env_built_ = muffler_env_built_ = false;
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
        // From the level ground to the body frame, see race_draws.
        const float x = wh.hub[0], y = wh.hub[1] - setup_.body_y - radius;
        const modelxf::Mat4 rake = modelxf::rz(static_cast<float>(-setup_.body_pitch_deg * kPi / 180.0));
        out[0] = x * rake.m[0][0] + y * rake.m[1][0];
        out[1] = x * rake.m[0][1] + y * rake.m[1][1];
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

// Glows of the lamps (FUN_00182BE0, FUN_00180420): pictures that face the camera, half a metre in front of the lamp. They shrink as the lamp
// turns away and grow with the distance.
void Garage3D::append_lamp_glows(ModelPass& pass, const RaceView& v, const modelxf::Mat4& proj) const {
    float eye[3];
    view_eye(v.view, eye);
    float ahead = 0.0f;   // cosine between the car and the view
    for (int i = 0; i < 3; ++i) ahead += v.car.m[0][i] * v.view.m[i][2];
    for (const LampPoint& p : lamp_points_) {
        // Car object +0x474: 0.5 by day, 0.6 at night, for the tail (+0x484) and the brake lamps (+0x488).
        const float level = p.kind == 'h' ? v.lamps.head : (p.kind == 't' ? v.lamps.tail : v.lamps.brake) * (v.lamps.night ? 0.6f : 0.5f);
        const float face = p.kind == 'h' ? -ahead * ahead * ahead : ahead;
        const GpuTexture& pic = lamp_pics_[p.kind == 'h' ? kPicHead : kPicGlow];
        if (!pic.tex || level <= 0.0f || face <= 0.0f) continue;
        float at[3], to[3], len = 0.0f, depth = v.view.m[3][2], down = v.view.m[3][1];
        for (int i = 0; i < 3; ++i) {
            at[i] = p.pos[0] * v.car.m[0][i] + p.pos[1] * v.car.m[1][i] + p.pos[2] * v.car.m[2][i] + v.car.m[3][i];
            to[i] = eye[i] - at[i];
            len += to[i] * to[i];
            depth += at[i] * v.view.m[i][2];
            down += at[i] * v.view.m[i][1];
        }
        len = std::sqrt(len);
        if (len < 1.0f || depth < v.near) continue;
        const float size = face * std::max(1.0f, 0.96049f * v.width / v.fx * (1.0f + 10.0f * depth / v.draw));
        // FUN_001412A0 with the x axis of the view: the rays lean by the angle at which the lamp lies below the eye (the sign is SEEN, pe7).
        const float ray = std::sqrt(down * down + depth * depth), s = down / ray, c = depth / ray;
        modelxf::Mat4 obj = modelxf::identity();
        for (int i = 0; i < 3; ++i) {
            obj.m[0][i] = -v.view.m[i][2] * face;
            obj.m[1][i] = (v.view.m[i][0] * -c + v.view.m[i][1] * s) * size;
            obj.m[2][i] = (v.view.m[i][0] * s + v.view.m[i][1] * c) * size;
            obj.m[3][i] = at[i] + 0.5f * to[i] / len;
        }
        // Mesh 6 = tail and brake lamps; meshes 0..3 = levels of the headlights.
        // FUN_00182BE0 gives one model (0x199, a special rival) tail lamps of its own colour.
        const bool violet = model_id_ == 0x199;
        const float red[4] = {violet ? 0.2f : 0.5f, 0.0f, violet ? 1.0f : 0.0f, level}, white[4] = {0.5f, 0.5f, 0.5f, level};
        append_lamp_fx(pass, lamp_fx_, banks_, p.kind == 'h' ? static_cast<uint32_t>(head_kind_) : 6u, pic, obj, v.view, proj, p.kind == 'h' ? white : red);
    }
}

// FUN_00183F00 with the record {0, 0, 1, 3} at 0x3975D0: LOD4, mirrored at the plane of the road under the wheels, in view 3.
void Garage3D::race_reflection(const RaceView& v, std::vector<ModelDraw>& out) const {
    if (!loaded_ || !car_ready_ || !v.have_ground) return;
    float a[3], b[3];
    for (int i = 0; i < 3; ++i) {
        a[i] = v.ground[3][i] - v.ground[0][i];
        b[i] = v.ground[2][i] - v.ground[1][i];
    }
    float n[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len <= 0.0f) return;
    for (float& x : n) x /= len;
    const float at = n[0] * v.ground[0][0] + n[1] * v.ground[0][1] + n[2] * v.ground[0][2];
    modelxf::Mat4 mirror = modelxf::identity();
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) mirror.m[i][j] -= 2.0f * n[i] * n[j];
        mirror.m[3][i] = 2.0f * at * n[i];
    }
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;
    ModelDrawSpec u;
    u.mv = modelxf::mul(modelxf::mul(v.car, mirror), v.view);
    u.screen = modelxf::mul(u.mv, proj);
    u.rot = v.car;
    u.cull = ModelCull::kNone;
    u.env = false;
    ModelPass pass;
    for (const ModelGpu::SubDraw& s : lod4_.subs()) lod4_.append(pass, u, s, banks_);
    for (ModelDraw& d : pass.draws) {
        d.tex = nullptr;
        d.blend = ModelBlend::kOpaque;
        d.depth = ModelDepth::kWrite;
        d.ps = {};
        d.ps.flags[3] = 1.0f;   // one colour: black
        d.ps.fogc[3] = 1.0f;
        out.push_back(d);
    }
}

void Garage3D::race_draws(const RaceView& v, std::vector<ModelDraw>& out, std::vector<ModelDraw>* road) {
    if (!loaded_ || !car_ready_) return;
    modelxf::Mat4 proj{};
    proj.m[0][0] = v.fx;
    proj.m[1][1] = v.fy;
    proj.m[2][0] = modelxf::kCentreGs;
    proj.m[2][1] = modelxf::kCentreGs;
    proj.m[2][2] = 0.0f;
    proj.m[2][3] = 1.0f;
    proj.m[3][2] = v.near * 1048576.0f;   // 2^20: depth = trunc(16 * Zo / w) / 2^24 = near / w
    const modelxf::Mat4 view = v.view;
    // The race car matrix is the BODY matrix, with the rake of the car in it (the physics stands on the contact points of the axles).
    // The wheels and the shadow are placed on the level ground of the GARAGE, where the body is Rz(pitch) + (0, body_y, 0): undo both.
    modelxf::Mat4 drop = modelxf::identity();
    drop.m[3][1] = -setup_.body_y;
    const modelxf::Mat4 ground = modelxf::mul(modelxf::mul(drop, modelxf::rz(static_cast<float>(-setup_.body_pitch_deg * kPi / 180.0))), v.car);
    ModelPass pass;
    [&] {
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
        const float down[3] = {0.0f, -1.0f, 0.0f};
        const float sun[3] = {-race_light_.dir[0][0], -race_light_.dir[0][1], -race_light_.dir[0][2]};
        // The game draws the shadow with its near plane 1.1 times further out: the depth is as if the shadow were 10 % closer to the
        // camera, so a kerb or bump that rises above the plane does not hide it.
        modelxf::Mat4 near_proj = proj;
        near_proj.m[3][2] *= 1.1f;
        const auto shadow = [&](int layer, const float dir[3], float alpha) {
            const modelxf::Mat4 obj = shadow_matrix(v.car, g, dir);
            ModelDrawSpec sl = sh;
            sl.screen = modelxf::mul(modelxf::mul(obj, view), near_proj);
            sl.mv = modelxf::mul(obj, view);
            for (const ModelGpu::SubDraw* s : mesh_subs(shared_, static_cast<uint32_t>(layer))) {
                if (s->sub != 0) continue;   // the trace draws sub 0 of both meshes only
                const size_t first = pass.draws.size();
                shared_.append(pass, sl, *s, banks_);
                for (size_t i = first; i < pass.draws.size(); ++i) pass.draws[i].vs.mat[3] = alpha;
            }
        };
        shadow(0, down, v.shadow_alpha);
        if (!v.lamps.night) shadow(1, sun, v.shadow_alpha);
        for (const RaceView::LampShadow& l : v.lamp_shadows) shadow(1, l.dir, l.alpha);
        // FUN_001833C4: the light of the headlights, 20 m x 12 m x the reach of the lamps, 2 m ahead of the body origin and flat on the ground.
        if (v.lamps.pool && v.lamps.head > 0.0f && lamp_pics_[kPicPool].tex) {
            float eye[3];
            view_eye(view, eye);
            const float far = std::clamp(std::hypot(eye[0] - v.car.m[3][0], eye[1] - v.car.m[3][1], eye[2] - v.car.m[3][2]), 8.0f, 100.0f), t = (far - 8.0f) / 92.0f;
            modelxf::Mat4 pool_proj = proj;
            pool_proj.m[3][2] *= t * 1.0054348f + (1.0f - t) * 1.5f;
            modelxf::Mat4 local = modelxf::identity();
            const float reach = 0.7f + 0.1f * static_cast<float>(head_kind_);   // 0x3D42C0
            local.m[0][0] = 200.0f * reach;
            local.m[2][2] = 120.0f * reach;
            local.m[3][0] = 2.0f * 0.9987492f;
            const float grey[4] = {0.3f, 0.3f, 0.3f, 0.4f * v.lamps.head};
            append_lamp_fx(pass, lamp_fx_, banks_, 5u, lamp_pics_[kPicPool], modelxf::mul(local, shadow_matrix(v.car, g, down)), view, pool_proj, grey);
        }
        if (road) {
            road->insert(road->end(), pass.draws.begin(), pass.draws.end());
            pass.draws.clear();
        }

        ModelDrawSpec u;
        u.screen = modelxf::mul(modelxf::mul(v.car, view), proj);
        u.mv = modelxf::mul(v.car, view);
        u.rot = v.car;
        u.cull = ModelCull::kBack;
        u.race_light = &race_light_;
        u.env_tex = v.env ? v.env : &e_real_;
        // FUN_00181C00: the fade is linear in 1 / distance, the distance is the depth of the car.
        ModelDrawSpec::Window win{{v.window_rgb[0], v.window_rgb[1], v.window_rgb[2]}, v.window_refl, 1.0f};
        const float depth = u.mv.m[3][2];
        if (depth <= v.window_near) win.fade = 0.0f;
        else if (depth < v.window_far) win.fade = (1.0f / v.window_near - 1.0f / depth) / (1.0f / v.window_near - 1.0f / v.window_far);
        u.window = &win;
        // Tail-lamp lens decals (race_start.md 23): TOC 2479 mesh 90 (traced runs 1278 / 1279, vi09 0x851, additive 0x48), drawn by the game
        // between the tinted glass (mesh 11) and the black rear glass (mesh 13). Its sub header names bank 0 block 1, a TEX0-only reference;
        // the picture the oracle samples (PSMT8 128 x 128, TBP 12256) is block 3 of the LOD0 package.
        const std::function<void(uint32_t)> lamps = [&](uint32_t mesh) {
            if (mesh == 7) {
                // Slot 0x0C: the licence-plate lamp. Slots 0x0D and 0x0E: the side lamps, lit with the headlights by a part of the car.
                const struct { uint32_t mesh; float level; } small[] = {{1, v.lamps.tail}, {2, side_lamps_ && !v.lamps.no_side ? v.lamps.head : 0.0f}, {3, side_lamps_ && !v.lamps.no_side ? v.lamps.head : 0.0f}};
                for (const auto& lamp : small) {
                    if (lamp.level <= 0.0f) continue;
                    for (const ModelGpu::SubDraw* s : mesh_subs(lod0_, lamp.mesh)) {
                        const size_t first = pass.draws.size();
                        lod0_.append(pass, u, *s, banks_);
                        if ((s->mat.flags & 0xFFu) == 0x50) continue;   // a lit part of the same mesh (car 219)
                        for (size_t i = first; i < pass.draws.size(); ++i) lamp_draw(pass.draws[i], lamp_pics_[kPicLens], lamp.level);
                    }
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
        append_body_race(pass, u, v.lamps.head, lamps);
        append_wheels(pass, 0.0, false, ModelCull::kBack, v.env ? v.env : &e_real_, &ground, &view, &proj,
                      v.wheel_spin, v.steer_angle, v.wheel_susp, v.wheel_omega);
        append_lamp_glows(pass, v, proj);
    }();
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

void Garage3D::emit(GsBatch& gs, double yaw_deg, unsigned stages, const std::function<void()>& backdrop, bool show_car,
                    const View* view) {
    if (!loaded_) return;
    env_for_view(view);
    ensure_env(gs);
    const bool same_view = (view != nullptr) == built_has_view_ && (!view || views_equal(*view, built_view_));
    if (built_yaw_ != yaw_deg || show_car != built_car_ || !same_view || pass_a_.draws.empty()) {
        build_passes(yaw_deg, show_car && car_ready_, view);
    }
    built_car_ = show_car;

    // G0 / G1: colour (17, 16, 15, 128), depth 0. G2..G4: the 2D backdrop (the scene's draws, into T3).
    gs.clear_target(t3_, 17.0f / 255.0f, 16.0f / 255.0f, 15.0f / 255.0f, 128.0f / 255.0f);
    if ((stages & kStageBackdrop) && backdrop) backdrop();
    if (stages & kStageMirror) gs.add_model(pass_a_);
    if (stages & kStageUpright) gs.add_model(pass_b_);
}

float Garage3D::axle_x(bool front) const {
    if (!car_ready_) return 0.0f;
    for (const carsetup::Wheel& wh : setup_.wheel) {
        if ((wh.hub[0] > 0.0f) == front) return wh.hub[0];
    }
    return 0.0f;
}

bool Garage3D::wing_place(float& x, float& y) const {
    if (!car_ready_ || !has_wing_) return false;
    x = wing_x_;
    y = wing_y_;
    return true;
}

bool Garage3D::load_muffler(Renderer& r, const IFileSource& game, std::string& err) {
    if (muffler_loaded_) return true;
    BuildToc toc;
    if (!toc.load(game, err)) return false;

    // TOC 2871: container of 3 chunks (model class 0, model class 1, shared TIM2).
    std::vector<uint8_t> raw;
    modelpkg::Package p0, p1;
    if (!read_package(toc, game, kTocMuffler, p0, &raw, err)) return false;
    if (p0.chunks.size() < 3) {
        err = "muffler package has fewer than 3 chunks";
        return false;
    }
    std::vector<uint8_t> d1 = raw;
    const uint32_t off1 = le32(d1, 8);
    for (int k = 0; k < 4; ++k) d1[4 + k] = static_cast<uint8_t>(off1 >> (8 * k));
    d1[0] = 1;
    d1[1] = d1[2] = d1[3] = 0;
    if (!modelpkg::parse_package(d1, p1, err)) return false;

    std::string te;
    if (!texture_chunk(raw, 2, 0, p0.textures, te)) {
        err = "muffler texture: " + te;
        return false;
    }
    p1.textures = p0.textures;

    if (!muffler_[0].build(r, p0, 0.0f, carmat::PaintTable{}, carmat::Runtime{}, err) ||
        !muffler_[1].build(r, p1, 0.0f, carmat::PaintTable{}, carmat::Runtime{}, err)) {
        muffler_[0].release(r);
        muffler_[1].release(r);
        return false;
    }

    // Room 6 (TOC 2862) as env layer A, read the same way as room 2858.
    modelpkg::Package room;
    if (!read_package(toc, game, kTocMufflerRoom, room, nullptr, err)) {
        muffler_[0].release(r);
        muffler_[1].release(r);
        return false;
    }
    if (room.textures.blocks.empty() || !room.textures.blocks[0].has_pixels) {
        err = "muffler room package has no texture";
        muffler_[0].release(r);
        muffler_[1].release(r);
        return false;
    }
    const modelpkg::TexBlock& tb = room.textures.blocks[0];
    std::vector<uint8_t> px = tb.rgba;
    if (tb.alpha_raw.size() == static_cast<size_t>(tb.width) * tb.height) {
        for (size_t i = 0; i < tb.alpha_raw.size(); ++i) px[4 * i + 3] = tb.alpha_raw[i];
    }
    if (!r.create_texture(tb.width, tb.height, px.data(), muffler_env_a_, err) ||
        !r.create_render_target(256, 256, muffler_env_, err)) {
        muffler_[0].release(r);
        muffler_[1].release(r);
        r.release_texture(muffler_env_a_);
        r.release_texture(muffler_env_);
        return false;
    }
    muffler_env_built_ = false;
    muffler_loaded_ = true;
    return true;
}

void Garage3D::emit_muffler(GsBatch& gs, const View& view, int cls, int mesh, const std::function<void()>& backdrop) {
    if (!loaded_ || !muffler_loaded_) return;
    env_for_view(&view, true);
    if (!muffler_env_built_) {
        // Same construction as e_real_ (build_env, not flipped for A), with room 2862 as layer A.
        gs.clear_target(muffler_env_, 0, 0, 0, 0);
        env_quad(gs, muffler_env_, muffler_env_a_, false, 128.0f);
        env_quad(gs, muffler_env_, env_b_, true, 255.0f);
        muffler_env_built_ = true;
    }

    gs.clear_target(t3_, 17.0f / 255.0f, 16.0f / 255.0f, 15.0f / 255.0f, 128.0f / 255.0f);
    if (backdrop) backdrop();

    const ModelGpu& g = muffler_[cls != 0 ? 1 : 0];
    TextureBanks mb;
    mb.bank[0] = mb.bank[1] = mb.bank[2] = &g;
    ModelDrawSpec u;
    const modelxf::Mat4 obj = modelxf::identity();
    u.mv = modelxf::mul(obj, view.view);
    u.screen = modelxf::mul(u.mv, view_projection(view, false));
    u.rot = obj;
    u.cull = ModelCull::kBack;
    u.env_tex = &muffler_env_;

    muffler_pass_.color = &t3_;
    muffler_pass_.depth = &depth_;
    muffler_pass_.clear_color = false;
    muffler_pass_.clear_depth = true;
    muffler_pass_.draws.clear();
    for (const ModelGpu::SubDraw* s : mesh_subs(g, static_cast<uint32_t>(std::max(0, mesh)))) {
        ModelGpu::SubDraw d = *s;
        d.mat.env_dst_alpha = true;   // the metal reflects at full strength
        d.mat.qw56 = d.mat.disc_qw56;
        g.append(muffler_pass_, u, d, mb);
    }
    gs.add_model(muffler_pass_);
}

bool Garage3D::dump_xform(const std::string&, double, std::string& err) const {
    err = "dump-xform: not implemented yet";
    return false;
}

}  // namespace garage
