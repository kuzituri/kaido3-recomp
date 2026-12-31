#include "render/nvrhi/renderer_nvrhi.h"

#include <SDL3/SDL.h>

#include <nvrhi/validation.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <vector>

#include "platform/log.h"
#include "render/debug_font8x8.h"
#include "render/present_common.h"
#include "render/shaders_gen/model_taa_vs_dxil.h"
#include "render/shaders_gen/model_taa_vs_spirv.h"
#include "render/shaders_gen/model_taa_ps_dxil.h"
#include "render/shaders_gen/model_taa_ps_spirv.h"
#include "render/shaders_gen/course_taa_vs_dxil.h"
#include "render/shaders_gen/course_taa_vs_spirv.h"
#include "render/shaders_gen/course_taa_ps_dxil.h"
#include "render/shaders_gen/course_taa_ps_spirv.h"
#include "render/shaders_gen/post_vs_dxil.h"
#include "render/shaders_gen/post_vs_spirv.h"
#include "render/shaders_gen/copy_ps_dxil.h"
#include "render/shaders_gen/copy_ps_spirv.h"
#include "render/shaders_gen/depth_ps_dxil.h"
#include "render/shaders_gen/depth_ps_spirv.h"
#include "render/shaders_gen/fxaa_ps_dxil.h"
#include "render/shaders_gen/fxaa_ps_spirv.h"
#include "render/shaders_gen/taa_ps_dxil.h"
#include "render/shaders_gen/taa_ps_spirv.h"
#include "render/shaders_gen/course_ps_dxil.h"
#include "render/shaders_gen/course_ps_spirv.h"
#include "render/shaders_gen/course_vs_dxil.h"
#include "render/shaders_gen/course_vs_spirv.h"
#include "render/shaders_gen/gs_ps_dxil.h"
#include "render/shaders_gen/gs_ps_spirv.h"
#include "render/shaders_gen/gs_vs_dxil.h"
#include "render/shaders_gen/gs_vs_spirv.h"
#include "render/shaders_gen/model_ps_dxil.h"
#include "render/shaders_gen/model_ps_spirv.h"
#include "render/shaders_gen/model_vs_dxil.h"
#include "render/shaders_gen/model_vs_spirv.h"
#include "render/shaders_gen/movie_ps_dxil.h"
#include "render/shaders_gen/movie_ps_spirv.h"
#include "render/shaders_gen/sprite_ps_dxil.h"
#include "render/shaders_gen/sprite_ps_spirv.h"
#include "render/shaders_gen/sprite_vs_dxil.h"
#include "render/shaders_gen/sprite_vs_spirv.h"

namespace {

constexpr uint64_t kUploadFlushBytes = 64ull * 1024ull * 1024ull;
constexpr uint32_t kCbMaxVersions = 16384;

inline GpuTextureObj* gpu_tex_ptr(void* p) { return reinterpret_cast<GpuTextureObj*>(p); }
inline GpuBufferObj* gpu_buf_ptr(void* p) { return reinterpret_cast<GpuBufferObj*>(p); }

nvrhi::Color make_color(const float rgba[4]) { return nvrhi::Color(rgba[0], rgba[1], rgba[2], rgba[3]); }

}  // namespace

std::unique_ptr<Renderer> create_renderer() { return std::make_unique<NvrhiRenderer>(); }

NvrhiRenderer::~NvrhiRenderer() { shutdown(); }

const char* NvrhiRenderer::api_name() const {
    if (!dev_) return "none";
    const char* d = dev_->driver_name();
    if (std::strcmp(d, "direct3d12") == 0) return "Direct3D 12";
    if (std::strcmp(d, "vulkan") == 0) return "Vulkan";
    return "NVRHI";
}

uint64_t NvrhiRenderer::window_flags(const char* driver) const {
    if (driver && std::strcmp(driver, "vulkan") == 0) return SDL_WINDOW_VULKAN;
    return 0;
}

GpuTexture NvrhiRenderer::output_target() const { return GpuTexture{gpu_tex_ptr(target_), kTargetW, kTargetH}; }

bool NvrhiRenderer::init(SDL_Window* window, bool fixed_step, const char* driver, bool prefer_low_power,
                         std::string& err) try {
    window_ = window;

    const char* chosen = (driver && *driver) ? driver : "direct3d12";
    bool use_dxil = false;
    if (std::strcmp(chosen, "direct3d12") == 0) {
        dev_ = create_device_d3d12();
        use_dxil = true;
    } else if (std::strcmp(chosen, "vulkan") == 0) {
        dev_ = create_device_vulkan();
        use_dxil = false;
    } else {
        err = std::string("unknown NVRHI driver '") + chosen + "' (expected direct3d12 or vulkan)";
        return false;
    }

    const char* dbg_env = SDL_getenv("KAIDO_GPU_DEBUG");
    const bool debug = (dbg_env && std::strcmp(dbg_env, "1") == 0);
    const bool vsync = !fixed_step;

    if (!dev_->create(window, vsync, prefer_low_power, debug, err)) {
        dev_.reset();
        return false;
    }

    if (debug) {
        validation_ = nvrhi::validation::createValidationLayer(dev_->device());
        if (!validation_) {
            err = "nvrhi::validation::createValidationLayer failed";
            shutdown();
            return false;
        }
        rhi_ = validation_.Get();
    } else {
        rhi_ = dev_->device();
    }

    std::printf("renderer: adapter \"%s\" driver %s %s (prefer-low-power=%d)\n",
                dev_->adapter_name(), dev_->driver_name(), dev_->driver_version(), prefer_low_power ? 1 : 0);
    std::fflush(stdout);

    cmd_ = rhi_->createCommandList();
    upload_cmd_ = rhi_->createCommandList();
    if (!cmd_ || !upload_cmd_) {
        err = "createCommandList failed";
        shutdown();
        return false;
    }

    for (size_t i = 0; i < kMaxFramesInFlight; ++i) {
        frame_queries_[i] = rhi_->createEventQuery();
        if (!frame_queries_[i]) {
            err = "createEventQuery failed";
            shutdown();
            return false;
        }
        frame_query_in_flight_[i] = false;
    }

    if (!create_shaders(use_dxil, err) || !create_layouts(err)) {
        shutdown();
        return false;
    }

    // Volatile constant buffers.
    auto make_cb = [&](CachedCb& cb, uint64_t bytes, const char* name) -> bool {
        nvrhi::BufferDesc bd;
        bd.byteSize = bytes;
        bd.isConstantBuffer = true;
        bd.isVolatile = true;
        bd.maxVersions = kCbMaxVersions;
        bd.debugName = name;
        cb.buf = rhi_->createBuffer(bd);
        if (!cb.buf) {
            err = std::string("createBuffer failed for ") + name;
            return false;
        }
        cb.last.resize(bytes);
        cb.valid = false;
        return true;
    };
    if (!make_cb(cb_post_, sizeof(float) * 4, "cb_post") ||
        !make_cb(cb_2d_, sizeof(float) * 8, "cb_2d") ||
        !make_cb(cb_model_vs_, sizeof(ModelVsUniform), "cb_model_vs") ||
        !make_cb(cb_model_ps_, sizeof(ModelPsUniform), "cb_model_ps") ||
        !make_cb(cb_course_vs_, sizeof(CourseVsUniform), "cb_course_vs") ||
        !make_cb(cb_course_ps_, sizeof(CoursePsUniform), "cb_course_ps")) {
        shutdown();
        return false;
    }

    // Samplers. The GS picks one filter for the texture whatever the size on screen, so min and mag are the same; no mipmaps.
    nvrhi::SamplerDesc smp;
    smp.mipFilter = false;
    smp.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
    smp.minFilter = smp.magFilter = false;
    sampler_nearest_ = rhi_->createSampler(smp);
    smp.minFilter = smp.magFilter = true;
    sampler_linear_ = rhi_->createSampler(smp);
    if (!sampler_nearest_ || !sampler_linear_) {
        err = "createSampler failed";
        shutdown();
        return false;
    }
    for (int k = 0; k < 4; ++k) {
        nvrhi::SamplerDesc ms;
        const bool linear = (k & 1) != 0;
        ms.minFilter = linear;
        ms.magFilter = linear;
        ms.mipFilter = false;
        ms.setAllAddressModes((k & 2) ? nvrhi::SamplerAddressMode::Wrap : nvrhi::SamplerAddressMode::Clamp);
        sampler_model_[k] = rhi_->createSampler(ms);
        if (!sampler_model_[k]) {
            err = "createSampler (model) failed";
            shutdown();
            return false;
        }
    }

    if (!create_pipelines(err)) {
        shutdown();
        return false;
    }

    // Offscreen 640x448 RGBA8 output target.
    GpuTexture out_gt{};
    if (!create_render_target(kTargetW, kTargetH, out_gt, err, true)) {
        shutdown();
        return false;
    }
    target_ = reinterpret_cast<TexObj*>(out_gt.tex);

    // Capture staging texture.
    if (!make_staging(err)) {
        shutdown();
        return false;
    }

    if (!ensure_vertex_capacity(64 * 1024, err)) {
        shutdown();
        return false;
    }

    const uint8_t white[4] = {255, 255, 255, 255};
    if (!create_texture(1, 1, white, white_, err)) {
        shutdown();
        return false;
    }

    const std::vector<uint8_t> atlas = make_font_atlas();
    if (!create_texture(debug_font::kAtlasW, debug_font::kAtlasH, atlas.data(), font_, err)) {
        shutdown();
        return false;
    }

    return true;
} catch (const std::exception& e) {
    // The Vulkan C++ headers inside NVRHI throw on errors such as a lost device.
    err = e.what();
    return false;
}

