#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <SDL3/SDL.h>

#include "render/debug_font8x8.h"
#include "render/shaders_gen/gs_ps_dxil.h"
#include "render/shaders_gen/movie_ps_dxil.h"
#include "render/shaders_gen/movie_ps_spirv.h"
#include "render/shaders_gen/gs_ps_spirv.h"
#include "render/shaders_gen/gs_vs_dxil.h"
#include "render/shaders_gen/gs_vs_spirv.h"
#include "render/shaders_gen/sprite_ps_dxil.h"
#include "render/shaders_gen/sprite_ps_spirv.h"
#include "render/shaders_gen/sprite_vs_dxil.h"
#include "render/shaders_gen/sprite_vs_spirv.h"

namespace {

// Fits a 4:3 rectangle into the window and centres it. The 640x448 target is stretched to it.
SDL_FRect letterbox_rect(int win_w, int win_h) {
    SDL_FRect r{};
    const float ww = static_cast<float>(win_w), wh = static_cast<float>(win_h);
    if (ww * 3.0f > wh * 4.0f) {  // window is wider than 4:3: pillarbox
        r.h = wh;
        r.w = wh * 4.0f / 3.0f;
    } else {                      // window is taller than 4:3: letterbox
        r.w = ww;
        r.h = ww * 3.0f / 4.0f;
    }
    r.x = (ww - r.w) * 0.5f;
    r.y = (wh - r.h) * 0.5f;
    return r;
}

// Two lines of text in a dark box at the top-left of the window. The scale is an integer, so the
// 8x8 glyphs stay sharp at any window size: round(height / 360), at least 1.
// Quads go into `b`, in swapchain pixels; font is the glyph atlas, white a 1x1 white texture.
void add_overlay(SpriteBatch& b, const GpuTexture& font, const GpuTexture& white, int sh,
                 const std::string& line1, const std::string& line2) {
    const int s = std::max(1, static_cast<int>(std::lround(sh / 360.0)));
    const float cell = 8.0f * static_cast<float>(s);  // one glyph
    const float pad = 4.0f * static_cast<float>(s);
    const float pitch = cell + 2.0f * static_cast<float>(s);
    const float margin = 4.0f * static_cast<float>(s);
    const float x0 = margin, y0 = margin;
    const size_t cols = std::max(line1.size(), line2.size());
    const float w = static_cast<float>(cols) * cell + 2.0f * pad;
    const float h = pitch + cell + 2.0f * pad;
    b.draw(white, x0, y0, w, h, Color{0.0f, 0.0f, 0.0f, 0.6f}, false);

    const std::string* lines[2] = {&line1, &line2};
    constexpr float kAtlasW = static_cast<float>(debug_font::kAtlasW);
    constexpr float kAtlasH = static_cast<float>(debug_font::kAtlasH);
    for (int ln = 0; ln < 2; ++ln) {
        const float y = y0 + pad + static_cast<float>(ln) * pitch;
        const std::string& t = *lines[ln];
        for (size_t i = 0; i < t.size(); ++i) {
            int ch = static_cast<unsigned char>(t[i]);
            if (ch < debug_font::kFirstChar || ch > debug_font::kLastChar) ch = '?';
            const int g = ch - debug_font::kFirstChar;
            const int col = g % debug_font::kAtlasCols;
            const int row = g / debug_font::kAtlasCols;
            const float u0 = static_cast<float>(col * 8) / kAtlasW;
            const float v0 = static_cast<float>(row * 8) / kAtlasH;
            const float u1 = static_cast<float>(col * 8 + 8) / kAtlasW;
            const float v1 = static_cast<float>(row * 8 + 8) / kAtlasH;
            b.draw(font, x0 + pad + static_cast<float>(i) * cell, y, cell, cell, Color{}, false, u0, v0, u1, v1);
        }
    }
}

}  // namespace

Renderer::~Renderer() { shutdown(); }

const char* Renderer::api_name() const {
    const std::string driver = driver_name();
    if (driver == "direct3d12") return "Direct3D 12";
    if (driver == "vulkan") return "Vulkan";
    if (driver == "metal") return "Metal";
    return driver == "none" ? "none" : "SDL_GPU";
}

