#include "formats/model_selftest.h"

#include <cstdio>
#include <vector>

#include "formats/car_db.h"
#include "formats/car_material.h"
#include "formats/car_setup.h"
#include "formats/model_pkg.h"
#include "formats/save_data.h"
#include "formats/toc.h"

namespace {

uint64_t fnv1a(const uint8_t* p, size_t n) {
    uint64_t h = 1469598103934665603ull;  // FNV-1a 64, as run_ui_check() in main.cpp
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

std::string hex64(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

std::string fnum(float f) {
    char b[32];
    std::snprintf(b, sizeof b, "%.9g", static_cast<double>(f));
    return b;
}

std::string farr(const float* v, int n) {
    std::string s = "[";
    for (int i = 0; i < n; ++i) s += (i ? "," : "") + fnum(v[i]);
    return s + "]";
}

std::string u8arr(const uint8_t* v, int n) {
    std::string s = "[";
    for (int i = 0; i < n; ++i) s += (i ? "," : "") + std::to_string(v[i]);
    return s + "]";
}

std::string i16arr(const int16_t* v, int n) {
    std::string s = "[";
    for (int i = 0; i < n; ++i) s += (i ? "," : "") + std::to_string(v[i]);
    return s + "]";
}

std::string layout_names(const modelpkg::Batch& b) {
    std::string s;
    for (const modelpkg::Slot& sl : b.slots) {
        if (!s.empty()) s += ",";
        s += std::string(modelpkg::unpack_name(sl.fmt)) + "@" + std::to_string(sl.addr);
    }
    return s;
}

std::string vertex_json(const modelpkg::Vertex& v) {
    std::string s = "{\"pos\":" + farr(v.pos, 3) + ",\"uv\":" + farr(v.uv, 2) + ",\"nrm\":" + farr(v.nrm, 3) +
                    ",\"nrm16\":" + i16arr(v.nrm16, 3) + ",\"flag\":" + u8arr(v.flag, 4) + ",\"posy_bits\":\"" +
                    hex64(v.pos_y_bits).substr(8) + "\"}";
    return s;
}

std::string batch_json(const modelpkg::Batch& b) {
    std::vector<uint32_t> tris;
    modelpkg::strip_to_list(b, tris);
    std::string idx_bytes;
    idx_bytes.reserve(tris.size() * 4);
    for (uint32_t t : tris) {
        for (int k = 0; k < 4; ++k) idx_bytes.push_back(static_cast<char>((t >> (8 * k)) & 0xFF));
    }
    const uint64_t tri_hash = fnv1a(reinterpret_cast<const uint8_t*>(idx_bytes.data()), idx_bytes.size());

    std::string s = "{";
    s += "\"n\":" + std::to_string(b.verts.size());
    s += ",\"count\":" + std::to_string(b.count);
    s += ",\"has_header\":" + std::string(b.has_header ? "true" : "false");
    s += ",\"winding\":" + std::to_string(b.winding);
    s += ",\"bmin\":" + farr(b.bmin, 4);
    s += ",\"bmax\":" + farr(b.bmax, 3);
    s += ",\"bmax_w\":" + std::to_string(b.bmax_w);
    s += ",\"layout\":\"" + layout_names(b) + "\"";
    s += ",\"layout_bits\":" + std::to_string(b.layout);
    s += ",\"strip_source\":\"" + std::string(b.flag_slot ? "flag_byte0" : "pos_y_lsb") + "\"";
    s += ",\"tris\":" + std::to_string(tris.size() / 3);
    s += ",\"tri_fnv\":\"" + hex64(tri_hash) + "\"";
    s += ",\"unknown_cmds\":" + std::to_string(b.unknown_cmds);
    s += ",\"mscal\":" + std::string(b.has_mscal ? "true" : "false");
    if (!b.verts.empty()) {
        s += ",\"first\":" + vertex_json(b.verts.front());
        s += ",\"last\":" + vertex_json(b.verts.back());
    }
    return s + "}";
}

std::string texblock_json(size_t index, const modelpkg::TexBlock& t) {
    std::string s = "{";
    s += "\"index\":" + std::to_string(index);
    s += ",\"offset\":" + std::to_string(t.offset);
    s += ",\"total\":" + std::to_string(t.total);
    s += ",\"clut_size\":" + std::to_string(t.clut_size);
    s += ",\"img_size\":" + std::to_string(t.img_size);
    s += ",\"hdr_size\":" + std::to_string(t.hdr_size);
    s += ",\"clut_colors\":" + std::to_string(t.clut_colors);
    s += ",\"w\":" + std::to_string(t.width);
    s += ",\"h\":" + std::to_string(t.height);
    s += ",\"psm\":" + std::to_string(t.psm);
    s += ",\"tex0\":\"" + hex64(t.tex0) + "\"";
    s += ",\"has_pixels\":" + std::string(t.has_pixels ? "true" : "false");
    if (t.has_pixels) {
        s += ",\"rgba_bytes\":" + std::to_string(t.rgba.size());
        s += ",\"rgba_fnv1a64\":\"" + hex64(fnv1a(t.rgba.data(), t.rgba.size())) + "\"";
    }
    return s + "}";
}

}  // namespace

bool model_selftest_json(const IFileSource& game, size_t toc_index, std::string& json, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, toc_index, data, err)) return false;
    modelpkg::Package pkg;
    if (!modelpkg::parse_package(data, pkg, err)) {
        err = "TOC " + std::to_string(toc_index) + ": " + err;
        return false;
    }

