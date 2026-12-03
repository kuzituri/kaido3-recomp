#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <SDL3/SDL_gpu.h>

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
    bool init(SDL_Window* window, bool fixed_step, const char* driver, std::string& err);
    void shutdown();

    bool create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err);
    void release_texture(GpuTexture& t);

    // Renders one frame. If capture is non-null, it receives the offscreen target (RGBA8, 640x448).
    bool render(const SpriteBatch& batch, std::vector<uint8_t>* capture, std::string& err);

    const char* driver_name() const { return device_ ? SDL_GetGPUDeviceDriver(device_) : "none"; }

private:
    bool make_pipeline(SDL_GPUTextureFormat format, SDL_GPUGraphicsPipeline*& out, std::string& err);
    bool ensure_vertex_capacity(uint32_t bytes, std::string& err);
    bool ensure_upload_capacity(uint32_t bytes, std::string& err);
    void draw_batch(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass, const SpriteBatch& batch,
                    uint32_t base_vertex, int target_w, int target_h);

    SDL_Window* window_ = nullptr;
    SDL_GPUDevice* device_ = nullptr;
    SDL_GPUShader* vs_ = nullptr;
    SDL_GPUShader* ps_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_offscreen_ = nullptr;
    SDL_GPUGraphicsPipeline* pipe_swap_ = nullptr;
    SDL_GPUSampler* sampler_nearest_ = nullptr;
    SDL_GPUSampler* sampler_linear_ = nullptr;
    SDL_GPUTexture* target_ = nullptr;
    SDL_GPUBuffer* vbuf_ = nullptr;
    uint32_t vbuf_cap_ = 0;
    SDL_GPUTransferBuffer* upload_ = nullptr;
    uint32_t upload_cap_ = 0;
    SDL_GPUTransferBuffer* download_ = nullptr;
    SDL_GPUTextureFormat swap_format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    bool fixed_step_ = false;
};