bool NvrhiRenderer::create_shaders(bool use_dxil, std::string& err) {
    auto load = [&](nvrhi::ShaderType type, const char* name,
                    const uint8_t* dxil, size_t dxil_sz,
                    const uint8_t* spv, size_t spv_sz,
                    nvrhi::ShaderHandle& out) -> bool {
        nvrhi::ShaderDesc sd;
        sd.shaderType = type;
        sd.entryName = "main";
        sd.debugName = name;
        out = rhi_->createShader(sd, use_dxil ? dxil : spv, use_dxil ? dxil_sz : spv_sz);
        if (!out) {
            err = std::string("createShader failed for ") + name;
            return false;
        }
        return true;
    };

    return load(nvrhi::ShaderType::Vertex, "sprite_vs",
                sprite_vs_dxil, sizeof(sprite_vs_dxil),
                sprite_vs_spirv, sizeof(sprite_vs_spirv), vs_) &&
           load(nvrhi::ShaderType::Pixel, "sprite_ps",
                sprite_ps_dxil, sizeof(sprite_ps_dxil),
                sprite_ps_spirv, sizeof(sprite_ps_spirv), ps_) &&
           load(nvrhi::ShaderType::Pixel, "movie_ps",
                movie_ps_dxil, sizeof(movie_ps_dxil),
                movie_ps_spirv, sizeof(movie_ps_spirv), movie_ps_) &&
           load(nvrhi::ShaderType::Vertex, "gs_vs",
                gs_vs_dxil, sizeof(gs_vs_dxil),
                gs_vs_spirv, sizeof(gs_vs_spirv), gs_vs_) &&
           load(nvrhi::ShaderType::Pixel, "gs_ps",
                gs_ps_dxil, sizeof(gs_ps_dxil),
                gs_ps_spirv, sizeof(gs_ps_spirv), gs_ps_) &&
           load(nvrhi::ShaderType::Vertex, "model_vs",
                model_vs_dxil, sizeof(model_vs_dxil),
                model_vs_spirv, sizeof(model_vs_spirv), model_vs_) &&
           load(nvrhi::ShaderType::Pixel, "model_ps",
                model_ps_dxil, sizeof(model_ps_dxil),
                model_ps_spirv, sizeof(model_ps_spirv), model_ps_) &&
           load(nvrhi::ShaderType::Vertex, "course_vs",
                course_vs_dxil, sizeof(course_vs_dxil),
                course_vs_spirv, sizeof(course_vs_spirv), course_vs_) &&
           load(nvrhi::ShaderType::Pixel, "course_ps",
                course_ps_dxil, sizeof(course_ps_dxil),
                course_ps_spirv, sizeof(course_ps_spirv), course_ps_) &&
           load(nvrhi::ShaderType::Vertex, "model_taa_vs", model_taa_vs_dxil, sizeof(model_taa_vs_dxil), model_taa_vs_spirv, sizeof(model_taa_vs_spirv), model_taa_vs_) &&
           load(nvrhi::ShaderType::Pixel, "model_taa_ps", model_taa_ps_dxil, sizeof(model_taa_ps_dxil), model_taa_ps_spirv, sizeof(model_taa_ps_spirv), model_taa_ps_) &&
           load(nvrhi::ShaderType::Vertex, "course_taa_vs", course_taa_vs_dxil, sizeof(course_taa_vs_dxil), course_taa_vs_spirv, sizeof(course_taa_vs_spirv), course_taa_vs_) &&
           load(nvrhi::ShaderType::Pixel, "course_taa_ps", course_taa_ps_dxil, sizeof(course_taa_ps_dxil), course_taa_ps_spirv, sizeof(course_taa_ps_spirv), course_taa_ps_) &&
           load(nvrhi::ShaderType::Vertex, "post_vs", post_vs_dxil, sizeof(post_vs_dxil), post_vs_spirv, sizeof(post_vs_spirv), post_vs_) &&
           load(nvrhi::ShaderType::Pixel, "copy_ps", copy_ps_dxil, sizeof(copy_ps_dxil), copy_ps_spirv, sizeof(copy_ps_spirv), copy_ps_) &&
           load(nvrhi::ShaderType::Pixel, "depth_ps", depth_ps_dxil, sizeof(depth_ps_dxil), depth_ps_spirv, sizeof(depth_ps_spirv), depth_ps_) &&
           load(nvrhi::ShaderType::Pixel, "fxaa_ps", fxaa_ps_dxil, sizeof(fxaa_ps_dxil), fxaa_ps_spirv, sizeof(fxaa_ps_spirv), fxaa_ps_) &&
           load(nvrhi::ShaderType::Pixel, "taa_ps", taa_ps_dxil, sizeof(taa_ps_dxil), taa_ps_spirv, sizeof(taa_ps_spirv), taa_ps_);
}

bool NvrhiRenderer::create_layouts(std::string& err) {
    // Vertex input layouts (bindings.hlsli: INA, INB, INC, IND).
    nvrhi::VertexAttributeDesc sprite_attrs[4]{};
    sprite_attrs[0].setName("INA").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(0).setElementStride(sizeof(SpriteVertex));
    sprite_attrs[1].setName("INB").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(8).setElementStride(sizeof(SpriteVertex));
    sprite_attrs[2].setName("INC").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(16).setElementStride(sizeof(SpriteVertex));
    sprite_attrs[3].setName("IND").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(32).setElementStride(sizeof(SpriteVertex));
    layout_in_sprite_ = rhi_->createInputLayout(sprite_attrs, 4);

    nvrhi::VertexAttributeDesc gs_attrs[6]{};
    gs_attrs[0].setName("INA").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(0).setElementStride(sizeof(GsVertex));
    gs_attrs[1].setName("INB").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(8).setElementStride(sizeof(GsVertex));
    gs_attrs[2].setName("INC").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(16).setElementStride(sizeof(GsVertex));
    gs_attrs[3].setName("IND").setFormat(nvrhi::Format::R32_FLOAT).setOffset(32).setElementStride(sizeof(GsVertex));
    gs_attrs[4].setName("INE").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(36).setElementStride(sizeof(GsVertex));
    gs_attrs[5].setName("INF").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(52).setElementStride(sizeof(GsVertex));
    layout_in_gs_ = rhi_->createInputLayout(gs_attrs, 6);

    nvrhi::VertexAttributeDesc model_attrs[4]{};
    model_attrs[0].setName("INA").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(0).setElementStride(40);
    model_attrs[1].setName("INB").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(12).setElementStride(40);
    model_attrs[2].setName("INC").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(20).setElementStride(40);
    model_attrs[3].setName("IND").setFormat(nvrhi::Format::RGBA8_UNORM).setOffset(32).setElementStride(40);
    layout_in_model_ = rhi_->createInputLayout(model_attrs, 4);

    if (!layout_in_sprite_ || !layout_in_gs_ || !layout_in_model_) {
        err = "createInputLayout failed";
        return false;
    }

    // Binding layouts (space 0, default VulkanBindingOffsets).
    nvrhi::BindingLayoutDesc d2;
    d2.setVisibility(nvrhi::ShaderType::All);
    d2.setRegisterSpace(0);
    d2.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
    d2.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
    d2.addItem(nvrhi::BindingLayoutItem::Sampler(0));
    bl_2d_ = rhi_->createBindingLayout(d2);
    d2.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
    bl_gs_ = rhi_->createBindingLayout(d2);

    nvrhi::BindingLayoutDesc dm;
    dm.setVisibility(nvrhi::ShaderType::All);
    dm.setRegisterSpace(0);
    dm.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
    dm.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
    dm.addItem(nvrhi::BindingLayoutItem::Sampler(0));
    dm.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
    dm.addItem(nvrhi::BindingLayoutItem::Sampler(1));
    bl_movie_ = rhi_->createBindingLayout(dm);

    nvrhi::BindingLayoutDesc dp;
    dp.setVisibility(nvrhi::ShaderType::All);
    dp.setRegisterSpace(0);
    dp.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
    for (uint32_t i = 0; i < 3; ++i) dp.addItem(nvrhi::BindingLayoutItem::Texture_SRV(i));
    dp.addItem(nvrhi::BindingLayoutItem::Sampler(0));
    bl_post_ = rhi_->createBindingLayout(dp);
    if (!bl_post_) {
        err = "createBindingLayout (post) failed";
        return false;
    }

    nvrhi::BindingLayoutDesc d3;
    d3.setVisibility(nvrhi::ShaderType::All);
    d3.setRegisterSpace(0);
    d3.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
    d3.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
    d3.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
    d3.addItem(nvrhi::BindingLayoutItem::Sampler(0));
    d3.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
    d3.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
    bl_model_ = rhi_->createBindingLayout(d3);

    if (!bl_2d_ || !bl_gs_ || !bl_movie_ || !bl_model_) {
        err = "createBindingLayout failed";
        return false;
    }
    return true;
}