void Renderer::set_overlay(bool on, const std::string& line1, const std::string& line2) {
    overlay_on_ = on;
    overlay_line1_ = line1;
    overlay_line2_ = line2;
}

bool Renderer::init(SDL_Window* window, bool fixed_step, const char* driver, std::string& err) {
    window_ = window;
    fixed_step_ = fixed_step;

    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    if (driver && *driver) SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, driver);
    device_ = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    if (!device_) {
        err = std::string("SDL_CreateGPUDeviceWithProperties failed: ") + SDL_GetError();
        return false;
    }

    // One blob per backend is built into the exe (see native/docs/DESIGN.md, section 4.2):
    // D3D12 takes DXIL, Vulkan takes SPIR-V. The driver SDL chose decides which one is used.
    const char* name = SDL_GetGPUDeviceDriver(device_);
    if (std::strcmp(name, "direct3d12") == 0) {
        shader_format_ = SDL_GPU_SHADERFORMAT_DXIL;
        vs_code_ = sprite_vs_dxil;
        vs_size_ = sizeof(sprite_vs_dxil);
        ps_code_ = sprite_ps_dxil;
        ps_size_ = sizeof(sprite_ps_dxil);
        gs_vs_code_ = gs_vs_dxil;
        gs_vs_size_ = sizeof(gs_vs_dxil);
        gs_ps_code_ = gs_ps_dxil;
        gs_ps_size_ = sizeof(gs_ps_dxil);
        movie_ps_code_ = movie_ps_dxil;
        movie_ps_size_ = sizeof(movie_ps_dxil);
    } else if (std::strcmp(name, "vulkan") == 0) {
        shader_format_ = SDL_GPU_SHADERFORMAT_SPIRV;
        vs_code_ = sprite_vs_spirv;
        vs_size_ = sizeof(sprite_vs_spirv);
        ps_code_ = sprite_ps_spirv;
        ps_size_ = sizeof(sprite_ps_spirv);
        gs_vs_code_ = gs_vs_spirv;
        gs_vs_size_ = sizeof(gs_vs_spirv);
        gs_ps_code_ = gs_ps_spirv;
        gs_ps_size_ = sizeof(gs_ps_spirv);
        movie_ps_code_ = movie_ps_spirv;
        movie_ps_size_ = sizeof(movie_ps_spirv);
    } else {
        err = std::string("no built-in shaders for the GPU driver '") + name + "'";
        return false;
    }
    if (!(SDL_GetGPUShaderFormats(device_) & shader_format_)) {
        err = std::string("the GPU driver '") + name + "' does not accept the shader format it was given";
        return false;
    }

    if (!SDL_ClaimWindowForGPUDevice(device_, window_)) {
        err = std::string("SDL_ClaimWindowForGPUDevice failed: ") + SDL_GetError();
        return false;
    }
    // Fixed-step captures should not wait for vsync; live runs use vsync for 60 fps pacing.
    SDL_GPUPresentMode mode = SDL_GPU_PRESENTMODE_VSYNC;
    if (fixed_step_ && SDL_WindowSupportsGPUPresentMode(device_, window_, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
        mode = SDL_GPU_PRESENTMODE_IMMEDIATE;
    }
    if (!SDL_SetGPUSwapchainParameters(device_, window_, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode)) {
        err = std::string("SDL_SetGPUSwapchainParameters failed: ") + SDL_GetError();
        return false;
    }
    swap_format_ = SDL_GetGPUSwapchainTextureFormat(device_, window_);

    // Shaders.
    SDL_GPUShaderCreateInfo sci{};
    sci.entrypoint = "main";
    sci.format = shader_format_;
    sci.code = vs_code_;
    sci.code_size = vs_size_;
    sci.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    sci.num_uniform_buffers = 1;  // b0 space1
    vs_ = SDL_CreateGPUShader(device_, &sci);
    if (!vs_) {
        err = std::string("vertex shader: ") + SDL_GetError();
        return false;
    }
    sci.code = ps_code_;
    sci.code_size = ps_size_;
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    sci.num_uniform_buffers = 0;
    sci.num_samplers = 1;  // t0 / s0 space2
    ps_ = SDL_CreateGPUShader(device_, &sci);
    if (!ps_) {
        err = std::string("fragment shader: ") + SDL_GetError();
        return false;
    }

    if (!make_pipeline(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, ps_, pipe_offscreen_, err)) return false;
    if (!make_pipeline(swap_format_, ps_, pipe_swap_, err)) return false;

    // Movie pass: the sprite vertex shader and movie_ps.hlsl (two picture textures, read with Load).
    sci.code = movie_ps_code_;
    sci.code_size = movie_ps_size_;
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    sci.num_uniform_buffers = 0;
    sci.num_samplers = 2;  // t0/s0 (picture k) and t1/s1 (picture k+1), space2
    movie_ps_ = SDL_CreateGPUShader(device_, &sci);
    if (!movie_ps_) {
        err = std::string("movie shader: ") + SDL_GetError();
        return false;
    }
    if (!make_pipeline(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, movie_ps_, pipe_movie_, err)) return false;

    // GS-model shaders (gs_vs / gs_ps): the LOAD screen passes draw into RGBA8 targets only.
    sci.code = gs_vs_code_;
    sci.code_size = gs_vs_size_;
    sci.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    sci.num_uniform_buffers = 1;
    sci.num_samplers = 0;
    gs_vs_ = SDL_CreateGPUShader(device_, &sci);
    sci.code = gs_ps_code_;
    sci.code_size = gs_ps_size_;
    sci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    sci.num_uniform_buffers = 0;
    sci.num_samplers = 1;
    gs_ps_ = SDL_CreateGPUShader(device_, &sci);
    if (!gs_vs_ || !gs_ps_) {
        err = std::string("GS shaders: ") + SDL_GetError();
        return false;
    }
    for (int b = 0; b < 3; ++b) {
        if (!make_gs_pipeline(static_cast<GsBlend>(b), pipe_gs_[b], err)) return false;
    }

    // Samplers: nearest for pixel-exact sprites, linear for scaling the target to the window.
    SDL_GPUSamplerCreateInfo smp{};
    smp.min_filter = smp.mag_filter = SDL_GPU_FILTER_NEAREST;
    smp.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    smp.address_mode_u = smp.address_mode_v = smp.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler_nearest_ = SDL_CreateGPUSampler(device_, &smp);
    smp.min_filter = smp.mag_filter = SDL_GPU_FILTER_LINEAR;
    sampler_linear_ = SDL_CreateGPUSampler(device_, &smp);
    if (!sampler_nearest_ || !sampler_linear_) {
        err = std::string("SDL_CreateGPUSampler failed: ") + SDL_GetError();
        return false;
    }

    // Offscreen 640x448 RGBA8 target: rendered into, sampled for the letterbox, downloaded for capture.
    SDL_GPUTextureCreateInfo tci{};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tci.width = kTargetW;
    tci.height = kTargetH;
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    target_ = SDL_CreateGPUTexture(device_, &tci);
    if (!target_) {
        err = std::string("offscreen target: ") + SDL_GetError();
        return false;
    }

    SDL_GPUTransferBufferCreateInfo dci{};
    dci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    dci.size = kTargetW * kTargetH * 4;
    download_ = SDL_CreateGPUTransferBuffer(device_, &dci);
    if (!download_) {
        err = std::string("capture buffer: ") + SDL_GetError();
        return false;
    }

    if (!ensure_vertex_capacity(64 * 1024, err)) return false;
    if (!ensure_upload_capacity(64 * 1024, err)) return false;

    const uint8_t white[4] = {255, 255, 255, 255};
    if (!create_texture(1, 1, white, white_, err)) return false;

    // Glyph atlas for the overlay: white glyph pixels, alpha = ink, so the sprite shader tints them.
    std::vector<uint8_t> atlas(static_cast<size_t>(debug_font::kAtlasW) * debug_font::kAtlasH * 4, 0);
    for (int g = 0; g < debug_font::kGlyphCount; ++g) {
        const int x0 = (g % debug_font::kAtlasCols) * 8, y0 = (g / debug_font::kAtlasCols) * 8;
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                if (!((debug_font::kGlyphs[g][r] >> c) & 1)) continue;
                uint8_t* p = &atlas[(static_cast<size_t>(y0 + r) * debug_font::kAtlasW + (x0 + c)) * 4];
                p[0] = p[1] = p[2] = p[3] = 255;
            }
        }
    }
    if (!create_texture(debug_font::kAtlasW, debug_font::kAtlasH, atlas.data(), font_, err)) return false;
    return true;
}