    const size_t total_meshes = pkg.model.meshes.size();
    size_t total_subs = 0, total_batches = 0, total_verts = 0, total_tris = 0;
    std::string meshes;
    for (size_t mi = 0; mi < pkg.model.meshes.size(); ++mi) {
        const modelpkg::Mesh& m = pkg.model.meshes[mi];
        std::string subs;
        size_t mesh_verts = 0;
        for (size_t si = 0; si < m.subs.size(); ++si) {
            const modelpkg::SubPart& sp = m.subs[si];
            ++total_subs;
            size_t sub_verts = 0, sub_tris = 0;
            float sbmin[4] = {0, 0, 0, 0}, sbmax[3] = {0, 0, 0};
            bool any_hdr = false;
            std::string batches;
            for (const modelpkg::Batch& b : sp.batches) {
                sub_verts += b.verts.size();
                std::vector<uint32_t> tris;
                modelpkg::strip_to_list(b, tris);
                sub_tris += tris.size() / 3;
                if (b.has_header) {
                    for (int k = 0; k < 3; ++k) {
                        sbmin[k] = any_hdr ? (b.bmin[k] < sbmin[k] ? b.bmin[k] : sbmin[k]) : b.bmin[k];
                        sbmax[k] = any_hdr ? (b.bmax[k] > sbmax[k] ? b.bmax[k] : sbmax[k]) : b.bmax[k];
                    }
                    any_hdr = true;
                }
                if (!batches.empty()) batches += ",";
                batches += batch_json(b);
            }
            total_batches += sp.batches.size();
            total_verts += sub_verts;
            total_tris += sub_tris;
            mesh_verts += sub_verts;
            if (!subs.empty()) subs += ",";
            subs += "{\"offset\":" + std::to_string(sp.offset);
            subs += ",\"flags\":\"" + hex64(sp.flags).substr(8) + "\"";
            subs += ",\"qwc\":" + std::to_string(sp.qwc);
            subs += ",\"header_bytes\":" + std::to_string(sp.header.size());
            subs += ",\"header_fnv1a64\":\"" + hex64(fnv1a(sp.header.data(), sp.header.size())) + "\"";
            subs += ",\"batch_count\":" + std::to_string(sp.batches.size());
            subs += ",\"verts\":" + std::to_string(sub_verts);
            subs += ",\"tris\":" + std::to_string(sub_tris);
            subs += ",\"bbox_union\":" + std::string(any_hdr ? "[" + farr(sbmin, 3) + "," + farr(sbmax, 3) + "]" : "null");
            subs += ",\"batches\":[" + batches + "]}";
        }
        if (!meshes.empty()) meshes += ",";
        meshes += "{\"list_pos\":" + std::to_string(mi);
        meshes += ",\"offset\":" + std::to_string(m.offset);
        meshes += ",\"index\":" + std::to_string(m.index);
        meshes += ",\"flags\":\"" + hex64(m.flags).substr(8) + "\"";
        meshes += ",\"has_geometry\":" + std::string(m.has_geometry ? "true" : "false");
        meshes += ",\"bmin\":" + farr(m.bmin, 3) + ",\"bmax\":" + farr(m.bmax, 3);
        meshes += ",\"verts\":" + std::to_string(mesh_verts);
        meshes += ",\"subs\":[" + subs + "]}";
    }
    std::string chunks;
    for (size_t i = 0; i < pkg.chunks.size(); ++i) {
        if (!chunks.empty()) chunks += ",";
        chunks += "{\"offset\":" + std::to_string(pkg.chunks[i].offset) + ",\"size\":" +
                  std::to_string(pkg.chunks[i].size) + "}";
    }

