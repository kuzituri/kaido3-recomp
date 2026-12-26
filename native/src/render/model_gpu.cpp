#include "render/model_gpu.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ui/gs_draw.h"   // field_phase_odd()

namespace {

void flatten(const modelxf::Mat4& m, float out[16]) {
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[i * 4 + j] = m.m[i][j];
}

// GS ALPHA register -> blend class. ABE off = no blend; 0x44 = 0x44 normal; 0x48 = additive. Other values do not occur
// in the car headers (FORMATS 10.8.1).
ModelBlend blend_of(const carmat::SubMat& m) {
    if (!(m.prim & 0x40)) return ModelBlend::kOpaque;
    return (m.alpha_reg & 0xFFFFFFFFull) == 0x48 ? ModelBlend::kAdd : ModelBlend::kNormal;
}

}  // namespace

int family_from_vi09(uint32_t vi09) {
    if (vi09 & 0x400) return modelxf::kFamLitNormal;
    if ((vi09 & 0x340) == 0x140) return modelxf::kFamMirror;
    if (vi09 & 0x1) return modelxf::kFamUnlitVcol;
    return modelxf::kFamLitVcol;
}

float scale_from_vi09(uint32_t vi09) { return (vi09 & 0x40) ? 128.01f : 255.0f; }

const GpuTexture* ModelGpu::block_texture(uint32_t block) const {
    return (block < textures_.size() && textures_[block].tex) ? &textures_[block] : nullptr;
}

bool ModelGpu::set_block_texture(Renderer& r, uint32_t block, int w, int h, const uint8_t* rgba, std::string& err) {
    if (block >= textures_.size()) return false;
    GpuTexture next;
    if (!r.create_texture(w, h, rgba, next, err)) return false;
    r.release_texture(textures_[block]);
    textures_[block] = next;
    return true;
}

void fill_model_uniforms(ModelVsUniform& vs, const ModelDrawSpec& spec, float amb56, const float mat[4], int family,
                         float scale, bool env, float refl, bool maziora) {
    static const modelxf::Lights lights = modelxf::default_lights();
    flatten(spec.screen, vs.screen);
    flatten(spec.rot, vs.rot);
    flatten(spec.mv, vs.mv);
    for (int k = 0; k < 2; ++k) {
        for (int c = 0; c < 3; ++c) vs.light[k][c] = lights.dir[k][c];
        vs.light[k][3] = 0.0f;
    }
    vs.amb[0] = amb56;
    vs.amb[1] = maziora ? 1.0f : 0.0f;
    vs.amb[2] = vs.amb[3] = 0.0f;
    for (int k = 0; k < 4; ++k) vs.mat[k] = mat[k];
    vs.family[0] = static_cast<float>(family);
    vs.family[1] = scale;
    vs.family[2] = env ? 1.0f : 0.0f;
    vs.family[3] = refl;
    vs.xyoff[0] = modelxf::kOffsetX;
    vs.xyoff[1] = modelxf::kOffsetY + (field_phase_odd() ? modelxf::kOffsetYOddFraction : 0.0f);
    vs.xyoff[2] = vs.xyoff[3] = 0.0f;
    vs.target[0] = modelxf::kTargetW;
    vs.target[1] = modelxf::kTargetH;
    vs.target[2] = 1.0f / 16777216.0f;  // Z24 scale: the integer Z of the VU is exact in float
    vs.target[3] = modelxf::kPixelCentre;
    vs.lrace[0] = vs.lrace[1] = vs.lrace[2] = vs.lrace[3] = 0.0f;
    for (float& x : vs.light2) x = 0.0f;
    if (spec.race_light) {
        const ModelDrawSpec::RaceLight& L = *spec.race_light;
        for (int k = 0; k < 2; ++k) {
            for (int c = 0; c < 3; ++c) vs.light[k][c] = L.dir[k][c];
            vs.light[k][3] = L.col[k];
        }
        for (int c = 0; c < 3; ++c) vs.light2[c] = L.dir[2][c];
        vs.light2[3] = L.col[2];
        vs.lrace[0] = 1.0f;
        vs.lrace[1] = L.amb;
    }
}

