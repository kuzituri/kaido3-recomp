#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <nvrhi/nvrhi.h>

#include "render/nvrhi/device.h"
#include "render/renderer.h"

// NVRHI backend implementing the Renderer interface (Direct3D 12 and Vulkan).
class NvrhiRenderer final : public Renderer {
public:
    ~NvrhiRenderer() override;

    bool init(SDL_Window* window, bool fixed_step, const char* driver, bool prefer_low_power,
              std::string& err) override;
    void shutdown() override;

    bool create_texture(int w, int h, const uint8_t* rgba, GpuTexture& out, std::string& err) override;
    bool create_render_target(int w, int h, GpuTexture& out, std::string& err, bool screen) override;
    void release_texture(GpuTexture& t) override;

    GpuTexture output_target() const override;

    bool render(const SpriteBatch& batch, const GsBatch& gs, const MoviePass* movie, const ModelPass* models,
                std::vector<uint8_t>* capture, std::string& err) override;

    bool create_static_buffer(const void* data, uint32_t bytes, BufferUsage usage, GpuBufferObj*& out,
                              std::string& err) override;
    void release_buffer(GpuBufferObj*& b) override;
    bool create_depth_target(int w, int h, GpuTexture& out, std::string& err, bool screen) override;

    const char* driver_name() const override { return dev_ ? dev_->driver_name() : "none"; }
    const char* api_name() const override;
    uint64_t window_flags(const char* driver) const override;

private:
    struct TexObj {
        nvrhi::TextureHandle tex;
        nvrhi::FramebufferHandle fb;        // colour only (made on first use)
        nvrhi::FramebufferHandle depth_fb;  // colour + depth (remade when depth_of changes)
        nvrhi::ITexture* depth_of = nullptr;
        nvrhi::BindingSetHandle sets_2d[2];      // [0] nearest, [1] linear
        nvrhi::BindingSetHandle sets_model[4];   // [sampler & 3]
        nvrhi::BindingSetHandle sets_course[4];  // [sampler & 3]
        nvrhi::TextureHandle course_light[4];    // second picture of sets_course
        nvrhi::TextureHandle course_mask[4];     // third picture of sets_course
        nvrhi::BindingSetHandle set_gs;          // with gs_depth
        nvrhi::TextureHandle gs_depth;
        int w = 0, h = 0;      // logical size of a target
        int scale = 1;         // pixels per logical pixel
        bool depth = false;
    };

    struct BufObj {
        nvrhi::BufferHandle buf;
    };

    struct CachedCb {
        nvrhi::BufferHandle buf;
        std::vector<uint8_t> last;
        bool valid = false;
    };

    bool create_shaders(bool use_dxil, std::string& err);
    bool create_layouts(std::string& err);
    bool create_pipelines(std::string& err);
    bool make_sprite_pipeline(nvrhi::Format format, nvrhi::IShader* ps, nvrhi::IBindingLayout* layout,
                              nvrhi::GraphicsPipelineHandle& out, std::string& err);
    bool make_gs_pipeline(GsBlend blend, nvrhi::GraphicsPipelineHandle& out, std::string& err);
    nvrhi::IGraphicsPipeline* model_pipeline(const ModelDraw& d);
    bool make_model_pipeline(ModelBlend blend, ModelDepth depth, ModelCull cull, int program, bool keep_alpha,
                             nvrhi::GraphicsPipelineHandle& out, std::string& err);

    nvrhi::IFramebuffer* get_color_fb(TexObj* t, std::string& err);
    nvrhi::IFramebuffer* get_depth_fb(TexObj* color, TexObj* depth, std::string& err);
    nvrhi::IBindingSet* get_set_2d(TexObj* t, bool linear);
    nvrhi::IBindingSet* get_set_gs(TexObj* t, TexObj* depth);
    nvrhi::IBindingSet* get_set_model(TexObj* t, int sampler_idx, bool course, TexObj* light, TexObj* mask);