    const char* kind = pkg.textures.kind == modelpkg::BankKind::kRaw    ? "raw"
                       : pkg.textures.kind == modelpkg::BankKind::kTim2 ? "tim2"
                                                                       : "none";
    std::string blocks;
    for (size_t i = 0; i < pkg.textures.blocks.size(); ++i) {
        if (!blocks.empty()) blocks += ",";
        blocks += texblock_json(i, pkg.textures.blocks[i]);
    }

    json = "{";
    json += "\"toc\":" + std::to_string(toc_index);
    json += ",\"bytes\":" + std::to_string(data.size());
    json += ",\"chunks\":[" + chunks + "]";
    json += ",\"model\":{\"nrec\":" + std::to_string(pkg.model.nrec) + ",\"nmesh\":" + std::to_string(pkg.model.nmesh) +
            ",\"slot_bytes\":" + std::to_string(pkg.model.slot_bytes) + ",\"end\":" + std::to_string(pkg.model.end) +
            ",\"meshes\":[" + meshes + "]}";
    json += ",\"textures\":{\"kind\":\"" + std::string(kind) + "\",\"blocks\":[" + blocks + "]}";
    json += ",\"totals\":{\"meshes\":" + std::to_string(total_meshes) + ",\"subparts\":" + std::to_string(total_subs) +
            ",\"batches\":" + std::to_string(total_batches) + ",\"verts\":" + std::to_string(total_verts) +
            ",\"tris\":" + std::to_string(total_tris) + "}";
    json += "}\n";
    return true;
}

bool car_selftest_json(const IFileSource& game, bool use_arg, uint32_t car_id, const std::string& memcard,
                       const std::string& game_dir, std::string& json, std::string& err) {
    const char* source = "arg";
    saveio::SaveData save;
    if (!use_arg) {
        if (!saveio::load_save(memcard, game_dir, save, err)) return false;
        car_id = static_cast<uint32_t>(static_cast<uint16_t>(save.car_model()));
        source = "save";
    }
    uint16_t model = 0;
    if (!cardb::model_id_of_car(game, car_id, 0, model, err)) return false;
    const cardb::CarTocIds ids = cardb::toc_ids_of_model(model);
    json = "{\"car_id\":" + std::to_string(car_id) + ",\"source\":\"" + source + "\"";
    json += ",\"model_id\":" + std::to_string(ids.model_id);
    json += ",\"shared\":" + std::to_string(ids.shared);
    json += ",\"lod\":[";
    for (int k = 0; k < 5; ++k) json += (k ? "," : "") + std::to_string(ids.lod[k]);
    json += "],\"room_env1\":" + std::to_string(cardb::room_toc(1));
    json += ",\"room_env2\":" + std::to_string(cardb::room_toc(2));
    if (!use_arg) {
        // Material of every sub-part of the three packages (LOD0, LOD1 = mirror pass, shared) of the save's car, one row
        // per sub-part: "toc mesh sub vi09 r g b a qw56 qw53w TEST". Checked by model_material.py --check.
        carsetup::CarSetup setup;
        if (!carsetup::load_car_setup(game, car_id, save, setup, err)) return false;
        const carmat::PaintTable paint = carmat::PaintTable::from_setup(setup);
        BuildToc toc;
        if (!toc.load(game, err)) return false;
        json += ",\"submat\":[";
        bool first = true;
        const uint32_t tocs[3] = {ids.lod[0], ids.lod[1], ids.shared};
        for (uint32_t t : tocs) {
            std::vector<uint8_t> data;
            modelpkg::Package pkg;
            if (!toc.read_entry(game, t, data, err) || !modelpkg::parse_package(data, pkg, err)) return false;
            carmat::Runtime rt;
            rt.shared = t == ids.shared;
            rt.body = !rt.shared;
            rt.mirror_lod_alpha = t == ids.lod[1];
            for (const modelpkg::Mesh& m : pkg.model.meshes) {
                for (size_t si = 0; si < m.subs.size(); ++si) {
                    const carmat::SubMat s = carmat::decode_sub(m, si, paint, rt);
                    char row[256];
                    std::snprintf(row, sizeof row, "%s\"%u %u %zu %03x %.7g %.7g %.7g %.7g 1 %.7g %llx\"", first ? "" : ",",
                                  t, m.index, si, s.vi09, s.qw54[0], s.qw54[1], s.qw54[2], s.qw54[3], s.qw53w,
                                  static_cast<unsigned long long>(s.test_reg));
                    json += row;
                    first = false;
                }
            }
        }
        json += "]";
    }
    json += "}\n";
    return true;
}