bool NvrhiRenderer::create_pipelines(std::string& err) {
    if (!make_sprite_pipeline(nvrhi::Format::RGBA8_UNORM, ps_.Get(), bl_2d_.Get(), pipe_offscreen_, err)) return false;
    if (!make_sprite_pipeline(dev_->swap_format(), ps_.Get(), bl_2d_.Get(), pipe_swap_, err)) return false;
    if (!make_sprite_pipeline(dev_->swap_format(), ps_.Get(), bl_2d_.Get(), pipe_picture_, err, true)) return false;
    if (!make_sprite_pipeline(nvrhi::Format::RGBA8_UNORM, movie_ps_.Get(), bl_movie_.Get(), pipe_movie_, err)) return false;
    if (!make_post_pipeline(copy_ps_.Get(), nvrhi::Format::RGBA8_UNORM, false, 4, pipe_copy_) ||
        !make_post_pipeline(depth_ps_.Get(), nvrhi::Format::UNKNOWN, true, 1, pipe_depth_) ||
        !make_post_pipeline(fxaa_ps_.Get(), nvrhi::Format::RGBA8_UNORM, false, 1, pipe_fxaa_) ||
        !make_post_pipeline(taa_ps_.Get(), nvrhi::Format::RGBA16_FLOAT, false, 1, pipe_taa_)) {
        err = "createGraphicsPipeline (anti-aliasing) failed";
        return false;
    }
    for (int b = 0; b < kGsBlendCount; ++b) {
        if (!make_gs_pipeline(static_cast<GsBlend>(b), pipe_gs_[b], err)) return false;
    }
    return true;
}

bool NvrhiRenderer::make_sprite_pipeline(nvrhi::Format format, nvrhi::IShader* ps, nvrhi::IBindingLayout* layout,
                                         nvrhi::GraphicsPipelineHandle& out, std::string& err, bool opaque) {
    nvrhi::BlendState::RenderTarget rt;
    rt.blendEnable = !opaque;
    rt.srcBlend = nvrhi::BlendFactor::SrcAlpha;
    rt.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
    rt.blendOp = nvrhi::BlendOp::Add;
    rt.srcBlendAlpha = nvrhi::BlendFactor::One;
    rt.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
    rt.blendOpAlpha = nvrhi::BlendOp::Add;
    rt.colorWriteMask = opaque ? (nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue) : nvrhi::ColorMask::All;

    nvrhi::GraphicsPipelineDesc desc;
    desc.primType = nvrhi::PrimitiveType::TriangleList;
    desc.inputLayout = layout_in_sprite_;
    desc.VS = vs_;
    desc.PS = ps;
    desc.renderState.blendState.targets[0] = rt;
    desc.renderState.depthStencilState.depthTestEnable = false;
    desc.renderState.depthStencilState.depthWriteEnable = false;
    desc.renderState.depthStencilState.stencilEnable = false;
    desc.renderState.rasterState.fillMode = nvrhi::RasterFillMode::Solid;
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.rasterState.frontCounterClockwise = true;
    desc.renderState.rasterState.depthClipEnable = false;
    desc.renderState.rasterState.scissorEnable = false;
    desc.bindingLayouts.push_back(layout);

    nvrhi::FramebufferInfo fb;
    fb.addColorFormat(format);

    out = rhi_->createGraphicsPipeline(desc, fb);
    if (!out) {
        err = "createGraphicsPipeline (sprite) failed";
        return false;
    }
    return true;
}

bool NvrhiRenderer::make_gs_pipeline(GsBlend blend, nvrhi::GraphicsPipelineHandle& out, std::string& err) {
    nvrhi::BlendState::RenderTarget rt;
    rt.blendEnable = true;
    rt.srcBlend = nvrhi::BlendFactor::SrcAlpha;
    rt.destBlend = blend == GsBlend::kNormal ? nvrhi::BlendFactor::InvSrcAlpha
                 : (blend == GsBlend::kHalfAdd || blend == GsBlend::kAdd || blend == GsBlend::kSub)
                     ? nvrhi::BlendFactor::One
                                               : nvrhi::BlendFactor::Zero;
    rt.blendOp = blend == GsBlend::kSub ? nvrhi::BlendOp::ReverseSubtract : nvrhi::BlendOp::Add;
    rt.srcBlendAlpha = nvrhi::BlendFactor::One;
    rt.destBlendAlpha = nvrhi::BlendFactor::Zero;
    rt.blendOpAlpha = nvrhi::BlendOp::Add;
    rt.colorWriteMask = nvrhi::ColorMask::All;

    nvrhi::GraphicsPipelineDesc desc;
    desc.primType = nvrhi::PrimitiveType::TriangleList;
    desc.inputLayout = layout_in_gs_;
    desc.VS = gs_vs_;
    desc.PS = gs_ps_;
    desc.renderState.blendState.targets[0] = rt;
    desc.renderState.depthStencilState.depthTestEnable = false;
    desc.renderState.depthStencilState.depthWriteEnable = false;
    desc.renderState.depthStencilState.stencilEnable = false;
    desc.renderState.rasterState.fillMode = nvrhi::RasterFillMode::Solid;
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.rasterState.frontCounterClockwise = true;
    desc.renderState.rasterState.depthClipEnable = false;
    desc.renderState.rasterState.scissorEnable = false;
    desc.bindingLayouts.push_back(bl_gs_);

    nvrhi::FramebufferInfo fb;
    fb.addColorFormat(nvrhi::Format::RGBA8_UNORM);

    out = rhi_->createGraphicsPipeline(desc, fb);
    if (!out) {
        err = "createGraphicsPipeline (GS) failed";
        return false;
    }
    return true;
}

nvrhi::IGraphicsPipeline* NvrhiRenderer::model_pipeline(const ModelDraw& d, int kind) {
    const int ka = (d.program != 1 && d.keep_alpha) ? 1 : 0;
    nvrhi::GraphicsPipelineHandle& slot =
        d.program == 1 ? pipe_course_[kind][static_cast<int>(d.blend)][static_cast<int>(d.depth)][static_cast<int>(d.cull)]
                       : pipe_model_[kind][static_cast<int>(d.blend)][static_cast<int>(d.depth)][static_cast<int>(d.cull)][ka];
    if (!slot) {
        std::string err;
        if (!make_model_pipeline(static_cast<PassKind>(kind), d.blend, d.depth, d.cull, d.program, ka != 0, slot, err)) {
            log_error("nvrhi model pipeline: %s", err.c_str());
            return nullptr;
        }
    }
    return slot.Get();
}

bool NvrhiRenderer::make_model_pipeline(PassKind kind, ModelBlend blend, ModelDepth depth, ModelCull cull, int program, bool keep_alpha,
                                        nvrhi::GraphicsPipelineHandle& out, std::string& err) {
    nvrhi::BlendState::RenderTarget rt;
    rt.blendEnable = blend != ModelBlend::kOpaque;
    switch (blend) {
    case ModelBlend::kNormal:
        rt.srcBlend = nvrhi::BlendFactor::SrcAlpha;
        rt.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
        break;
    case ModelBlend::kAdd:
        rt.srcBlend = nvrhi::BlendFactor::SrcAlpha;
        rt.destBlend = nvrhi::BlendFactor::One;
        break;
    case ModelBlend::kPremul:
        rt.srcBlend = nvrhi::BlendFactor::One;
        rt.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
        break;
    case ModelBlend::kSubtract:
        rt.srcBlend = nvrhi::BlendFactor::One;
        rt.destBlend = nvrhi::BlendFactor::One;
        break;
    case ModelBlend::kSubAlpha:
        rt.srcBlend = nvrhi::BlendFactor::SrcAlpha;
        rt.destBlend = nvrhi::BlendFactor::One;
        break;
    case ModelBlend::kDstAlpha:
        rt.srcBlend = nvrhi::BlendFactor::DstAlpha;
        rt.destBlend = nvrhi::BlendFactor::Zero;
        break;
    case ModelBlend::kSubScale:
        rt.srcBlend = nvrhi::BlendFactor::One;
        rt.destBlend = nvrhi::BlendFactor::SrcAlpha;
        break;
    case ModelBlend::kEnvDstAlpha:
        rt.srcBlend = nvrhi::BlendFactor::DstAlpha;
        rt.destBlend = nvrhi::BlendFactor::One;
        break;
    default:
        rt.srcBlend = nvrhi::BlendFactor::One;
        rt.destBlend = nvrhi::BlendFactor::Zero;
        break;
    }
    rt.blendOp = blend == ModelBlend::kSubtract || blend == ModelBlend::kSubScale || blend == ModelBlend::kSubAlpha ? nvrhi::BlendOp::ReverseSubtract : nvrhi::BlendOp::Add;
    rt.srcBlendAlpha = nvrhi::BlendFactor::One;
    rt.destBlendAlpha = nvrhi::BlendFactor::Zero;
    rt.blendOpAlpha = nvrhi::BlendOp::Add;
    rt.colorWriteMask = keep_alpha
                            ? (nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue)
                            : nvrhi::ColorMask::All;

    nvrhi::GraphicsPipelineDesc desc;
    desc.primType = nvrhi::PrimitiveType::TriangleList;
    desc.inputLayout = layout_in_model_;
    const bool taa = kind == kTaaPass;
    desc.VS = program == 1 ? (taa ? course_taa_vs_ : course_vs_) : (taa ? model_taa_vs_ : model_vs_);
    desc.PS = program == 1 ? (taa ? course_taa_ps_ : course_ps_) : (taa ? model_taa_ps_ : model_ps_);
    if (taa) {   // see-through things leave the movement of what lies behind them
        nvrhi::BlendState::RenderTarget mv;
        mv.colorWriteMask = blend == ModelBlend::kOpaque || depth == ModelDepth::kWrite ? nvrhi::ColorMask::All : static_cast<nvrhi::ColorMask>(0);
        desc.renderState.blendState.targets[1] = mv;
    }
    desc.renderState.rasterState.multisampleEnable = kind == kMsPass;
    desc.renderState.blendState.targets[0] = rt;
    desc.renderState.rasterState.fillMode = nvrhi::RasterFillMode::Solid;
    desc.renderState.rasterState.cullMode = cull == ModelCull::kFront ? nvrhi::RasterCullMode::Front
                                          : cull == ModelCull::kBack ? nvrhi::RasterCullMode::Back
                                                                     : nvrhi::RasterCullMode::None;
    desc.renderState.rasterState.frontCounterClockwise = true;
    desc.renderState.rasterState.depthClipEnable = false;
    desc.renderState.rasterState.scissorEnable = false;
    desc.renderState.depthStencilState.depthTestEnable = true;
    desc.renderState.depthStencilState.depthWriteEnable =
        program == 1 ? (depth == ModelDepth::kWrite) : (depth != ModelDepth::kTestOnly);
    desc.renderState.depthStencilState.depthFunc =
        depth == ModelDepth::kAlwaysWrite ? nvrhi::ComparisonFunc::Always
                                          : nvrhi::ComparisonFunc::GreaterOrEqual;
    desc.renderState.depthStencilState.stencilEnable = false;
    desc.bindingLayouts.push_back(bl_model_);

    nvrhi::FramebufferInfo fb;
    fb.addColorFormat(nvrhi::Format::RGBA8_UNORM);
    if (taa) fb.addColorFormat(nvrhi::Format::RG16_FLOAT);
    fb.setDepthFormat(nvrhi::Format::D32);
    if (kind == kMsPass) fb.setSampleCount(4);

    out = rhi_->createGraphicsPipeline(desc, fb);
    if (!out) {
        err = "createGraphicsPipeline (model) failed";
        return false;
    }
    return true;
}

