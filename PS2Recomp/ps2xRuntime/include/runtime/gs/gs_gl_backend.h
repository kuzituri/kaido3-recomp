#pragma once

#include "runtime/gs/gs_backend.h"
#include "runtime/gs/gs_cpu_backend.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

class GlRenderer;

// Why the GL backend read GPU pixels back into VRAM (PS2X_GS_GL_STATS), one per call site.
// The Submit/Upload/Present entries are timed work that is not a readback.
enum class GlStat : size_t
{
    ReadVSync,           // GSGlBackend::ResolveForVblank (Sync VSync)
    ReadHostToLocal,     // BeginTransfer host->local and UploadImage: pages of the destination span
    ReadHostToLocalAll,  // UploadImage with no host->local span (ResolveTarget(true))
    ReadLocalToHost,     // BeginTransfer with direction != 0 (ResolveTarget(true))
    ReadClutLoad,        // LoadClut on the owner: CLUT pages only
    ReadClearRect,       // ClearFramebuffer with a valid rectangle: scissor pages only
    ReadClearAll,        // ClearFramebuffer without a rectangle (ResolveTarget(true))
    ReadTextureOverlap,  // TryDrawOnGpu textured draw whose texels meet dirty rows
    ReadTargetSwitch,    // ActivateTarget leaving the previous frame
    ReadDepthPrepare,    // PrepareDepth reloading the Z mirror while Z is GPU-written
    ReadCpuFallbackDraw, // Submit: CPU draw that needs the whole frame in VRAM
    ReadVramRead,        // ReadVram (CPU read by the owner)
    ReadSnapshot,        // SnapshotVram
    ReadConsume,         // ConsumeLocalToHostBytes
    ReadWriteVram,       // WriteVram
    ReadPresent,         // Present
    ReadOwnerRequest,    // ApplyOwnerRequests: a resolve requested by another thread
    ReadInitReset,       // Initialize / Reset
    SubmitFlush,         // FlushPending: queued draws issued (rows = draw ranges)
    UploadFull,          // UploadFull: whole frame re-uploaded
    UploadRect,          // UploadRect: CPU-written rows or patch rectangle
    UploadDepth,         // UploadDepthRows: Z mirror rows
    TextureDecode,       // DecodeTexture on the CPU (rows = texture height)
    TextureStore,        // StoreTexture: texture upload
    SampleCopy,          // CopyActiveForSampling: GPU copy of the frame
    PresentCopy,         // CopyVramForPresentation: VRAM scan-out copy
    PresenterPresent,    // m_presenter.Present (CPU)
    DepthResolve,        // ResolveDepth: stencil-marked Z read back (rows = rect rows)
    Count
};

// Records the host (raylib) WGL context. The GS context is created unshared, but the
// host's pixel format is copied from it. Must be called on the main thread after the
// host window has been created.
// Does nothing on non-Windows builds.
void GSGlCaptureHostContext();

// Selected with PS2X_GS_BACKEND=gl. Eligible draws are rendered on the GPU into
// a GPU mirror of the current FRAME buffer. Everything else runs on the CPU
// backend, and VRAM stays the source of truth: GPU results are written back into
// VRAM before any operation that reads or writes VRAM on the CPU side.
//
// Threading: the GS GL context is made current once, on the thread that submits
// the first eligible draw (the owner, normally the game thread), and stays current
// there. Only the owner touches GL. The owner writes the GPU target's dirty rows into
// VRAM at every vblank (Sync(VSync)), before the displayed field is captured, and
// before any owner-side CPU operation that reads the pages it overlaps. Other threads
// (presentation, debug reads) never read the GPU: they read VRAM as the owner last
// resolved it and ask the owner to resolve at its next Submit or vblank.
class GSGlBackend final : public GSRasterBackend
{
public:
    GSGlBackend();
    ~GSGlBackend() override;

    void Initialize(uint8_t *vram, uint32_t vramSize) override;
    void Reset() override;

    void Submit(const GSPrimitiveBatch &batch) override;
    void LoadClut(const GSTex0Reg &tex0, const GSTexClutReg &texclut) override;
    void BeginTransfer(const GSTransferCommand &command) override;
    void UploadImage(const uint8_t *data, uint32_t sizeBytes) override;

    void Flush() override;
    void TextureFlush() override;
    void Sync(GSSyncReason reason) override;
    PresentationFrame Present(const GSPresentationRequest &request) override;

    bool ClearFramebuffer(const GSContext &context, uint32_t rgba) override;
    uint32_t ConsumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes) override;

    uint32_t ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const override;
    void WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value) override;
    void SnapshotVram(std::vector<uint8_t> &out) const override;
    GSTransferSnapshot GetTransferSnapshot() const override;