bool ModelGpu::build(Renderer& r, const modelpkg::Package& pkg, float y_offset,
                     const carmat::PaintTable& paint, const carmat::Runtime& rt, std::string& err) {
    std::vector<ModelVertex> verts;
    std::vector<uint32_t> idx;
    std::vector<uint32_t> tris;

    // One texture per bank block (the index is the block number the sub-part headers name).
    for (const modelpkg::TexBlock& tb : pkg.textures.blocks) {
        GpuTexture t;
        if (tb.has_pixels && !r.create_texture(tb.width, tb.height, tb.rgba.data(), t, err)) return false;
        textures_.push_back(t);
    }

    for (size_t mi = 0; mi < pkg.model.meshes.size(); ++mi) {
        const modelpkg::Mesh& mesh = pkg.model.meshes[mi];
        if (!mesh.has_geometry) continue;
        for (size_t si = 0; si < mesh.subs.size(); ++si) {
            const modelpkg::SubPart& sp = mesh.subs[si];
            SubDraw cur{};
            cur.mesh = mesh.index;
            cur.mesh_pos = static_cast<uint32_t>(mi);
            cur.sub = static_cast<uint32_t>(si);
            cur.mat = carmat::decode_sub(mesh, si, paint, rt);
            cur.family = family_from_vi09(cur.mat.vi09);
            cur.scale = scale_from_vi09(cur.mat.vi09);
            cur.first_index = static_cast<uint32_t>(idx.size());
            const uint32_t first_vertex = static_cast<uint32_t>(verts.size());
            for (const modelpkg::Batch& b : sp.batches) {
                if (b.verts.empty()) continue;
                const uint32_t base = static_cast<uint32_t>(verts.size());
                const bool has_uv = (b.layout & (modelpkg::kSlotUv2 | modelpkg::kSlotUv4)) != 0;
                // Vertex colour rule (FORMATS 10.8.5): V4-8 RGBA, or the S-8 flag byte in all four lanes, else 255.
                const bool has_col = (b.layout & (modelpkg::kSlotColour4 | modelpkg::kSlotFlagS8)) != 0;
                for (const modelpkg::Vertex& v : b.verts) {
                    ModelVertex mv{};
                    std::memcpy(mv.pos, v.pos, sizeof mv.pos);
                    mv.pos[1] = v.pos[1] + y_offset;
                    if (has_uv) std::memcpy(mv.uv, v.uv, sizeof mv.uv);
                    if (b.layout & modelpkg::kSlotNrm8) {
                        std::memcpy(mv.nrm, v.nrm, sizeof mv.nrm);
                    } else if (b.layout & modelpkg::kSlotNrm16) {
                        // V3-16 normals (ITOF15, used by race wheel specular meshes 0x0854 / 0x0814, race_start.md 23.1).
                        float nx = static_cast<float>(v.nrm16[0]) / 32768.0f;
                        float ny = static_cast<float>(v.nrm16[1]) / 32768.0f;
                        float nz = static_cast<float>(v.nrm16[2]) / 32768.0f;
                        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                        if (len > 1e-5f) {
                            nx /= len;
                            ny /= len;
                            nz /= len;
                        }
                        mv.nrm[0] = nx;
                        mv.nrm[1] = ny;
                        mv.nrm[2] = nz;
                    }
                    for (int k = 0; k < 4; ++k) mv.col[k] = has_col ? v.flag[k] : 255;
                    mv.spare = static_cast<float>(b.winding);
                    verts.push_back(mv);
                }
                modelpkg::strip_to_list(b, tris, cur.family == modelxf::kFamUnlitVcol);
                // Strip restart of the unlit vertex-colour subs without an S-8 flag slot that carry V4-8 colour: bit 0 of the colour byte of lane 0
                // (race_start.md 22.2, traced: TOC 2474 mesh 15 sub 1, 2479 mesh 1). The ground shadow (mesh 0) follows the same rule; the
                // position-Y bits of these meshes are not flags (20 cars compared with PCSX2).
                if (cur.family == modelxf::kFamUnlitVcol && !b.flag_slot &&
                    (mesh.index == 1 || (b.layout & modelpkg::kSlotColour4))) {
                    tris.clear();
                    for (size_t i = 2; i < b.verts.size(); ++i) {
                        if (b.verts[i].flag[0] & 1u) continue;
                        uint32_t a = static_cast<uint32_t>(i - 2), bb = static_cast<uint32_t>(i - 1), c = static_cast<uint32_t>(i);
                        if (i & 1) std::swap(a, bb);
                        if (b.winding < 0) std::swap(bb, c);
                        tris.push_back(a);
                        tris.push_back(bb);
                        tris.push_back(c);
                    }
                }
                for (uint32_t t : tris) idx.push_back(base + t);
            }
            cur.index_count = static_cast<uint32_t>(idx.size()) - cur.first_index;
            if (cur.mat.carbon) {
                const uint32_t base = static_cast<uint32_t>(verts.size());
                for (const modelpkg::Batch& b : sp.batches)
                    for (const modelpkg::Vertex& v : b.verts) {
                        ModelVertex mv = verts[first_vertex + (verts.size() - base)];
                        std::memcpy(mv.uv, v.uv2, sizeof mv.uv);
                        verts.push_back(mv);
                    }
                cur.carbon_index = static_cast<uint32_t>(idx.size());
                for (uint32_t i = 0; i < cur.index_count; ++i) idx.push_back(idx[cur.first_index + i] - first_vertex + base);
            }
            if (cur.index_count != 0) subs_.push_back(cur);
        }
    }
    if (pkg.model.meshes.empty() && !textures_.empty()) return true;   // a package used for its pictures only
    if (verts.empty() || idx.empty()) {
        err = "model package has no triangles";
        return false;
    }

    const uint32_t vbytes = static_cast<uint32_t>(verts.size() * sizeof(ModelVertex));
    const uint32_t ibytes = static_cast<uint32_t>(idx.size() * sizeof(uint32_t));
    if (!r.create_static_buffer(verts.data(), vbytes, BufferUsage::kVertex, vb_, err)) return false;
    if (!r.create_static_buffer(idx.data(), ibytes, BufferUsage::kIndex, ib_, err)) return false;
    vcount_ = static_cast<uint32_t>(verts.size());
    icount_ = static_cast<uint32_t>(idx.size());
    return true;
}