nvrhi::IFramebuffer* NvrhiRenderer::get_color_fb(TexObj* t, std::string& err) {
    if (!t->fb) {
        nvrhi::FramebufferDesc fd;
        fd.addColorAttachment(t->tex.Get());
        t->fb = rhi_->createFramebuffer(fd);
        if (!t->fb) {
            err = "createFramebuffer (color) failed";
            return nullptr;
        }
    }
    return t->fb.Get();
}

nvrhi::IFramebuffer* NvrhiRenderer::get_depth_fb(TexObj* color, TexObj* depth, std::string& err) {
    if (!color->depth_fb || color->depth_of != depth->tex.Get()) {
        nvrhi::FramebufferDesc fd;
        fd.addColorAttachment(color->tex.Get());
        fd.setDepthAttachment(depth->tex.Get());
        color->depth_fb = rhi_->createFramebuffer(fd);
        color->depth_of = color->depth_fb ? depth->tex.Get() : nullptr;
        if (!color->depth_fb) {
            err = "createFramebuffer (color+depth) failed";
            return nullptr;
        }
    }
    return color->depth_fb.Get();
}

nvrhi::IBindingSet* NvrhiRenderer::get_set_2d(TexObj* t, bool linear) {
    const int idx = linear ? 1 : 0;
    if (!t->sets_2d[idx]) {
        nvrhi::BindingSetDesc bsd;
        bsd.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, cb_2d_.buf.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(0, t->tex.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Sampler(0, linear ? sampler_linear_.Get() : sampler_nearest_.Get()));
        t->sets_2d[idx] = rhi_->createBindingSet(bsd, bl_2d_.Get());
    }
    return t->sets_2d[idx].Get();
}

nvrhi::IBindingSet* NvrhiRenderer::get_set_gs(TexObj* t, TexObj* depth) {
    if (!t->set_gs || t->gs_depth != depth->tex) {
        t->gs_depth = depth->tex;
        nvrhi::BindingSetDesc bsd;
        bsd.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, cb_2d_.buf.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(0, t->tex.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Sampler(0, sampler_linear_.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depth->tex.Get()));
        t->set_gs = rhi_->createBindingSet(bsd, bl_gs_.Get());
    }
    return t->set_gs.Get();
}

nvrhi::IBindingSet* NvrhiRenderer::get_set_model(TexObj* t, int sampler_idx, bool course, TexObj* light, TexObj* mask) {
    const int idx = sampler_idx & 3;
    nvrhi::BindingSetHandle& slot = course ? t->sets_course[idx] : t->sets_model[idx];
    if (!slot || (course && (t->course_light[idx] != light->tex || t->course_mask[idx] != mask->tex))) {
        if (course) {
            t->course_light[idx] = light->tex;
            t->course_mask[idx] = mask->tex;
        }
        nvrhi::BindingSetDesc bsd;
        bsd.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, (course ? cb_course_vs_ : cb_model_vs_).buf.Get()));
        bsd.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, (course ? cb_course_ps_ : cb_model_ps_).buf.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(0, t->tex.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Sampler(0, sampler_model_[idx].Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(1, light->tex.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(2, mask->tex.Get()));
        slot = rhi_->createBindingSet(bsd, bl_model_.Get());
    }
    return slot.Get();
}

void NvrhiRenderer::reset_cb_caches() {
    cb_2d_.valid = false;
    cb_post_.valid = false;
    cb_model_vs_.valid = false;
    cb_model_ps_.valid = false;
    cb_course_vs_.valid = false;
    cb_course_ps_.valid = false;
}

void NvrhiRenderer::update_cb(CachedCb& cb, const void* data, size_t size) {
    if (!cb.valid || std::memcmp(cb.last.data(), data, size) != 0) {
        cmd_->writeBuffer(cb.buf.Get(), data, size);
        std::memcpy(cb.last.data(), data, size);
        cb.valid = true;
    }
}

bool NvrhiRenderer::ensure_upload_open(std::string& err) {
    if (!upload_cmd_) {
        err = "upload command list is not initialized";
        return false;
    }
    if (!upload_open_) {
        upload_cmd_->open();
        upload_open_ = true;
    }
    return true;
}

void NvrhiRenderer::flush_uploads() {
    if (!upload_open_ || !upload_cmd_ || !rhi_) return;
    upload_cmd_->close();
    nvrhi::ICommandList* lists[] = {upload_cmd_.Get()};
    rhi_->executeCommandLists(lists, 1);
    upload_open_ = false;
    upload_bytes_ = 0;
}

bool NvrhiRenderer::ensure_vertex_capacity(uint32_t bytes, std::string& err) {
    if (bytes == 0) bytes = 64;
    if (vbuf_ && vbuf_cap_ >= bytes) return true;
    nvrhi::BufferDesc bd;
    bd.byteSize = bytes;
    bd.isVertexBuffer = true;
    bd.initialState = nvrhi::ResourceStates::VertexBuffer;
    bd.keepInitialState = true;
    bd.debugName = "dynamic_vb";
    nvrhi::BufferHandle nb = rhi_->createBuffer(bd);
    if (!nb) {
        err = "createBuffer (dynamic vertex buffer) failed";
        return false;
    }
    vbuf_ = std::move(nb);
    vbuf_cap_ = bytes;
    return true;
}

bool NvrhiRenderer::create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err) {
    nvrhi::TextureDesc td;
    td.width = static_cast<uint32_t>(w);
    td.height = static_cast<uint32_t>(h);
    td.format = nvrhi::Format::RGBA8_UNORM;
    td.isShaderResource = true;
    td.initialState = nvrhi::ResourceStates::ShaderResource;
    td.keepInitialState = true;
    nvrhi::TextureHandle tex = rhi_->createTexture(td);
    if (!tex) {
        err = "createTexture failed";
        return false;
    }
    if (!ensure_upload_open(err)) return false;
    const size_t row_pitch = static_cast<size_t>(w) * 4;
    upload_cmd_->writeTexture(tex.Get(), 0, 0, rgba, row_pitch);
    upload_bytes_ += row_pitch * static_cast<size_t>(h);
    if (upload_bytes_ > kUploadFlushBytes) flush_uploads();

    TexObj* obj = new TexObj();
    obj->tex = std::move(tex);
    out.tex = gpu_tex_ptr(obj);
    out.w = w;
    out.h = h;
    return true;
}

nvrhi::TextureHandle NvrhiRenderer::make_target(int w, int h, bool depth, int samples) {
    nvrhi::TextureDesc td;
    if (samples > 1) {
        td.sampleCount = static_cast<uint32_t>(samples);
        td.dimension = nvrhi::TextureDimension::Texture2DMS;
    }
    td.width = static_cast<uint32_t>(w);
    td.height = static_cast<uint32_t>(h);
    td.isRenderTarget = true;
    td.isShaderResource = true;
    td.keepInitialState = true;
    if (depth) {
        td.format = nvrhi::Format::D32;
        td.isTypeless = true;
        td.initialState = nvrhi::ResourceStates::DepthWrite;
        td.useClearValue = true;
        td.clearValue = nvrhi::Color(0.0f);
    } else {
        td.format = nvrhi::Format::RGBA8_UNORM;
        td.initialState = nvrhi::ResourceStates::ShaderResource;
    }
    return rhi_->createTexture(td);
}