bool Renderer::make_pipeline(SDL_GPUTextureFormat format, SDL_GPUShader* fs, SDL_GPUGraphicsPipeline*& out,
                            std::string& err) {
    SDL_GPUVertexBufferDescription vb{};
    vb.slot = 0;
    vb.pitch = sizeof(SpriteVertex);
    vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[4]{};
    attrs[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};   // POSITION
    attrs[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8};   // TEXCOORD0
    attrs[2] = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16};  // COLOR0
    attrs[3] = {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 32};  // MODULATE (even, odd)

    SDL_GPUColorTargetDescription ctd{};
    ctd.format = format;
    ctd.blend_state.enable_blend = true;
    ctd.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    ctd.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    ctd.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    ctd.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    ctd.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    ctd.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = vs_;
    pci.fragment_shader = fs;
    pci.vertex_input_state.vertex_buffer_descriptions = &vb;
    pci.vertex_input_state.num_vertex_buffers = 1;
    pci.vertex_input_state.vertex_attributes = attrs;
    pci.vertex_input_state.num_vertex_attributes = 4;
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pci.target_info.color_target_descriptions = &ctd;
    pci.target_info.num_color_targets = 1;
    pci.target_info.has_depth_stencil_target = false;

    out = SDL_CreateGPUGraphicsPipeline(device_, &pci);
    if (!out) {
        err = std::string("sprite pipeline: ") + SDL_GetError();
        return false;
    }
    return true;
}

