#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <SDL3/SDL_gpu.h>

#include "render/gs_batch.h"
#include "render/model_pass.h"
#include "render/movie_pass.h"
#include "render/sprite_batch.h"

struct SDL_Window;

// SDL_GPU device, swapchain and sprite pipeline.
// Each frame: the SpriteBatch is drawn into an offscreen 640x448 RGBA8 target, then that
// target is drawn onto the window with a 4:3 letterbox.
class Renderer {
public:
    static constexpr int kTargetW = 640;
    static constexpr int kTargetH = 448;

    ~Renderer();

    // driver: SDL_GPU driver name ("direct3d12", "vulkan") or nullptr for SDL's choice.
    // Both DXIL and SPIR-V are requested; the blob used follows the driver SDL creates.
    // prefer_low_power: SDL_PROP_GPU_DEVICE_CREATE_PREFERLOWPOWER (the iGPU when there is one).
    bool init(SDL_Window* window, bool fixed_step, const char* driver, bool prefer_low_power, std::string& err);
    void shutdown();

    bool create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err);
    // Empty RGBA8 texture that can be a render target and be sampled (the GS-model passes use these).
    bool create_render_target(int w, int h, GpuTexture& out, std::string& err);
    void release_texture(GpuTexture& t);

    // The 640x448 output frame as a GS render target (GsOp::target).
    GpuTexture output_target() const { return GpuTexture{target_, kTargetW, kTargetH}; }

    // Renders one frame: first the GS-model ops (gs), then the sprite batch. If the GS ops ran, the
    // sprite pass keeps the output they wrote. If capture is non-null, it receives the output (RGBA8, 640x448).
    // If movie is active, the movie pass (two pictures, exact GS field copy) is drawn after the GS ops and
    // before the sprites; the sprites are drawn on top of it.
    // If models is non-null, the 3D model pass (depth-tested, into models->color / models->depth) runs first, before
    // the GS ops, so the GS ops can present its target. models == nullptr is the 2D flow, unchanged.
    bool render(const SpriteBatch& batch, const GsBatch& gs, const MoviePass* movie, const ModelPass* models,
                std::vector<uint8_t>* capture, std::string& err);

    // Static GPU buffer, uploaded once (usage: SDL_GPU_BUFFERUSAGE_VERTEX or _INDEX). Release with release_buffer.
    bool create_static_buffer(const void* data, uint32_t bytes, SDL_GPUBufferUsageFlags usage, SDL_GPUBuffer*& out,
                              std::string& err);
    void release_buffer(SDL_GPUBuffer*& b);
    // D32_FLOAT depth target (DEPTH_STENCIL_TARGET). Fails if the driver does not support the format.
    bool create_depth_target(int w, int h, GpuTexture& out, std::string& err);

    const char* driver_name() const { return device_ ? SDL_GetGPUDeviceDriver(device_) : "none"; }
    // Human name of the API: "Direct3D 12", "Vulkan", ...
    const char* api_name() const;

    // On-screen text drawn over the window (FPS overlay). It is drawn in the swapchain pass only, after the
    // letterbox, so it is never in the 640x448 target and never in a capture.
    void set_overlay(bool on, const std::string& line1, const std::string& line2);

private:
    bool make_pipeline(SDL_GPUTextureFormat format, SDL_GPUShader* fs, SDL_GPUGraphicsPipeline*& out,
                       std::string& err);
    bool make_gs_pipeline(GsBlend blend, SDL_GPUGraphicsPipeline*& out, std::string& err);
    void draw_gs(SDL_GPUCommandBuffer* cmd, const GsBatch& gs, uint32_t vb_offset);
    bool ensure_vertex_capacity(uint32_t bytes, std::string& err);
    bool ensure_upload_capacity(uint32_t bytes, std::string& err);
    SDL_GPUGraphicsPipeline* model_pipeline(const ModelDraw& d);
    bool make_model_pipeline(ModelBlend blend, ModelDepth depth, ModelCull cull, int program,
                             SDL_GPUGraphicsPipeline*& out, std::string& err);
    void draw_models(SDL_GPUCommandBuffer* cmd, const ModelPass& mp);
    void draw_batch(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const SpriteBatch& batch,
                    uint32_t base_vertex, int target_w, int target_h);

    SDL_Window* window_ = nullptr;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUShader* vs_ = nullptr;
    SDL_GPUShader* ps_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_offscreen_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_swap_ = nullptr;
    SDL_GPUShader* movie_ps_ = nullptr;          // movie_ps.hlsl (sprite vertex shader)
    SDL_GPUGraphicsPipeline* pipe_movie_ = nullptr;
    SDL_GPUShader* gs_vs_ = nullptr;
    SDL_GPUShader* gs_ps_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_gs_[4] = {nullptr, nullptr, nullptr, nullptr};  // indexed by GsBlend
    SDL_GPUShader* model_vs_ = nullptr;          // model_vs.hlsl (3D model pass)
    SDL_GPUShader* model_ps_ = nullptr;          // model_ps.hlsl
    // Model pipelines, made on first use: [ModelBlend][ModelDepth][ModelCull].
    SDL_GPUGraphicsPipeline* pipe_model_[4][3][3] = {};
    SDL_GPUShader* course_vs_ = nullptr;         // course_vs.hlsl / course_ps.hlsl (race course program, ModelDraw::program 1)
    SDL_GPUShader* course_ps_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_course_[3] = {};   // [ModelDepth]
    const uint8_t* course_vs_code_ = nullptr;
    size_t course_vs_size_ = 0;
    const uint8_t* course_ps_code_ = nullptr;
    size_t course_ps_size_ = 0;
    SDL_GPUSampler* sampler_model_[4] = {};             // [mag linear | repeat << 1], min filter linear
    const uint8_t* model_vs_code_ = nullptr;
    size_t model_vs_size_ = 0;
    const uint8_t* model_ps_code_ = nullptr;
    size_t model_ps_size_ = 0;
    GpuTexture white_;                                   // 1x1 texture for untextured GS triangles
    GpuTexture font_;                                    // 8x8 ASCII glyph atlas (debug_font8x8.h), RGBA8
    bool overlay_on_ = false;
    std::string overlay_line1_;
    std::string overlay_line2_;
    const uint8_t* gs_vs_code_ = nullptr;
    size_t gs_vs_size_ = 0;
    const uint8_t* gs_ps_code_ = nullptr;
    size_t gs_ps_size_ = 0;
    SDL_GPUSampler* sampler_nearest_ = nullptr;
    SDL_GPUSampler* sampler_linear_ = nullptr;
    SDL_GPUTexture* target_ = nullptr;
    SDL_GPUBuffer* vbuf_ = nullptr;
    uint32_t vbuf_cap_ = 0;
    SDL_GPUTransferBuffer* upload_ = nullptr;
    uint32_t upload_cap_ = 0;
    SDL_GPUTransferBuffer* download_ = nullptr;
    SDL_GPUTextureFormat swap_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUShaderFormat shader_format_ = 0;      // DXIL for direct3d12, SPIR-V for vulkan
    const uint8_t* vs_code_ = nullptr;           // blob for shader_format_, built into the exe
    size_t vs_size_ = 0;
    const uint8_t* ps_code_ = nullptr;
    size_t ps_size_ = 0;
    const uint8_t* movie_ps_code_ = nullptr;
    size_t movie_ps_size_ = 0;
    bool fixed_step_ = false;
};