bool NvrhiRenderer::add_target(int w, int h, bool depth, bool screen, GpuTexture& out, std::string& err) {
    screen = screen || (w == kTargetW && h == kTargetH);
    const int scale = screen ? scale_ : 1;
    nvrhi::TextureHandle tex = make_target(w * scale, h * scale, depth);
    if (!tex) {
        err = depth ? "createTexture (depth target) failed" : "createTexture (render target) failed";
        return false;
    }
    TexObj* obj = new TexObj();
    obj->tex = std::move(tex);
    obj->w = w;
    obj->h = h;
    obj->scale = scale;
    obj->depth = depth;
    obj->screen = screen;
    if (screen) screen_targets_.push_back(obj);
    out.tex = gpu_tex_ptr(obj);
    out.w = w;
    out.h = h;
    return true;
}

bool NvrhiRenderer::create_render_target(int w, int h, GpuTexture& out, std::string& err, bool screen) {
    return add_target(w, h, false, screen, out, err);
}

bool NvrhiRenderer::create_depth_target(int w, int h, GpuTexture& out, std::string& err, bool screen) {
    return add_target(w, h, true, screen, out, err);
}

bool NvrhiRenderer::make_staging(std::string& err) {
    nvrhi::TextureDesc d;
    d.width = static_cast<uint32_t>(kTargetW * scale_);
    d.height = static_cast<uint32_t>(kTargetH * scale_);
    d.format = nvrhi::Format::RGBA8_UNORM;
    d.debugName = "capture_staging";
    staging_ = rhi_->createStagingTexture(d, nvrhi::CpuAccessMode::Read);
    if (!staging_) err = "createStagingTexture failed";
    return staging_ != nullptr;
}

// Makes the targets of the picture again in the new size. The scenes redraw them every frame; what was in them is lost.
bool NvrhiRenderer::apply_render_scale(int scale, std::string& err) {
    if (scale == scale_) return true;
    flush_uploads();
    rhi_->waitForIdle();
    std::vector<nvrhi::TextureHandle> made;
    for (const TexObj* t : screen_targets_) {
        made.push_back(make_target(t->w * scale, t->h * scale, t->depth));
        if (!made.back()) {
            // Too large for the video memory: keep the size in use.
            log_error("render scale %d: createTexture failed, staying at %d", scale, scale_);
            if (aa_setting_ == AntiAliasing::kSsaa) aa_setting_ = AntiAliasing::kNone;
            else scale_setting_ = scale_;
            return true;
        }
    }
    cmd_->open();
    for (size_t i = 0; i < screen_targets_.size(); ++i) {
        TexObj* t = screen_targets_[i];
        const int w = t->w, h = t->h;
        const bool depth = t->depth;
        *t = TexObj{};   // drops the framebuffers and binding sets of the old texture
        t->tex = made[i];
        t->w = w;
        t->h = h;
        t->scale = scale;
        t->depth = depth;
        t->screen = true;
        if (depth) cmd_->clearDepthStencilTexture(t->tex.Get(), nvrhi::AllSubresources, true, 0.0f, false, 0);
        else cmd_->clearTextureFloat(t->tex.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
    }
    cmd_->close();
    nvrhi::ICommandList* lists[] = {cmd_.Get()};
    rhi_->executeCommandLists(lists, 1);
    scale_ = scale;
    log_info("render scale: %d (%d x %d)", scale_, kTargetW * scale_, kTargetH * scale_);
    return make_staging(err);
}

void NvrhiRenderer::release_texture(GpuTexture& t) {
    if (t.tex) {
        TexObj* obj = reinterpret_cast<TexObj*>(t.tex);
        std::erase(screen_targets_, obj);
        delete obj;
    }
    t = GpuTexture{};
}

bool NvrhiRenderer::create_static_buffer(const void* data, uint32_t bytes, BufferUsage usage,
                                         GpuBufferObj*& out, std::string& err) {
    nvrhi::BufferDesc bd;
    bd.byteSize = bytes;
    if (usage == BufferUsage::kVertex) {
        bd.isVertexBuffer = true;
        bd.initialState = nvrhi::ResourceStates::VertexBuffer;
    } else {
        bd.isIndexBuffer = true;
        bd.initialState = nvrhi::ResourceStates::IndexBuffer;
    }
    bd.keepInitialState = true;
    nvrhi::BufferHandle buf = rhi_->createBuffer(bd);
    if (!buf) {
        err = "createBuffer (static buffer) failed";
        out = nullptr;
        return false;
    }
    if (!ensure_upload_open(err)) {
        out = nullptr;
        return false;
    }
    upload_cmd_->writeBuffer(buf.Get(), data, bytes);
    upload_bytes_ += bytes;
    if (upload_bytes_ > kUploadFlushBytes) flush_uploads();

    BufObj* obj = new BufObj();
    obj->buf = std::move(buf);
    out = gpu_buf_ptr(obj);
    return true;
}

void NvrhiRenderer::release_buffer(GpuBufferObj*& b) {
    if (b) {
        delete reinterpret_cast<BufObj*>(b);
        b = nullptr;
    }
}

// ------------------------------------------------------------ anti-aliasing (DESIGN.md 23)

NvrhiRenderer::PassKind NvrhiRenderer::pass_kind(const TexObj* color) const {
    if (!color->screen) return kPlainPass;
    return aa_ == AntiAliasing::kMsaa ? kMsPass : aa_ == AntiAliasing::kTaa ? kTaaPass : kPlainPass;
}

// Halton sequence, 0..1.
static float halton(uint32_t i, uint32_t base) {
    float f = 1.0f, r = 0.0f;
    for (; i > 0; i /= base) {
        f /= static_cast<float>(base);
        r += f * static_cast<float>(i % base);
    }
    return r;
}

void NvrhiRenderer::start_aa_frame() {
    ++frame_;
    if (aa_ != aa_setting_) {
        aa_ = aa_setting_;
        for (TexObj* t : screen_targets_) {
            t->ms = t->move = nullptr;
            t->ms_fb = t->move_fb = nullptr;
            t->ms_depth = t->move_depth = nullptr;
            t->ms_newer = t->ms_valid = false;
            t->post[0].reset();
            t->post[1].reset();
            t->post_frame = 0;
        }
        mat_now_.clear();
        log_info("anti-aliasing: %s", aa_name(aa_));
    }
    if (aa_ != AntiAliasing::kTaa) return;
    const uint32_t k = static_cast<uint32_t>(frame_ % 8) + 1;
    jitter_[0] = halton(k, 2) - 0.5f;
    jitter_[1] = halton(k, 3) - 0.5f;
    std::swap(mat_now_, mat_before_);
    mat_now_.clear();
    mat_count_.clear();
}

bool NvrhiRenderer::make_post_pipeline(nvrhi::IShader* ps, nvrhi::Format color, bool depth, int samples, nvrhi::GraphicsPipelineHandle& out) {
    nvrhi::GraphicsPipelineDesc desc;
    desc.primType = nvrhi::PrimitiveType::TriangleList;
    desc.VS = post_vs_;
    desc.PS = ps;
    desc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::None;
    desc.renderState.rasterState.depthClipEnable = false;
    desc.renderState.rasterState.multisampleEnable = samples > 1;
    desc.renderState.depthStencilState.depthTestEnable = depth;
    desc.renderState.depthStencilState.depthWriteEnable = depth;
    desc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::Always;
    desc.renderState.depthStencilState.stencilEnable = false;
    desc.bindingLayouts.push_back(bl_post_);
    nvrhi::FramebufferInfo fb;
    if (depth) fb.setDepthFormat(nvrhi::Format::D32);
    else fb.addColorFormat(color);
    fb.setSampleCount(static_cast<uint32_t>(samples));
    out = rhi_->createGraphicsPipeline(desc, fb);
    return out != nullptr;
}

void NvrhiRenderer::post_draw(nvrhi::IGraphicsPipeline* pipe, nvrhi::IFramebuffer* fb, const TexObj* size, nvrhi::ITexture* t0, nvrhi::ITexture* t1,
                              nvrhi::ITexture* t2, bool history) {
    TexObj* white = reinterpret_cast<TexObj*>(white_.tex);
    const float w = static_cast<float>(size->w * size->scale), h = static_cast<float>(size->h * size->scale);
    const float c[4] = {1.0f / w, 1.0f / h, static_cast<float>(size->scale), history ? 1.0f : 0.0f};
    update_cb(cb_post_, c, sizeof(c));
    nvrhi::BindingSetDesc bsd;
    bsd.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, cb_post_.buf.Get()));
    bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(0, t0));
    bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(1, t1 ? t1 : white->tex.Get()));
    bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(2, t2 ? t2 : white->tex.Get()));
    bsd.addItem(nvrhi::BindingSetItem::Sampler(0, sampler_linear_.Get()));
    nvrhi::BindingSetHandle bs = rhi_->createBindingSet(bsd, bl_post_.Get());
    if (!bs || !fb || !pipe) {
        log_error("nvrhi post_draw: cannot draw");
        return;
    }
    nvrhi::GraphicsState state;
    state.pipeline = pipe;
    state.framebuffer = fb;
    state.viewport.addViewportAndScissorRect(nvrhi::Viewport(w, h));
    state.bindings.push_back(bs.Get());
    cmd_->setGraphicsState(state);
    nvrhi::DrawArguments da;
    da.vertexCount = 3;
    cmd_->draw(da);
}

