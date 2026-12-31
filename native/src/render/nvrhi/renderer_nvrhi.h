#pragma once
#include <array>
#include <unordered_map>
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
        bool screen = false;   // follows the render scale; its 3D passes get the anti-aliasing
        // Anti-aliasing, made on first use (DESIGN.md 23).
        nvrhi::TextureHandle ms;                // MSAA: 4 samples per pixel
        nvrhi::FramebufferHandle ms_fb;         // ms + the ms of the depth target ms_depth
        nvrhi::ITexture* ms_depth = nullptr;
        bool ms_newer = false;                  // ms holds draws that tex does not have yet
        bool ms_valid = false;                  // ms holds everything that tex has
        nvrhi::TextureHandle move;              // TAA: movement of each pixel
        nvrhi::FramebufferHandle move_fb;       // tex + move + move_depth
        nvrhi::ITexture* move_depth = nullptr;
        uint64_t move_frame = 0;
        uint64_t model_frame = 0;               // last frame with a 3D pass into this target
        std::unique_ptr<TexObj> post[2];        // FXAA: result in [0]; TAA: results of this and the last frame in turn
        int post_at = 0;
        uint64_t post_frame = 0;                // frame of the newest result
        bool post_stale = false;                // tex was drawn into after that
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
                              nvrhi::GraphicsPipelineHandle& out, std::string& err, bool opaque = false);
    bool make_gs_pipeline(GsBlend blend, nvrhi::GraphicsPipelineHandle& out, std::string& err);
    nvrhi::IGraphicsPipeline* model_pipeline(const ModelDraw& d, int kind);
    enum PassKind { kPlainPass, kMsPass, kTaaPass, kPassKinds };
    PassKind pass_kind(const TexObj* color) const;
    void start_aa_frame();
    bool make_post_pipeline(nvrhi::IShader* ps, nvrhi::Format color, bool depth, int samples, nvrhi::GraphicsPipelineHandle& out);
    void post_draw(nvrhi::IGraphicsPipeline* pipe, nvrhi::IFramebuffer* fb, const TexObj* size, nvrhi::ITexture* t0, nvrhi::ITexture* t1,
                   nvrhi::ITexture* t2, bool history);
    nvrhi::IFramebuffer* begin_ms(TexObj* color, TexObj* depth, const ModelPass& mp);
    nvrhi::IFramebuffer* begin_taa(TexObj* color, TexObj* depth, const ModelPass& mp);
    void resolve_ms(TexObj* t);
    TexObj* anti_aliased(TexObj* t);
    void before_matrix(const TexObj* color, const ModelDraw& d, const float* now, float* taa, float* before);

    bool make_model_pipeline(PassKind kind, ModelBlend blend, ModelDepth depth, ModelCull cull, int program, bool keep_alpha,
                             nvrhi::GraphicsPipelineHandle& out, std::string& err);

    nvrhi::IFramebuffer* get_color_fb(TexObj* t, std::string& err);
    nvrhi::IFramebuffer* get_depth_fb(TexObj* color, TexObj* depth, std::string& err);
    nvrhi::IBindingSet* get_set_2d(TexObj* t, bool linear);
    nvrhi::IBindingSet* get_set_gs(TexObj* t, TexObj* depth);
    nvrhi::IBindingSet* get_set_model(TexObj* t, int sampler_idx, bool course, TexObj* light, TexObj* mask);

    nvrhi::TextureHandle make_target(int w, int h, bool depth, int samples = 1);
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
    nvrhi::GraphicsPipelineHandle pipe_picture_;  // the picture onto the window: its alpha is left over from drawing it and does not count
    nvrhi::GraphicsPipelineHandle pipe_movie_;
    nvrhi::GraphicsPipelineHandle pipe_gs_[kGsBlendCount];
    nvrhi::GraphicsPipelineHandle pipe_model_[3][static_cast<int>(ModelBlend::kCount)][3][3][2];
    nvrhi::GraphicsPipelineHandle pipe_course_[3][static_cast<int>(ModelBlend::kCount)][3][3];   // [ModelBlend][ModelDepth][ModelCull]

    // Anti-aliasing.
    AntiAliasing aa_ = AntiAliasing::kNone;   // in use
    uint64_t frame_ = 1;
    float jitter_[2] = {};                     // camera shift of this frame, target pixels
    std::unordered_map<uint64_t, std::array<float, 16>> mat_now_, mat_before_;   // matrices of the draws, this and the last frame
    std::unordered_map<uint64_t, uint32_t> mat_count_;                           // how often a draw came up in this frame
    nvrhi::ShaderHandle model_taa_vs_, model_taa_ps_, course_taa_vs_, course_taa_ps_, post_vs_, copy_ps_, depth_ps_, fxaa_ps_, taa_ps_;
    nvrhi::BindingLayoutHandle bl_post_;
    nvrhi::GraphicsPipelineHandle pipe_copy_, pipe_depth_, pipe_fxaa_, pipe_taa_;
    CachedCb cb_post_;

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