    nvrhi::TextureHandle make_target(int w, int h, bool depth);
    bool add_target(int w, int h, bool depth, bool screen, GpuTexture& out, std::string& err);
    bool make_staging(std::string& err);
    bool apply_render_scale(int scale, std::string& err);

    void reset_cb_caches();
    void update_cb(CachedCb& cb, const void* data, size_t size);

    bool ensure_upload_open(std::string& err);
    void flush_uploads();
    bool ensure_vertex_capacity(uint32_t bytes, std::string& err);

    void draw_batch(const SpriteBatch& batch, nvrhi::IFramebuffer* fb, nvrhi::IGraphicsPipeline* pipe,
                    uint32_t base_vertex, int target_w, int target_h, int scale);
    void draw_gs(const GsBatch& gs, uint32_t vb_offset);
    void draw_models(const ModelPass& mp);

    SDL_Window* window_ = nullptr;
    std::unique_ptr<NvrhiDevice> dev_;
    nvrhi::DeviceHandle validation_;  // non-null only when KAIDO_GPU_DEBUG=1
    nvrhi::IDevice* rhi_ = nullptr;    // points to validation_ or dev_->device()

    nvrhi::CommandListHandle cmd_;
    nvrhi::CommandListHandle upload_cmd_;
    bool upload_open_ = false;
    uint64_t upload_bytes_ = 0;

    static constexpr size_t kMaxFramesInFlight = 2;
    nvrhi::EventQueryHandle frame_queries_[kMaxFramesInFlight];
    bool frame_query_in_flight_[kMaxFramesInFlight] = {};
    size_t frame_cursor_ = 0;

    // Shaders.
    nvrhi::ShaderHandle vs_;
    nvrhi::ShaderHandle ps_;
    nvrhi::ShaderHandle movie_ps_;
    nvrhi::ShaderHandle gs_vs_;
    nvrhi::ShaderHandle gs_ps_;
    nvrhi::ShaderHandle model_vs_;
    nvrhi::ShaderHandle model_ps_;
    nvrhi::ShaderHandle course_vs_;
    nvrhi::ShaderHandle course_ps_;

    // Input layouts.
    nvrhi::InputLayoutHandle layout_in_sprite_;
    nvrhi::InputLayoutHandle layout_in_gs_;
    nvrhi::InputLayoutHandle layout_in_model_;

    // Binding layouts.
    nvrhi::BindingLayoutHandle bl_2d_;
    nvrhi::BindingLayoutHandle bl_gs_;   // bl_2d_ and a depth target
    nvrhi::BindingLayoutHandle bl_movie_;
    nvrhi::BindingLayoutHandle bl_model_;

    // Pipelines.
    nvrhi::GraphicsPipelineHandle pipe_offscreen_;
    nvrhi::GraphicsPipelineHandle pipe_swap_;
    nvrhi::GraphicsPipelineHandle pipe_movie_;
    nvrhi::GraphicsPipelineHandle pipe_gs_[kGsBlendCount];
    nvrhi::GraphicsPipelineHandle pipe_model_[static_cast<int>(ModelBlend::kCount)][3][3][2];
    nvrhi::GraphicsPipelineHandle pipe_course_[static_cast<int>(ModelBlend::kCount)][3][3];   // [ModelBlend][ModelDepth][ModelCull]

    // Samplers.
    nvrhi::SamplerHandle sampler_nearest_;
    nvrhi::SamplerHandle sampler_linear_;
    nvrhi::SamplerHandle sampler_model_[4];

    // Volatile constant buffers.
    CachedCb cb_2d_;
    CachedCb cb_model_vs_;
    CachedCb cb_model_ps_;
    CachedCb cb_course_vs_;
    CachedCb cb_course_ps_;

    // Per-frame dynamic vertex buffer.
    nvrhi::BufferHandle vbuf_;
    uint32_t vbuf_cap_ = 0;

    // Persistent render target and capture staging texture.
    TexObj* target_ = nullptr;
    std::vector<TexObj*> screen_targets_;   // targets that follow the render scale
    nvrhi::StagingTextureHandle staging_;

    GpuTexture white_;
    GpuTexture font_;
};