bool Renderer::ensure_vertex_capacity(uint32_t bytes, std::string& err) {
    if (vbuf_ && vbuf_cap_ >= bytes) return true;
    // SDL defers releasing a buffer that the GPU is still reading, so this is safe mid-run.
    SDL_ReleaseGPUBuffer(device_, vbuf_);
    SDL_GPUBufferCreateInfo bci{};
    bci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    bci.size = bytes;
    vbuf_ = SDL_CreateGPUBuffer(device_, &bci);
    vbuf_cap_ = vbuf_ ? bytes : 0;
    if (!vbuf_) {
        err = std::string("vertex buffer: ") + SDL_GetError();
        return false;
    }
    return true;
}

bool Renderer::ensure_upload_capacity(uint32_t bytes, std::string& err) {
    if (upload_ && upload_cap_ >= bytes) return true;
    SDL_ReleaseGPUTransferBuffer(device_, upload_);
    SDL_GPUTransferBufferCreateInfo tci{};
    tci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tci.size = bytes;
    upload_ = SDL_CreateGPUTransferBuffer(device_, &tci);
    upload_cap_ = upload_ ? bytes : 0;
    if (!upload_) {
        err = std::string("upload buffer: ") + SDL_GetError();
        return false;
    }
    return true;
}

bool Renderer::create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err) {
    const uint32_t bytes = static_cast<uint32_t>(w) * static_cast<uint32_t>(h) * 4;

    SDL_GPUTextureCreateInfo tci{};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tci.width = static_cast<uint32_t>(w);
    tci.height = static_cast<uint32_t>(h);
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture* tex = SDL_CreateGPUTexture(device_, &tci);
    if (!tex) {
        err = std::string("texture: ") + SDL_GetError();
        return false;
    }

    SDL_GPUTransferBufferCreateInfo bci{};
    bci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    bci.size = bytes;
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device_, &bci);
    if (!tb) {
        SDL_ReleaseGPUTexture(device_, tex);
        err = std::string("texture upload buffer: ") + SDL_GetError();
        return false;
    }
    void* mapped = SDL_MapGPUTransferBuffer(device_, tb, false);
    if (!mapped) {
        SDL_ReleaseGPUTransferBuffer(device_, tb);
        SDL_ReleaseGPUTexture(device_, tex);
        err = std::string("map: ") + SDL_GetError();
        return false;
    }
    std::memcpy(mapped, rgba, bytes);
    SDL_UnmapGPUTransferBuffer(device_, tb);

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo src{};
    src.transfer_buffer = tb;
    src.pixels_per_row = static_cast<uint32_t>(w);
    src.rows_per_layer = static_cast<uint32_t>(h);
    SDL_GPUTextureRegion dst{};
    dst.texture = tex;
    dst.w = static_cast<uint32_t>(w);
    dst.h = static_cast<uint32_t>(h);
    dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    bool ok = SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device_, tb);  // released after submit; SDL keeps it until the copy ends
    if (!ok) {
        SDL_ReleaseGPUTexture(device_, tex);
        err = std::string("texture upload submit: ") + SDL_GetError();
        return false;
    }
    out.tex = tex;
    out.w = w;
    out.h = h;
    return true;
}