private:
    bool EnsureRenderer();
    bool TryDrawOnGpu(const GSPrimitiveBatch &batch);
    uint32_t TargetHeightFor(uint32_t base, uint32_t bw) const;
    bool CanPatchTargetForCpuDraw(const GSPrimitiveBatch &batch) const;
    bool NarrowCpuDrawPages(const GSPrimitiveBatch &batch, uint32_t (&lo)[2], uint32_t (&hi)[2]) const;
    void PatchTargetFromVram(const GSScissorReg &scissor);
    void NoteCpuWrite(const GSPrimitiveBatch &batch);
    // Writes the active target's dirty rectangle back into VRAM. invalidate also
    // marks every cached frame stale, for CPU operations that may write VRAM.
    // reason names the call site for PS2X_GS_GL_STATS.
    void ResolveTarget(bool invalidate, GlStat reason) const;
    // Owner: flushes pending draws. Other threads: request a resolve from the owner.
    void PublishOwnerWork();
    // Non-owner threads record a resolve (and optionally an invalidation) for the owner.
    void RequestOwnerResolve(bool invalidate) const;
    // Owner: applies requests from other threads at the start of Submit.
    void ApplyOwnerRequests() const;
    // Owner: vblank resolve of the active target, then the shadow compare.
    void ResolveForVblank() const;
    void LogCountersIfDue();
    // Host-to-local uploads only touch the pages of their destination rectangle.
    void ResolveAndInvalidatePages(uint32_t lo, uint32_t hi, GlStat reason);
    // Mirrors the CLUT state that GSCpuBackend::LoadClut keeps privately, so textures
    // can be decoded with the same palette the CPU would sample.
    void MirrorLoadClut(const GSTex0Reg &tex0, const GSTexClutReg &texclut);
    void MirrorResetClut();
    // PS2X_GS_GL_SHADOW=1 only: compares all of VRAM with the shadow CPU backend.
    void CompareWithShadow(GlStat reason) const;

    // Interface methods that only read VRAM keep the cached frames (invalidate=false).
    // The mutable members let const read paths resolve the target.
    mutable std::mutex m_glMutex;
    mutable GSCpuBackend m_cpu;
    mutable std::unique_ptr<GlRenderer> m_gl;
    uint8_t *m_vram = nullptr;
    bool m_glDisabled = false;
    uint32_t m_vramSize = 0;
    // CT32 frames shown by presentations: {base block, bw, columns, rows}, one entry per (base, bw). A frame's
    // displayed size is its real frame area for sampling. It is kept until the same frame is shown again.
    std::vector<std::array<uint32_t, 4>> m_displayedFrames;

    uint64_t m_gpuDraws = 0;
    uint64_t m_cpuDraws = 0;
    mutable uint64_t m_resolves = 0;
    uint64_t m_submitsSinceLog = 0;
    std::chrono::steady_clock::time_point m_lastLog{};

    // Shadow mode: a second CPU backend on its own VRAM copy receives every call.
    // Each GPU readback is compared with it, so a GPU mismatch shows up as a count.
    std::unique_ptr<GSCpuBackend> m_shadow;
    std::vector<uint8_t> m_shadowVram;
    mutable uint64_t m_shadowCompares = 0;
    mutable uint64_t m_shadowMismatchWords = 0;

    // Set by non-owner threads; the owner applies them at its next Submit or vblank.
    mutable std::atomic<bool> m_resolveRequested{false};
    mutable std::atomic<bool> m_invalidateRequested{false};

    // Presentation reads a copy of VRAM taken at each vblank, after the GPU results are resolved,
    // as scan-out does. Live VRAM can lag the GPU and mix stale and newer rows in one picture.
    GSCpuBackend m_presenter;
    std::vector<uint8_t> m_presentVram;
    bool m_presentValid = false;
    void CopyVramForPresentation();

    // CLUT mirror: entries, the CBP latch used by cld modes 4 and 5, and the id of the
    // current entries (texture cache key). Equal entries always share an id, so a
    // palette that comes back hits the textures decoded with it.
    std::array<uint16_t, 512> m_clutMirror{};
    std::array<uint32_t, 2> m_clutMirrorCbp{};
    uint32_t m_clutGen = 0;
    std::map<std::array<uint16_t, 512>, uint32_t> m_clutIds;
    uint32_t m_clutNextId = 1;
    uint32_t InternClutPalette();
    // Scratch for decoding VRAM textures on the owner thread.
    GSMem::TexturePageCache m_texPages;
    std::vector<uint8_t> m_texStaging;
    bool m_uploadSpanValid = false;
    uint32_t m_uploadLo = 0;
    uint32_t m_uploadHi = 0;
};