nvrhi::IFramebuffer* NvrhiRenderer::begin_ms(TexObj* color, TexObj* depth, const ModelPass& mp) {
    for (TexObj* t : {color, depth}) {
        if (t->ms) continue;
        t->ms = make_target(t->w * t->scale, t->h * t->scale, t->depth, 4);
        t->ms_valid = t->ms_newer = false;
        if (!t->ms) return nullptr;
    }
    if (!color->ms_fb || color->ms_depth != depth->ms.Get()) {
        nvrhi::FramebufferDesc fd;
        fd.addColorAttachment(color->ms.Get());
        fd.setDepthAttachment(depth->ms.Get());
        color->ms_fb = rhi_->createFramebuffer(fd);
        color->ms_depth = depth->ms.Get();
        if (!color->ms_fb) return nullptr;
    }
    if (mp.clear_color) {
        cmd_->clearTextureFloat(color->ms.Get(), nvrhi::AllSubresources, make_color(mp.clear_rgba));
    } else if (!color->ms_valid) {   // something was drawn into the picture between two passes
        nvrhi::FramebufferDesc fd;
        fd.addColorAttachment(color->ms.Get());
        nvrhi::FramebufferHandle fb = rhi_->createFramebuffer(fd);
        post_draw(pipe_copy_.Get(), fb.Get(), color, color->tex.Get(), nullptr, nullptr, false);
    }
    if (mp.clear_depth || !depth->ms_valid) cmd_->clearDepthStencilTexture(depth->ms.Get(), nvrhi::AllSubresources, true, 0.0f, false, 0);
    color->ms_valid = depth->ms_valid = true;
    color->ms_newer = depth->ms_newer = true;
    return color->ms_fb.Get();
}

nvrhi::IFramebuffer* NvrhiRenderer::begin_taa(TexObj* color, TexObj* depth, const ModelPass& mp) {
    if (!color->move) {
        nvrhi::TextureDesc td;
        td.width = static_cast<uint32_t>(color->w * color->scale);
        td.height = static_cast<uint32_t>(color->h * color->scale);
        td.format = nvrhi::Format::RG16_FLOAT;
        td.isRenderTarget = td.isShaderResource = td.keepInitialState = true;
        td.initialState = nvrhi::ResourceStates::ShaderResource;
        color->move = rhi_->createTexture(td);
        if (!color->move) return nullptr;
    }
    if (!color->move_fb || color->move_depth != depth->tex.Get()) {
        nvrhi::FramebufferDesc fd;
        fd.addColorAttachment(color->tex.Get());
        fd.addColorAttachment(color->move.Get());
        fd.setDepthAttachment(depth->tex.Get());
        color->move_fb = rhi_->createFramebuffer(fd);
        color->move_depth = depth->tex.Get();
        if (!color->move_fb) return nullptr;
    }
    if (mp.clear_color || color->move_frame != frame_) {
        cmd_->clearTextureFloat(color->move.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f));
        color->move_frame = frame_;
    }
    return color->move_fb.Get();
}

// Brings tex up to date with the multisampled one.
void NvrhiRenderer::resolve_ms(TexObj* t) {
    if (!t->ms_newer) return;
    t->ms_newer = false;
    if (!t->depth) {
        cmd_->resolveTexture(t->tex.Get(), nvrhi::AllSubresources, t->ms.Get(), nvrhi::AllSubresources);
        return;
    }
    if (!t->fb) {
        nvrhi::FramebufferDesc fd;
        fd.setDepthAttachment(t->tex.Get());
        t->fb = rhi_->createFramebuffer(fd);
    }
    post_draw(pipe_depth_.Get(), t->fb.Get(), t, t->ms.Get(), nullptr, nullptr, false);
}

// The finished 3D picture after FXAA or TAA; t itself with the other settings or if it holds no 3D of this frame.
NvrhiRenderer::TexObj* NvrhiRenderer::anti_aliased(TexObj* t) {
    const bool taa = aa_ == AntiAliasing::kTaa;
    if (!t->screen || t->model_frame != frame_ || (!taa && aa_ != AntiAliasing::kFxaa)) return t;
    if (t->post_frame == frame_) {
        if (!t->post_stale) return t->post[t->post_at].get();
        if (taa) return t;   // a second picture in the same target (course map over the GARAGE): its passes are not shifted, see before_matrix
    }
    const int to = taa ? 1 - t->post_at : 0;
    for (int i = 0; i < (taa ? 2 : 1); ++i) {
        if (t->post[i]) continue;
        auto o = std::make_unique<TexObj>();
        nvrhi::TextureDesc td;
        td.width = static_cast<uint32_t>(t->w * t->scale);
        td.height = static_cast<uint32_t>(t->h * t->scale);
        td.format = taa ? nvrhi::Format::RGBA16_FLOAT : nvrhi::Format::RGBA8_UNORM;   // TAA adds a tenth per frame: 8 bits would stop short
        td.isRenderTarget = td.isShaderResource = td.keepInitialState = true;
        td.initialState = nvrhi::ResourceStates::ShaderResource;
        o->tex = rhi_->createTexture(td);
        if (!o->tex) return t;
        o->w = t->w;
        o->h = t->h;
        o->scale = t->scale;
        t->post[i] = std::move(o);
    }
    TexObj* out = t->post[to].get();
    std::string err;
    nvrhi::IFramebuffer* fb = get_color_fb(out, err);
    if (taa) {
        post_draw(pipe_taa_.Get(), fb, t, t->tex.Get(), t->post[1 - to]->tex.Get(), t->move.Get(), t->post_frame + 1 == frame_);
    } else {
        post_draw(pipe_fxaa_.Get(), fb, t, t->tex.Get(), nullptr, nullptr, false);
    }
    t->post_at = to;
    t->post_frame = frame_;
    t->post_stale = false;
    return out;
}

// Finds the matrix that the same draw had in the frame before: same target and geometry, same turn among equal ones (wheels).
void NvrhiRenderer::before_matrix(const TexObj* color, const ModelDraw& d, const float* now, float* taa, float* before) {
    const auto mix = [](uint64_t h, uint64_t v) {
        h = (h ^ v) * 0x9E3779B97F4A7C15ull;
        return h ^ (h >> 29);
    };
    uint64_t key = mix(mix(mix(mix(1, reinterpret_cast<uintptr_t>(color)), reinterpret_cast<uintptr_t>(d.vb)), reinterpret_cast<uintptr_t>(d.ib)),
                       (static_cast<uint64_t>(d.first_index) << 32) | d.index_count);
    key = mix(key, mat_count_[key]++);
    std::array<float, 16>& m = mat_now_[key];
    std::memcpy(m.data(), now, sizeof(m));
    const float shift = color->post_frame == frame_ ? 0.0f : 1.0f / static_cast<float>(color->scale);
    taa[0] = jitter_[0] * shift;
    taa[1] = jitter_[1] * shift;
    const auto it = mat_before_.find(key);
    taa[2] = it != mat_before_.end() ? 1.0f : 0.0f;
    if (it != mat_before_.end()) std::memcpy(before, it->second.data(), sizeof(m));
}

void NvrhiRenderer::draw_batch(const SpriteBatch& batch, nvrhi::IFramebuffer* fb, nvrhi::IGraphicsPipeline* pipe,
                               uint32_t base_vertex, int target_w, int target_h, int scale) {
    const float s = static_cast<float>(scale);
    const float xf[8] = {2.0f / static_cast<float>(target_w), -2.0f / static_cast<float>(target_h), -1.0f, 1.0f, s, 1.0f, 1.0f, pipe == pipe_swap_.Get() ? 1.0f : 0.0f};
    update_cb(cb_2d_, xf, sizeof(xf));

    nvrhi::ViewportState vp;
    vp.addViewportAndScissorRect(nvrhi::Viewport(static_cast<float>(target_w * scale), static_cast<float>(target_h * scale)));
    nvrhi::VertexBufferBinding vb{vbuf_.Get(), 0, 0};

    for (const SpriteDraw& d : batch.draws()) {
        TexObj* t = reinterpret_cast<TexObj*>(d.tex);
        if (!t) continue;
        nvrhi::IBindingSet* bs = get_set_2d(t, d.linear || scale > 1);
        if (!bs) continue;

        nvrhi::GraphicsState gs;
        gs.pipeline = pipe == pipe_swap_.Get() && t == target_ ? pipe_picture_.Get() : pipe;
        gs.framebuffer = fb;
        gs.viewport = vp;
        gs.bindings.push_back(bs);
        gs.vertexBuffers.push_back(vb);
        cmd_->setGraphicsState(gs);

        nvrhi::DrawArguments da;
        da.vertexCount = d.count;
        da.startVertexLocation = base_vertex + d.first;
        cmd_->draw(da);
    }
}