void Renderer::release_texture(GpuTexture& t) {
    if (device_ && t.tex) SDL_ReleaseGPUTexture(device_, t.tex);
    t = GpuTexture{};
}

void Renderer::draw_batch(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const SpriteBatch& batch,
                          uint32_t base_vertex, int target_w, int target_h) {
    // Pixel space to NDC: x' = x*2/W - 1, y' = 1 - y*2/H. The vertex shader does x*xf.xy + xf.zw.
    const float xf[4] = {2.0f / static_cast<float>(target_w), -2.0f / static_cast<float>(target_h), -1.0f, 1.0f};
    SDL_PushGPUVertexUniformData(cmd, 0, xf, sizeof(xf));
    for (const SpriteDraw& d : batch.draws()) {
        SDL_GPUTextureSamplerBinding tsb{};
        tsb.texture = d.tex;
        tsb.sampler = d.linear ? sampler_linear_ : sampler_nearest_;
        SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        SDL_DrawGPUPrimitives(pass, d.count, 1, base_vertex + d.first, 0);
    }
}

bool Renderer::make_gs_pipeline(GsBlend blend, SDL_GPUGraphicsPipeline*& out, std::string& err) {
    SDL_GPUVertexBufferDescription vb{};
    vb.slot = 0;
    vb.pitch = sizeof(GsVertex);
    vb.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attrs[4]{};
    attrs[0] = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0};   // POSITION
    attrs[1] = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8};   // TEXCOORD0 (normalised texel)
    attrs[2] = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16};  // COLOR0 (GS units)
    attrs[3] = {3, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, 32};   // flags

    // Colour blend per GsBlend (gs_ps.hlsl writes the GS factor as the source alpha):
    //   kNormal:      Cs * As + Cd * (1 - As)          (GS ALPHA_BLEND, As = A / 128)
    //   kHalfReplace: Cs * 0.5                          (GS ALPHA_HALF, first tap of GLOW40)
    //   kHalfAdd:     Cs * 0.5 + Cd                     (GS ALPHA_ADD, second tap)
    SDL_GPUColorTargetDescription ctd{};
    ctd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    ctd.blend_state.enable_blend = true;
    ctd.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    ctd.blend_state.dst_color_blendfactor = blend == GsBlend::kNormal ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
                                          : blend == GsBlend::kHalfAdd ? SDL_GPU_BLENDFACTOR_ONE
                                                                       : SDL_GPU_BLENDFACTOR_ZERO;
    ctd.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    ctd.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    ctd.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    ctd.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

    SDL_GPUGraphicsPipelineCreateInfo pci{};
    pci.vertex_shader = gs_vs_;
    pci.fragment_shader = gs_ps_;
    pci.vertex_input_state.vertex_buffer_descriptions = &vb;
    pci.vertex_input_state.num_vertex_buffers = 1;
    pci.vertex_input_state.vertex_attributes = attrs;
    pci.vertex_input_state.num_vertex_attributes = 4;
    pci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    pci.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pci.target_info.color_target_descriptions = &ctd;
    pci.target_info.num_color_targets = 1;
    pci.target_info.has_depth_stencil_target = false;

    out = SDL_CreateGPUGraphicsPipeline(device_, &pci);
    if (!out) {
        err = std::string("GS pipeline: ") + SDL_GetError();
        return false;
    }
    return true;
}