void ModelGpu::release(Renderer& r) {
    r.release_buffer(vb_);
    r.release_buffer(ib_);
    for (GpuTexture& t : textures_) r.release_texture(t);
    textures_.clear();
    subs_.clear();
    vcount_ = icount_ = 0;
}

void ModelGpu::repaint(const carmat::PaintTable& paint, bool body) {
    for (SubDraw& s : subs_) {
        carmat::SubMat& m = s.mat;
        const uint32_t paints = body && !carmat::is_painted(s.mesh) ? m.mask & ~carmat::kBodyPaints : m.mask;
        for (int i = 0; i < carmat::PaintTable::kN; ++i) {
            if (!(paints & paint.bit[i])) continue;
            if ((paint.bit[i] & 0xFu) != 0) {
                const carsetup::Paint& pv = paint.rec[i];
                if (!(m.mask & 0x400u)) {
                    for (int k = 0; k < 3; ++k) m.qw54[k] = pv.rgb[k];
                }
                if (!(m.mask & 0x1000u)) m.qw54[3] = pv.alpha;
                if (!(m.mask & 0x800u)) m.qw53w = pv.refl;
                m.maziora = paint.maziora && (m.vi09 & 0x400u) != 0;
            }
            break;
        }
    }
}

void ModelGpu::append(ModelPass& pass, const ModelDrawSpec& spec, const SubDraw& s, const TextureBanks& banks) const {
    const carmat::SubMat& m = s.mat;
    float qw54[4] = {m.qw54[0], m.qw54[1], m.qw54[2], m.qw54[3]};
    float refl = m.qw53w;
    if (spec.window && (m.mask & 0xC0)) {
        if (!(m.mask & 0x400)) std::copy(spec.window->rgb, spec.window->rgb + 3, qw54);
        if (!(m.mask & 0x800) && spec.window->refl > 0.0f) refl = spec.window->refl;
        if (!(m.mask & 0x1000)) qw54[3] = 1.0f - (1.0f - spec.window->fade) * ((m.mask & 0x40) ? 0.3333333f : 0.1372549f);
    }
    ModelDraw d;
    d.vb = vb_;
    d.ib = ib_;
    d.first_index = s.first_index;
    d.index_count = s.index_count;
    // vi09 bit 0x10 turns the back-face test of the VU programs on; the sidewall and tread of the race tyre (TOC 2578 mesh 8) are without it. The game sets the
    // bit for the ground shadows (FUN_00182FB0).
    d.cull = ((m.vi09 & 0x10) || spec.force_shadow) ? spec.cull : ModelCull::kNone;

    // Texture: block `block` of bank `bank` (FORMATS 10.8.3); a LOD1 block without pixels is LOD0's (FUN_0017AD80).
    if (m.textured) {
        const GpuTexture* t = nullptr;
        if (m.bank < 3 && banks.bank[m.bank]) t = banks.bank[m.bank]->block_texture(m.block);
        if (!t && m.bank == 2 && banks.bank[1]) t = banks.bank[1]->block_texture(m.block);
        d.tex = t ? t->tex : nullptr;
    }
    d.sampler = static_cast<uint8_t>((m.mmag_linear ? 1 : 0) | (((m.clamp_tmpl & 3) == 3) ? 2 : 0));

    // GS state of the header: ABE -> ALPHA, TEST (ATE alpha key / AFAIL FB_ONLY colour only).
    d.blend = blend_of(m);
    if (spec.sub_alpha && (m.prim & 0x40) && (m.alpha_reg & 0xFFFFFFFFull) == 0x42) d.blend = ModelBlend::kSubAlpha;
    const uint32_t test = static_cast<uint32_t>(m.test_reg & 0xFFFFFFFFull);
    const bool ate = (test & 1) != 0;
    const uint32_t atst = (test >> 1) & 7, afail = (test >> 12) & 3;
    d.depth = ModelDepth::kWrite;
    float aref = 0.0f;
    if (ate && atst == 6 /*GREATER*/ && afail == 0 /*KEEP*/) aref = static_cast<float>((test >> 4) & 0xFF);
    if (ate && atst == 0 /*NEVER*/ && afail == 1 /*FB_ONLY*/) d.depth = ModelDepth::kTestOnly;
    if (spec.force_shadow) {
        d.blend = ModelBlend::kNormal;
        d.depth = ModelDepth::kTestOnly;
    }
    // PS2 race wheel specular program (0x11A0, vi09 & 7 == 4): mild specular brightness lift without unmasked additive quads.
    const bool wheel_spec = (spec.race_light != nullptr) && ((m.vi09 & 7u) == 4u);
    if (wheel_spec) {
        const float boost = 1.35f;
        for (int k = 0; k < 3; ++k) qw54[k] = qw54[k] * boost > 1.0f ? 1.0f : qw54[k] * boost;
    }
    fill_model_uniforms(d.vs, spec, m.qw56, qw54, s.family, s.scale, false, refl, m.maziora && !spec.force_shadow);
    d.ps.flags[0] = d.tex ? 1.0f : 0.0f;
    d.ps.flags[1] = aref;
    d.fogged = (m.prim & 0x20) != 0;
    pass.draws.push_back(d);

    // Cutting sheet / carbon pass (header +0x70, PRIM 0x3C, TEST 0x5040B): opaque, alpha test A >= 0x40, white
    // material, same lights. NORMAL keeps destination alpha; LUSTER writes texel alpha (GS alpha 0x80 = 1.0).
    if (m.carbon && !spec.force_shadow) {
        const GpuTexture* t = m.carbon_bank < 3 && banks.bank[m.carbon_bank] ? banks.bank[m.carbon_bank]->block_texture(m.carbon_block) : nullptr;
        if (!t && m.carbon_bank == 2 && banks.bank[1]) t = banks.bank[1]->block_texture(m.carbon_block);
        if (t) {
            ModelDraw c = d;
            c.first_index = s.carbon_index;
            c.tex = t->tex;
            c.blend = ModelBlend::kOpaque;
            c.keep_alpha = !m.sheet_luster;
            c.sampler = (m.mask & 0x20) ? 3 : 1;   // boot carbon repeats; bonnet/side sheets clamp
            const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            fill_model_uniforms(c.vs, spec, m.qw56, white, s.family, s.scale, false, 0.0f);
            c.ps.flags[0] = 1.0f;
            c.ps.flags[1] = 63.0f;
            pass.draws.push_back(c);
        }
    }

    // Reflection packet (prim 0x27C, ctx 2): the lit draw's triangles again, sampling the environment map. Only the lit-by-normal
    // programs 3152 (textured) and 3088 (untextured) have it (oracle_3d_audit 13).
    // Class A: ALPHA 0x58, strength = destination alpha (the paint texture's CLUT alpha). Class B: 0x48, strength = As =
    // trunc(128 qw53.w). See car_material.cpp.
    const bool env_a = m.env_dst_alpha;
    const GpuTexture* env = spec.env_tex;
    if (!env && m.env_ref && m.env_bank < 3 && banks.bank[m.env_bank]) env = banks.bank[m.env_bank]->block_texture(m.env_block);
    if (spec.env && env && s.family == modelxf::kFamLitNormal && !spec.force_shadow &&
        (env_a || m.textured || refl != 0.0f)) {
        ModelDraw e = d;
        e.tex = env->tex;
        e.blend = env_a ? ModelBlend::kEnvDstAlpha : ModelBlend::kAdd;
        e.sampler = 1;  // bilinear, clamp (TEX1 0x60, CLAMP 0x5)
        fill_model_uniforms(e.vs, spec, m.qw56, qw54, s.family, s.scale, true, refl);
        e.ps.flags[0] = 1.0f;
        e.ps.flags[1] = 0.0f;
        e.fogged = true;   // prim 0x27C
        pass.draws.push_back(e);
    }
}
