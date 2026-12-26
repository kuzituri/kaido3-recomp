#pragma once
// GPU copies of one model package (native/docs/DESIGN.md 19.3): one static vertex buffer and one static index buffer
// for all batches of the package, one texture per texture-bank block with pixels, and one draw per sub-part (the
// material and the GS state of the sub-part come from its header, formats/car_material.h). Built once at load; nothing
// is uploaded per frame. Layout facts: native/docs/FORMATS.md 10. Sub-part programs and materials: audit 11.2 / 11.3.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "formats/car_material.h"
#include "formats/model_pkg.h"
#include "render/model_pass.h"
#include "render/model_xform.h"
#include "render/renderer.h"

// Vertex as uploaded (40 bytes; the offsets are the attributes of the model pipeline, see Renderer::make_model_pipeline).
struct ModelVertex {
    float pos[3];
    float uv[2];       // s16 / 4096 (normalised texel, 0..1 over the texture)
    float nrm[3];      // s8 / 127 (not renormalised, audit 11.3)
    uint8_t col[4];    // vertex colour lanes (vcol rule of FORMATS 10.8.5: V4-8 RGBA, S-8 byte in all lanes, else 255)
    float spare;       // triangle winding sign of the batch (+1 / -1); recorded, not read by the shader
};
static_assert(sizeof(ModelVertex) == 40, "ModelVertex layout");

// Program family and colour scale of a sub-part from its vi09 (audit 11.3): bit 0x400 = lit by normal (programs
// 3088 / 3152); otherwise bit 0x1 = unlit vertex colour (2049 / 2065 / 2067 / 2075), otherwise lit x vertex colour
// (2064 / 2066 / 2128). Bit 0x40 = qw218 scale 128.01 (else 255).
int family_from_vi09(uint32_t vi09);
float scale_from_vi09(uint32_t vi09);

// The textures of the three banks a sub-part can name (FORMATS 10.8.3): bank 0 = shared package, 1 = LOD0, 2 = LOD1.
class ModelGpu;
struct TextureBanks {
    const ModelGpu* bank[3] = {nullptr, nullptr, nullptr};
};

// Per-draw parameters of one object (placement and pass state; the material is per sub-part).
struct ModelDrawSpec {
    modelxf::Mat4 screen{};         // obj x view x proj (mirror or upright)
    modelxf::Mat4 mv{};             // obj x view of this pass (reflection packet)
    modelxf::Mat4 rot{};            // upright object rotation, for the lighting
    ModelCull cull = ModelCull::kBack;   // upright: back faces culled (audit 11.7); mirror pass: front faces
    bool force_shadow = false;      // the ground shadow: 0x44 blend, depth test only (garage_render.md 2.2, G11)
    bool sub_alpha = false;         // honour ALPHA 0x42 (Cd - Cs * As), the shadows on the ground of a parking area
    bool env = true;                // append the reflection packet draw of the reflection programs (3088 / 3152)
    // Race lighting (race_start.md 14.3): three lights (world directions toward the light, colours) and the ambient constant.
    struct RaceLight {
        float dir[3][3];
        float col[3];
        float amb;
    };
    const RaceLight* race_light = nullptr;   // null = the GARAGE lighting (two lights 0.5, ambient 0.53)
    const GpuTexture* env_tex = nullptr;   // the environment map of this pass (256 x 256, garage_render.md 2.2); null = the one that the package names
    // Race windows (race_start.md 22.1): colour of the glass, its reflection strength (0 = the package value) and the fade with the distance
    // of the car, 0 = near (see-through) .. 1 = far (opaque).
    struct Window {
        float rgb[3];
        float refl;
        float fade;
    };
    const Window* window = nullptr;   // null = the package values
};

class ModelGpu {
public:
    struct SubDraw {
        uint32_t mesh = 0;           // Mesh::index (+0x04): the mesh number of the oracle / disc tables (toc/mesh)
        uint32_t mesh_pos = 0;       // position in Package::model.meshes
        uint32_t sub = 0;            // index into Mesh::subs
        uint32_t first_index = 0;
        uint32_t index_count = 0;
        uint32_t carbon_index = 0;   // the same triangles with the uv of the carbon weave (mat.carbon)
        carmat::SubMat mat;
        int family = modelxf::kFamLitNormal;
        float scale = 255.0f;
    };

    // Builds the vertex and index buffers and the textures of `pkg`. `y_offset` is added to every
    // vertex y at upload (the body packages carry -0.17556345 in their vertex data, audit 11.1; 0 for the others).
    bool build(Renderer& r, const modelpkg::Package& pkg, float y_offset, const carmat::PaintTable& paint,
               const carmat::Runtime& rt, std::string& err);
    void release(Renderer& r);

    const std::vector<SubDraw>& subs() const { return subs_; }
    // Texture of block `block` of this package (nullptr when the block has no pixels).
    const GpuTexture* block_texture(uint32_t block) const;
    size_t block_count() const { return textures_.size(); }
    // Replaces one texture block in place without rebuilding GPU buffers.
    bool set_block_texture(Renderer& r, uint32_t block, int w, int h, const uint8_t* rgba, std::string& err);
    uint32_t vertex_count() const { return vcount_; }
    uint32_t index_count() const { return icount_; }
    GpuBufferObj* vertex_buffer() const { return vb_; }
    GpuBufferObj* index_buffer() const { return ib_; }

    // Updates body paint colours and MAZIORA state in place without rebuilding GPU buffers or textures.
    void repaint(const carmat::PaintTable& paint, bool body);

    // Appends the draw of sub-part run `s`, and for the reflection programs the env draw that follows it. `bank` is the
    // package index (0 shared, 1 LOD0, 2 LOD1) of this package, used for the LOD1 -> LOD0 block fallback.
    void append(ModelPass& pass, const ModelDrawSpec& spec, const SubDraw& s, const TextureBanks& banks) const;

private:
    GpuBufferObj* vb_ = nullptr;
    GpuBufferObj* ib_ = nullptr;
    uint32_t vcount_ = 0;
    uint32_t icount_ = 0;
    std::vector<GpuTexture> textures_;   // one per bank block (tex == nullptr without pixels)
    std::vector<SubDraw> subs_;
};

// Fills the uniforms of one draw (shared by the car draws and the screen-space quads).
void fill_model_uniforms(ModelVsUniform& vs, const ModelDrawSpec& spec, float amb56, const float mat[4], int family,
                         float scale, bool env, float refl, bool maziora = false);