bool Renderer::create_render_target(int w, int h, GpuTexture& out, std::string& err) {
    SDL_GPUTextureCreateInfo tci{};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tci.width = static_cast<uint32_t>(w);
    tci.height = static_cast<uint32_t>(h);
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    tci.sample_count = SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture* tex = SDL_CreateGPUTexture(device_, &tci);
    if (!tex) {
        err = std::string("render target: ") + SDL_GetError();
        return false;
    }
    out.tex = tex;
    out.w = w;
    out.h = h;
    return true;
}

// Runs the GS ops in order. A clear op begins and ends a pass with a clear load; draw ops share the pass of
// their target, which is begun with a load (the content of the target is kept).
void Renderer::draw_gs(SDL_GPUCommandBuffer* cmd, const GsBatch& gs, uint32_t vb_offset) {
    SDL_GPURenderPass* pass = nullptr;
    const GpuTexture* pass_target = nullptr;
    SDL_GPUBufferBinding vb{vbuf_, vb_offset};
    for (const GsOp& op : gs.ops()) {
        if (op.clear) {
            if (pass) {
                SDL_EndGPURenderPass(pass);
                pass = nullptr;
            }
            SDL_GPUColorTargetInfo ct{};
            ct.texture = op.target->tex;
            ct.clear_color = SDL_FColor{op.clear_rgba[0], op.clear_rgba[1], op.clear_rgba[2], op.clear_rgba[3]};
            ct.load_op = SDL_GPU_LOADOP_CLEAR;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            SDL_EndGPURenderPass(SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr));
            pass_target = nullptr;
            continue;
        }
        if (!pass || op.target != pass_target) {
            if (pass) SDL_EndGPURenderPass(pass);
            SDL_GPUColorTargetInfo ct{};
            ct.texture = op.target->tex;
            ct.load_op = SDL_GPU_LOADOP_LOAD;
            ct.store_op = SDL_GPU_STOREOP_STORE;
            pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
            SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
            pass_target = op.target;
        }
        const float xf[4] = {2.0f / static_cast<float>(op.target->w), -2.0f / static_cast<float>(op.target->h),
                             -1.0f, 1.0f};
        SDL_PushGPUVertexUniformData(cmd, 0, xf, sizeof(xf));
        SDL_BindGPUGraphicsPipeline(pass, pipe_gs_[static_cast<int>(op.blend)]);
        SDL_GPUTextureSamplerBinding tsb{};
        tsb.texture = op.tex ? op.tex->tex : white_.tex;
        tsb.sampler = sampler_linear_;
        SDL_BindGPUFragmentSamplers(pass, 0, &tsb, 1);
        SDL_DrawGPUPrimitives(pass, op.count, 1, op.first, 0);
    }
    if (pass) SDL_EndGPURenderPass(pass);
}

