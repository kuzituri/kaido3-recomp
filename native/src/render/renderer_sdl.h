#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <SDL3/SDL_gpu.h>

#include "render/renderer.h"

// SDL_GPU backend implementing the Renderer interface.
class SdlGpuRenderer final : public Renderer {
public:
    ~SdlGpuRenderer() override;

    bool init(SDL_Window* window, bool fixed_step, const char* driver, bool prefer_low_power,
              std::string& err) override;
    void shutdown() override;

    bool create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err) override;
    bool create_render_target(int w, int h, GpuTexture& out, std::string& err) override;
    void release_texture(GpuTexture& t) override;

    GpuTexture output_target() const override;

    bool render(const SpriteBatch& batch, const GsBatch& gs, const MoviePass* movie, const ModelPass* models,
                std::vector<uint8_t>* capture, std::string& err) override;

    bool create_static_buffer(const void* data, uint32_t bytes, BufferUsage usage, GpuBufferObj*& out,
                              std::string& err) override;
    void release_buffer(GpuBufferObj*& b) override;
    bool create_depth_target(int w, int h, GpuTexture& out, std::string& err) override;

    const char* driver_name() const override { return device_ ? SDL_GetGPUDeviceDriver(device_) : "none"; }
    const char* api_name() const override;
    const char* backend_name() const override { return "SDL_GPU"; }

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
    SDL_GPUGraphicsPipeline* pipe_gs_[kGsBlendCount] = {};  // indexed by GsBlend
    SDL_GPUShader* model_vs_ = nullptr;          // model_vs.hlsl (3D model pass)
    SDL_GPUShader* model_ps_ = nullptr;          // model_ps.hlsl
    // Model pipelines, made on first use: [ModelBlend][ModelDepth][ModelCull].
    SDL_GPUGraphicsPipeline* pipe_model_[static_cast<int>(ModelBlend::kCount)][3][3] = {};
    SDL_GPUShader* course_vs_ = nullptr;         // course_vs.hlsl / course_ps.hlsl (race course program, ModelDraw::program 1)
    SDL_GPUShader* course_ps_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_course_[static_cast<int>(ModelBlend::kCount)][3][3] = {};   // [ModelBlend][ModelDepth][ModelCull]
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
