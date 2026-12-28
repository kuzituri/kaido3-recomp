#pragma once
// Draw list of the GS-model passes (LOAD SYSTEM DATA screen, native/docs/scenes/load_system_data.md).
// Every op draws triangles into one render target: the output frame, the fb0 backdrop target or a 224-row
// field target. Vertices are in the pixel space of that target (origin top-left, pixel centres at +0.5).
#include <cstdint>
#include <vector>

#include "render/model_pass.h"
#include "render/sprite_batch.h"

// Blend of an op. Normal = GS ALPHA_BLEND 0x44 (Cs-Cd)*As+Cd with As = A/128; the two others are the GS
// ALPHA_HALF / ALPHA_ADD pair of the 2-tap average (Cs*0.5 and Cs*0.5+Cd, see gs_ps.hlsl); kAdd is
// ALPHA 0x48 (Cd + Cs*As); kSub is ALPHA 0x62 FIX 0x40 (max(0, Cd - Cs*0.5)).
enum class GsBlend : uint8_t { kNormal, kHalfReplace, kHalfAdd, kAdd, kSub };
constexpr int kGsBlendCount = 5;

// One vertex. uv is normalised to the texture of the op; col holds GS colour values (0..255, alpha 0x80 =
// 1.0); flags: bit0 textured (MODULATE with the texel), bit1 alpha test (drop A == 0), bit2 half-colour
// output (GS FIX 0x40), bit3 field compose (see gs_ps.hlsl).
struct GsVertex {
    float x, y;
    float u, v;
    float r, g, b, a;
    float flags;
    // Used above render scale 1 only (DESIGN.md 24): movement of position and uv onto the pixel grid of the game, and the range of uv.
    float dx = 0, dy = 0, du = 0, dv = 0;
    float u_min = -1e9f, v_min = -1e9f, u_max = 1e9f, v_max = 1e9f;
    uint32_t snap = 0;   // which coordinates move (gs_draw.cpp)
};

struct GsOp {
    const GpuTexture* target = nullptr;  // render target (never null)
    const GpuTexture* tex = nullptr;     // sampled texture; nullptr = untextured (white)
    const GpuTexture* depth = nullptr;   // depth target that the shaders read (gs_vs.hlsl, gs_ps.hlsl: sun and flares)
    GsBlend blend = GsBlend::kNormal;
    bool clear = false;                  // clear the target to clear_rgba and draw nothing
    float clear_rgba[4] = {0, 0, 0, 0};
    uint32_t first = 0, count = 0;       // triangle-list range in vertices()
    const ModelPass* model = nullptr;    // non-null: this op is a 3D pass (draws, clear flags), run in sequence
};

class GsBatch {
public:
    void clear() {
        verts_.clear();
        ops_.clear();
    }

    void clear_target(const GpuTexture& target) {
        GsOp op;
        op.target = &target;
        op.clear = true;
        ops_.push_back(op);
    }

    // Clear with an explicit colour (the 3D target: RGB (17,16,15), A = 128 / 255).
    void clear_target(const GpuTexture& target, float r, float g, float b, float a) {
        GsOp op;
        op.target = &target;
        op.clear = true;
        op.clear_rgba[0] = r;
        op.clear_rgba[1] = g;
        op.clear_rgba[2] = b;
        op.clear_rgba[3] = a;
        ops_.push_back(op);
    }

    // A 3D model pass run in sequence with the ops around it (the pass keeps its own colour / depth targets).
    void add_model(const ModelPass& pass) {
        GsOp op;
        op.target = pass.color;
        op.model = &pass;
        ops_.push_back(op);
    }

    // Appends one triangle (3 vertices) to the op for (target, tex, blend); consecutive triangles with the
    // same state share one draw call.
    void add_triangle(const GpuTexture& target, const GpuTexture* tex, GsBlend blend, const GsVertex (&t)[3], const GpuTexture* depth = nullptr) {
        if (ops_.empty() || ops_.back().clear || ops_.back().model || ops_.back().target != &target || ops_.back().tex != tex ||
            ops_.back().blend != blend || ops_.back().depth != depth) {
            GsOp op;
            op.target = &target;
            op.tex = tex;
            op.depth = depth;
            op.blend = blend;
            op.first = static_cast<uint32_t>(verts_.size());
            op.count = 0;
            ops_.push_back(op);
        }
        verts_.insert(verts_.end(), t, t + 3);
        ops_.back().count += 3;
    }

    // The vertices of the last op, n of them (3 or more after add_triangle).
    GsVertex* last_op_vertices(size_t& n) {
        n = ops_.back().count;
        return verts_.data() + ops_.back().first;
    }

    const std::vector<GsVertex>& vertices() const { return verts_; }
    const std::vector<GsOp>& ops() const { return ops_; }
    bool empty() const { return ops_.empty(); }

private:
    std::vector<GsVertex> verts_;
    std::vector<GsOp> ops_;
};