bool Renderer::render(const SpriteBatch& batch, const GsBatch& gs, const MoviePass* movie,
                      std::vector<uint8_t>* capture, std::string& err) {
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_);
    if (!cmd) {
        err = std::string("acquire command buffer: ") + SDL_GetError();
        return false;
    }

    // Acquire first: the letterbox depends on the real swapchain size. A null texture means the
    // window is minimised; the scene still renders and captures, it is just not presented.
    SDL_GPUTexture* swap = nullptr;
    uint32_t sw = 0, sh = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window_, &swap, &sw, &sh)) {
        err = std::string("swapchain: ") + SDL_GetError();
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }

    // The letterbox quad goes into the same vertex buffer, after the scene's vertices.
    SpriteBatch blit;
    if (swap) {
        const SDL_FRect r = letterbox_rect(static_cast<int>(sw), static_cast<int>(sh));
        GpuTexture target{target_, kTargetW, kTargetH};
        blit.draw(target, r.x, r.y, r.w, r.h, Color{}, true);
        // The overlay is part of the swapchain pass only: the target and any capture never see it.
        if (overlay_on_) {
            add_overlay(blit, font_, white_, static_cast<int>(sh), overlay_line1_, overlay_line2_);
        }
    }

    // The movie quad (the whole target, weave flag in mod.x) goes after the letterbox sprites.
    const bool movie_on = movie && movie->active && movie->a && movie->b;
    SpriteBatch mquad;
    if (movie_on) mquad.draw(*movie->a, 0.0f, 0.0f, kTargetW, kTargetH, Color{}, false, 0.0f, 0.0f, 1.0f, 1.0f,
                             Modulate{movie->weave ? 1.0f : 0.0f, 0.0f});

    const uint32_t nscene = static_cast<uint32_t>(batch.vertices().size());
    const uint32_t nblit = static_cast<uint32_t>(blit.vertices().size());
    const uint32_t nmovie = static_cast<uint32_t>(mquad.vertices().size());
    // Buffer layout: [scene sprites][letterbox sprites][movie quad][GS vertices]; the parts are bound with offsets.
    const uint32_t movie_offset = (nscene + nblit) * sizeof(SpriteVertex);
    const uint32_t gs_offset = movie_offset + nmovie * sizeof(SpriteVertex);
    const uint32_t ngs = static_cast<uint32_t>(gs.vertices().size());
    const uint32_t bytes = gs_offset + ngs * sizeof(GsVertex);
    if (!ensure_vertex_capacity(bytes, err) || !ensure_upload_capacity(bytes, err)) {
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }

    void* mapped = SDL_MapGPUTransferBuffer(device_, upload_, true);
    if (!mapped) {
        err = std::string("map upload: ") + SDL_GetError();
        SDL_CancelGPUCommandBuffer(cmd);
        return false;
    }
    if (nscene) std::memcpy(mapped, batch.vertices().data(), nscene * sizeof(SpriteVertex));
    if (nblit) {
        std::memcpy(static_cast<char*>(mapped) + nscene * sizeof(SpriteVertex), blit.vertices().data(),
                    nblit * sizeof(SpriteVertex));
    }
    if (nmovie) {
        std::memcpy(static_cast<char*>(mapped) + movie_offset, mquad.vertices().data(), nmovie * sizeof(SpriteVertex));
    }
    if (ngs) std::memcpy(static_cast<char*>(mapped) + gs_offset, gs.vertices().data(), ngs * sizeof(GsVertex));
    SDL_UnmapGPUTransferBuffer(device_, upload_);

    // Upload vertices.
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTransferBufferLocation vsrc{upload_, 0};
    SDL_GPUBufferRegion vdst{vbuf_, 0, bytes};
    SDL_UploadToGPUBuffer(copy, &vsrc, &vdst, false);
    SDL_EndGPUCopyPass(copy);

    // GS-model passes first (they write the output frame completely when present).
    const bool gs_ran = !gs.empty();
    if (gs_ran) draw_gs(cmd, gs, gs_offset);

    // Movie pass: the whole target (opaque), black where no movie frame is shown.
    if (movie_on) {
        SDL_GPUColorTargetInfo mct{};
        mct.texture = target_;
        mct.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
        mct.load_op = SDL_GPU_LOADOP_CLEAR;
        mct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* mp = SDL_BeginGPURenderPass(cmd, &mct, 1, nullptr);
        SDL_BindGPUGraphicsPipeline(mp, pipe_movie_);
        SDL_GPUBufferBinding mvb{vbuf_, movie_offset};
        SDL_BindGPUVertexBuffers(mp, 0, &mvb, 1);
        const float xf[4] = {2.0f / static_cast<float>(kTargetW), -2.0f / static_cast<float>(kTargetH), -1.0f, 1.0f};
        SDL_PushGPUVertexUniformData(cmd, 0, xf, sizeof(xf));
        SDL_GPUTextureSamplerBinding tsb[2] = {{movie->a->tex, sampler_nearest_}, {movie->b->tex, sampler_nearest_}};
        SDL_BindGPUFragmentSamplers(mp, 0, tsb, 2);
        SDL_DrawGPUPrimitives(mp, nmovie, 1, 0, 0);
        SDL_EndGPURenderPass(mp);
    }

    // Scene into the offscreen target (kept as drawn by the GS or movie pass, if any).
    SDL_GPUColorTargetInfo ct{};
    ct.texture = target_;
    ct.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
    ct.load_op = (gs_ran || movie_on) ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, pipe_offscreen_);
    SDL_GPUBufferBinding vb{vbuf_, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    draw_batch(cmd, pass, batch, 0, kTargetW, kTargetH);
    SDL_EndGPURenderPass(pass);

    // Capture: copy the offscreen target to the download buffer, before this frame's submit.
    if (capture) {
        SDL_GPUCopyPass* dl = SDL_BeginGPUCopyPass(cmd);
        SDL_GPUTextureRegion src{};
        src.texture = target_;
        src.w = kTargetW;
        src.h = kTargetH;
        src.d = 1;
        SDL_GPUTextureTransferInfo dst{};
        dst.transfer_buffer = download_;
        dst.pixels_per_row = kTargetW;
        dst.rows_per_layer = kTargetH;
        SDL_DownloadFromGPUTexture(dl, &src, &dst);
        SDL_EndGPUCopyPass(dl);
    }

    // Letterbox the target onto the window.
    if (swap) {
        SDL_GPUColorTargetInfo st{};
        st.texture = swap;
        st.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 1.0f};
        st.load_op = SDL_GPU_LOADOP_CLEAR;
        st.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* sp = SDL_BeginGPURenderPass(cmd, &st, 1, nullptr);
        SDL_BindGPUGraphicsPipeline(sp, pipe_swap_);
        SDL_BindGPUVertexBuffers(sp, 0, &vb, 1);
        draw_batch(cmd, sp, blit, nscene, static_cast<int>(sw), static_cast<int>(sh));
        SDL_EndGPURenderPass(sp);
    }

    if (!SDL_SubmitGPUCommandBuffer(cmd)) {
        err = std::string("submit: ") + SDL_GetError();
        return false;
    }

    if (capture) {
        SDL_WaitForGPUIdle(device_);  // capture is slow by design; the download must be finished to read it
        void* mapped_dl = SDL_MapGPUTransferBuffer(device_, download_, false);
        if (!mapped_dl) {
            err = std::string("map capture: ") + SDL_GetError();
            return false;
        }
        capture->resize(static_cast<size_t>(kTargetW) * kTargetH * 4);
        std::memcpy(capture->data(), mapped_dl, capture->size());
        SDL_UnmapGPUTransferBuffer(device_, download_);
    }
    return true;
}