void NvrhiRenderer::draw_gs(const GsBatch& gs, uint32_t vb_offset) {
    std::string err;
    for (const GsOp& op : gs.ops()) {
        if (op.model) {
            if (op.model->color && op.model->depth && !op.model->draws.empty()) draw_models(*op.model);
            continue;
        }
        TexObj* tgt = op.target ? reinterpret_cast<TexObj*>(op.target->tex) : nullptr;
        if (!tgt) continue;
        if (op.clear) {
            cmd_->clearTextureFloat(tgt->tex.Get(), nvrhi::AllSubresources, make_color(op.clear_rgba));
            tgt->ms_newer = tgt->ms_valid = false;
            tgt->post_stale = true;
            continue;
        }
        nvrhi::IFramebuffer* fb = get_color_fb(tgt, err);
        if (!fb) {
            log_error("nvrhi draw_gs: %s", err.c_str());
            continue;
        }
        TexObj* tex_obj = op.tex ? reinterpret_cast<TexObj*>(op.tex->tex) : reinterpret_cast<TexObj*>(white_.tex);
        if (!tex_obj) continue;
        TexObj* depth_obj = reinterpret_cast<TexObj*>(op.depth ? op.depth->tex : white_.tex);
        for (TexObj* t : {tgt, tex_obj, depth_obj}) resolve_ms(t);
        tgt->ms_valid = false;
        tgt->post_stale = true;
        if (tgt->w == kTargetW && tgt->h == kTargetH && tex_obj->screen) {
            // The 3D picture goes into the frame here. A copy that comes back into it later (the ghost car) is not the finished picture.
            const auto back = [&](const GsOp& o) { return !o.model && !o.clear && o.target && o.target->tex == op.tex->tex && o.tex && o.tex->tex == op.target->tex; };
            if (std::none_of(gs.ops().begin() + (&op - gs.ops().data()) + 1, gs.ops().end(), back)) tex_obj = anti_aliased(tex_obj);
        }
        const float xf[8] = {2.0f / static_cast<float>(op.target->w), -2.0f / static_cast<float>(op.target->h), -1.0f, 1.0f,
                             static_cast<float>(tgt->scale), static_cast<float>(tex_obj->scale), static_cast<float>(depth_obj->scale), 0.0f};
        update_cb(cb_2d_, xf, sizeof(xf));
        nvrhi::IBindingSet* bs = get_set_gs(tex_obj, depth_obj);
        if (!bs) continue;

        nvrhi::ViewportState vp;
        vp.addViewportAndScissorRect(
            nvrhi::Viewport(static_cast<float>(op.target->w * tgt->scale), static_cast<float>(op.target->h * tgt->scale)));

        nvrhi::GraphicsState state;
        state.pipeline = pipe_gs_[static_cast<int>(op.blend)].Get();
        state.framebuffer = fb;
        state.viewport = vp;
        state.bindings.push_back(bs);
        state.vertexBuffers.push_back(nvrhi::VertexBufferBinding{vbuf_.Get(), 0, vb_offset});
        cmd_->setGraphicsState(state);

        nvrhi::DrawArguments da;
        da.vertexCount = op.count;
        da.startVertexLocation = op.first;
        cmd_->draw(da);
    }
}

void NvrhiRenderer::draw_models(const ModelPass& mp) {
    TexObj* color = reinterpret_cast<TexObj*>(mp.color->tex);
    TexObj* depth = reinterpret_cast<TexObj*>(mp.depth->tex);
    if (!color || !depth) return;

    const PassKind kind = pass_kind(color);
    color->model_frame = frame_;
    color->post_stale = true;
    if (mp.clear_color && kind != kMsPass) {
        cmd_->clearTextureFloat(color->tex.Get(), nvrhi::AllSubresources, make_color(mp.clear_rgba));
    }
    if (mp.clear_depth && kind != kMsPass) {
        cmd_->clearDepthStencilTexture(depth->tex.Get(), nvrhi::AllSubresources, true, 0.0f, false, 0);
    }

    std::string err;
    nvrhi::IFramebuffer* fb = kind == kMsPass ? begin_ms(color, depth, mp) : kind == kTaaPass ? begin_taa(color, depth, mp) : get_depth_fb(color, depth, err);
    if (!fb) {
        log_error("nvrhi draw_models: %s", err.c_str());
        return;
    }

    nvrhi::ViewportState vp;
    vp.addViewportAndScissorRect(
        nvrhi::Viewport(static_cast<float>(mp.color->w * color->scale), static_cast<float>(mp.color->h * color->scale)));

    for (const ModelDraw& d : mp.draws) {
        nvrhi::IGraphicsPipeline* pipe = model_pipeline(d, kind);
        if (!pipe) continue;
        BufObj* vb = reinterpret_cast<BufObj*>(d.vb);
        BufObj* ib = reinterpret_cast<BufObj*>(d.ib);
        if (!vb || !ib) continue;

        const bool course = (d.program == 1);
        if (course) {
            CourseVsUniform cvs = d.cvs;
            CoursePsUniform cps = d.cps;
            cvs.rs[0] = cps.rs[0] = static_cast<float>(color->scale);
            if (kind == kTaaPass) before_matrix(color, d, d.cvs.mvp, cvs.taa, cvs.before);
            update_cb(cb_course_vs_, &cvs, sizeof(cvs));
            update_cb(cb_course_ps_, &cps, sizeof(cps));
        } else {
            ModelVsUniform mvs = d.vs;
            mvs.xyoff[2] = static_cast<float>(color->scale);
            if (kind == kTaaPass) before_matrix(color, d, d.vs.screen, mvs.taa, mvs.before);
            update_cb(cb_model_vs_, &mvs, sizeof(mvs));
            update_cb(cb_model_ps_, &d.ps, sizeof(d.ps));
        }

        TexObj* tex_obj = d.tex ? reinterpret_cast<TexObj*>(d.tex) : reinterpret_cast<TexObj*>(white_.tex);
        if (!tex_obj) continue;
        nvrhi::IBindingSet* bs = get_set_model(tex_obj, d.sampler & 3, course, reinterpret_cast<TexObj*>(d.light ? d.light : white_.tex),
                                                reinterpret_cast<TexObj*>(d.mask ? d.mask : white_.tex));
        if (!bs) continue;

        nvrhi::GraphicsState state;
        state.pipeline = pipe;
        state.framebuffer = fb;
        state.viewport = vp;
        state.bindings.push_back(bs);
        state.vertexBuffers.push_back(nvrhi::VertexBufferBinding{vb->buf.Get(), 0, 0});
        state.indexBuffer = nvrhi::IndexBufferBinding{ib->buf.Get(), nvrhi::Format::R32_UINT, 0};
        cmd_->setGraphicsState(state);

        nvrhi::DrawArguments da;
        da.vertexCount = d.index_count;
        da.startIndexLocation = d.first_index;
        cmd_->drawIndexed(da);
    }
}