void Renderer::shutdown() {
    if (!device_) return;
    SDL_WaitForGPUIdle(device_);
    SDL_ReleaseGPUTransferBuffer(device_, download_);
    SDL_ReleaseGPUTransferBuffer(device_, upload_);
    SDL_ReleaseGPUBuffer(device_, vbuf_);
    SDL_ReleaseGPUTexture(device_, target_);
    SDL_ReleaseGPUSampler(device_, sampler_linear_);
    SDL_ReleaseGPUSampler(device_, sampler_nearest_);
    SDL_ReleaseGPUGraphicsPipeline(device_, pipe_swap_);
    SDL_ReleaseGPUGraphicsPipeline(device_, pipe_offscreen_);
    for (SDL_GPUGraphicsPipeline*& p : pipe_gs_) {
        SDL_ReleaseGPUGraphicsPipeline(device_, p);
        p = nullptr;
    }
    SDL_ReleaseGPUGraphicsPipeline(device_, pipe_movie_);
    SDL_ReleaseGPUShader(device_, movie_ps_);
    pipe_movie_ = nullptr;
    movie_ps_ = nullptr;
    SDL_ReleaseGPUShader(device_, gs_ps_);
    SDL_ReleaseGPUShader(device_, gs_vs_);
    gs_ps_ = gs_vs_ = nullptr;
    release_texture(white_);
    release_texture(font_);
    SDL_ReleaseGPUShader(device_, ps_);
    SDL_ReleaseGPUShader(device_, vs_);
    SDL_ReleaseWindowFromGPUDevice(device_, window_);
    SDL_DestroyGPUDevice(device_);
    device_ = nullptr;
    download_ = upload_ = nullptr;
    vbuf_ = nullptr;
    target_ = nullptr;
    sampler_linear_ = sampler_nearest_ = nullptr;
    pipe_swap_ = pipe_offscreen_ = nullptr;
    ps_ = vs_ = nullptr;
}