bool NvrhiRenderer::render(const SpriteBatch& batch, const GsBatch& gs, const MoviePass* movie, const ModelPass* models,
                           std::vector<uint8_t>* capture, std::string& err) try {
    // Acquire the back buffer before recording. Skip while minimised; scene still renders and captures.
    nvrhi::ITexture* swap_tex = nullptr;
    int sw = 0, sh = 0;
    const SDL_WindowFlags wflags = SDL_GetWindowFlags(window_);
    if (!(wflags & SDL_WINDOW_MINIMIZED)) {
        SDL_GetWindowSizeInPixels(window_, &sw, &sh);
        if (sw > 0 && sh > 0) {
            swap_tex = dev_->acquire(sw, sh, err);
            if (!swap_tex && !err.empty()) return false;
        }
    }

    int want = scale_setting_;
    if (want <= 0) {   // automatic: enough pixels for the picture on the window (a quarter less is taken as enough)
        want = aa_ == AntiAliasing::kSsaa ? scale_ / 2 : scale_;
        if (swap_tex) {
            const RectF r = letterbox_rect(sw, sh);
            want = static_cast<int>(std::ceil(std::max(r.w / kTargetW, r.h / kTargetH) - 0.25f));
        }
    }
    want = std::clamp(want, 1, static_cast<int>(kMaxScale)) * (aa_setting_ == AntiAliasing::kSsaa ? 2 : 1);
    if (!apply_render_scale(want, err)) return false;
    start_aa_frame();

    // Flush any pending asset uploads before opening the frame's command list.
    flush_uploads();

    SpriteBatch blit;
    if (swap_tex) {
        const RectF r = letterbox_rect(sw, sh);
        GpuTexture target{gpu_tex_ptr(target_), kTargetW, kTargetH};
        blit.draw(target, r.x, r.y, r.w, r.h, Color{}, true);
        if (overlay_on_) {
            add_overlay(blit, font_, white_, sh, overlay_line1_, overlay_line2_);
        }
    }

    const bool movie_on = movie && movie->active && movie->a && movie->b;
    SpriteBatch mquad;
    if (movie_on) {
        mquad.draw(*movie->a, 0.0f, 0.0f, kTargetW, kTargetH, Color{}, false, 0.0f, 0.0f, 1.0f, 1.0f,
                   Modulate{0.0f, 0.0f});
    }

    const uint32_t nscene = static_cast<uint32_t>(batch.vertices().size());
    const uint32_t nblit = static_cast<uint32_t>(blit.vertices().size());
    const uint32_t nmovie = static_cast<uint32_t>(mquad.vertices().size());
    const uint32_t movie_offset = (nscene + nblit) * sizeof(SpriteVertex);
    const uint32_t gs_offset = movie_offset + nmovie * sizeof(SpriteVertex);
    const uint32_t ngs = static_cast<uint32_t>(gs.vertices().size());
    const uint32_t bytes = gs_offset + ngs * sizeof(GsVertex);

    if (!ensure_vertex_capacity(bytes, err)) return false;

    std::vector<uint8_t> staging_verts;
    if (bytes > 0) {
        staging_verts.resize(bytes);
        if (nscene) std::memcpy(staging_verts.data(), batch.vertices().data(), nscene * sizeof(SpriteVertex));
        if (nblit) {
            std::memcpy(staging_verts.data() + nscene * sizeof(SpriteVertex), blit.vertices().data(),
                        nblit * sizeof(SpriteVertex));
        }
        if (nmovie) {
            std::memcpy(staging_verts.data() + movie_offset, mquad.vertices().data(), nmovie * sizeof(SpriteVertex));
        }
        if (ngs) {
            std::memcpy(staging_verts.data() + gs_offset, gs.vertices().data(), ngs * sizeof(GsVertex));
        }
    }

    cmd_->open();
    reset_cb_caches();

    if (bytes > 0) {
        cmd_->writeBuffer(vbuf_.Get(), staging_verts.data(), bytes);
    }

    // 1. 3D model pass.
    if (models && models->color && models->depth && !models->draws.empty()) {
        draw_models(*models);
    }

    // 2. GS ops.
    const bool gs_ran = !gs.empty();
    if (gs_ran) {
        draw_gs(gs, gs_offset);
    }

    // 3. Movie pass.
    if (movie_on) {
        cmd_->clearTextureFloat(target_->tex.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
        nvrhi::IFramebuffer* fb = get_color_fb(target_, err);
        if (!fb) {
            cmd_->close();
            return false;
        }
        TexObj* ta = reinterpret_cast<TexObj*>(movie->a->tex);
        TexObj* tb = reinterpret_cast<TexObj*>(movie->b->tex);
        nvrhi::BindingSetDesc bsd;
        bsd.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, cb_2d_.buf.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(0, ta->tex.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Sampler(0, sampler_nearest_.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Texture_SRV(1, tb->tex.Get()));
        bsd.addItem(nvrhi::BindingSetItem::Sampler(1, sampler_nearest_.Get()));
        nvrhi::BindingSetHandle mbs = rhi_->createBindingSet(bsd, bl_movie_.Get());
        if (!mbs) {
            err = "createBindingSet (movie) failed";
            cmd_->close();
            return false;
        }

        const float xf[8] = {2.0f / static_cast<float>(kTargetW), -2.0f / static_cast<float>(kTargetH), -1.0f, 1.0f,
                             static_cast<float>(scale_), 1.0f, 1.0f, 0.0f};
        update_cb(cb_2d_, xf, sizeof(xf));

        nvrhi::ViewportState vp;
        vp.addViewportAndScissorRect(nvrhi::Viewport(static_cast<float>(kTargetW * scale_), static_cast<float>(kTargetH * scale_)));

        nvrhi::GraphicsState state;
        state.pipeline = pipe_movie_.Get();
        state.framebuffer = fb;
        state.viewport = vp;
        state.bindings.push_back(mbs.Get());
        state.vertexBuffers.push_back(nvrhi::VertexBufferBinding{vbuf_.Get(), 0, movie_offset});
        cmd_->setGraphicsState(state);

        nvrhi::DrawArguments da;
        da.vertexCount = nmovie;
        cmd_->draw(da);
    }

    // 4. Scene sprites into the offscreen target.
    if (!gs_ran && !movie_on) {
        cmd_->clearTextureFloat(target_->tex.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
    }
    nvrhi::IFramebuffer* target_fb = get_color_fb(target_, err);
    if (!target_fb) {
        cmd_->close();
        return false;
    }
    draw_batch(batch, target_fb, pipe_offscreen_.Get(), 0, kTargetW, kTargetH, scale_);

    // 5. Capture copy into the staging texture.
    if (capture) {
        nvrhi::TextureSlice slice;
        slice.x = 0;
        slice.y = 0;
        slice.width = kTargetW * scale_;
        slice.height = kTargetH * scale_;
        slice.depth = 1;
        cmd_->copyTexture(staging_.Get(), slice, target_->tex.Get(), slice);
    }

    // 6. Window pass: clear back buffer to black, draw letterbox + overlay.
    if (swap_tex) {
        cmd_->clearTextureFloat(swap_tex, nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
        nvrhi::FramebufferDesc sfd;
        sfd.addColorAttachment(swap_tex);
        nvrhi::FramebufferHandle sfb = rhi_->createFramebuffer(sfd);
        if (!sfb) {
            err = "createFramebuffer (swapchain) failed";
            cmd_->close();
            return false;
        }
        draw_batch(blit, sfb.Get(), pipe_swap_.Get(), nscene, sw, sh, 1);
    }

    cmd_->close();
    nvrhi::ICommandList* lists[] = {cmd_.Get()};
    rhi_->executeCommandLists(lists, 1);

    if (swap_tex) {
        if (!dev_->present(err)) return false;
    }

    if (capture) {
        rhi_->waitForIdle();
        size_t row_pitch = 0;
        nvrhi::TextureSlice slice;
        slice.x = 0;
        slice.y = 0;
        slice.width = kTargetW * scale_;
        slice.height = kTargetH * scale_;
        slice.depth = 1;
        void* mapped = rhi_->mapStagingTexture(staging_.Get(), slice, nvrhi::CpuAccessMode::Read, &row_pitch);
        if (!mapped) {
            err = "mapStagingTexture failed";
            return false;
        }
        const size_t dst_pitch = static_cast<size_t>(kTargetW * scale_) * 4;
        capture->resize(dst_pitch * kTargetH * scale_);
        const uint8_t* src = static_cast<const uint8_t*>(mapped);
        uint8_t* dst = capture->data();
        for (int y = 0; y < kTargetH * scale_; ++y) {
            std::memcpy(dst + static_cast<size_t>(y) * dst_pitch, src + static_cast<size_t>(y) * row_pitch, dst_pitch);
        }
        rhi_->unmapStagingTexture(staging_.Get());
    }

    // Limit frames in flight to 2 using a ring of event queries.
    const size_t qidx = frame_cursor_;
    frame_cursor_ = (frame_cursor_ + 1) % kMaxFramesInFlight;
    if (frame_query_in_flight_[qidx]) {
        rhi_->waitEventQuery(frame_queries_[qidx].Get());
        rhi_->resetEventQuery(frame_queries_[qidx].Get());
    }
    rhi_->setEventQuery(frame_queries_[qidx].Get(), nvrhi::CommandQueue::Graphics);
    frame_query_in_flight_[qidx] = true;

    rhi_->runGarbageCollection();
    return true;
} catch (const std::exception& e) {
    err = e.what();
    return false;
}

void NvrhiRenderer::shutdown() {
    if (!dev_) return;
    if (rhi_) {
        try {
            rhi_->waitForIdle();
        } catch (const std::exception& e) {
            log_error("nvrhi shutdown: %s", e.what());
        }
    }

    release_texture(white_);
    release_texture(font_);
    if (target_) {
        std::erase(screen_targets_, target_);
        delete target_;
        target_ = nullptr;
    }

    staging_ = nullptr;
    vbuf_ = nullptr;
    vbuf_cap_ = 0;

    cb_2d_ = {};
    cb_post_ = {};
    pipe_copy_ = pipe_depth_ = pipe_fxaa_ = pipe_taa_ = nullptr;
    bl_post_ = nullptr;
    model_taa_vs_ = model_taa_ps_ = course_taa_vs_ = course_taa_ps_ = post_vs_ = copy_ps_ = depth_ps_ = fxaa_ps_ = taa_ps_ = nullptr;
    cb_model_vs_ = {};
    cb_model_ps_ = {};
    cb_course_vs_ = {};
    cb_course_ps_ = {};

    sampler_nearest_ = nullptr;
    sampler_linear_ = nullptr;
    for (auto& s : sampler_model_) s = nullptr;

    pipe_offscreen_ = nullptr;
    pipe_swap_ = nullptr;
    pipe_picture_ = nullptr;
    pipe_movie_ = nullptr;
    for (auto& p : pipe_gs_) p = nullptr;
    for (auto& kind : pipe_model_)
        for (auto& plane : kind)
            for (auto& row : plane)
                for (auto& pair : row)
                    for (auto& p : pair) p = nullptr;
    for (auto& kind : pipe_course_)
        for (auto& plane : kind)
            for (auto& row : plane)
                for (auto& p : row) p = nullptr;

    bl_2d_ = nullptr;
    bl_gs_ = nullptr;
    bl_movie_ = nullptr;
    bl_model_ = nullptr;

    layout_in_sprite_ = nullptr;
    layout_in_gs_ = nullptr;
    layout_in_model_ = nullptr;

    vs_ = nullptr;
    ps_ = nullptr;
    movie_ps_ = nullptr;
    gs_vs_ = nullptr;
    gs_ps_ = nullptr;
    model_vs_ = nullptr;
    model_ps_ = nullptr;
    course_vs_ = nullptr;
    course_ps_ = nullptr;

    for (size_t i = 0; i < kMaxFramesInFlight; ++i) {
        frame_queries_[i] = nullptr;
        frame_query_in_flight_[i] = false;
    }

    upload_cmd_ = nullptr;
    upload_open_ = false;
    upload_bytes_ = 0;
    cmd_ = nullptr;

    if (rhi_) {
        rhi_->runGarbageCollection();
    }
    validation_ = nullptr;
    rhi_ = nullptr;

    dev_->destroy();
    dev_.reset();
    window_ = nullptr;
}
