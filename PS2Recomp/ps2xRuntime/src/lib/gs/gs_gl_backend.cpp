#include "runtime/gs/gs_gl_backend.h"

#include "runtime/gs/ps2_gs_common.h"
#include "runtime/gs/ps2_gs_memory.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <map>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif



// PS2X_GS_GL_STATS=1 turns on resolve and timing counters, printed as [GS-GL-STATS] about
// every 5 s. Read once at startup. When it is off, each instrumented point costs one bool test.
// Counters are only touched on the owner thread under GSGlBackend's mutex.
namespace
{
constexpr const char *kGlStatNames[] = {
    "ReadVSync",         "ReadHostToLocal",    "ReadHostToLocalAll", "ReadLocalToHost",    "ReadClutLoad",
    "ReadClearRect",     "ReadClearAll",       "ReadTextureOverlap", "ReadTargetSwitch",   "ReadDepthPrepare",
    "ReadCpuFallbackDraw", "ReadVramRead",     "ReadSnapshot",       "ReadConsume",        "ReadWriteVram",
    "ReadPresent",       "ReadOwnerRequest",   "ReadInitReset",      "SubmitFlush",        "UploadFull",
    "UploadRect",        "UploadDepth",        "TextureDecode",      "TextureStore",       "SampleCopy",
    "PresentCopy",       "PresenterPresent",   "DepthResolve",
};
static_assert(sizeof(kGlStatNames) / sizeof(kGlStatNames[0]) == static_cast<size_t>(GlStat::Count),
              "every GlStat needs a name");

// PS2X_GS_GL_SWITCHDBG=1: analysis only, off by default. Each VRAM word (4 bytes) that a colour
// readback writes is "pending" until a CPU-side reader consumes it (Read) or a write overwrites it
// (Overwrite). Counts are kept per frame and printed by FrameEnd. Pages (8 KiB) are used only for texture reads.
namespace SwitchTrace
{
enum Consumer : size_t
{
    kEntry = 0,    // UploadFull/UploadRect of a target: entering-target stale rows and first uploads
    kEntryCovered, // same, but inside the rect the pending draw fully overwrites (avoidable upload)
    kTexture,      // texture decode / revalidate, whole texture pages
    kPresent,      // displayed rectangle read by Present (CT32 circuits only)
    kHost,         // local->host transfer rectangle (CT32 only)
    kCpuFallback,  // bounding box of a CPU-raster draw
    kOther,        // SnapshotVram
    kConsumerCount
};
enum Overwrite : size_t
{
    kOwGpu = 0, // a GPU draw fully covers the word
    kOwCpu,     // a host->local transfer rectangle (CT32) overwrites the word
    kOwReadback, // a newer colour readback rewrites the word
    kOwCount
};
const char *const kConsumerNames[kConsumerCount] = {"entry", "entry-covered", "texture", "present", "host", "cpu-fallback", "other"};
const char *const kOverwriteNames[kOwCount] = {"gpu-draw", "cpu-write", "readback"};
constexpr size_t kReasons = static_cast<size_t>(GlStat::Count);

struct DepthRec
{
    uint32_t zbp = 0;
    uint32_t bw = 0;
    uint8_t zpsm = 0;
    int32_t x0 = 0, x1 = -1, y0 = 0, y1 = -1;
    uint64_t pixels = 0;
};

struct Counters
{
    uint64_t readWords[kReasons][kConsumerCount] = {};
    uint64_t overwritten[kReasons][kOwCount] = {};
    uint64_t readbackWords[kReasons] = {};
    uint64_t switches = 0;
    uint64_t entryWords = 0;
    uint64_t entryCoveredWords = 0;
    uint64_t depthResolved = 0;
    uint64_t depthRead = 0;
    uint64_t depthSuperseded = 0;
    uint64_t gpuCoverDraws = 0;
    uint64_t cpuDraws = 0;
    // SetCover outcomes: notSprite, abe, fbmsk, ate, ztst, empty, covered.
    uint64_t coverWhy[7] = {};
    uint64_t texMissLogged = 0;
};

struct State
{
    std::vector<uint8_t> owner; // per VRAM word: 0 = settled, else reason + 1
    Counters c;
    std::vector<DepthRec> depth;
    // Rectangle of the GPU draw being submitted that fully overwrites its pixels.
    bool coverValid = false;
    uint32_t coverBase = 0;
    uint32_t coverBw = 0;
    int32_t cx0 = 0, cx1 = -1, cy0 = 0, cy1 = -1;
    uint64_t frame = 0;
};

State &S()
{
    static State s;
    return s;
}

bool On()
{
    static const bool on = []()
    {
        const char *e = std::getenv("PS2X_GS_GL_SWITCHDBG");
        return e != nullptr && std::strcmp(e, "0") != 0;
    }();
    return on;
}

void Reset(uint32_t vramBytes)
{
    S().owner.assign(vramBytes / 4u, 0);
}

// Visits the CT32 word index of every pixel in the rectangle (inclusive bounds).
template <class F>
void ForCt32(uint32_t block, uint32_t bw, int32_t x0, int32_t y0, int32_t x1, int32_t y1, F &&f)
{
    for (int32_t y = y0; y <= y1; ++y)
        for (int32_t x = x0; x <= x1; ++x)
            f(GSMem::CT32WordIndex(block, bw, static_cast<uint32_t>(x), static_cast<uint32_t>(y)), x, y);
}

void Read(uint32_t w, size_t consumer)
{
    State &s = S();
    if (w >= s.owner.size() || s.owner[w] == 0)
        return;
    s.c.readWords[s.owner[w] - 1u][consumer]++;
    s.owner[w] = 0;
}

void Overwrite(uint32_t w, size_t kind)
{
    State &s = S();
    if (w >= s.owner.size() || s.owner[w] == 0)
        return;
    s.c.overwritten[s.owner[w] - 1u][kind]++;
    s.owner[w] = 0;
}

void Pend(uint32_t w, size_t reason)
{
    State &s = S();
    if (w >= s.owner.size())
        return;
    if (s.owner[w] != 0)
        s.c.overwritten[s.owner[w] - 1u][kOwReadback]++;
    s.owner[w] = static_cast<uint8_t>(reason + 1u);
}

void OnColourReadback(uint32_t block, uint32_t bw, int32_t x0, int32_t y0, int32_t x1, int32_t y1, size_t reason)
{
    State &s = S();
    uint64_t n = 0;
    ForCt32(block, bw, x0, y0, x1, y1, [&](uint32_t w, int32_t, int32_t) { Pend(w, reason); ++n; });
    s.c.readbackWords[reason] += n;
    if (reason == static_cast<size_t>(GlStat::ReadTargetSwitch))
    {
        ++s.c.switches;
        std::fprintf(stderr, "SWITCHDBG-SWITCH leave blk=%u bw=%u CT32 rect=%d..%d,%d..%d words=%llu\n", block, bw, x0, x1,
                     y0, y1, static_cast<unsigned long long>(n));
    }
}

void OnEnter(uint32_t block, uint32_t bw, uint32_t width, uint32_t height, bool valid)
{
    std::fprintf(stderr, "SWITCHDBG-SWITCH enter blk=%u bw=%u CT32 size=%ux%u valid=%d\n", block, bw, width, height,
                 valid ? 1 : 0);
}

// Full-overwrite test for the draw being submitted. Only sprites qualify: their rectangle is known
// exactly. The rectangle is the inner pixel set (conservative), clipped to the scissor.
void SetCover(const GSPrimitiveBatch &batch, uint32_t base, uint32_t bw, const GSScissorReg &scissor)
{
    State &s = S();
    s.coverValid = false;
    const GSContext &ctx = batch.state.context;
    const uint64_t test = ctx.test;
    if (batch.state.prim.type != GS_PRIM_SPRITE)
        { ++s.c.coverWhy[0]; return; }
    if (batch.state.prim.abe)
        { ++s.c.coverWhy[1]; return; }
    if (ctx.frame.fbmsk != 0u)
        { ++s.c.coverWhy[2]; return; }
    const bool ate = (test & 1u) != 0u;
    const uint32_t atst = static_cast<uint32_t>((test >> 1) & 0x7u);
    if (ate && atst != 1u)
        { ++s.c.coverWhy[3]; return; }
    if (static_cast<uint32_t>((test >> 17) & 0x3u) != 1u)
        { ++s.c.coverWhy[4]; return; }
    const float ofx = static_cast<float>(ctx.xyoffset.ofx) / 16.0f;
    const float ofy = static_cast<float>(ctx.xyoffset.ofy) / 16.0f;
    const GSVertex &v0 = batch.vertices[0];
    const GSVertex &v1 = batch.vertices[1];
    const float ax = std::min(v0.x, v1.x) - ofx;
    const float bx = std::max(v0.x, v1.x) - ofx;
    const float ay = std::min(v0.y, v1.y) - ofy;
    const float by = std::max(v0.y, v1.y) - ofy;
    int32_t x0 = std::max<int32_t>(static_cast<int32_t>(std::ceil(ax)), scissor.x0);
    int32_t x1 = std::min<int32_t>(static_cast<int32_t>(std::floor(bx)) - 1, scissor.x1);
    int32_t y0 = std::max<int32_t>(static_cast<int32_t>(std::ceil(ay)), scissor.y0);
    int32_t y1 = std::min<int32_t>(static_cast<int32_t>(std::floor(by)) - 1, scissor.y1);
    if (x1 < x0 || y1 < y0)
        { ++s.c.coverWhy[5]; return; }
    ++s.c.coverWhy[6];
    s.coverValid = true;
    s.coverBase = base;
    s.coverBw = bw;
    s.cx0 = x0;
    s.cx1 = x1;
    s.cy0 = y0;
    s.cy1 = y1;
}

void ClearCover()
{
    S().coverValid = false;
}

struct CoverScope
{
    ~CoverScope() { ClearCover(); }
};

void OnGpuDraw()
{
    State &s = S();
    if (!s.coverValid)
        return;
    ++s.c.gpuCoverDraws;
    ForCt32(s.coverBase, s.coverBw, s.cx0, s.cy0, s.cx1, s.cy1, [&](uint32_t w, int32_t, int32_t) { Overwrite(w, kOwGpu); });
}

// An upload from VRAM into a target's texture. Words inside the pending full-overwrite rect are
// counted separately: that upload is avoidable.
void OnEntryUpload(uint32_t block, uint32_t bw, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    State &s = S();
    const bool cover = s.coverValid && s.coverBase == block && s.coverBw == bw;
    ForCt32(block, bw, x0, y0, x1, y1, [&](uint32_t w, int32_t x, int32_t y)
            {
                const bool covered = cover && x >= s.cx0 && x <= s.cx1 && y >= s.cy0 && y <= s.cy1;
                ++s.c.entryWords;
                if (covered)
                    ++s.c.entryCoveredWords;
                Read(w, covered ? kEntryCovered : kEntry);
            });
}

void OnCpuDraw(const GSPrimitiveBatch &batch)
{
    const GSContext &ctx = batch.state.context;
    if (ctx.frame.psm != GS_PSM_CT32)
        return;
    State &s = S();
    ++s.c.cpuDraws;
    const float ofx = static_cast<float>(ctx.xyoffset.ofx) / 16.0f;
    const float ofy = static_cast<float>(ctx.xyoffset.ofy) / 16.0f;
    const uint32_t count = batch.state.prim.type == GS_PRIM_SPRITE ? 2u : 3u;
    float xmin = batch.vertices[0].x, xmax = xmin, ymin = batch.vertices[0].y, ymax = ymin;
    for (uint32_t i = 1; i < count; ++i)
    {
        xmin = std::min(xmin, batch.vertices[i].x);
        xmax = std::max(xmax, batch.vertices[i].x);
        ymin = std::min(ymin, batch.vertices[i].y);
        ymax = std::max(ymax, batch.vertices[i].y);
    }
    const int32_t x0 = std::max<int32_t>(static_cast<int32_t>(std::floor(xmin - ofx)), ctx.scissor.x0);
    const int32_t x1 = std::min<int32_t>(static_cast<int32_t>(std::ceil(xmax - ofx)), ctx.scissor.x1);
    const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(std::floor(ymin - ofy)), ctx.scissor.y0);
    const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(std::ceil(ymax - ofy)), ctx.scissor.y1);
    const uint32_t block = GSInternal::framePageBaseToBlock(ctx.frame.fbp);
    ForCt32(block, std::max<uint32_t>(ctx.frame.fbw, 1u), x0, y0, x1, y1,
            [&](uint32_t w, int32_t, int32_t) { Read(w, kCpuFallback); });
}

void OnPresent(const GSPresentationRequest &r)
{
    for (int c = 0; c < 2; ++c)
    {
        if (((r.pmode >> c) & 1u) == 0u)
            continue;
        const uint64_t dispfb = c == 0 ? r.dispfb1 : r.dispfb2;
        const uint64_t display = c == 0 ? r.display1 : r.display2;
        if (((dispfb >> 15) & 0x1Fu) != 0u)
            continue; // CT32 only
        const uint32_t fbw = static_cast<uint32_t>((dispfb >> 9) & 0x3Fu);
        if (fbw == 0u)
            continue;
        const uint32_t block = GSInternal::framePageBaseToBlock(static_cast<uint32_t>(dispfb & 0x1FFu));
        const int32_t w = static_cast<int32_t>((display >> 32) & 0xFFFu) + 1;
        const int32_t h = static_cast<int32_t>((display >> 44) & 0x7FFu) + 1;
        ForCt32(block, fbw, 0, 0, w - 1, h - 1, [&](uint32_t idx, int32_t, int32_t) { Read(idx, kPresent); });
    }
}

void OnLocalToHost(const GSTransferCommand &cmd)
{
    if (cmd.bitbltbuf.spsm != GS_PSM_CT32)
        return;
    const int32_t x0 = cmd.trxpos.ssax;
    const int32_t y0 = cmd.trxpos.ssay;
    ForCt32(cmd.bitbltbuf.sbp, std::max<uint32_t>(cmd.bitbltbuf.sbw, 1u), x0, y0,
            x0 + std::max<int32_t>(cmd.trxreg.rrw, 1) - 1, y0 + std::max<int32_t>(cmd.trxreg.rrh, 1) - 1,
            [&](uint32_t w, int32_t, int32_t) { Read(w, kHost); });
}

void OnHostWrite(const GSTransferCommand &cmd)
{
    if (cmd.bitbltbuf.dpsm != GS_PSM_CT32)
        return;
    const int32_t x0 = cmd.trxpos.dsax;
    const int32_t y0 = cmd.trxpos.dsay;
    ForCt32(cmd.bitbltbuf.dbp, std::max<uint32_t>(cmd.bitbltbuf.dbw, 1u), x0, y0,
            x0 + std::max<int32_t>(cmd.trxreg.rrw, 1) - 1, y0 + std::max<int32_t>(cmd.trxreg.rrh, 1) - 1,
            [&](uint32_t w, int32_t, int32_t) { Overwrite(w, kOwCpu); });
}

void OnTextureMiss(uint32_t tbp0, uint32_t tbw, uint32_t psm, uint32_t width, uint32_t height, uint32_t pageLo, uint32_t pageHi,
                   int32_t u0, int32_t u1, int32_t v0, int32_t v1, uint64_t clamp)
{
    State &s = S();
    if (width < 1024u || s.c.texMissLogged++ >= 12)
        return;
    std::fprintf(stderr, "SWITCHDBG-TEX miss tbp0=%u tbw=%u psm=%u size=%ux%u pages=%u..%u sample=%d..%d,%d..%d clamp=%llx\n",
                 tbp0, tbw, psm, width, height, pageLo, pageHi, u0, u1, v0, v1, static_cast<unsigned long long>(clamp));
}

void OnWordRange(uint32_t lo, uint32_t hi, size_t consumer)
{
    for (uint32_t w = lo; w < hi; ++w)
        Read(w, consumer);
}

void OnDepthResolve(uint32_t zbp, uint32_t bw, uint8_t zpsm, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint64_t pixels)
{
    State &s = S();
    for (size_t i = 0; i < s.depth.size();)
    {
        const DepthRec &d = s.depth[i];
        if (d.zbp == zbp && d.zpsm == zpsm && d.x0 <= x1 && x0 <= d.x1 && d.y0 <= y1 && y0 <= d.y1)
        {
            s.c.depthSuperseded += d.pixels;
            s.depth.erase(s.depth.begin() + static_cast<std::ptrdiff_t>(i));
        }
        else
        {
            ++i;
        }
    }
    s.depth.push_back(DepthRec{zbp, bw, zpsm, x0, x1, y0, y1, pixels});
    s.c.depthResolved += pixels;
}

void OnDepthRead(uint32_t zbp, uint8_t zpsm, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    State &s = S();
    for (size_t i = 0; i < s.depth.size();)
    {
        const DepthRec &d = s.depth[i];
        if (d.zbp == zbp && d.zpsm == zpsm && d.x0 <= x1 && x0 <= d.x1 && d.y0 <= y1 && y0 <= d.y1)
        {
            s.c.depthRead += d.pixels;
            s.depth.erase(s.depth.begin() + static_cast<std::ptrdiff_t>(i));
        }
        else
        {
            ++i;
        }
    }
}

// Called once per presented frame: prints this frame's counts and resets them.
void FrameEnd()
{
    State &s = S();
    const uint64_t frame = s.frame++;
    const size_t sw = static_cast<size_t>(GlStat::ReadTargetSwitch);
    uint64_t pendSwitch = 0, pendAll = 0;
    for (uint8_t o : s.owner)
    {
        if (o == 0)
            continue;
        ++pendAll;
        if (o == sw + 1u)
            ++pendSwitch;
    }
    uint64_t depthPend = 0;
    for (const DepthRec &d : s.depth)
        depthPend += d.pixels;
    const Counters &c = s.c;
    std::fprintf(stderr, "SWITCHDBG-FRAME %llu switches=%llu switchReadbackWords=%llu otherReadbackWords=%llu\n",
                 static_cast<unsigned long long>(frame), static_cast<unsigned long long>(c.switches),
                 static_cast<unsigned long long>(c.readbackWords[sw]),
                 static_cast<unsigned long long>([&]() { uint64_t t = 0; for (size_t r = 0; r < kReasons; ++r) if (r != sw) t += c.readbackWords[r]; return t; }()));
    std::fprintf(stderr, "SWITCHDBG-READ switchWords by consumer:");
    for (size_t k = 0; k < kConsumerCount; ++k)
        std::fprintf(stderr, " %s=%llu", kConsumerNames[k], static_cast<unsigned long long>(c.readWords[sw][k]));
    std::fprintf(stderr, "\nSWITCHDBG-OVER switchWords overwritten:");
    for (size_t k = 0; k < kOwCount; ++k)
        std::fprintf(stderr, " %s=%llu", kOverwriteNames[k], static_cast<unsigned long long>(c.overwritten[sw][k]));
    std::fprintf(stderr, "\nSWITCHDBG-PEND switchWordsStillPending=%llu allWordsPending=%llu\n",
                 static_cast<unsigned long long>(pendSwitch), static_cast<unsigned long long>(pendAll));
    std::fprintf(stderr, "SWITCHDBG-STALE entryWords=%llu entryCoveredByNextDraw=%llu gpuCoverDraws=%llu cpuDraws=%llu\n",
                 static_cast<unsigned long long>(c.entryWords), static_cast<unsigned long long>(c.entryCoveredWords),
                 static_cast<unsigned long long>(c.gpuCoverDraws), static_cast<unsigned long long>(c.cpuDraws));
    std::fprintf(stderr, "SWITCHDBG-COVER notSprite=%llu abe=%llu fbmsk=%llu ate=%llu ztst=%llu empty=%llu covered=%llu\n",
                 static_cast<unsigned long long>(c.coverWhy[0]), static_cast<unsigned long long>(c.coverWhy[1]),
                 static_cast<unsigned long long>(c.coverWhy[2]), static_cast<unsigned long long>(c.coverWhy[3]),
                 static_cast<unsigned long long>(c.coverWhy[4]), static_cast<unsigned long long>(c.coverWhy[5]),
                 static_cast<unsigned long long>(c.coverWhy[6]));
    std::fprintf(stderr, "SWITCHDBG-DEPTH resolvedPix=%llu readPix=%llu supersededPix=%llu pendingPix=%llu\n",
                 static_cast<unsigned long long>(c.depthResolved), static_cast<unsigned long long>(c.depthRead),
                 static_cast<unsigned long long>(c.depthSuperseded), static_cast<unsigned long long>(depthPend));
    s.c = Counters{};
}
} // namespace SwitchTrace

// Set once from the environment. Dynamic init runs before the owner thread exists.
const bool g_glStatsOn = [] {
    const char *value = std::getenv("PS2X_GS_GL_STATS");
    return value != nullptr && std::strcmp(value, "1") == 0;
}();

struct GlStatBucket
{
    uint64_t count = 0;
    uint64_t rows = 0;
    uint64_t bytes = 0;
    uint64_t ns = 0;
};

struct GlStatsState
{
    GlStatBucket buckets[static_cast<size_t>(GlStat::Count)];
    std::chrono::steady_clock::time_point lastPrint{};
};
GlStatsState g_glStats;

using GlStatClock = std::chrono::steady_clock::time_point;

// Zero time point when stats are off, so the timed path never reads the clock.
inline GlStatClock GlStatStart()
{
    return g_glStatsOn ? std::chrono::steady_clock::now() : GlStatClock{};
}

inline void GlStatAdd(GlStat which, GlStatClock start, uint64_t rows, uint64_t bytes)
{
    if (!g_glStatsOn)
        return;
    GlStatBucket &b = g_glStats.buckets[static_cast<size_t>(which)];
    ++b.count;
    b.rows += rows;
    b.bytes += bytes;
    b.ns += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                      std::chrono::steady_clock::now() - start)
                                      .count());
}

// Why a draw stayed on the CPU backend. Ok means the GPU path takes it. Each classifier
// check reports the first failing reason, in the order the checks run.
enum class GpuReject : size_t
{
    Ok,
    Stq,
    TexPsm,
    Region,
    FrmPsm,
    FbMask,
    Fba,
    Date,
    ZbPsm,
    ZRange,
    AtezWrite,
    Prim,
    Verts,
    TexAfail3,
    UntexAlpha,
    Disabled,
    Scissor,
    Renderer,
    NotOwner,
    Target,
    Blend,
    DepthPrep,
    TexId0,
    Count
};
constexpr const char *kGpuRejectNames[] = {
    "ok", "stq", "texpsm", "region", "fpsm", "fbmsk", "fba", "date", "z32", "zrange", "atezw", "prim",
    "verts", "tex_afail3", "untex_alpha", "disabled", "scissor", "renderer", "notowner", "target",
    "blend", "depthprep", "texid0",
};
static_assert(sizeof(kGpuRejectNames) / sizeof(kGpuRejectNames[0]) == static_cast<size_t>(GpuReject::Count),
              "every GpuReject needs a name");

// Per-window fallback counters, reset with the GlStat buckets. Owner thread, under the mutex.
struct GpuFallbackState
{
    uint64_t reject[static_cast<size_t>(GpuReject::Count)] = {};
    uint64_t gpu = 0;
    uint64_t cpu = 0;
    // FBMSK draws by signature (diagnostic): fbmsk | abe<<32 | tme<<33 | zmask<<34 | ate<<35 | prim<<36 | fge<<40 | date<<41 | fba<<42 | ztst<<43.
    std::map<uint64_t, uint64_t> fbmskSig;
};
GpuFallbackState g_gpuFallback;

// Records the reason and returns false, so a classifier can `return RejectGpu(...)`.
inline bool RejectGpu(GpuReject why)
{
    if (g_glStatsOn)
        ++g_gpuFallback.reject[static_cast<size_t>(why)];
    return false;
}

inline void CountGpuRoute(bool onGpu)
{
    if (!g_glStatsOn)
        return;
    if (onGpu)
        ++g_gpuFallback.gpu;
    else
        ++g_gpuFallback.cpu;
}

// Texture cache counters (PS2X_GS_GL_STATS). Owner thread, under the mutex.
// A miss is classified by the closest cached entry: Invalid = same key, dropped by a VRAM write;
// Clut = same texture with another palette (clutGen); Texa = same texture with other TEXA;
// New = no entry (first use, or evicted).
enum class TexMiss : size_t
{
    New,
    Invalid,
    Clut,
    Texa,
    Count
};
constexpr const char *kTexMissNames[] = {"new", "invalid", "clut", "texa"};
static_assert(sizeof(kTexMissNames) / sizeof(kTexMissNames[0]) == static_cast<size_t>(TexMiss::Count),
              "every TexMiss needs a name");

struct GlTexStatsState
{
    uint64_t lookups = 0;
    uint64_t hits = 0;
    uint64_t decodes = 0;
    uint64_t texels = 0;
    uint64_t miss[static_cast<size_t>(TexMiss::Count)] = {};
    uint64_t evicted = 0;
    uint64_t revalHit = 0;
    uint64_t revalDiff = 0;
    uint64_t clutLoads = 0;
    uint64_t clutChanges = 0;
    uint64_t invalidated = 0;
};
GlTexStatsState g_texStats;

// PS2X_GS_GL_STATS: why a textured draw's CT32 source is or is not a non-active target (Step 1 measurement).
// Rows are the reason from GlRenderer::ClassifySampleSource; columns are how the texture was obtained.
enum class SampleWhy : size_t
{
    Psm,
    NoTarget,
    Active,
    NoTexture,
    Invalid,
    Size,
    Stale,
    Ok,
    Count
};
constexpr const char *kSampleWhyNames[] = {"psm", "no-target", "active", "no-texture", "invalid", "size", "stale", "ok"};
static_assert(sizeof(kSampleWhyNames) / sizeof(kSampleWhyNames[0]) == static_cast<size_t>(SampleWhy::Count),
              "every SampleWhy needs a name");
enum class SampleOutcome : size_t
{
    Copy,
    Cache,
    Decode,
    Count
};
uint64_t g_sampleWhy[static_cast<size_t>(SampleWhy::Count)][static_cast<size_t>(SampleOutcome::Count)] = {};
// Textured draws by filter: [0] nearest, [1] linear (state.linearFilter).
uint64_t g_sampleFilter[2] = {};
// Lazy Z: parked depth resolved to VRAM, by call site (FlushParkedDepth), printed with the stats.
uint64_t g_parkSiteWork[13] = {};
uint64_t g_parkResolved = 0;
uint64_t g_sampleLogged = 0;

// Prints the buckets accumulated since the last print, then clears them. Owner thread, under the mutex.
void PrintGlStatsIfDue()
{
    if (!g_glStatsOn)
        return;
    const auto now = std::chrono::steady_clock::now();
    if (g_glStats.lastPrint == GlStatClock{})
    {
        g_glStats.lastPrint = now;
        return;
    }
    const double window = std::chrono::duration<double>(now - g_glStats.lastPrint).count();
    if (window < 5.0)
        return;

    std::cout << std::fixed << std::setprecision(2) << "[GS-GL-STATS] window_s=" << window << std::endl;
    GlStatBucket total;
    for (size_t i = 0; i < static_cast<size_t>(GlStat::Count); ++i)
    {
        const GlStatBucket &b = g_glStats.buckets[i];
        if (b.count == 0)
            continue;
        if (i <= static_cast<size_t>(GlStat::ReadInitReset))
        {
            total.count += b.count;
            total.rows += b.rows;
            total.bytes += b.bytes;
            total.ns += b.ns;
        }
        std::cout << "[GS-GL-STATS] " << kGlStatNames[i] << " n=" << b.count << " ms=" << std::setprecision(3)
                  << static_cast<double>(b.ns) / 1e6 << " rows=" << b.rows << " MiB=" << std::setprecision(2)
                  << static_cast<double>(b.bytes) / 1048576.0 << std::endl;
    }
    if (total.count != 0)
    {
        std::cout << "[GS-GL-STATS] ReadbackTotal n=" << total.count << " ms=" << std::setprecision(3)
                  << static_cast<double>(total.ns) / 1e6 << " rows=" << total.rows << " MiB="
                  << std::setprecision(2) << static_cast<double>(total.bytes) / 1048576.0 << std::endl;
    }
    std::cout << "[GS-GL-FALLBACK]";
    for (size_t i = 1; i < static_cast<size_t>(GpuReject::Count); ++i)
        std::cout << ' ' << kGpuRejectNames[i] << '=' << g_gpuFallback.reject[i];
    std::cout << " gpu=" << g_gpuFallback.gpu << " cpu=" << g_gpuFallback.cpu
              << " total=" << (g_gpuFallback.gpu + g_gpuFallback.cpu) << std::endl;
    for (const auto &kv : g_gpuFallback.fbmskSig)
    {
        if (kv.second < 100)
            continue;
        const uint64_t k = kv.first;
        std::cout << "[GS-GL-FBMSK] mask=" << std::hex << (k & 0xFFFFFFFFull) << std::dec << " abe=" << ((k >> 32) & 1) << " tme=" << ((k >> 33) & 1)
                  << " zmask=" << ((k >> 34) & 1) << " ate=" << ((k >> 35) & 1) << " prim=" << ((k >> 36) & 15) << " fge=" << ((k >> 40) & 1)
                  << " date=" << ((k >> 41) & 1) << " fba=" << ((k >> 42) & 1) << " ztst=" << ((k >> 43) & 3) << " n=" << kv.second << std::endl;
    }
    std::cout << "[GS-GL-SAMPLESRC]";
    for (size_t i = 0; i < static_cast<size_t>(SampleWhy::Count); ++i)
    {
        std::cout << ' ' << kSampleWhyNames[i] << "=" << g_sampleWhy[i][0] << "/" << g_sampleWhy[i][1] << "/" << g_sampleWhy[i][2];
    }
    std::cout << " (copy/cache/decode) nearest=" << g_sampleFilter[0] << " linear=" << g_sampleFilter[1] << std::endl;
    std::memset(g_sampleWhy, 0, sizeof(g_sampleWhy));
    std::memset(g_sampleFilter, 0, sizeof(g_sampleFilter));
    std::cout << "[GS-GL-PARKFLUSH] resolved=" << g_parkResolved << " uploadFull=" << g_parkSiteWork[1] << " evict=" << g_parkSiteWork[2]
              << " prepareDepth=" << g_parkSiteWork[3] << " readbackColour=" << g_parkSiteWork[4] << " readbackDepth=" << g_parkSiteWork[5]
              << " uploadRect=" << g_parkSiteWork[6] << " dirtyOverlaps=" << g_parkSiteWork[7] << " activeOverlap=" << g_parkSiteWork[8]
              << " resolveTarget=" << g_parkSiteWork[9] << " present=" << g_parkSiteWork[10] << " destroy=" << g_parkSiteWork[11]
              << " shadow=" << g_parkSiteWork[12] << std::endl;
    std::memset(g_parkSiteWork, 0, sizeof(g_parkSiteWork));
    g_parkResolved = 0;
    if (g_texStats.lookups != 0 || g_texStats.clutLoads != 0 || g_texStats.invalidated != 0)
    {
        const GlTexStatsState &t = g_texStats;
        std::cout << "[GS-GL-TEX] lookups=" << t.lookups << " hits=" << t.hits << " decodes=" << t.decodes
                  << " texels=" << t.texels << " miss_" << kTexMissNames[0] << '=' << t.miss[0];
        for (size_t i = 1; i < static_cast<size_t>(TexMiss::Count); ++i)
            std::cout << " miss_" << kTexMissNames[i] << '=' << t.miss[i];
        std::cout << " evicted=" << t.evicted << " reval_hit=" << t.revalHit << " reval_diff=" << t.revalDiff << " clut_loads=" << t.clutLoads << " clut_changes=" << t.clutChanges
                  << " invalidated=" << t.invalidated << std::endl;
    }
    g_texStats = GlTexStatsState{};
    g_gpuFallback = GpuFallbackState{};
    g_glStats = GlStatsState{};
    g_glStats.lastPrint = now;
}
} // namespace

// Raylib's context is captured on the main thread after InitWindow. Guarded
// because GSGlCaptureHostContext and GlRenderer::Create can run on different threads.
static std::mutex g_hostContextMutex;

#if defined(_WIN32)
static HDC g_hostDc = nullptr;
static HGLRC g_hostRc = nullptr;

// Only GL 4.3 core and the GL 1.1 entry points used here are needed. The GL
// headers are deliberately not included: every entry point is fetched at
// runtime so this file does not depend on raylib's internal glad loader.
using GLenum = unsigned int;
using GLbitfield = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLfloat = float;
using GLboolean = unsigned char;
using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLuint64 = unsigned long long;
using GLubyte = unsigned char;
struct GLsyncObject;
using GLsync = GLsyncObject *;

constexpr GLenum GL_TRIANGLES = 0x0004;
constexpr GLenum GL_TEXTURE_2D = 0x0DE1;
constexpr GLenum GL_TEXTURE_BINDING_2D = 0x8069;
constexpr GLenum GL_UNSIGNED_BYTE = 0x1401;
constexpr GLenum GL_FLOAT = 0x1406;
constexpr GLenum GL_RGBA = 0x1908;
constexpr GLint GL_RGBA8 = 0x8058;
constexpr GLint GL_NEAREST = 0x2600;
constexpr GLenum GL_TEXTURE_MAG_FILTER = 0x2800;
constexpr GLenum GL_TEXTURE_MIN_FILTER = 0x2801;
constexpr GLenum GL_SCISSOR_TEST = 0x0C11;
constexpr GLenum GL_DITHER = 0x0BD0;
constexpr GLenum GL_BLEND = 0x0BE2;
constexpr GLenum GL_DEPTH_TEST = 0x0B71;
constexpr GLenum GL_CULL_FACE = 0x0B44;
constexpr GLenum GL_ARRAY_BUFFER = 0x8892;
constexpr GLenum GL_STREAM_DRAW = 0x88E0;
constexpr GLenum GL_FRAMEBUFFER = 0x8D40;
constexpr GLenum GL_COLOR_ATTACHMENT0 = 0x8CE0;
constexpr GLenum GL_FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr GLenum GL_VERTEX_SHADER = 0x8B31;
constexpr GLenum GL_FRAGMENT_SHADER = 0x8B30;
constexpr GLenum GL_COMPILE_STATUS = 0x8B81;
constexpr GLenum GL_LINK_STATUS = 0x8B82;
constexpr GLenum GL_INFO_LOG_LENGTH = 0x8B84;
constexpr GLenum GL_SYNC_GPU_COMMANDS_COMPLETE = 0x9117;
constexpr GLbitfield GL_SYNC_FLUSH_COMMANDS_BIT = 0x00000001;
constexpr GLenum GL_TIMEOUT_EXPIRED = 0x911B;
constexpr GLenum GL_WAIT_FAILED = 0x911D;
constexpr GLint GL_RGBA8UI = 0x8D7C;
constexpr GLenum GL_RGBA_INTEGER = 0x8D99;
constexpr GLenum GL_DEPTH_COMPONENT = 0x1902;
constexpr GLenum GL_DEPTH_ATTACHMENT = 0x8D00;
constexpr GLenum GL_DEPTH_STENCIL_ATTACHMENT = 0x821A;
constexpr GLenum GL_DEPTH32F_STENCIL8 = 0x8CAD;
constexpr GLenum GL_DEPTH_STENCIL = 0x84F9;
constexpr GLenum GL_FLOAT_32_UNSIGNED_INT_24_8_REV = 0x8DAD;
constexpr GLenum GL_STENCIL_INDEX = 0x1901;
constexpr GLenum GL_STENCIL = 0x1802;
constexpr GLenum GL_STENCIL_TEST = 0x0B90;
constexpr GLenum GL_PACK_ALIGNMENT = 0x0D05;
constexpr GLenum GL_UNPACK_ALIGNMENT = 0x0CF5;
constexpr GLenum GL_KEEP = 0x1E00;
constexpr GLenum GL_REPLACE = 0x1E01;
constexpr GLint GL_DEPTH_COMPONENT32F = 0x8CAC;
constexpr GLenum GL_LESS = 0x0201;
constexpr GLenum GL_GREATER = 0x0204;
constexpr GLenum GL_GEQUAL = 0x0206;
constexpr GLenum GL_ALWAYS = 0x0207;
constexpr GLenum GL_NEVER = 0x0200;
constexpr GLenum GL_TEXTURE0 = 0x84C0;
constexpr GLenum GL_TEXTURE1 = 0x84C1;
constexpr GLenum GL_RENDERER = 0x1F01;
constexpr GLenum GL_VERSION = 0x1F02;
constexpr GLboolean GL_FALSE = 0;
constexpr GLboolean GL_TRUE = 1;

constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091;
constexpr int WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092;
constexpr int WGL_CONTEXT_FLAGS_ARB = 0x2094;
constexpr int WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126;
constexpr int WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x00000001;
constexpr int WGL_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB = 0x00000002;

using PFN_wglCreateContextAttribsARB = HGLRC(WINAPI *)(HDC, HGLRC, const int *);

using PFN_glEnable = void(WINAPI *)(GLenum);
using PFN_glDisable = void(WINAPI *)(GLenum);
using PFN_glViewport = void(WINAPI *)(GLint, GLint, GLsizei, GLsizei);
using PFN_glScissor = void(WINAPI *)(GLint, GLint, GLsizei, GLsizei);
using PFN_glReadPixels = void(WINAPI *)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
using PFN_glGetTexImage = void(WINAPI *)(GLenum, GLint, GLenum, GLenum, void *);
using PFN_glGetIntegerv = void(WINAPI *)(GLenum, GLint *);
using PFN_glPixelStorei = void(WINAPI *)(GLenum, GLint);
using PFN_glDrawArrays = void(WINAPI *)(GLenum, GLint, GLsizei);
using PFN_glColorMask = void(WINAPI *)(GLboolean, GLboolean, GLboolean, GLboolean);
using PFN_glFlush = void(WINAPI *)(void);
using PFN_glGenTextures = void(WINAPI *)(GLsizei, GLuint *);
using PFN_glDeleteTextures = void(WINAPI *)(GLsizei, const GLuint *);
using PFN_glBindTexture = void(WINAPI *)(GLenum, GLuint);
using PFN_glTexImage2D = void(WINAPI *)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
using PFN_glTexSubImage2D = void(WINAPI *)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
using PFN_glTexParameteri = void(WINAPI *)(GLenum, GLenum, GLint);
using PFN_glGenVertexArrays = void(WINAPI *)(GLsizei, GLuint *);
using PFN_glDeleteVertexArrays = void(WINAPI *)(GLsizei, const GLuint *);
using PFN_glBindVertexArray = void(WINAPI *)(GLuint);
using PFN_glGenBuffers = void(WINAPI *)(GLsizei, GLuint *);
using PFN_glDeleteBuffers = void(WINAPI *)(GLsizei, const GLuint *);
using PFN_glBindBuffer = void(WINAPI *)(GLenum, GLuint);
using PFN_glBufferData = void(WINAPI *)(GLenum, GLsizeiptr, const void *, GLenum);
using PFN_glBufferSubData = void(WINAPI *)(GLenum, GLsizeiptr, GLsizeiptr, const void *);
using PFN_glEnableVertexAttribArray = void(WINAPI *)(GLuint);
using PFN_glVertexAttribPointer = void(WINAPI *)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
using PFN_glCreateShader = GLuint(WINAPI *)(GLenum);
using PFN_glShaderSource = void(WINAPI *)(GLuint, GLsizei, const GLchar *const *, const GLint *);
using PFN_glCompileShader = void(WINAPI *)(GLuint);
using PFN_glGetShaderiv = void(WINAPI *)(GLuint, GLenum, GLint *);
using PFN_glGetShaderInfoLog = void(WINAPI *)(GLuint, GLsizei, GLsizei *, GLchar *);
using PFN_glDeleteShader = void(WINAPI *)(GLuint);
using PFN_glCreateProgram = GLuint(WINAPI *)(void);
using PFN_glAttachShader = void(WINAPI *)(GLuint, GLuint);
using PFN_glLinkProgram = void(WINAPI *)(GLuint);
using PFN_glGetProgramiv = void(WINAPI *)(GLuint, GLenum, GLint *);
using PFN_glGetProgramInfoLog = void(WINAPI *)(GLuint, GLsizei, GLsizei *, GLchar *);
using PFN_glDeleteProgram = void(WINAPI *)(GLuint);
using PFN_glUseProgram = void(WINAPI *)(GLuint);
using PFN_glGetUniformLocation = GLint(WINAPI *)(GLuint, const GLchar *);
using PFN_glUniform2f = void(WINAPI *)(GLint, GLfloat, GLfloat);
using PFN_glGenFramebuffers = void(WINAPI *)(GLsizei, GLuint *);
using PFN_glDeleteFramebuffers = void(WINAPI *)(GLsizei, const GLuint *);
using PFN_glBindFramebuffer = void(WINAPI *)(GLenum, GLuint);
using PFN_glFramebufferTexture2D = void(WINAPI *)(GLenum, GLenum, GLenum, GLuint, GLint);
using PFN_glCheckFramebufferStatus = GLenum(WINAPI *)(GLenum);
using PFN_glStencilFunc = void(WINAPI *)(GLenum, GLint, GLuint);
using PFN_glStencilOp = void(WINAPI *)(GLenum, GLenum, GLenum);
using PFN_glStencilMask = void(WINAPI *)(GLuint);
using PFN_glClearBufferiv = void(WINAPI *)(GLenum, GLint, const GLint *);
using PFN_glFenceSync = GLsync(WINAPI *)(GLenum, GLbitfield);
using PFN_glClientWaitSync = GLenum(WINAPI *)(GLsync, GLbitfield, GLuint64);
using PFN_glDeleteSync = void(WINAPI *)(GLsync);
using PFN_glDepthFunc = void(WINAPI *)(GLenum);
using PFN_glDepthMask = void(WINAPI *)(GLboolean);
using PFN_glActiveTexture = void(WINAPI *)(GLenum);
using PFN_glTextureBarrier = void(WINAPI *)(void);
using PFN_glCopyImageSubData = void(WINAPI *)(GLuint, GLenum, GLint, GLint, GLint, GLint, GLuint, GLenum, GLint, GLint,
                                               GLint, GLint, GLsizei, GLsizei, GLsizei);
using PFN_glGetString = const GLubyte *(WINAPI *)(GLenum);

// X-macro over every entry point the renderer calls.
#define GS_GL_PROCS(X)                                                                                                  \
    X(glEnable) X(glDisable) X(glViewport) X(glScissor) X(glReadPixels) X(glGetTexImage) X(glGetIntegerv)               \
    X(glDrawArrays) X(glColorMask) X(glFlush)                                                                           \
    X(glGenTextures) X(glDeleteTextures) X(glBindTexture) X(glTexImage2D) X(glTexSubImage2D) X(glTexParameteri)         \
    X(glGenVertexArrays) X(glDeleteVertexArrays) X(glBindVertexArray)                                                   \
    X(glGenBuffers) X(glDeleteBuffers) X(glBindBuffer) X(glBufferData) X(glBufferSubData)                                                  \
    X(glEnableVertexAttribArray) X(glVertexAttribPointer)                                                               \
    X(glCreateShader) X(glShaderSource) X(glCompileShader) X(glGetShaderiv) X(glGetShaderInfoLog) X(glDeleteShader)     \
    X(glCreateProgram) X(glAttachShader) X(glLinkProgram) X(glGetProgramiv) X(glGetProgramInfoLog)                      \
    X(glDeleteProgram) X(glUseProgram) X(glGetUniformLocation) X(glUniform2f)                                           \
    X(glGenFramebuffers) X(glDeleteFramebuffers) X(glBindFramebuffer) X(glFramebufferTexture2D)                         \
    X(glCheckFramebufferStatus) X(glFenceSync) X(glClientWaitSync) X(glDeleteSync) X(glDepthFunc) X(glDepthMask) X(glActiveTexture) X(glCopyImageSubData) \
    X(glStencilFunc) X(glStencilOp) X(glStencilMask) X(glClearBufferiv) X(glGetString) X(glPixelStorei)

#define GS_GL_DECLARE_PROC(name) PFN_##name name = nullptr;
struct GlApi
{
    GS_GL_PROCS(GS_GL_DECLARE_PROC)
    // Optional: ARB_texture_barrier. Blended draws need it; without it they stay on the CPU.
    PFN_glTextureBarrier glTextureBarrier = nullptr;
};
#undef GS_GL_DECLARE_PROC

// wglGetProcAddress only resolves GL 1.2+ entry points. GL 1.1 functions live in
// opengl32.dll itself, and wglGetProcAddress returns 0, 1, 2, 3 or -1 for some
// failures, so fall back to GetProcAddress in those cases.
static void *LoadGlProc(HMODULE module, const char *name)
{
    void *proc = reinterpret_cast<void *>(wglGetProcAddress(name));
    const auto bits = reinterpret_cast<uintptr_t>(proc);
    if (proc == nullptr || bits == 1u || bits == 2u || bits == 3u || bits == static_cast<uintptr_t>(-1))
        proc = reinterpret_cast<void *>(GetProcAddress(module, name));
    return proc;
}

static bool LoadGlApi(GlApi &api, HMODULE module, std::string &missing)
{
#define GS_GL_LOAD_PROC(name)                                                                  \
    if (!(api.name = reinterpret_cast<PFN_##name>(LoadGlProc(module, #name))))                 \
    {                                                                                          \
        missing = #name;                                                                       \
        return false;                                                                          \
    }
    GS_GL_PROCS(GS_GL_LOAD_PROC)
#undef GS_GL_LOAD_PROC
    api.glTextureBarrier = reinterpret_cast<PFN_glTextureBarrier>(LoadGlProc(module, "glTextureBarrier"));
    return true;
}

// Makes a GL context current on this thread for the guard's lifetime and then
// restores whatever was current before. Used only while creating contexts.
class GlCurrentGuard
{
public:
    GlCurrentGuard(HDC dc, HGLRC rc)
        : m_prevDc(wglGetCurrentDC()), m_prevRc(wglGetCurrentContext())
    {
        m_ok = rc != nullptr && wglMakeCurrent(dc, rc) != FALSE;
    }

    ~GlCurrentGuard()
    {
        if (m_prevRc != nullptr)
            wglMakeCurrent(m_prevDc, m_prevRc);
        else
            wglMakeCurrent(nullptr, nullptr);
    }

    GlCurrentGuard(const GlCurrentGuard &) = delete;
    GlCurrentGuard &operator=(const GlCurrentGuard &) = delete;

    bool ok() const { return m_ok; }

private:
    HDC m_prevDc;
    HGLRC m_prevRc;
    bool m_ok = false;
};

// Creates a hidden window with the host's pixel format and a GL 4.3 context that
// does not share objects with raylib's context. Nothing is shared: the GS
// context's GL names never leave the owner thread, and the presenter hands
// raylib CPU pixels. Sharing is also what NVIDIA's WGL rejects (ERROR_INVALID_OPERATION)
// when the host context is current on another thread, which is the case here.
// Several attribute sets are tried in order; `variant` names the one that worked.
// The context is not made current.
static bool CreateGsWindowContext(HDC hostDc, HWND &window, HDC &dc, HGLRC &rc, std::string &variant, std::string &reason)
{
    const wchar_t *className = L"PS2XGlHiddenWindow";
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = className;
    RegisterClassW(&windowClass); // Fails harmlessly when the class already exists.
    window = CreateWindowExW(0, className, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (window == nullptr)
    {
        reason = "CreateWindowExW failed, error " + std::to_string(GetLastError());
        return false;
    }
    dc = GetDC(window);

    // The pixel format is copied from the host so the window matches raylib's format.
    const int pixelFormat = GetPixelFormat(hostDc);
    PIXELFORMATDESCRIPTOR pfd{};
    if (pixelFormat == 0 || DescribePixelFormat(hostDc, pixelFormat, sizeof(pfd), &pfd) == 0 ||
        !SetPixelFormat(dc, pixelFormat, &pfd))
    {
        reason = "could not copy the host pixel format, error " + std::to_string(GetLastError());
        return false;
    }

    // wglCreateContextAttribsARB is only reachable through wglGetProcAddress on a
    // current context, so bootstrap it from a legacy context first.
    HGLRC bootstrap = wglCreateContext(dc);
    if (bootstrap == nullptr)
    {
        reason = "wglCreateContext failed, error " + std::to_string(GetLastError());
        return false;
    }
    PFN_wglCreateContextAttribsARB createAttribs = nullptr;
    {
        GlCurrentGuard guard(dc, bootstrap);
        if (guard.ok())
            createAttribs = reinterpret_cast<PFN_wglCreateContextAttribsARB>(wglGetProcAddress("wglCreateContextAttribsARB"));
    }
    wglDeleteContext(bootstrap);
    if (createAttribs == nullptr)
    {
        reason = "wglCreateContextAttribsARB is not available";
        return false;
    }

    // Tried in order. The first is the target; the others only run if the driver refuses it.
    struct ContextAttempt
    {
        const char *name;
        const char *attribs;
        bool sendProfile;
        int profileBit;
    };
    static const ContextAttempt kAttempts[] = {
        {"4.3 core", "version=4.3 profile=core flags=0", true, WGL_CONTEXT_CORE_PROFILE_BIT_ARB},
        {"4.3 driver default", "version=4.3 profile=default flags=0", false, 0},
        {"4.3 compatibility", "version=4.3 profile=compatibility flags=0", true, WGL_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB},
    };
    auto hex32 = [](DWORD value) {
        std::ostringstream text;
        text << "0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << value;
        return text.str();
    };
    for (const ContextAttempt &attempt : kAttempts)
    {
        int attribs[9] = {};
        int n = 0;
        attribs[n++] = WGL_CONTEXT_MAJOR_VERSION_ARB;
        attribs[n++] = 4;
        attribs[n++] = WGL_CONTEXT_MINOR_VERSION_ARB;
        attribs[n++] = 3;
        if (attempt.sendProfile)
        {
            attribs[n++] = WGL_CONTEXT_PROFILE_MASK_ARB;
            attribs[n++] = attempt.profileBit;
        }
        attribs[n++] = WGL_CONTEXT_FLAGS_ARB;
        attribs[n++] = 0;
        attribs[n] = 0;

        SetLastError(0);
        rc = createAttribs(dc, nullptr, attribs);
        if (rc != nullptr)
        {
            variant = attempt.name;
            return true;
        }
        const DWORD error = GetLastError();
        std::cout << "[GS-GL] context attempt failed (" << attempt.name << ": " << attempt.attribs
                  << "): wglCreateContextAttribsARB error " << hex32(error) << std::endl;
        reason = std::string("wglCreateContextAttribsARB failed for every attribute set; last (") + attempt.name +
                 ") error " + hex32(error);
    }
    return false;
}

// Shader: positions are PS2 pixel units; the uniform maps them to clip space for
// the bound target, so window pixel (x, y) is PS2 pixel (x, y) with no flip.
static const char *const kVertexSource = R"(#version 430 core
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec4 aColor;
uniform vec2 uInvTargetSize;
out vec4 vColor;
void main()
{
    gl_Position = vec4(aPosition * uInvTargetSize - vec2(1.0), 0.0, 1.0);
    vColor = aColor;
}
)";
static const char *const kFragmentSource = R"(#version 430 core
in vec4 vColor;
out vec4 fragColor;
void main()
{
    fragColor = vColor;
}
)";

// Textured draws carry their whole primitive in flat attributes, so every vertex
// of a triangle or sprite sees the same values and the fragment shader can compute
// the CPU backend's per-pixel maths exactly. Attribute 0 is the position; attributes
// 1..14 are vec4 records laid out by FillTexState() and the Build*Attribs helpers.
static const char *const kTexVertexSource = R"(#version 430 core
layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec4 aP0;
layout(location = 2) in vec4 aP1;
layout(location = 3) in vec4 aC0;
layout(location = 4) in vec4 aC1;
layout(location = 5) in vec4 aC2;
layout(location = 6) in vec4 aUV;
layout(location = 7) in vec4 aUV2;
layout(location = 8) in vec4 aMode;
layout(location = 9) in vec4 aSize;
layout(location = 10) in vec4 aWrap;
layout(location = 11) in vec4 aWrap2;
layout(location = 12) in vec4 aAlpha;
layout(location = 13) in vec4 aZ;
layout(location = 14) in vec4 aF;
layout(location = 15) in vec4 aQ;
uniform vec2 uInvTargetSize;
flat out vec4 vP0;
flat out vec4 vP1;
flat out vec4 vC0;
flat out vec4 vC1;
flat out vec4 vC2;
flat out vec4 vUV;
flat out vec4 vUV2;
flat out vec4 vMode;
flat out vec4 vSize;
flat out vec4 vWrap;
flat out vec4 vWrap2;
flat out vec4 vAlpha;
flat out vec4 vZ;
flat out vec4 vF;
flat out vec4 vQ;
void main()
{
    gl_Position = vec4(aPosition * uInvTargetSize - vec2(1.0), 0.0, 1.0);
    vP0 = aP0;
    vP1 = aP1;
    vC0 = aC0;
    vC1 = aC1;
    vC2 = aC2;
    vUV = aUV;
    vUV2 = aUV2;
    vMode = aMode;
    vSize = aSize;
    vWrap = aWrap;
    vWrap2 = aWrap2;
    vAlpha = aAlpha;
    vZ = aZ;
    vF = aF;
    vQ = aQ;
}
)";

// Intermediates that the CPU computes in float are marked precise so the compiler
// keeps the CPU's operation order and does not fuse multiply-adds.
static const char *const kTexFragmentSource = R"(#version 430 core
layout(binding = 0) uniform usampler2D uTexture;
layout(binding = 1) uniform sampler2D uDest;
flat in vec4 vP0;
flat in vec4 vP1;
flat in vec4 vC0;
flat in vec4 vC1;
flat in vec4 vC2;
flat in vec4 vUV;
flat in vec4 vUV2;
flat in vec4 vMode;
flat in vec4 vSize;
flat in vec4 vWrap;
flat in vec4 vWrap2;
flat in vec4 vAlpha;
flat in vec4 vZ;
flat in vec4 vF;
flat in vec4 vQ;
out vec4 fragColor;

// Mirrors wrapTextureCoordinate() in gs_cpu_backend.cpp.
int WrapCoord(int c, int size, int mode, int lo, int hi)
{
    if (mode == 0)
        return c & (size - 1);
    if (mode == 1)
        return clamp(c, 0, size - 1);
    if (mode == 2)
        return min(max(c, lo), hi);
    return (c & lo) | hi;
}

// Mirrors samplePoint() in SampleTexture(): the texel at an integer coordinate after wrapping.
ivec4 FetchTexel(int u, int v)
{
    const int texW = int(vSize.x);
    const int texH = int(vSize.y);
    const int wu = WrapCoord(u, texW, int(vWrap.x), int(vWrap.z), int(vWrap.w));
    const int wv = WrapCoord(v, texH, int(vWrap.y), int(vWrap2.x), int(vWrap2.y));
    return ivec4(texelFetch(uTexture, ivec2(wu, wv), 0));
}

// Mirrors fastFloorToInt() in gs_cpu_backend.cpp.
int FastFloor(float value)
{
    const int truncated = int(value);
    return truncated - (value < float(truncated) ? 1 : 0);
}

// Mirrors SampleTexture() for FST coordinates; fu and fv are in texel units.
ivec4 SampleTexel(float fu, float fv)
{
    if (vSize.z == 0.0)
        return FetchTexel(int(fu), int(fv));
    precise float su = fu - 0.5;
    precise float sv = fv - 0.5;
    const int u0 = FastFloor(su);
    const int v0 = FastFloor(sv);
    precise float fx = (su - float(u0)) * 256.0 + 0.5;
    precise float fy = (sv - float(v0)) * 256.0 + 0.5;
    const int wx = clamp(int(fx), 0, 256);
    const int wy = clamp(int(fy), 0, 256);
    const ivec4 c00 = FetchTexel(u0, v0);
    const ivec4 c10 = FetchTexel(u0 + 1, v0);
    const ivec4 c01 = FetchTexel(u0, v0 + 1);
    const ivec4 c11 = FetchTexel(u0 + 1, v0 + 1);
    const int w00 = (256 - wx) * (256 - wy);
    const int w10 = wx * (256 - wy);
    const int w01 = (256 - wx) * wy;
    const int w11 = wx * wy;
    // Mirrors bilinearRgba(): the weights sum to 65536, hence the rounded shift.
    return (c00 * w00 + c10 * w10 + c01 * w01 + c11 * w11 + 32768) >> 16;
}

// Mirrors combineTexture() in gs_cpu_backend.cpp. Colours are integers 0..255.
ivec4 CombineTexture(ivec4 shade, ivec4 tex, int tfx, bool hasAlpha)
{
    ivec4 out4 = ivec4(tex.r, tex.g, tex.b, hasAlpha ? tex.a : shade.a);
    if (tfx == 0)
    {
        out4.r = clamp((tex.r * shade.r) >> 7, 0, 255);
        out4.g = clamp((tex.g * shade.g) >> 7, 0, 255);
        out4.b = clamp((tex.b * shade.b) >> 7, 0, 255);
        out4.a = hasAlpha ? clamp((tex.a * shade.a) >> 7, 0, 255) : shade.a;
    }
    else if (tfx == 2 || tfx == 3)
    {
        out4.r = clamp(((tex.r * shade.r) >> 7) + shade.a, 0, 255);
        out4.g = clamp(((tex.g * shade.g) >> 7) + shade.a, 0, 255);
        out4.b = clamp(((tex.b * shade.b) >> 7) + shade.a, 0, 255);
        if (tfx == 2)
            out4.a = hasAlpha ? clamp(tex.a + shade.a, 0, 255) : shade.a;
        else
            out4.a = hasAlpha ? tex.a : shade.a;
    }
    return out4;
}

// Mirrors pickRGB() in WritePixel(): selector 0 is the source, 1 the destination, else 0.
int BlendSelect(int sel, int cs, int cd)
{
    if (sel == 0)
        return cs;
    if (sel == 1)
        return cd;
    return 0;
}

// Mirrors the ABE branch of WritePixel(): ((A - B) * C >> 7) + D, clamped to 0..255.
int BlendChannel(int asel, int bsel, int dsel, int c, int cs, int cd)
{
    return clamp(((BlendSelect(asel, cs, cd) - BlendSelect(bsel, cs, cd)) * c >> 7) + BlendSelect(dsel, cs, cd), 0, 255);
}

void main()
{
    const int x = int(floor(gl_FragCoord.x));
    const int y = int(floor(gl_FragCoord.y));
    ivec4 shade;
    float fu;
    float fv;
    int zi;
    int fogv;
    if (vMode.x == 0.0)
    {
        // Sprite: DrawSprite() computes coordinates linearly from the left/top edge.
        precise float tu = vP1.x + (float(x) - vP0.x) * vP0.z;
        precise float tv = vP1.y + (float(y) - vP0.y) * vP0.w;
        fu = float(clamp(int(tu * 16.0 + 0.5), 0, 65535)) / 16.0;
        fv = float(clamp(int(tv * 16.0 + 0.5), 0, 65535)) / 16.0;
        shade = ivec4(vC0);
        // Sprite Z and fog are the second vertex's values, as in DrawSprite().
        zi = int(vZ.x);
        fogv = int(vF.x);
    }
    else
    {
        // Triangle: DrawTriangle() takes barycentric weights from double edge functions.
        const double dx0 = double(vP0.x);
        const double dy0 = double(vP0.y);
        const double dx1 = double(vP0.z);
        const double dy1 = double(vP0.w);
        const double dx2 = double(vP1.x);
        const double dy2 = double(vP1.y);
        const double dw = double(vP1.w);
        const double eA0 = (dy1 - dy2) * dw;
        const double eB0 = (dx2 - dx1) * dw;
        const double eA1 = (dy2 - dy0) * dw;
        const double eB1 = (dx0 - dx2) * dw;
        const double dpx = double(x) + 0.5;
        const double dpy = double(y) + 0.5;
        const double e0 = eA0 * (dpx - dx2) + eB0 * (dpy - dy2);
        const double e1 = eA1 * (dpx - dx2) + eB1 * (dpy - dy2);
        const float invAbsDenom = vP1.z;
        precise float w0 = float(e0) * invAbsDenom;
        precise float w1 = float(e1) * invAbsDenom;
        precise float w2 = 1.0 - w0 - w1;
        if (vMode.y != 0.0)
        {
            // precise: a fused multiply-add would round differently from DrawTriangle().
            precise float sr = vC0.r * w0 + vC1.r * w1 + vC2.r * w2;
            precise float sg = vC0.g * w0 + vC1.g * w1 + vC2.g * w2;
            precise float sb = vC0.b * w0 + vC1.b * w1 + vC2.b * w2;
            precise float sa = vC0.a * w0 + vC1.a * w1 + vC2.a * w2;
            shade.r = clamp(int(sr), 0, 255);
            shade.g = clamp(int(sg), 0, 255);
            shade.b = clamp(int(sb), 0, 255);
            shade.a = clamp(int(sa), 0, 255);
        }
        else
        {
            shade = ivec4(vC2);
        }
        // Z is interpolated in double and rounded the way WritePixel's caller does.
        precise double zd = double(vZ.x) * double(w0) + double(vZ.y) * double(w1) + double(vZ.z) * double(w2);
        zi = int(zd + 0.5lf);
        // Fog is interpolated in float and clamped, as in DrawTriangle().
        precise float fogD = vF.x * w0 + vF.y * w1 + vF.z * w2;
        fogv = clamp(int(fogD), 0, 255);
        precise float iuF = vUV.x * w0 + vUV.z * w1 + vUV2.x * w2;
        precise float ivF = vUV.y * w0 + vUV.w * w1 + vUV2.y * w2;
        if (vQ.w != 0.0)
        {
            // STQ: S, T and Q are interpolated linearly, then divided per pixel as
            // SampleTexture() does (fabsQ(), then s * invQ * size).
            precise float iq = vQ.x * w0 + vQ.y * w1 + vQ.z * w2;
            precise float qd = abs(iq) > 1.0e-8 ? iq : 1.0;
            // GPU division may be off by an ULP: one fma Newton step makes 1/qd correctly rounded,
            // matching the CPU's IEEE division.
            precise float invQ = 1.0 / qd;
            precise float rem = fma(-qd, invQ, 1.0);
            invQ = fma(invQ, rem, invQ);
            precise float suF = iuF * invQ;
            precise float tvF = ivF * invQ;
            fu = suF * vSize.x;
            fv = tvF * vSize.y;
        }
        else
        {
            fu = float(int(iuF) & 0xFFFF) / 16.0;
            fv = float(int(ivF) & 0xFFFF) / 16.0;
        }
    }

    ivec4 color = shade;
    if (vSize.w != 0.0)
        color = CombineTexture(shade, SampleTexel(fu, fv), int(vMode.z), vMode.w != 0.0);

    if (vAlpha.x != 0.0)
    {
        // Mirrors passesAlphaTest(). AFAIL 1 still writes the colour, while 0 and 2
        // write nothing here (ZMSK is required on this path). RGB_ONLY is handled below.
        const int atst = int(vAlpha.y);
        const int aref = int(vAlpha.z);
        bool pass = true;
        if (atst == 0)
            pass = false;
        else if (atst == 2)
            pass = color.a < aref;
        else if (atst == 3)
            pass = color.a <= aref;
        else if (atst == 4)
            pass = color.a == aref;
        else if (atst == 5)
            pass = color.a >= aref;
        else if (atst == 6)
            pass = color.a > aref;
        else if (atst == 7)
            pass = color.a != aref;
        // AFAIL 3 (RGB_ONLY) reaches this shader only for untextured draws whose uniform alpha fails; the colour
        // mask (alpha not written) and the policy (no Z write) carry the rest, so the colour is not discarded.
        if (!pass && int(vAlpha.w) != 1 && int(vAlpha.w) != 3)
            discard;
    }

    const int a = color.a;
    int r = color.r;
    int g = color.g;
    int b = color.b;
    // Fog mirrors applyFog() in WritePixel(): uint8 wrap, and alpha is untouched.
    if (vF.w != 0.0)
    {
        const int inv = 255 - fogv;
        const int fr = int(vWrap2.z);
        const int fgc = int(vWrap2.w);
        const int fbc = int(vUV2.z);
        r = (((fogv * r) >> 8) + ((inv * fr) >> 8)) & 0xFF;
        g = (((fogv * g) >> 8) + ((inv * fgc) >> 8)) & 0xFF;
        b = (((fogv * b) >> 8) + ((inv * fbc) >> 8)) & 0xFF;
    }

    // The ABE branch of WritePixel(). vZ.w packs: bit 0 ABE, bit 1 PABE, bits 2..9 the
    // ALPHA selectors (A, B, C, D), bits 10..17 FIX.
    int outR = r;
    int outG = g;
    int outB = b;
    const int bp = int(vZ.w);
    if ((bp & 1) != 0)
    {
        const bool pabe = ((bp >> 1) & 1) != 0;
        // PABE keeps the source colour where the source alpha MSB is clear.
        if (!(pabe && (a & 0x80) == 0))
        {
            const int sel = (bp >> 2) & 0xFF;
            const int fix = (bp >> 10) & 0xFF;
            const int asel = sel & 3;
            const int bsel = (sel >> 2) & 3;
            const int csel = (sel >> 4) & 3;
            const int dsel = (sel >> 6) & 3;
            // The destination is the frame texel itself, read after the barrier in FlushPending.
            const vec4 dv = texelFetch(uDest, ivec2(gl_FragCoord.xy), 0);
            const ivec4 dst = ivec4(dv * 255.0 + 0.5);
            const int cAlpha = csel == 0 ? a : (csel == 1 ? dst.a : fix);
            outR = BlendChannel(asel, bsel, dsel, cAlpha, r, dst.r);
            outG = BlendChannel(asel, bsel, dsel, cAlpha, g, dst.g);
            outB = BlendChannel(asel, bsel, dsel, cAlpha, b, dst.b);
        }
    }

    // WritePixel() stores Z as a 24-bit integer; the depth mirror holds it exactly.
    gl_FragDepth = float(zi) / 16777216.0;
    fragColor = vec4(ivec4(outR, outG, outB, a)) / 255.0;
}
)";

static bool CompileShader(GlApi &api, GLenum type, const char *source, GLuint &shader, std::string &reason)
{
    shader = api.glCreateShader(type);
    api.glShaderSource(shader, 1, &source, nullptr);
    api.glCompileShader(shader);
    GLint status = 0;
    api.glGetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (status == 0)
    {
        GLint length = 0;
        api.glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
        api.glGetShaderInfoLog(shader, length, nullptr, log.data());
        reason = "shader compile failed: " + log;
        api.glDeleteShader(shader);
        shader = 0;
        return false;
    }
    return true;
}

// Vertices are stored interleaved as x, y (PS2 pixel units) then r, g, b, a in [0, 1].
constexpr size_t kFloatsPerVertex = 6;
// Flush before the pending vertex buffer grows without bound.
constexpr size_t kMaxPendingFloats = size_t(1) << 22;
// Owner draws are batched and published at most every kMaxPendingDraws draws.
constexpr size_t kMaxPendingDraws = 512;
// Target height is capped by the GS VRAM rows a single frame can address.
constexpr uint32_t kMaxTargetRows = 1024u;
constexpr uint32_t kVramPageBytes = 8192u;
constexpr uint32_t kPageRows = 32u;
// PS2X_GS_GL_LAZY_ROWS=0 restores the eager upload of every stale row when a target is activated.
// Read once at startup.
const bool g_lazyRowsOn = [] {
    const char *value = std::getenv("PS2X_GS_GL_LAZY_ROWS");
    return !(value != nullptr && std::strcmp(value, "0") == 0);
}();
// PS2X_GS_GL_LAZY_Z=0 restores the eager Z readback at every target switch. Otherwise the leaving
// target keeps its GPU depth pending until a VRAM Z reader or writer needs those pages (FlushParkedDepth).
const bool g_lazyZOn = [] {
    const char *value = std::getenv("PS2X_GS_GL_LAZY_Z");
    return !(value != nullptr && std::strcmp(value, "0") == 0);
}();
// PS2X_GS_GL_LAZY_SWITCH=0 restores the eager colour readback at every target switch. Otherwise the leaving
// target's drawn rows stay on the GPU as parked rows until a VRAM reader or writer needs their pages (see FlushParkedDepth).
const bool g_lazySwitchOn = [] {
    const char *value = std::getenv("PS2X_GS_GL_LAZY_SWITCH");
    return !(value != nullptr && std::strcmp(value, "0") == 0);
}();
// Frames whose pages are all resident keep their textures; the rest are evicted.
constexpr size_t kMaxTargets = 4;
// The top-left fill rule decides pixel-centre ties on an edge, and CPU sprites
// place their edges exactly on integer coordinates. Pulling the edges in by a
// sixteenth of a pixel moves them off every pixel centre, so the rule never decides a sprite edge.
constexpr float kSpriteEdgeBias = 1.0f / 32.0f;

// Page size in pixels of a psm (PixelStorageTraits::PageExtent). The 8/4-bit high parts
// (T8H, T4HL, T4HH) are stored in 32-bit pages.
static void PsmPageSize(uint8_t psm, uint32_t &pageW, uint32_t &pageH)
{
    pageW = 64u;
    pageH = kPageRows;
    switch (psm)
    {
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
    case GS_PSM_Z16:
    case GS_PSM_Z16S:
        pageH = 64u;
        break;
    case GS_PSM_T8:
        pageW = 128u;
        pageH = 64u;
        break;
    case GS_PSM_T4:
        pageW = 128u;
        pageH = 128u;
        break;
    default:
        break;
    }
}

// Pages across one page row of a buffer with pitch bw (64-pixel units). Integer math as in
// PixelStorageTraits::PageId, clamped to 1 so that a narrow pitch stays conservative.
static uint32_t PagesAcross(uint32_t bw, uint32_t pageW)
{
    return std::max<uint32_t>(std::max<uint32_t>(bw, 1u) * 64u / pageW, 1u);
}

// Page span of a frame rectangle in rows [y0, y1], laid out with bw pages per page row in
// the psm's own page height. Rows are contiguous page ranges [lo, hi).
static void PageSpan(uint32_t base, uint32_t bw, uint8_t psm, int32_t y0, int32_t y1, uint32_t &lo, uint32_t &hi)
{
    uint32_t pageW = 0;
    uint32_t pageH = 0;
    PsmPageSize(psm, pageW, pageH);
    const uint32_t across = PagesAcross(bw, pageW);
    const uint32_t page0 = base >> 5u;
    lo = page0 + (static_cast<uint32_t>(y0) / pageH) * across;
    hi = page0 + (static_cast<uint32_t>(y1) / pageH + 1u) * across;
}

// Pages touched by the 'pages' pages of 32 blocks that start at block 'block'. The start
// need not be page-aligned (TBP0 is in blocks), so the last block can sit in the next page.
static void BlockPages(uint64_t block, uint64_t pages, uint32_t &lo, uint32_t &hi)
{
    lo = static_cast<uint32_t>(block >> 5u);
    hi = static_cast<uint32_t>(((block + pages * 32u - 1u) >> 5u) + 1u);
}

// PS2X_GS_GL_MMDBG=1: a ring of recent GS operations (draws, transfers, CLUT loads, readbacks,
// uploads), dumped with a shadow mismatch. Each entry keeps the VRAM pages it touched. Off by
// default: a disabled run pays one bool test per operation.
struct MmDbgEntry
{
    uint64_t seq = 0;
    bool framed = false; // frame pages: bw pages per page row of psm, rows y0..y1 of base
    uint32_t lo = 0;     // page span [lo, hi) for entries that are not framed
    uint32_t hi = 0;
    uint32_t base = 0;
    uint32_t bw = 0;
    uint8_t psm = 0;
    int32_t y0 = 0;
    int32_t y1 = -1;
    std::string text;
};
constexpr size_t kMmDbgRing = 4096;
static MmDbgEntry g_mmDbgRing[kMmDbgRing];
static uint64_t g_mmDbgSeq = 0;
static std::mutex g_mmDbgMutex;
// Seq of the last op at a shadow compare that matched, and whether a mismatch run is open.
static uint64_t g_mmDbgCleanSeq = 0;
static bool g_mmDbgInEpisode = false;
static int g_mmDbgEpisodes = 0;

static bool MmDbgOn()
{
    static const bool on = [] {
        const char *env = std::getenv("PS2X_GS_GL_MMDBG");
        return env != nullptr && std::strcmp(env, "1") == 0;
    }();
    return on;
}

static void MmDbgPush(MmDbgEntry e)
{
    std::lock_guard<std::mutex> lock(g_mmDbgMutex);
    e.seq = ++g_mmDbgSeq;
    g_mmDbgRing[(e.seq - 1u) % kMmDbgRing] = std::move(e);
}

// VRAM page count (4 MiB of 8 KiB pages). Textures index pages the same way frames do.
constexpr uint32_t kVramPageCount = 512u;
// Texture cache capacity; the least recently used entry is evicted first.
constexpr size_t kMaxTextures = 128;
// Textured vertices: a position plus twelve vec4 attribute records (see kTexVertexSource).
constexpr size_t kTexFloatsPerVertex = 2 + 15 * 4;
constexpr size_t kTexRingVertices = size_t(1) << 16;

// Everything that the decoded RGBA8 texels depend on. Wrap modes, filtering and TFX/TCC
// are per-draw shader inputs and are not part of the key.
struct TextureKey
{
    uint32_t tbp0 = 0;
    uint32_t clutGen = 0;
    uint16_t width = 0;
    uint16_t height = 0;
    uint8_t psm = 0;
    uint8_t tbw = 0;
    uint8_t cpsm = 0;
    uint8_t csm = 0;
    uint8_t csa = 0;
    uint8_t ta0 = 0;
    uint8_t ta1 = 0;
    bool aem = false;

    bool operator==(const TextureKey &o) const
    {
        return tbp0 == o.tbp0 && clutGen == o.clutGen && width == o.width && height == o.height && psm == o.psm &&
               tbw == o.tbw && cpsm == o.cpsm && csm == o.csm && csa == o.csa && ta0 == o.ta0 && ta1 == o.ta1 &&
               aem == o.aem;
    }
};

// Conservative page span [lo, hi) of a texture, from its psm's page layout: texRows page
// rows of pagesAcross pages each. A span that runs past VRAM wraps, and is reported as the
// whole of VRAM so that any write invalidates it.
static void TexturePageSpan(const TextureKey &key, uint32_t &lo, uint32_t &hi)
{
    uint32_t pageW = 0;
    uint32_t pageH = 0;
    PsmPageSize(key.psm, pageW, pageH);
    const uint32_t across = std::max<uint32_t>(PagesAcross(key.tbw, pageW), (key.width + pageW - 1u) / pageW);
    const uint64_t texRows = std::max<uint64_t>((uint64_t(key.height) + pageH - 1u) / pageH, 1u);
    BlockPages(key.tbp0, texRows * across, lo, hi);
    if (hi > kVramPageCount)
    {
        lo = 0;
        hi = kVramPageCount;
    }
}

static bool IsFourBitIndexedPsm(uint8_t psm)
{
    return psm == GS_PSM_T4 || psm == GS_PSM_T4HL || psm == GS_PSM_T4HH;
}

static bool IsEightBitIndexedPsm(uint8_t psm)
{
    return psm == GS_PSM_T8 || psm == GS_PSM_T8H;
}

// True when GSCpuBackend::LoadClut reads CLUT pixels for this call. It applies the same early
// returns as the CPU backend (indexed psm, CLD, CLUT psm, and the CLD 4/5 latch) without
// changing the latch. Other calls read nothing, so they need no VRAM resolve.
static bool ClutCallReads(const GSTex0Reg &tex0, const std::array<uint32_t, 2> &latch)
{
    if (!IsFourBitIndexedPsm(tex0.psm) && !IsEightBitIndexedPsm(tex0.psm))
        return false;
    if (tex0.cpsm != GS_PSM_CT16 && tex0.cpsm != GS_PSM_CT16S && tex0.cpsm != GS_PSM_CT32 && tex0.cpsm != GS_PSM_CT24)
        return false;
    switch (tex0.cld)
    {
    case 0u:
    case 6u:
    case 7u:
        return false;
    case 4u:
        return latch[0] != tex0.cbp;
    case 5u:
        return latch[1] != tex0.cbp;
    default:
        return true;
    }
}

// Mirrors swizzleClutIndexCSM1() in gs_cpu_backend.cpp.
static uint32_t SwizzleClutIndexCsm1(uint32_t index)
{
    return (index & ~0x18u) | ((index & 0x08u) << 1u) | ((index & 0x10u) >> 1u);
}

// Mirrors Rgba5551ToRgba8888() in gs_cpu_backend.cpp.
static uint32_t MirrorRgba5551ToRgba8888(uint16_t c)
{
    const uint32_t r = (static_cast<uint32_t>(c) & 0x1Fu) << 3u;
    const uint32_t g = ((static_cast<uint32_t>(c) >> 5u) & 0x1Fu) << 3u;
    const uint32_t b = ((static_cast<uint32_t>(c) >> 10u) & 0x1Fu) << 3u;
    const uint32_t a = ((static_cast<uint32_t>(c) >> 15u) & 0x01u) << 7u;
    return r | (g << 8u) | (b << 16u) | (a << 24u);
}

// Mirrors applyTexa() in gs_cpu_backend.cpp.
static uint32_t MirrorApplyTexa(const GSTexaReg &texa, uint8_t psm, uint32_t texel)
{
    if (psm == GS_PSM_CT32)
        return texel;

    const uint8_t r = static_cast<uint8_t>(texel & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((texel >> 8) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((texel >> 16) & 0xFFu);
    const bool rgbZero = r == 0u && g == 0u && b == 0u;
    uint8_t a = static_cast<uint8_t>((texel >> 24) & 0xFFu);

    switch (psm)
    {
    case GS_PSM_CT24:
        a = (texa.aem && rgbZero) ? 0u : texa.ta0;
        break;
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
        if ((a & 0x80u) != 0u)
            a = texa.ta1;
        else
            a = (texa.aem && rgbZero) ? 0u : texa.ta0;
        break;
    default:
        break;
    }

    return (texel & 0x00FFFFFFu) | (static_cast<uint32_t>(a) << 24);
}

// Mirrors LookupCLUT() in gs_cpu_backend.cpp, reading the CLUT mirror instead of m_clut.
static uint32_t MirrorLookupClut(const GSTexaReg &texa,
                                 uint8_t index,
                                 uint8_t cpsm,
                                 uint8_t csm,
                                 uint8_t csa,
                                 uint8_t sourcePsm,
                                 const std::array<uint16_t, 512> &clut)
{
    const bool sixteenBit = cpsm == GS_PSM_CT16 || cpsm == GS_PSM_CT16S;
    const uint32_t csaMask = sixteenBit ? 0x1Fu : 0x0Fu;
    const uint32_t clutBase = (static_cast<uint32_t>(csa) & csaMask) << 4u;
    const uint32_t sourceIndex = IsFourBitIndexedPsm(sourcePsm) ? (static_cast<uint32_t>(index) & 0x0Fu)
                                                                : static_cast<uint32_t>(index);

    uint32_t clutIndex = (clutBase + sourceIndex) & (sixteenBit ? 0x1FFu : 0x0FFu);
    if (!sixteenBit && csm == 0u && IsEightBitIndexedPsm(sourcePsm))
    {
        const uint32_t block = std::min((sourceIndex & 0xF0u) + clutBase, 240u);
        clutIndex = block + (sourceIndex & 0x0Fu);
    }

    switch (cpsm)
    {
    case GS_PSM_CT32:
    {
        const uint32_t raw = static_cast<uint32_t>(clut[clutIndex]) | (static_cast<uint32_t>(clut[clutIndex + 256u]) << 16u);
        return MirrorApplyTexa(texa, cpsm, raw);
    }
    case GS_PSM_CT24:
    {
        const uint32_t raw = static_cast<uint32_t>(clut[clutIndex]) | (static_cast<uint32_t>(clut[clutIndex + 256u]) << 16u);
        return MirrorApplyTexa(texa, cpsm, raw & 0x00FFFFFFu);
    }
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
        return MirrorApplyTexa(texa, cpsm, MirrorRgba5551ToRgba8888(clut[clutIndex]));
    default:
        break;
    }
    return 0xFFFF00FFu;
}

// Reference decode: one GSMem::ReadTexture call and one palette lookup per texel. Kept as the
// oracle for PS2X_GS_GL_DECODE_CHECK; DecodeTexture must produce the same bytes.
static void DecodeTextureReference(GSMem::TexturePageCache &cache,
                          const uint8_t *vram,
                          const TextureKey &key,
                          const GSTexaReg &texa,
                          const std::array<uint16_t, 512> &clut,
                          std::vector<uint8_t> &out)
{
    const uint32_t width = key.width;
    const uint32_t height = key.height;
    out.resize(static_cast<size_t>(width) * height * 4u);
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            const uint32_t raw = GSMem::ReadTexture(cache, vram, key.psm, key.tbp0, key.tbw, x, y);
            uint32_t texel = 0xFFFF00FFu;
            switch (key.psm)
            {
            case GS_PSM_CT32:
            case GS_PSM_Z32:
            case GS_PSM_CT24:
            case GS_PSM_Z24:
                texel = MirrorApplyTexa(texa, key.psm, raw);
                break;
            case GS_PSM_CT16:
            case GS_PSM_CT16S:
            case GS_PSM_Z16:
            case GS_PSM_Z16S:
                texel = MirrorApplyTexa(texa, key.psm, MirrorRgba5551ToRgba8888(static_cast<uint16_t>(raw)));
                break;
            case GS_PSM_T8:
            case GS_PSM_T8H:
            case GS_PSM_T4:
            case GS_PSM_T4HL:
            case GS_PSM_T4HH:
                texel = MirrorLookupClut(texa, static_cast<uint8_t>(raw), key.cpsm, key.csm, key.csa, key.psm, clut);
                break;
            default:
                break;
            }
            uint8_t *dst = &out[(static_cast<size_t>(y) * width + x) * 4u];
            dst[0] = static_cast<uint8_t>(texel & 0xFFu);
            dst[1] = static_cast<uint8_t>((texel >> 8) & 0xFFu);
            dst[2] = static_cast<uint8_t>((texel >> 16) & 0xFFu);
            dst[3] = static_cast<uint8_t>((texel >> 24) & 0xFFu);
        }
    }
}

// PS2X_GS_GL_DECODE_CHECK=1 decodes each texture a second time with DecodeTextureReference and
// counts the texels that differ. Read once at startup.
const bool g_decodeCheckOn = [] {
    const char *value = std::getenv("PS2X_GS_GL_DECODE_CHECK");
    return value != nullptr && std::strcmp(value, "1") == 0;
}();
uint64_t g_decodeChecks = 0;
uint64_t g_decodeMismatchTextures = 0;
uint64_t g_decodeMismatchTexels = 0;

// Decodes a whole texture into row-major RGBA8 bytes. Each texel is the value that
// SampleTexture() fetches for its integer coordinate, so the GPU copy holds exactly the
// texels the CPU backend would read. Wrap modes are applied by the shader.
// The bytes equal DecodeTextureReference: one batched read supplies the raw values, and an
// indexed format maps them through a 256-entry palette table built once per decode.
static void DecodeTexture(GSMem::TexturePageCache &cache,
                          const uint8_t *vram,
                          const TextureKey &key,
                          const GSTexaReg &texa,
                          const std::array<uint16_t, 512> &clut,
                          std::vector<uint8_t> &out)
{
    const uint32_t width = key.width;
    const uint32_t height = key.height;
    const size_t count = static_cast<size_t>(width) * height;
    out.resize(count * 4u);

    // Only the owner thread decodes, so one raw buffer is reused across calls.
    static std::vector<uint32_t> raw;
    raw.resize(count);
    GSMem::ReadTextureRows(cache, vram, key.psm, key.tbp0, key.tbw, width, height, raw.data());

    const auto store = [&out](size_t i, uint32_t texel) {
        uint8_t *dst = &out[i * 4u];
        dst[0] = static_cast<uint8_t>(texel & 0xFFu);
        dst[1] = static_cast<uint8_t>((texel >> 8) & 0xFFu);
        dst[2] = static_cast<uint8_t>((texel >> 16) & 0xFFu);
        dst[3] = static_cast<uint8_t>((texel >> 24) & 0xFFu);
    };
    switch (key.psm)
    {
    case GS_PSM_CT32:
    case GS_PSM_Z32:
    case GS_PSM_CT24:
    case GS_PSM_Z24:
        for (size_t i = 0; i < count; ++i)
            store(i, MirrorApplyTexa(texa, key.psm, raw[i]));
        break;
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
    case GS_PSM_Z16:
    case GS_PSM_Z16S:
        for (size_t i = 0; i < count; ++i)
            store(i, MirrorApplyTexa(texa, key.psm, MirrorRgba5551ToRgba8888(static_cast<uint16_t>(raw[i]))));
        break;
    case GS_PSM_T8:
    case GS_PSM_T8H:
    case GS_PSM_T4:
    case GS_PSM_T4HL:
    case GS_PSM_T4HH:
    {
        // MirrorLookupClut takes an 8-bit index, so entry i equals the per-texel lookup of raw & 0xFF.
        uint32_t lut[256];
        for (uint32_t index = 0; index < 256u; ++index)
            lut[index] = MirrorLookupClut(texa, static_cast<uint8_t>(index), key.cpsm, key.csm, key.csa, key.psm, clut);
        for (size_t i = 0; i < count; ++i)
            store(i, lut[raw[i] & 0xFFu]);
        break;
    }
    default:
        for (size_t i = 0; i < count; ++i)
            store(i, 0xFFFF00FFu);
        break;
    }

    if (g_decodeCheckOn)
    {
        std::vector<uint8_t> reference;
        DecodeTextureReference(cache, vram, key, texa, clut, reference);
        uint64_t bad = 0;
        for (size_t i = 0; i < count; ++i)
        {
            if (std::memcmp(&out[i * 4u], &reference[i * 4u], 4u) != 0)
                ++bad;
        }
        ++g_decodeChecks;
        if (bad != 0)
        {
            ++g_decodeMismatchTextures;
            g_decodeMismatchTexels += bad;
        }
        if (bad != 0 || g_decodeChecks % 100u == 0u)
        {
            std::cout << "[GS-GL-DECODE-CHECK] decodes=" << g_decodeChecks
                      << " mismatched_textures=" << g_decodeMismatchTextures
                      << " mismatches=" << g_decodeMismatchTexels << std::endl;
        }
    }
}

// Z buffer access by format, mirroring the readers and writers in CPU ReadVramUnlocked/WriteVramUnlocked.
static uint32_t ReadDepthValue(uint8_t psm, const uint8_t *vram, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y)
{
    switch (psm)
    {
    case GS_PSM_Z24:
        return GSMem::ReadZ24(const_cast<uint8_t *>(vram), bp, bw, x, y);
    case GS_PSM_Z16S:
        return GSMem::ReadZ16S(const_cast<uint8_t *>(vram), bp, bw, x, y);
    default:
        return GSMem::ReadZ16(const_cast<uint8_t *>(vram), bp, bw, x, y);
    }
}

static void WriteDepthValue(uint8_t psm, uint8_t *vram, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y, uint32_t value)
{
    switch (psm)
    {
    case GS_PSM_Z24:
        GSMem::WriteZ24(vram, bp, bw, x, y, value);
        break;
    case GS_PSM_Z16S:
        GSMem::WriteZ16S(vram, bp, bw, x, y, value);
        break;
    default:
        GSMem::WriteZ16(vram, bp, bw, x, y, value);
        break;
    }
}

// Flat attribute records for one textured primitive. Every vertex of the primitive
// carries all twelve records, so the shader sees the same values at every vertex.
struct TexAttribs
{
    float a[15][4] = {};
};

static void SetRecord(TexAttribs &at, int index, float x, float y, float z, float w)
{
    at.a[index][0] = x;
    at.a[index][1] = y;
    at.a[index][2] = z;
    at.a[index][3] = w;
}

// Record 7: kind (0 sprite, 1 triangle), iip, TFX, TCC. Record 8: texture size, linear
// flag. Records 9 and 10: wrap modes and region bounds. Record 11: alpha test state.
static void FillTexState(TexAttribs &at, const GSDrawState &state, float kind, bool iip)
{
    const GSContext &ctx = state.context;
    const uint64_t clamp = ctx.clamp;
    const uint64_t test = ctx.test;
    SetRecord(at, 7, kind, iip ? 1.0f : 0.0f, static_cast<float>(ctx.tex0.tfx), ctx.tex0.tcc != 0u ? 1.0f : 0.0f);
    SetRecord(at, 8, static_cast<float>(state.textureWidth), static_cast<float>(state.textureHeight),
              state.linearFilter ? 1.0f : 0.0f, state.prim.tme ? 1.0f : 0.0f);
    SetRecord(at, 9, static_cast<float>(clamp & 0x3u), static_cast<float>((clamp >> 2) & 0x3u),
              static_cast<float>((clamp >> 4) & 0x3FFu), static_cast<float>((clamp >> 14) & 0x3FFu));
    SetRecord(at, 10, static_cast<float>((clamp >> 24) & 0x3FFu), static_cast<float>((clamp >> 34) & 0x3FFu),
              static_cast<float>(state.fogR), static_cast<float>(state.fogG));
    // Record 6 has room for the blue fog colour; it is unused by sprites.
    at.a[6][2] = static_cast<float>(state.fogB);
    at.a[6][3] = 0.0f;
    // Record 12 w packs: bit 0 ABE, bit 1 PABE, bits 2..9 the ALPHA selectors, bits 10..17 FIX.
    const uint64_t alphaReg = ctx.alpha;
    const uint32_t blendPack = (state.prim.abe ? 1u : 0u) | (state.pabe ? 2u : 0u) |
                               (static_cast<uint32_t>(alphaReg & 0xFFu) << 2u) |
                               (static_cast<uint32_t>((alphaReg >> 32u) & 0xFFu) << 10u);
    at.a[12][3] = static_cast<float>(blendPack);
    SetRecord(at, 11, static_cast<float>(test & 0x1u), static_cast<float>((test >> 1) & 0x7u),
              static_cast<float>((test >> 4) & 0xFFu), static_cast<float>((test >> 12) & 0x3u));
}

static void AppendTexVertex(std::vector<float> &out, float x, float y, const TexAttribs &at)
{
    out.push_back(x);
    out.push_back(y);
    for (const auto &record : at.a)
    {
        out.push_back(record[0]);
        out.push_back(record[1]);
        out.push_back(record[2]);
        out.push_back(record[3]);
    }
}

// True when pages [lo, hi) meet the pages a frame (base, bw) uses in rows [y0, y1]. A frame
// covers bw pages per page row, so its span has gaps that a plain [lo, hi) range would hit.
// True when pages [lo, hi) meet the pages a frame (base, bw, psm) uses in rows [y0, y1].
// A frame covers pagesAcross pages per page row, so its span has gaps that a plain
// [lo, hi) range would hit.
static bool FramePagesOverlap(uint32_t base, uint32_t bw, uint8_t psm, int32_t y0, int32_t y1, uint32_t lo, uint32_t hi)
{
    uint32_t pageW = 0;
    uint32_t pageH = 0;
    PsmPageSize(psm, pageW, pageH);
    const uint32_t across = PagesAcross(bw, pageW);
    const uint32_t page0 = base >> 5u;
    const uint32_t rowFirst = static_cast<uint32_t>(y0) / pageH;
    const uint32_t rowLast = static_cast<uint32_t>(y1) / pageH;
    for (uint32_t row = rowFirst; row <= rowLast; ++row)
    {
        const uint32_t rowLo = page0 + row * across;
        const uint32_t rowHi = rowLo + across;
        if (lo < rowHi && rowLo < hi)
            return true;
    }
    return false;
}

// Bit r is set when pages [lo, hi) meet page row r of frame (base, bw, psm), for the rows the
// frame's height covers. A psm's page rows are at least 32 pixels high, so 32 bits suffice.
static uint32_t FrameRowsMeeting(uint32_t base, uint32_t bw, uint8_t psm, uint32_t height, uint32_t lo, uint32_t hi)
{
    uint32_t pageW = 0;
    uint32_t pageH = 0;
    PsmPageSize(psm, pageW, pageH);
    const uint32_t across = PagesAcross(bw, pageW);
    const uint32_t page0 = base >> 5u;
    const uint32_t rows = std::min<uint32_t>((height + pageH - 1u) / pageH, 32u);
    uint32_t mask = 0;
    for (uint32_t row = 0; row < rows; ++row)
    {
        const uint32_t rowLo = page0 + row * across;
        if (lo < rowLo + across && rowLo < hi)
            mask |= 1u << row;
    }
    return mask;
}

// Bit r is set when pixel rows [y0, y1] meet page row r of a psm's page layout.
static uint32_t PageRowMask(uint8_t psm, int32_t y0, int32_t y1)
{
    uint32_t pageW = 0;
    uint32_t pageH = 0;
    PsmPageSize(psm, pageW, pageH);
    const uint32_t rowFirst = static_cast<uint32_t>(y0) / pageH;
    const uint32_t rowLast = std::min<uint32_t>(static_cast<uint32_t>(y1) / pageH, 31u);
    uint32_t mask = 0;
    for (uint32_t row = rowFirst; row <= rowLast; ++row)
        mask |= 1u << row;
    return mask;
}

// True when the texture's own pages meet the pages of a frame (frameBase, frameBw, framePsm)
// in rows [y0, y1]. Each texture row is the pages of 32 blocks per page, pagesAcross wide;
// only the page rows the texture covers are tested.
static bool TexturePagesMeetFrame(const TextureKey &key, uint32_t frameBase, uint32_t frameBw, uint8_t framePsm, int32_t y0,
                                  int32_t y1)
{
    uint32_t pageW = 0;
    uint32_t pageH = 0;
    PsmPageSize(key.psm, pageW, pageH);
    const uint32_t across = std::max<uint32_t>(PagesAcross(key.tbw, pageW), (key.width + pageW - 1u) / pageW);
    const uint32_t texRows = std::max<uint32_t>((static_cast<uint32_t>(key.height) + pageH - 1u) / pageH, 1u);
    uint32_t framePageW = 0;
    uint32_t framePageH = 0;
    PsmPageSize(framePsm, framePageW, framePageH);
    const uint32_t frameAcross = PagesAcross(frameBw, framePageW);
    const uint32_t framePage0 = frameBase >> 5u;
    const uint32_t frameRowFirst = static_cast<uint32_t>(y0) / framePageH;
    const uint32_t frameRowLast = static_cast<uint32_t>(y1) / framePageH;
    for (uint32_t tr = 0; tr < texRows; ++tr)
    {
        uint32_t lo = 0;
        uint32_t hi = 0;
        BlockPages(uint64_t(key.tbp0) + uint64_t(tr) * across * 32u, across, lo, hi);
        for (uint32_t fr = frameRowFirst; fr <= frameRowLast; ++fr)
        {
            const uint32_t rowLo = framePage0 + fr * frameAcross;
            if (lo < rowLo + frameAcross && rowLo < hi)
                return true;
        }
    }
    return false;
}

// Size of the decoded copy a textured draw samples. Region wrap modes can produce texel
// coordinates past the texture: REGION_CLAMP yields at most maxU, REGION_REPEAT at most
// minU | maxU (see wrapTextureCoordinate()). The CPU reads those texels from VRAM with the
// texture's own tbp/tbw/psm, so the copy grows to hold them; the shader's wrap math keeps
// using the real texture size.
static void DecodedTextureSize(const GSDrawState &state, uint32_t &width, uint32_t &height)
{
    const uint64_t clamp = state.context.clamp;
    const uint32_t wrapU = static_cast<uint32_t>(clamp & 0x3u);
    const uint32_t wrapV = static_cast<uint32_t>((clamp >> 2) & 0x3u);
    const uint32_t minU = static_cast<uint32_t>((clamp >> 4) & 0x3FFu);
    const uint32_t maxU = static_cast<uint32_t>((clamp >> 14) & 0x3FFu);
    const uint32_t minV = static_cast<uint32_t>((clamp >> 24) & 0x3FFu);
    const uint32_t maxV = static_cast<uint32_t>((clamp >> 34) & 0x3FFu);
    width = state.textureWidth;
    height = state.textureHeight;
    if (wrapU == 2u)
        width = std::max(width, maxU + 1u);
    else if (wrapU == 3u)
        width = std::max(width, (minU | maxU) + 1u);
    if (wrapV == 2u)
        height = std::max(height, maxV + 1u);
    else if (wrapV == 3u)
        height = std::max(height, (minV | maxV) + 1u);
}

// Texel rectangle a draw can sample, from its vertex UVs (FST). Conservative: the UV bounds
// are widened by one texel for bilinear, and a wrap mode that can reach beyond the texture
// gives the whole texture.
struct SampleRect
{
    int32_t u0 = 0;
    int32_t u1 = 0;
    int32_t v0 = 0;
    int32_t v1 = 0;
    // REPEAT or REGION_REPEAT on that axis: a texel index below 0 wraps to the far end of the texture.
    bool wrapU = false;
    bool wrapV = false;
};

static SampleRect SampledTexels(const GSDrawState &state, const GSPrimitiveBatch &batch)
{
    const uint32_t count = state.prim.type == GS_PRIM_SPRITE ? 2u : 3u;
    // STQ coordinates are only known after the per-pixel division: assume any texel can be reached.
    const bool stq = !state.prim.fst;
    float uMin = static_cast<float>(batch.vertices[0].u) / 16.0f;
    float uMax = uMin;
    float vMin = static_cast<float>(batch.vertices[0].v) / 16.0f;
    float vMax = vMin;
    for (uint32_t i = 1; i < count; ++i)
    {
        const float u = static_cast<float>(batch.vertices[i].u) / 16.0f;
        const float v = static_cast<float>(batch.vertices[i].v) / 16.0f;
        uMin = std::min(uMin, u);
        uMax = std::max(uMax, u);
        vMin = std::min(vMin, v);
        vMax = std::max(vMax, v);
    }
    if (stq)
    {
        uMin = vMin = -1.0e6f;
        uMax = vMax = 1.0e6f;
    }
    const int32_t w = state.textureWidth;
    const int32_t h = state.textureHeight;
    const uint64_t clamp = state.context.clamp;
    const uint32_t wrapU = static_cast<uint32_t>(clamp & 0x3u);
    const uint32_t wrapV = static_cast<uint32_t>((clamp >> 2) & 0x3u);
    const int32_t minU = static_cast<int32_t>((clamp >> 4) & 0x3FFu);
    const int32_t maxU = static_cast<int32_t>((clamp >> 14) & 0x3FFu);
    const int32_t minV = static_cast<int32_t>((clamp >> 24) & 0x3FFu);
    const int32_t maxV = static_cast<int32_t>((clamp >> 34) & 0x3FFu);

    auto axis = [](float lo, float hi, int32_t size, uint32_t mode, int32_t regionMin, int32_t regionMax,
                   int32_t &out0, int32_t &out1) {
        int32_t a = static_cast<int32_t>(std::floor(lo)) - 1;
        int32_t b = static_cast<int32_t>(std::ceil(hi)) + 1;
        switch (mode & 0x3u)
        {
        case 0: // REPEAT: wraps, so only an in-range span keeps its bounds.
            if (a < 0 || b >= size)
            {
                a = 0;
                b = size - 1;
            }
            break;
        case 1: // CLAMP: monotone, so the clamped endpoints bound the image.
            a = std::min(std::max(a, 0), size - 1);
            b = std::min(std::max(b, 0), size - 1);
            break;
        case 2: // REGION_CLAMP: monotone in the same way.
            a = std::min(std::max(a, regionMin), regionMax);
            b = std::min(std::max(b, regionMin), regionMax);
            break;
        default: // REGION_REPEAT: every result is a subset of [0, minU | maxU].
            a = 0;
            b = regionMin | regionMax;
            break;
        }
        out0 = std::min(a, b);
        out1 = std::max(a, b);
    };
    SampleRect r;
    axis(uMin, uMax, w, wrapU, minU, maxU, r.u0, r.u1);
    axis(vMin, vMax, h, wrapV, minV, maxV, r.v0, r.v1);
    r.wrapU = wrapU == 0u || wrapU == 3u;
    r.wrapV = wrapV == 0u || wrapV == 3u;
    return r;
}

class GlRenderer
{
public:
    struct DrawRange
    {
        GLint first;
        GLsizei count;
        GLint x;
        GLint y;
        GLsizei width;
        GLsizei height;
        // Channels the draw writes: bit 0 R, 1 G, 2 B, 3 A (0xF = all).
        uint8_t colorMask;
        // Textured ranges index pendingTexVertices and sample `texture`.
        bool textured;
        GLuint texture;
        // Depth state for this draw: test with depthFunc, write when depthMask is set.
        bool depthTest;
        GLenum depthFunc;
        bool depthMask;
        // Marks covered pixels in the stencil buffer (Z-writing draws).
        bool stencilWrite;
        // Blended draw: the frame texture is bound as the destination for the shader.
        bool blend;
    };

    struct Rect
    {
        int32_t x0 = 0;
        int32_t x1 = -1;
        int32_t y0 = 0;
        int32_t y1 = -1;
        bool empty() const { return x1 < x0 || y1 < y0; }
    };

    // A GPU mirror of one CT32 frame. `valid` means the texture equals VRAM over
    // the whole frame; any CPU write that overlaps the frame's pages clears it.
    struct Target
    {
        uint32_t base = 0;
        uint32_t bw = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t pageLo = 0;
        uint32_t pageHi = 0;
        GLuint fbo = 0;
        GLuint texture = 0;
        bool valid = false;
        // Bit r: page row r (32 rows) of the texture no longer matches VRAM, so only that
        // row needs an upload. Written by CPU writes that meet the row; cleared on upload.
        uint32_t staleRows = 0;
        uint64_t lastUse = 0;
        // Depth mirror of the Z buffer at (zbp, zpsm). zValid means it equals VRAM over
        // the Z pages. zWritten means GPU draws changed depth that VRAM does not hold yet, and
        // zDirty is the frame rectangle of those draws. Only the active target can be zWritten:
        // ActivateTarget resolves it before switching away. Colour-only readbacks (VSync,
        // Present) leave it pending; anything that reads VRAM Z resolves it (ReadbackActive).
        GLuint depth = 0;
        bool zValid = false;
        bool zWritten = false;
        Rect zDirty;
        // Order in which a parked (non-active) target was left: older parks reach VRAM first.
        uint64_t zParkSeq = 0;
        // Colour rows drawn on the GPU that VRAM does not hold yet (the target was left without a readback).
        Rect colourParked;
        // One flag per Z page in [zPageLo, zPageHi): set when a write since the last upload
        // covered that page. Only flagged pages are re-read on the next depth use.
        std::vector<uint8_t> zStalePages;
        uint32_t zbp = 0;
        uint8_t zpsm = 0;
        uint32_t zPageLo = 0;
        uint32_t zPageHi = 0;
    };

    GlRenderer() = default;
    ~GlRenderer();

    GlRenderer(const GlRenderer &) = delete;
    GlRenderer &operator=(const GlRenderer &) = delete;

    // Owner thread only: creates the context and keeps it current on this thread.
    bool Create(std::string &reason);
    bool IsOwnerThread() const { return std::this_thread::get_id() == m_ownerThread; }

    // Owner thread only: makes the frame the active target, reusing a cached texture.
    bool ActivateTarget(uint8_t *vram, uint32_t base, uint32_t bw, uint32_t width, uint32_t height);
    // Owner thread only: uploads the stale page-row bands of the active target that meet rows y0..y1.
    void UploadStaleRowsIn(uint8_t *vram, int32_t y0, int32_t y1);
    const Target *ActiveTarget() const { return m_active >= 0 ? &m_targets[static_cast<size_t>(m_active)] : nullptr; }
    bool HasDirtyActive() const
    {
        return m_active >= 0 && (!pendingDirty.empty() || !flushedDirty.empty() ||
                                 m_targets[static_cast<size_t>(m_active)].zWritten);
    }
    // Debug text of the active target and its dirty state (PS2X_GS_GL_MMDBG dumps).
    std::string DescribeActive() const;
    bool HasFlushedDirty() const { return m_active >= 0 && !flushedDirty.empty(); }
    bool HasPendingDraws() const { return !pendingRanges.empty(); }
    void MarkDirty(int32_t x0, int32_t x1, int32_t y0, int32_t y1);
    // Owner thread only.
    void FlushPending();
    void BindTargetState(const Target &target);
    // Writes the active target's dirty rectangle into VRAM, and its pending depth when
    // withDepth. withDepth=false leaves depth pending: only callers that never read VRAM Z
    // (VSync, Present) may pass it. Returns true when anything was written.
    bool ReadbackActive(uint8_t *vram, GlStat reason, bool withDepth = true);
    // Writes only the active target's pending GPU depth to VRAM. The colour rows stay on the GPU: a Z mirror move or a Z page
    // re-read has no use for them.
    bool ResolveActiveDepth(uint8_t *vram, GlStat reason);
    // Owner thread only. Writes every parked target's pending Z to VRAM, oldest park first. A target other than
    // the active one can hold pending Z under LAZY_Z; any VRAM Z read or write must call this first.
    void FlushParkedDepth(uint8_t *vram, size_t site);
    // Owner thread only: FlushParkedDepth for the parked rows and depth that meet pages [lo, hi).
    void FlushParkedRange(uint8_t *vram, uint32_t lo, uint32_t hi, size_t site);
    // Owner thread only: leaves the active target without a colour readback. Its queued draws are submitted and its
    // drawn rows are parked; depth follows withDepth (eager when LAZY_Z is off).
    void ParkActive(uint8_t *vram, bool withDepth);
    // Owner thread only: writes one parked target's colour rows to VRAM from its texture.
    void WriteParkedColour(uint8_t *vram, size_t index);
    // True when a parked target's pending Z lies in pages [lo, hi).
    bool ParkedDepthOverlaps(uint32_t lo, uint32_t hi) const;
    // True when some target other than the active one has colour or depth parked on the GPU.
    bool AnyParkedDepth() const
    {
        for (size_t i = 0; i < m_targets.size(); ++i)
        {
            if (static_cast<int>(i) != m_active && (m_targets[i].zWritten || !m_targets[i].colourParked.empty()))
                return true;
        }
        return false;
    }
    // Owner thread only: records a CPU write into the active target. The rectangle is
    // uploaded later, once, by FlushPatch, before the GPU touches it again.
    void PatchActive(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
    void FlushPatch(uint8_t *vram);
    bool PatchOverlaps(int32_t x0, int32_t y0, int32_t x1, int32_t y1) const;
    bool InPendingPatch(int32_t x, int32_t y) const;
    // A CPU write to rows [y0, y1] of frame (base, bw) invalidates every cached frame
    // whose pages overlap it, except target index `skip`.
    void InvalidateOverlapping(uint32_t base, uint32_t bw, uint8_t psm, int32_t y0, int32_t y1, int32_t skip);
    void InvalidateAll();
    // Invalidates every cached frame, Z mirror and texture overlapping pages [lo, hi).
    void InvalidatePageRange(uint32_t lo, uint32_t hi, int32_t skip);
    // Frame form: textures are tested against the frame's own page stripes (framePsm).
    void InvalidatePageRange(uint32_t lo, uint32_t hi, int32_t skip, uint32_t base, uint32_t bw, uint8_t framePsm, int32_t y0,
                             int32_t y1);
    // Reads back the active frame only when its dirty rows overlap pages [lo, hi).
    bool ResolveIfDirtyOverlaps(uint8_t *vram, uint32_t lo, uint32_t hi, GlStat reason);

    // Texture cache. Owner thread only. A texture entry is valid while no VRAM write has
    // overlapped its pages since it was decoded; the invalidation paths above cover that.
    // Resolves the dirty active frame when it overlaps the texture pages. Returns true
    // when a readback happened.
    bool ResolveActiveIfOverlapping(uint8_t *vram, const TextureKey &key, const SampleRect &sample);
    // Owner thread only. A texture whose CT32 source is a non-active target, and whose sampled texels
    // lie in that target's valid rows, can be copied from the target's GPU texture instead of decoded
    // from VRAM. outIndex receives the target. PS2X_GS_GL_SAMPLE_TARGETS=0 turns this off.
    // copy receives the rectangle to copy (the sampled rectangle plus a margin, inside the frame area). shown is the
    // backend's list of displayed frames, which gives each target its frame area.
    bool CanSampleTargetFor(const TextureKey &key, const SampleRect &sample, const std::vector<std::array<uint32_t, 4>> &shown,
                            SampleRect &copy, int &outIndex) const;
    // Stats only: the reason CanSampleTargetFor would or would not take the copy path for this draw.
    SampleWhy ClassifySampleSource(const TextureKey &key, const SampleRect &sample) const;
    GLuint CopyTargetForSampling(const TextureKey &key, const SampleRect &copy, int index, const uint8_t *vram);
    void CheckTargetAgainstVram(const Target &t, const SampleRect &sample, const uint8_t *vram);
    // A textured draw that samples the active frame itself reads its current pixels through a
    // GPU-side copy, so no VRAM readback is needed for it.
    bool CanSampleActiveFrame(const TextureKey &key) const;
    GLuint CopyActiveForSampling(uint8_t *vram, const TextureKey &key);
    bool BlendSupported() const { return m_api.glTextureBarrier != nullptr; }
    // Owner thread only: makes the active frame's depth mirror match Z buffer (zbp, zpsm).
    bool PrepareDepth(uint8_t *vram, uint32_t zbp, uint8_t zpsm, bool testsDepth, const Rect &draw);
    void MarkZWritten(int32_t x0, int32_t x1, int32_t y0, int32_t y1);
    GLuint FindValidTexture(const TextureKey &key);
    GLuint RevalidateTexture(const TextureKey &key, const uint8_t *vram);
    TexMiss ClassifyTextureMiss(const TextureKey &key) const;
    GLuint StoreTexture(const TextureKey &key, uint32_t pageLo, uint32_t pageHi, const uint8_t *texels, const uint8_t *vram);

    std::vector<float> pendingVertices;
    std::vector<float> pendingTexVertices;
    std::vector<DrawRange> pendingRanges;

private:
    struct IndexMapEntry
    {
        uint32_t base;
        uint32_t bw;
        uint32_t width;
        uint32_t height;
        std::vector<uint32_t> map;
    };

    const std::vector<uint32_t> &IndexMap(uint32_t base, uint32_t bw, uint32_t width, uint32_t height);
    static void Scatter(uint8_t *vram, const uint32_t *src, size_t srcStride, int32_t x0, int32_t y0, int32_t rw,
                        int32_t rh, uint32_t width, const std::vector<uint32_t> &map);
    int CreateTarget(uint32_t base, uint32_t bw, uint32_t width, uint32_t height);
    void DeleteTargetObjects(Target &target);
    void UploadFull(uint8_t *vram, Target &target);
    void UploadStaleRows(uint8_t *vram, Target &target);
    void UploadRect(uint8_t *vram, int32_t x0, int32_t y0, int32_t x1, int32_t y1);
    static void UniteRect(Rect &into, int32_t x0, int32_t x1, int32_t y0, int32_t y1);
    GlApi m_api;
    bool m_apiLoaded = false;
    HMODULE m_module = nullptr;
    HDC m_hostDc = nullptr;
    HWND m_window = nullptr;
    HDC m_dc = nullptr;
    HGLRC m_rc = nullptr;
    std::thread::id m_ownerThread{};
    GLuint m_program = 0;
    GLuint m_vao = 0;
    GLuint m_vbo = 0;
    GLint m_invSizeLocation = -1;
    // Textured program with its own vertex stream (wider vertices).
    GLuint m_texProgram = 0;
    GLuint m_texVao = 0;
    GLuint m_texVbo = 0;
    GLint m_texInvSizeLocation = -1;
    size_t m_texRingUsed = 0;
    std::vector<float> m_depthStaging;
    std::vector<uint8_t> m_stencilStaging;
    // Depth state last set on the GL context.
    GLenum m_depthFunc = GL_LESS;
    bool m_depthTestOn = false;
    bool m_depthMaskOn = true;
    bool m_stencilWriteOn = false;
    bool m_destBound = false;
    // Program bound by the last draw, so unchanged state is not set again.
    GLuint m_boundProgram = 0;

    struct CachedTexture
    {
        TextureKey key{};
        GLuint name = 0;
        uint32_t pageLo = 0;
        uint32_t pageHi = 0;
        bool valid = false;
        uint64_t lastUse = 0;
        // VRAM bytes of [pageLo, pageHi) that the texels were decoded from. Empty when too large to keep.
        std::vector<uint8_t> source;
    };
    std::vector<CachedTexture> m_textures;
    void InvalidateTexturesOverlapping(uint32_t pageLo, uint32_t pageHi);
    void SetDepthMirror(Target &target, uint32_t zbp, uint8_t zpsm);
    // Re-reads the stale Z pages that meet `area` (all of the target when `area` is empty).
    void UploadStaleDepthRows(uint8_t *vram, Target &target, const Rect &area);
    // True when a stale Z page that meets `area` also meets the pending GPU depth rectangle.
    bool StaleDepthMeetsPending(const Target &target, const Rect &area) const;
    static bool ZPagesUnder(const Target &target, const Rect &area, uint32_t &across, uint32_t &pageW, uint32_t &pageH, uint32_t &px0,
                            uint32_t &px1, uint32_t &py0, uint32_t &py1);
    void UploadDepthRect(uint8_t *vram, Target &target, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h);
    // Writes the active frame's depth changes in rows [y0, y0 + rh) back to VRAM.
    // Writes target `index`'s depth changes in rows [y0, y0 + rh) back to VRAM. It does not flush other parked Z.
    void ResolveDepth(uint8_t *vram, size_t index, int32_t x0, int32_t y0, int32_t rw, int32_t rh);
    void ClearStencilRect(const Target &target, int32_t x0, int32_t y0, int32_t rw, int32_t rh);
    // Copies src into the ring of vbo and returns the first vertex index it occupies.
    size_t UploadRing(GLuint vbo, const std::vector<float> &src, size_t floatsPerVertex, size_t ringVertices, size_t &used);

    std::vector<Target> m_targets;
    int m_active = -1;
    uint64_t m_clock = 0;
    // Draw state that stays bound between draws; it is re-set when the target changes.
    int m_stateTarget = -1;
    // Vertex ring: new vertices are written past the last ones, so no draw in flight
    // is touched. The buffer is re-allocated only when the ring wraps.
    static constexpr size_t kRingVertices = size_t(1) << 18;
    size_t m_ringUsed = 0;
    uint8_t m_colorMask = 0xFu;
    bool m_patchPending = false;
    int32_t m_patchX0 = 0;
    int32_t m_patchX1 = -1;
    int32_t m_patchY0 = 0;
    int32_t m_patchY1 = -1;
    // pendingDirty: draws queued but not yet submitted. flushedDirty: drawn and
    // published, but not yet written back to VRAM.
    Rect pendingDirty;
    Rect flushedDirty;
    std::vector<uint32_t> m_staging;
    std::vector<IndexMapEntry> m_indexMaps;
    // Copies made for the draws queued since the last submit; deleted once those draws are issued.
    std::vector<GLuint> m_scratch;
    // Copies made for sampling a non-active target. They are reused once the draws that read them are submitted:
    // m_copyUsed holds this batch's copies, m_copyPool the free ones (same layout, reused only at the same size).
    struct CopyTexture
    {
        GLuint name = 0;
        uint32_t width = 0;
        uint32_t height = 0;
    };
    std::vector<CopyTexture> m_copyUsed;
    std::vector<CopyTexture> m_copyPool;
};

GlRenderer::~GlRenderer()
{
    // Only the owner can delete GL objects and its window; other threads leak
    // theirs at process exit.
    if (!IsOwnerThread() || m_rc == nullptr)
        return;
    if (m_apiLoaded)
    {
        for (Target &target : m_targets)
            DeleteTargetObjects(target);
        for (CachedTexture &texture : m_textures)
            m_api.glDeleteTextures(1, &texture.name);
        for (GLuint name : m_scratch)
            m_api.glDeleteTextures(1, &name);
        for (const CopyTexture &c : m_copyUsed)
            m_api.glDeleteTextures(1, &c.name);
        for (const CopyTexture &c : m_copyPool)
            m_api.glDeleteTextures(1, &c.name);
        if (m_texVbo)
            m_api.glDeleteBuffers(1, &m_texVbo);
        if (m_texVao)
            m_api.glDeleteVertexArrays(1, &m_texVao);
        if (m_texProgram)
            m_api.glDeleteProgram(m_texProgram);
        if (m_vbo)
            m_api.glDeleteBuffers(1, &m_vbo);
        if (m_vao)
            m_api.glDeleteVertexArrays(1, &m_vao);
        if (m_program)
            m_api.glDeleteProgram(m_program);
    }
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(m_rc);
    if (m_window != nullptr)
    {
        if (m_dc != nullptr)
            ReleaseDC(m_window, m_dc);
        DestroyWindow(m_window);
    }
}

bool GlRenderer::Create(std::string &reason)
{
    HDC hostDc = nullptr;
    HGLRC hostRc = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_hostContextMutex);
        hostDc = g_hostDc;
        hostRc = g_hostRc;
    }
    if (hostDc == nullptr || hostRc == nullptr)
    {
        reason = "host GL context was not captured (GSGlCaptureHostContext not called after InitWindow)";
        return false;
    }
    m_hostDc = hostDc;

    m_module = LoadLibraryW(L"opengl32.dll");
    if (m_module == nullptr)
    {
        reason = "LoadLibrary(opengl32.dll) failed";
        return false;
    }
    std::string variant;
    if (!CreateGsWindowContext(hostDc, m_window, m_dc, m_rc, variant, reason))
        return false;

    // From here on this thread owns the GS context and keeps it current.
    m_ownerThread = std::this_thread::get_id();
    if (!wglMakeCurrent(m_dc, m_rc))
    {
        reason = "wglMakeCurrent on the GS context failed, error " + std::to_string(GetLastError());
        return false;
    }
    std::string missing;
    if (!LoadGlApi(m_api, m_module, missing))
    {
        reason = "missing GL entry point " + missing;
        return false;
    }
    m_apiLoaded = true;
    // Identifies the context actually in use (our context, now current), not raylib's.
    auto glString = [this](GLenum name) {
        const GLubyte *text = m_api.glGetString(name);
        return text != nullptr ? reinterpret_cast<const char *>(text) : "(null)";
    };
    std::cout << "[GS-GL] context ready: " << variant << " (GL_VERSION=" << glString(GL_VERSION)
              << ", GL_RENDERER=" << glString(GL_RENDERER) << ")" << std::endl;

    // The GS draws only with scissored, opaque writes, so the fixed-function
    // stages that would alter the output are switched off once.
    m_api.glDisable(GL_DITHER);
    m_api.glDisable(GL_BLEND);
    m_api.glDisable(GL_DEPTH_TEST);
    m_api.glDisable(GL_CULL_FACE);
    m_api.glEnable(GL_SCISSOR_TEST);
    // Rows are tightly packed in every transfer. The default 4-byte alignment pads each row of
    // the 1-byte stencil readback, which then overruns its rw*rh buffer when rw is not a multiple of 4.
    m_api.glPixelStorei(GL_PACK_ALIGNMENT, 1);
    m_api.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    GLuint vertexShader = 0;
    GLuint fragmentShader = 0;
    if (!CompileShader(m_api, GL_VERTEX_SHADER, kVertexSource, vertexShader, reason) ||
        !CompileShader(m_api, GL_FRAGMENT_SHADER, kFragmentSource, fragmentShader, reason))
    {
        if (vertexShader)
            m_api.glDeleteShader(vertexShader);
        return false;
    }
    m_program = m_api.glCreateProgram();
    m_api.glAttachShader(m_program, vertexShader);
    m_api.glAttachShader(m_program, fragmentShader);
    m_api.glLinkProgram(m_program);
    m_api.glDeleteShader(vertexShader);
    m_api.glDeleteShader(fragmentShader);
    GLint linked = 0;
    m_api.glGetProgramiv(m_program, GL_LINK_STATUS, &linked);
    if (linked == 0)
    {
        GLint length = 0;
        m_api.glGetProgramiv(m_program, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
        m_api.glGetProgramInfoLog(m_program, length, nullptr, log.data());
        reason = "program link failed: " + log;
        return false;
    }
    m_invSizeLocation = m_api.glGetUniformLocation(m_program, "uInvTargetSize");

    m_api.glGenVertexArrays(1, &m_vao);
    m_api.glBindVertexArray(m_vao);
    m_api.glGenBuffers(1, &m_vbo);
    m_api.glBindBuffer(GL_ARRAY_BUFFER, m_vbo);
    m_api.glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(kRingVertices * kFloatsPerVertex * sizeof(float)),
                       nullptr, GL_STREAM_DRAW);
    m_api.glEnableVertexAttribArray(0);
    m_api.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(kFloatsPerVertex * sizeof(float)), nullptr);
    m_api.glEnableVertexAttribArray(1);
    m_api.glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, static_cast<GLsizei>(kFloatsPerVertex * sizeof(float)),
                                reinterpret_cast<const void *>(2 * sizeof(float)));

    // Textured program: its own vertex layout, position plus twelve vec4 records.
    GLuint texVertexShader = 0;
    GLuint texFragmentShader = 0;
    if (!CompileShader(m_api, GL_VERTEX_SHADER, kTexVertexSource, texVertexShader, reason) ||
        !CompileShader(m_api, GL_FRAGMENT_SHADER, kTexFragmentSource, texFragmentShader, reason))
    {
        if (texVertexShader)
            m_api.glDeleteShader(texVertexShader);
        return false;
    }
    m_texProgram = m_api.glCreateProgram();
    m_api.glAttachShader(m_texProgram, texVertexShader);
    m_api.glAttachShader(m_texProgram, texFragmentShader);
    m_api.glLinkProgram(m_texProgram);
    m_api.glDeleteShader(texVertexShader);
    m_api.glDeleteShader(texFragmentShader);
    linked = 0;
    m_api.glGetProgramiv(m_texProgram, GL_LINK_STATUS, &linked);
    if (linked == 0)
    {
        GLint length = 0;
        m_api.glGetProgramiv(m_texProgram, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
        m_api.glGetProgramInfoLog(m_texProgram, length, nullptr, log.data());
        reason = "textured program link failed: " + log;
        return false;
    }
    m_texInvSizeLocation = m_api.glGetUniformLocation(m_texProgram, "uInvTargetSize");

    m_api.glGenVertexArrays(1, &m_texVao);
    m_api.glBindVertexArray(m_texVao);
    m_api.glGenBuffers(1, &m_texVbo);
    m_api.glBindBuffer(GL_ARRAY_BUFFER, m_texVbo);
    m_api.glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(kTexRingVertices * kTexFloatsPerVertex * sizeof(float)),
                       nullptr, GL_STREAM_DRAW);
    const GLsizei texStride = static_cast<GLsizei>(kTexFloatsPerVertex * sizeof(float));
    for (GLuint location = 0; location <= 15; ++location)
    {
        // Location 0 is the vec2 position; locations 1..12 are the vec4 records.
        const GLint size = location == 0 ? 2 : 4;
        const size_t offsetFloats = location == 0 ? 0 : 2 + 4 * (location - 1);
        m_api.glEnableVertexAttribArray(location);
        m_api.glVertexAttribPointer(location, size, GL_FLOAT, GL_FALSE, texStride,
                                    reinterpret_cast<const void *>(offsetFloats * sizeof(float)));
    }
    m_api.glBindVertexArray(0);
    return true;
}

const std::vector<uint32_t> &GlRenderer::IndexMap(uint32_t base, uint32_t bw, uint32_t width, uint32_t height)
{
    for (const IndexMapEntry &entry : m_indexMaps)
    {
        if (entry.base == base && entry.bw == bw && entry.width == width && entry.height == height)
            return entry.map;
    }
    constexpr size_t kMaxEntries = 8;
    if (m_indexMaps.size() >= kMaxEntries)
        m_indexMaps.erase(m_indexMaps.begin());

    IndexMapEntry entry{base, bw, width, height, {}};
    entry.map.resize(static_cast<size_t>(width) * height);
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
            entry.map[static_cast<size_t>(y) * width + x] = GSMem::CT32WordIndex(base, bw, x, y);
    }
    m_indexMaps.push_back(std::move(entry));
    return m_indexMaps.back().map;
}

// src points at the first pixel of the rectangle, with srcStride words per row.
void GlRenderer::Scatter(uint8_t *vram, const uint32_t *src, size_t srcStride, int32_t x0, int32_t y0, int32_t rw,
                         int32_t rh, uint32_t width, const std::vector<uint32_t> &map)
{
    for (int32_t r = 0; r < rh; ++r)
    {
        const uint32_t *row = src + static_cast<size_t>(r) * srcStride;
        const size_t y = static_cast<size_t>(y0 + r);
        for (int32_t c = 0; c < rw; ++c)
        {
            const uint32_t word = row[c];
            const uint32_t index = map[y * width + static_cast<size_t>(x0 + c)];
            std::memcpy(vram + static_cast<size_t>(index) * sizeof(word), &word, sizeof(word));
        }
    }
}

void GlRenderer::DeleteTargetObjects(Target &target)
{
    if (target.depth != 0)
        m_api.glDeleteTextures(1, &target.depth);
    target.depth = 0;
    target.zValid = false;
    target.zWritten = false;
    target.zDirty = Rect{};
    if (target.fbo != 0)
        m_api.glDeleteFramebuffers(1, &target.fbo);
    if (target.texture != 0)
        m_api.glDeleteTextures(1, &target.texture);
    target.fbo = 0;
    target.texture = 0;
    target.valid = false;
}

// Creates an empty target for a frame and returns its index, or -1. Evicts the
// least recently used cached frame when the cache is full. Owner thread only.
int GlRenderer::CreateTarget(uint32_t base, uint32_t bw, uint32_t width, uint32_t height)
{
    if (m_targets.size() >= kMaxTargets)
    {
        size_t victim = 0;
        for (size_t i = 1; i < m_targets.size(); ++i)
        {
            if (m_targets[i].lastUse < m_targets[victim].lastUse)
                victim = i;
        }
        DeleteTargetObjects(m_targets[victim]);
        m_targets.erase(m_targets.begin() + static_cast<std::ptrdiff_t>(victim));
    }

    GLuint texture = 0;
    m_api.glGenTextures(1, &texture);
    m_api.glBindTexture(GL_TEXTURE_2D, texture);
    m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // A little-endian u32 CT32 pixel is already r, g, b, a in memory, so the
    // VRAM words upload as RGBA8 without any conversion.
    m_api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(width), static_cast<GLsizei>(height), 0,
                       GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    m_api.glBindTexture(GL_TEXTURE_2D, 0);

    GLuint depth = 0;
    m_api.glGenTextures(1, &depth);
    m_api.glBindTexture(GL_TEXTURE_2D, depth);
    m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // Packed depth and stencil: the stencil marks GPU-written depth pixels (see ResolveDepth).
    m_api.glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, static_cast<GLsizei>(width),
                       static_cast<GLsizei>(height), 0, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, nullptr);
    m_api.glBindTexture(GL_TEXTURE_2D, 0);

    GLuint fbo = 0;
    m_api.glGenFramebuffers(1, &fbo);
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    m_api.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    m_api.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    // New marks start empty. The clear is scissored, and draws set their own scissor later.
    const GLint zeroStencil = 0;
    m_api.glScissor(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    m_api.glStencilMask(0xFFu);
    m_api.glClearBufferiv(GL_STENCIL, 0, &zeroStencil);
    const GLenum status = m_api.glCheckFramebufferStatus(GL_FRAMEBUFFER);
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        m_api.glDeleteFramebuffers(1, &fbo);
        m_api.glDeleteTextures(1, &texture);
        m_api.glDeleteTextures(1, &depth);
        return -1;
    }

    Target target;
    target.base = base;
    target.bw = bw;
    target.width = width;
    target.height = height;
    PageSpan(base, bw, GS_PSM_CT32, 0, static_cast<int32_t>(height) - 1, target.pageLo, target.pageHi);
    target.fbo = fbo;
    target.texture = texture;
    target.depth = depth;
    m_targets.push_back(target);
    return static_cast<int>(m_targets.size() - 1);
}

// Re-uploads the whole frame from VRAM into the target's texture. Owner thread only.
void GlRenderer::UploadFull(uint8_t *vram, Target &target)
{
    // The upload reads VRAM over the target's pages, so parked depth over them reaches VRAM first.
    {
        uint32_t lo = 0;
        uint32_t hi = 0;
        PageSpan(target.base, target.bw, GS_PSM_CT32, 0, static_cast<int32_t>(target.height) - 1, lo, hi);
        FlushParkedRange(vram, lo, hi, 1);
    }
    const GlStatClock start = GlStatStart();
    const std::vector<uint32_t> &map = IndexMap(target.base, target.bw, target.width, target.height);
    if (SwitchTrace::On())
        SwitchTrace::OnEntryUpload(target.base, target.bw, 0, 0, static_cast<int32_t>(target.width) - 1,
                                   static_cast<int32_t>(target.height) - 1);
    m_staging.resize(static_cast<size_t>(target.width) * target.height);
    for (size_t i = 0; i < m_staging.size(); ++i)
        std::memcpy(&m_staging[i], vram + static_cast<size_t>(map[i]) * sizeof(uint32_t), sizeof(uint32_t));

    m_api.glBindTexture(GL_TEXTURE_2D, target.texture);
    m_api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(target.width), static_cast<GLsizei>(target.height),
                          GL_RGBA, GL_UNSIGNED_BYTE, m_staging.data());
    m_api.glBindTexture(GL_TEXTURE_2D, 0);
    target.valid = true;
    GlStatAdd(GlStat::UploadFull, start, target.height,
              static_cast<uint64_t>(target.width) * target.height * sizeof(uint32_t));
}

// Re-uploads only the page rows that VRAM changed since the texture last matched it. The
// caller guarantees these rows hold no unwritten GPU work (see ResolveIfDirtyOverlaps).
void GlRenderer::UploadStaleRows(uint8_t *vram, Target &target)
{
    for (uint32_t row = 0; row < 32u; ++row)
    {
        if ((target.staleRows & (1u << row)) == 0u)
            continue;
        const int32_t y0 = static_cast<int32_t>(row * kPageRows);
        if (y0 >= static_cast<int32_t>(target.height))
            break;
        const int32_t y1 = std::min<int32_t>(y0 + static_cast<int32_t>(kPageRows) - 1, static_cast<int32_t>(target.height) - 1);
        UploadRect(vram, 0, y0, static_cast<int32_t>(target.width) - 1, y1);
    }
    target.staleRows = 0;
}

// Lazy form of UploadStaleRows: re-uploads only the stale bands that meet rows y0..y1, merging
// adjacent stale bands into one UploadRect. A band is re-uploaded whole, so the rows of a band that
// the caller does not touch also match VRAM from then on. Bits of uploaded bands are cleared; the
// rest stay stale until a draw, sample or readback reaches them.
void GlRenderer::UploadStaleRowsIn(uint8_t *vram, int32_t y0, int32_t y1)
{
    if (m_active < 0)
        return;
    Target &target = m_targets[static_cast<size_t>(m_active)];
    const int32_t height = static_cast<int32_t>(target.height);
    if (target.staleRows == 0u || y1 < y0 || y0 >= height || y1 < 0)
        return;
    const uint32_t first = static_cast<uint32_t>(std::max<int32_t>(y0, 0)) / kPageRows;
    const uint32_t last = std::min<uint32_t>(static_cast<uint32_t>(std::min<int32_t>(y1, height - 1)) / kPageRows, 31u);
    uint32_t row = first;
    while (row <= last)
    {
        if ((target.staleRows & (1u << row)) == 0u)
        {
            ++row;
            continue;
        }
        uint32_t end = row;
        while (end < last && (target.staleRows & (1u << (end + 1))) != 0u)
            ++end;
        const int32_t runY0 = static_cast<int32_t>(row * kPageRows);
        const int32_t runY1 = std::min<int32_t>(static_cast<int32_t>((end + 1) * kPageRows) - 1, height - 1);
        UploadRect(vram, 0, runY0, static_cast<int32_t>(target.width) - 1, runY1);
        for (uint32_t r = row; r <= end; ++r)
            target.staleRows &= ~(1u << r);
        row = end + 1;
    }
}

bool GlRenderer::ActivateTarget(uint8_t *vram, uint32_t base, uint32_t bw, uint32_t width, uint32_t height)
{
    const Target *active = ActiveTarget();
    if (active == nullptr || active->base != base || active->bw != bw || active->width != width ||
        active->height != height)
    {
        // Leave the previous frame's GPU pixels in VRAM before switching away.
        FlushPatch(vram);
        // The leaving target's pending colour and depth stay on the GPU when lazy, stamped with their park time.
        if (m_active >= 0)
            m_targets[static_cast<size_t>(m_active)].zParkSeq = ++m_clock;
        if (g_lazySwitchOn)
            ParkActive(vram, !g_lazyZOn);
        else
            ReadbackActive(vram, GlStat::ReadTargetSwitch, !g_lazyZOn);
        m_active = -1;

        int index = -1;
        for (size_t i = 0; i < m_targets.size(); ++i)
        {
            const Target &t = m_targets[i];
            if (t.base == base && t.bw == bw && t.width == width && t.height == height)
            {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index < 0)
        {
            // CreateTarget evicts the least recently used target. Its parked rows reach VRAM first.
            size_t victim = 0;
            for (size_t i = 1; i < m_targets.size(); ++i)
            {
                if (m_targets[i].lastUse < m_targets[victim].lastUse)
                    victim = i;
            }
            if (m_targets.size() >= kMaxTargets && (m_targets[victim].zWritten || !m_targets[victim].colourParked.empty()))
            {
                WriteParkedColour(vram, victim);
                if (m_targets[victim].zWritten)
                {
                    const Rect zr = m_targets[victim].zDirty;
                    ResolveDepth(vram, victim, zr.x0, zr.y0, zr.x1 - zr.x0 + 1, zr.y1 - zr.y0 + 1);
                }
            }
            index = CreateTarget(base, bw, width, height);
            if (index < 0)
                return false;
        }
        m_active = index;
        // Rows parked on the GPU are this target's own drawn rows: they become its pending rows again, with no upload.
        Target &entered = m_targets[static_cast<size_t>(index)];
        if (!entered.colourParked.empty())
        {
            UniteRect(flushedDirty, entered.colourParked.x0, entered.colourParked.x1, entered.colourParked.y0,
                      entered.colourParked.y1);
            entered.colourParked = Rect{};
        }
        if (SwitchTrace::On())
            SwitchTrace::OnEnter(base, bw, width, height, m_targets[static_cast<size_t>(index)].valid);
        m_stateTarget = -1;
    }

    Target &target = m_targets[static_cast<size_t>(m_active)];
    target.lastUse = ++m_clock;
    if (!target.valid)
    {
        UploadFull(vram, target);
        target.staleRows = 0;
        m_patchPending = false;
    }
    else if (target.staleRows != 0u && !g_lazyRowsOn)
    {
        UploadStaleRows(vram, target);
    }
    return true;
}

void GlRenderer::UniteRect(Rect &into, int32_t x0, int32_t x1, int32_t y0, int32_t y1)
{
    if (into.empty())
    {
        into = Rect{x0, x1, y0, y1};
        return;
    }
    into.x0 = std::min(into.x0, x0);
    into.x1 = std::max(into.x1, x1);
    into.y0 = std::min(into.y0, y0);
    into.y1 = std::max(into.y1, y1);
}

void GlRenderer::MarkDirty(int32_t x0, int32_t x1, int32_t y0, int32_t y1)
{
    UniteRect(pendingDirty, x0, x1, y0, y1);
}

void GlRenderer::BindTargetState(const Target &target)
{
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    m_api.glViewport(0, 0, static_cast<GLsizei>(target.width), static_cast<GLsizei>(target.height));
    m_api.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    m_colorMask = 0xFu;
    m_stateTarget = m_active;
}

void GlRenderer::FlushPending()
{
    if (pendingRanges.empty())
        return;
    const GlStatClock start = GlStatStart();
    const uint64_t drawRanges = pendingRanges.size();
    const uint64_t vertexBytes = (pendingVertices.size() + pendingTexVertices.size()) * sizeof(float);
    if (m_stateTarget != m_active)
        BindTargetState(m_targets[static_cast<size_t>(m_active)]);

    // Both streams are uploaded before the first draw, so every draw reads the
    // vertices it was queued with.
    const size_t base = UploadRing(m_vbo, pendingVertices, kFloatsPerVertex, kRingVertices, m_ringUsed);
    const size_t texBase = UploadRing(m_texVbo, pendingTexVertices, kTexFloatsPerVertex, kTexRingVertices, m_texRingUsed);
    const Target &target = m_targets[static_cast<size_t>(m_active)];
    const GLfloat invW = 2.0f / static_cast<GLfloat>(target.width);
    const GLfloat invH = 2.0f / static_cast<GLfloat>(target.height);

    // Draws stay in submission order, so overlapping primitives still end up with
    // last-writer-wins results. Each draw sets its own scissor; the colour mask is
    // only changed when it differs from the bound state.
    for (const DrawRange &range : pendingRanges)
    {
        m_api.glScissor(range.x, range.y, range.width, range.height);
        if (range.colorMask != m_colorMask)
        {
            m_api.glColorMask((range.colorMask & 1u) ? GL_TRUE : GL_FALSE, (range.colorMask & 2u) ? GL_TRUE : GL_FALSE,
                              (range.colorMask & 4u) ? GL_TRUE : GL_FALSE, (range.colorMask & 8u) ? GL_TRUE : GL_FALSE);
            m_colorMask = range.colorMask;
        }
        const GLuint program = range.textured ? m_texProgram : m_program;
        if (m_boundProgram != program)
        {
            m_api.glUseProgram(program);
            m_boundProgram = program;
        }
        m_api.glBindVertexArray(range.textured ? m_texVao : m_vao);
        m_api.glUniform2f(range.textured ? m_texInvSizeLocation : m_invSizeLocation, invW, invH);
        if (range.textured)
        {
            m_api.glActiveTexture(GL_TEXTURE0);
            m_api.glBindTexture(GL_TEXTURE_2D, range.texture);
            if (range.blend)
            {
                // Earlier writes must reach the frame texture before this draw reads it as the destination.
                m_api.glTextureBarrier();
                m_api.glActiveTexture(GL_TEXTURE1);
                m_api.glBindTexture(GL_TEXTURE_2D, target.texture);
                m_api.glActiveTexture(GL_TEXTURE0);
                m_destBound = true;
            }
            else if (m_destBound)
            {
                m_api.glActiveTexture(GL_TEXTURE1);
                m_api.glBindTexture(GL_TEXTURE_2D, 0);
                m_api.glActiveTexture(GL_TEXTURE0);
                m_destBound = false;
            }
        }
        if (range.depthTest)
        {
            if (!m_depthTestOn)
            {
                m_api.glEnable(GL_DEPTH_TEST);
                m_depthTestOn = true;
            }
            if (m_depthFunc != range.depthFunc)
            {
                m_api.glDepthFunc(range.depthFunc);
                m_depthFunc = range.depthFunc;
            }
        }
        else if (m_depthTestOn)
        {
            m_api.glDisable(GL_DEPTH_TEST);
            m_depthTestOn = false;
        }
        if (range.depthMask != m_depthMaskOn)
        {
            m_api.glDepthMask(range.depthMask ? GL_TRUE : GL_FALSE);
            m_depthMaskOn = range.depthMask;
        }
        if (range.stencilWrite != m_stencilWriteOn)
        {
            if (range.stencilWrite)
            {
                m_api.glEnable(GL_STENCIL_TEST);
                m_api.glStencilFunc(GL_ALWAYS, 1, 0xFFu);
                m_api.glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
                m_api.glStencilMask(0xFFu);
            }
            else
            {
                m_api.glDisable(GL_STENCIL_TEST);
            }
            m_stencilWriteOn = range.stencilWrite;
        }
        const size_t streamBase = range.textured ? texBase : base;
        m_api.glDrawArrays(GL_TRIANGLES, range.first + static_cast<GLint>(streamBase), range.count);
    }

    UniteRect(flushedDirty, pendingDirty.x0, pendingDirty.x1, pendingDirty.y0, pendingDirty.y1);
    pendingDirty = Rect{};
    pendingVertices.clear();
    pendingTexVertices.clear();
    pendingRanges.clear();
    for (GLuint name : m_scratch)
        m_api.glDeleteTextures(1, &name);
    m_scratch.clear();
    // The copies this batch read are free now: keep up to a few of them for the next copies of the same size.
    for (const CopyTexture &c : m_copyUsed)
    {
        if (m_copyPool.size() < 16u)
            m_copyPool.push_back(c);
        else
            m_api.glDeleteTextures(1, &c.name);
    }
    m_copyUsed.clear();
    GlStatAdd(GlStat::SubmitFlush, start, drawRanges, vertexBytes);
}

void GlRenderer::MarkZWritten(int32_t x0, int32_t x1, int32_t y0, int32_t y1)
{
    if (m_active < 0)
        return;
    Target &target = m_targets[static_cast<size_t>(m_active)];
    target.zWritten = true;
    // The Z writes of a draw cover the same scissor rectangle as its colour dirty rectangle.
    UniteRect(target.zDirty, x0, x1, y0, y1);
}

// Points the active target's depth mirror at the Z buffer (zbp, zpsm) and prepares its pages
// for a depth draw. Only a depth test reads mirror values, so VRAM is read only for depth tests
// (testsDepth); a Z-writing draw overwrites what it covers and VRAM is read only when needed.
// Returns false when pending GPU depth could not be written back, so the draw goes to the CPU.
bool GlRenderer::PrepareDepth(uint8_t *vram, uint32_t zbp, uint8_t zpsm, bool testsDepth, const Rect &draw)
{
    if (m_active < 0)
        return false;
    if (!m_targets[static_cast<size_t>(m_active)].zValid || m_targets[static_cast<size_t>(m_active)].zbp != zbp ||
        m_targets[static_cast<size_t>(m_active)].zpsm != zpsm)
    {
        // GPU depth writes reach VRAM under the old Z buffer before the mirror moves.
        if (m_targets[static_cast<size_t>(m_active)].zWritten)
            ResolveActiveDepth(vram, GlStat::ReadDepthPrepare);
        if (m_targets[static_cast<size_t>(m_active)].zWritten)
            return false;
        SetDepthMirror(m_targets[static_cast<size_t>(m_active)], zbp, zpsm);
    }
    Target &target = m_targets[static_cast<size_t>(m_active)];
    // A depth test reads the mirror only under the draw, so only the stale pages the draw meets are re-read; stale pages
    // elsewhere (say, rows of the Z buffer that another frame's colour pages overlap) stay stale until a draw needs them.
    if (testsDepth && std::any_of(target.zStalePages.begin(), target.zStalePages.end(), [](uint8_t f) { return f != 0u; }))
    {
        // Re-reading a page would overwrite GPU depth that is not in VRAM yet, so resolve first.
        if (target.zWritten && StaleDepthMeetsPending(target, draw))
            ResolveActiveDepth(vram, GlStat::ReadDepthPrepare);
        if (target.zWritten && StaleDepthMeetsPending(target, draw))
            return false;
        // The stale pages are read from VRAM, so parked depth over them reaches VRAM first.
        // Only the stale pages under the draw are read, so only parked depth over those pages must land first.
        {
            uint32_t across, pageW, pageH, ax0, ax1, ay0, ay1;
            ZPagesUnder(target, draw, across, pageW, pageH, ax0, ax1, ay0, ay1);
            uint32_t first = 0xFFFFFFFFu;
            uint32_t last = 0u;
            for (size_t k = 0; k < target.zStalePages.size(); ++k)
            {
                if (target.zStalePages[k] == 0u)
                    continue;
                const uint32_t px = static_cast<uint32_t>(k) % across;
                const uint32_t py = static_cast<uint32_t>(k) / across;
                if (px < ax0 || px > ax1 || py < ay0 || py > ay1)
                    continue;
                first = std::min<uint32_t>(first, static_cast<uint32_t>(k));
                last = std::max<uint32_t>(last, static_cast<uint32_t>(k));
            }
            if (first != 0xFFFFFFFFu)
                FlushParkedRange(vram, target.zPageLo + first, target.zPageLo + last + 1u, 3);
        }
        UploadStaleDepthRows(vram, target, draw);
    }
    return true;
}

// The mirror of Z buffer (zbp, zpsm) holds no VRAM copy yet, so every page is stale until a depth
// test reads it.
void GlRenderer::SetDepthMirror(Target &target, uint32_t zbp, uint8_t zpsm)
{
    target.zbp = zbp;
    target.zpsm = zpsm;
    PageSpan(zbp, target.bw, target.zpsm, 0, static_cast<int32_t>(target.height) - 1, target.zPageLo, target.zPageHi);
    target.zStalePages.assign(target.zPageHi - target.zPageLo, 1u);
    target.zValid = true;
}

// Re-reads only the Z pages that a write has covered since the last upload. A page is one
// Z-psm page (64x64 for Z16S), so a small write re-reads one page, not a whole page row.
// Stale-page index range of a pixel rectangle: pages [px0, px1] x [py0, py1] in the Z buffer's page grid.
bool GlRenderer::ZPagesUnder(const Target &target, const Rect &area, uint32_t &across, uint32_t &pageW, uint32_t &pageH, uint32_t &px0,
                        uint32_t &px1, uint32_t &py0, uint32_t &py1)
{
    PsmPageSize(target.zpsm, pageW, pageH);
    across = PagesAcross(target.bw, pageW);
    if (area.empty())
    {
        px0 = 0u;
        px1 = across - 1u;
        py0 = 0u;
        py1 = 0xFFFFFFFFu;
        return true;
    }
    px0 = static_cast<uint32_t>(std::max<int32_t>(area.x0, 0)) / pageW;
    px1 = std::min<uint32_t>(static_cast<uint32_t>(std::max<int32_t>(area.x1, 0)) / pageW, across - 1u);
    py0 = static_cast<uint32_t>(std::max<int32_t>(area.y0, 0)) / pageH;
    py1 = static_cast<uint32_t>(std::max<int32_t>(area.y1, 0)) / pageH;
    return true;
}

bool GlRenderer::StaleDepthMeetsPending(const Target &target, const Rect &area) const
{
    if (target.zDirty.empty())
        return false;
    uint32_t across, pageW, pageH, ax0, ax1, ay0, ay1, dx0, dx1, dy0, dy1;
    ZPagesUnder(target, area, across, pageW, pageH, ax0, ax1, ay0, ay1);
    ZPagesUnder(target, target.zDirty, across, pageW, pageH, dx0, dx1, dy0, dy1);
    for (size_t k = 0; k < target.zStalePages.size(); ++k)
    {
        if (target.zStalePages[k] == 0u)
            continue;
        const uint32_t px = static_cast<uint32_t>(k) % across;
        const uint32_t py = static_cast<uint32_t>(k) / across;
        if (px >= ax0 && px <= ax1 && py >= ay0 && py <= ay1 && px >= dx0 && px <= dx1 && py >= dy0 && py <= dy1)
            return true;
    }
    return false;
}

void GlRenderer::UploadStaleDepthRows(uint8_t *vram, Target &target, const Rect &area)
{
    uint32_t across, pageW, pageH, ax0, ax1, ay0, ay1;
    ZPagesUnder(target, area, across, pageW, pageH, ax0, ax1, ay0, ay1);
    for (size_t k = 0; k < target.zStalePages.size(); ++k)
    {
        if (target.zStalePages[k] == 0u)
            continue;
        // zPageLo is the Z buffer's first page (row 0), so index k is also its page index in the buffer.
        const uint32_t rel = static_cast<uint32_t>(k);
        const uint32_t px = rel % across;
        const uint32_t py = rel / across;
        if (px < ax0 || px > ax1 || py < ay0 || py > ay1)
            continue;
        target.zStalePages[k] = 0u;
        const uint32_t x0 = px * pageW;
        const uint32_t y0 = py * pageH;
        if (x0 >= target.width || y0 >= target.height)
            continue;
        UploadDepthRect(vram, target, x0, y0, std::min(pageW, target.width - x0), std::min(pageH, target.height - y0));
    }
}

// Re-reads the w x h Z rectangle at (x0, y0) of the mirror from VRAM.
void GlRenderer::UploadDepthRect(uint8_t *vram, Target &target, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h)
{
    const GlStatClock start = GlStatStart();
    if (SwitchTrace::On())
        SwitchTrace::OnDepthRead(target.zbp, target.zpsm, static_cast<int32_t>(x0), static_cast<int32_t>(y0),
                                 static_cast<int32_t>(x0 + w - 1), static_cast<int32_t>(y0 + h - 1));
    // Two words per texel: the float depth, then the stencil word, which is zero. No stencil
    // marks are pending here because callers resolve them before a re-read.
    m_depthStaging.resize(static_cast<size_t>(w) * h * 2u);
    for (uint32_t y = 0; y < h; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
        {
            // Stored Z values are below 2^24, so the division is exact in float.
            const uint32_t z = ReadDepthValue(target.zpsm, vram, target.zbp, target.bw, x0 + x, y0 + y);
            const size_t texel = (static_cast<size_t>(y) * w + x) * 2u;
            m_depthStaging[texel] = static_cast<float>(z) / 16777216.0f;
            m_depthStaging[texel + 1u] = 0.0f;
        }
    }
    m_api.glBindTexture(GL_TEXTURE_2D, target.depth);
    m_api.glTexSubImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(x0), static_cast<GLint>(y0), static_cast<GLsizei>(w),
                          static_cast<GLsizei>(h), GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV,
                          m_depthStaging.data());
    m_api.glBindTexture(GL_TEXTURE_2D, 0);
    GlStatAdd(GlStat::UploadDepth, start, h, static_cast<uint64_t>(w) * h * 2u * sizeof(float));
}

void GlRenderer::ResolveDepth(uint8_t *vram, size_t index, int32_t x0, int32_t y0, int32_t rw, int32_t rh)
{
    Target &target = m_targets[index];
    const size_t count = static_cast<size_t>(rw) * static_cast<size_t>(rh);
    m_depthStaging.resize(count);
    m_stencilStaging.resize(count);
    const GlStatClock depthStart = GlStatStart();
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    m_api.glReadPixels(x0, y0, rw, rh, GL_DEPTH_COMPONENT, GL_FLOAT, m_depthStaging.data());
    m_api.glReadPixels(x0, y0, rw, rh, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, m_stencilStaging.data());
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_stateTarget = -1;
    GlStatAdd(GlStat::DepthResolve, depthStart, static_cast<uint64_t>(rh), static_cast<uint64_t>(count) * 5u);
    if (SwitchTrace::On())
    {
        uint64_t wr = 0;
        for (size_t i = 0; i < count; ++i)
            wr += m_stencilStaging[i] != 0 ? 1u : 0u;
        SwitchTrace::OnDepthResolve(target.zbp, target.bw, target.zpsm, x0, y0, x0 + rw - 1, y0 + rh - 1, wr);
    }
    for (int32_t r = 0; r < rh; ++r)
    {
        for (int32_t c = 0; c < rw; ++c)
        {
            const size_t i = static_cast<size_t>(r) * rw + c;
            // Unmarked pixels were not written by the GPU, so VRAM already holds their depth.
            if (m_stencilStaging[i] == 0)
                continue;
            const float depth = m_depthStaging[i];
            const uint32_t z = static_cast<uint32_t>(depth * 16777216.0f + 0.5f);
            WriteDepthValue(target.zpsm, vram, target.zbp, target.bw, static_cast<uint32_t>(x0 + c),
                            static_cast<uint32_t>(y0 + r), z);
        }
    }
    if (MmDbgOn())
    {
        MmDbgEntry e;
        e.framed = true;
        e.base = target.zbp;
        e.bw = target.bw;
        e.psm = target.zpsm;
        e.y0 = y0;
        e.y1 = y0 + rh - 1;
        std::ostringstream os;
        os << "READBACK[depth] zbp=" << target.zbp << " zpsm=" << int(target.zpsm) << " rows " << y0 << ".." << (y0 + rh - 1);
        e.text = os.str();
        MmDbgPush(std::move(e));
    }
    target.zWritten = false;
    target.zDirty = Rect{};
    ClearStencilRect(target, x0, y0, rw, rh);
    // The Z rows just written are VRAM truth, so other frames and textures over them are stale.
    InvalidateOverlapping(target.zbp, target.bw, target.zpsm, y0, y0 + rh - 1, static_cast<int32_t>(index));
}

// Writes the parked colour and depth of every target that meets pages [lo, hi) to VRAM, oldest park first. Colour
// comes before depth, as the eager switch readback wrote them. Pages neither flush: a parked target whose rows lie
// elsewhere stays parked. `site` only labels the PARKFLUSH counters.
void GlRenderer::FlushParkedRange(uint8_t *vram, uint32_t lo, uint32_t hi, size_t site)
{
    std::vector<size_t> parked;
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        const Target &t = m_targets[i];
        if (static_cast<int>(i) == m_active)
            continue;
        const bool colour = !t.colourParked.empty() &&
                            FramePagesOverlap(t.base, t.bw, GS_PSM_CT32, t.colourParked.y0, t.colourParked.y1, lo, hi);
        const bool depth = t.zWritten && FramePagesOverlap(t.zbp, t.bw, t.zpsm, t.zDirty.y0, t.zDirty.y1, lo, hi);
        if (colour || depth)
            parked.push_back(i);
    }
    std::sort(parked.begin(), parked.end(),
              [this](size_t a, size_t b) { return m_targets[a].zParkSeq < m_targets[b].zParkSeq; });
    if (!parked.empty())
    {
        g_parkResolved += parked.size();
        ++g_parkSiteWork[site < 13 ? site : 0];
    }
    for (size_t i : parked)
    {
        Target &t = m_targets[i];
        const bool colour = !t.colourParked.empty() &&
                            FramePagesOverlap(t.base, t.bw, GS_PSM_CT32, t.colourParked.y0, t.colourParked.y1, lo, hi);
        const bool depth = t.zWritten && FramePagesOverlap(t.zbp, t.bw, t.zpsm, t.zDirty.y0, t.zDirty.y1, lo, hi);
        if (colour)
            WriteParkedColour(vram, i);
        if (depth)
        {
            const Rect zr = t.zDirty;
            ResolveDepth(vram, i, zr.x0, zr.y0, zr.x1 - zr.x0 + 1, zr.y1 - zr.y0 + 1);
        }
    }
}

void GlRenderer::FlushParkedDepth(uint8_t *vram, size_t site)
{
    FlushParkedRange(vram, 0u, 0xFFFFFFFFu, site);
}

void GlRenderer::ParkActive(uint8_t *vram, bool withDepth)
{
    if (m_active < 0)
        return;
    Target &target = m_targets[static_cast<size_t>(m_active)];
    if (!pendingDirty.empty() || !flushedDirty.empty())
    {
        // The texture must hold the queued draws before it is parked. Its stale bands in the parked rows must match
        // VRAM first, because the parked rows are later written back from the texture as a whole.
        FlushPending();
        if (!pendingDirty.empty())
            UniteRect(flushedDirty, pendingDirty.x0, pendingDirty.x1, pendingDirty.y0, pendingDirty.y1);
        pendingDirty = Rect{};
        if (!flushedDirty.empty())
        {
            UploadStaleRowsIn(vram, flushedDirty.y0, flushedDirty.y1);
            if (target.colourParked.empty())
                target.colourParked = flushedDirty;
            else
                UniteRect(target.colourParked, flushedDirty.x0, flushedDirty.x1, flushedDirty.y0, flushedDirty.y1);
            // The parked rows are newer than any texture decoded from VRAM over them, and other targets' copies of those
            // rows are stale: both go stale now, not when the rows are finally written (which only the eager readback did).
            InvalidateOverlapping(target.base, target.bw, GS_PSM_CT32, flushedDirty.y0, flushedDirty.y1, m_active);
            flushedDirty = Rect{};
        }
    }
    if (withDepth)
        ReadbackActive(vram, GlStat::ReadTargetSwitch, true);
    else if (target.zWritten && !target.zDirty.empty())
        InvalidateOverlapping(target.zbp, target.bw, target.zpsm, target.zDirty.y0, target.zDirty.y1, m_active);
}

void GlRenderer::WriteParkedColour(uint8_t *vram, size_t index)
{
    Target &target = m_targets[index];
    const Rect r = target.colourParked;
    if (r.empty())
        return;
    const GlStatClock start = GlStatStart();
    const int32_t rw = r.x1 - r.x0 + 1;
    const int32_t rh = r.y1 - r.y0 + 1;
    const std::vector<uint32_t> &map = IndexMap(target.base, target.bw, target.width, target.height);
    m_staging.resize(static_cast<size_t>(rw) * rh);
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    m_api.glReadPixels(r.x0, r.y0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, m_staging.data());
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_stateTarget = -1;
    Scatter(vram, m_staging.data(), static_cast<size_t>(rw), r.x0, r.y0, rw, rh, target.width, map);
    target.colourParked = Rect{};
    // The rows just written are VRAM truth now, so other cached frames over them are stale.
    InvalidateOverlapping(target.base, target.bw, GS_PSM_CT32, r.y0, r.y1, static_cast<int32_t>(index));
    GlStatAdd(GlStat::ReadTargetSwitch, start, static_cast<uint64_t>(rh), static_cast<uint64_t>(rw) * rh * sizeof(uint32_t));
}

// True when a parked target's colour or pending depth lies in pages [lo, hi).
bool GlRenderer::ParkedDepthOverlaps(uint32_t lo, uint32_t hi) const
{
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        const Target &t = m_targets[i];
        if (static_cast<int>(i) == m_active)
            continue;
        if (t.zWritten && FramePagesOverlap(t.zbp, t.bw, t.zpsm, t.zDirty.y0, t.zDirty.y1, lo, hi))
            return true;
        if (!t.colourParked.empty() &&
            FramePagesOverlap(t.base, t.bw, GS_PSM_CT32, t.colourParked.y0, t.colourParked.y1, lo, hi))
            return true;
    }
    return false;
}

// Clears the stencil marks in a rectangle of the target, after ResolveDepth has consumed them.
void GlRenderer::ClearStencilRect(const Target &target, int32_t x0, int32_t y0, int32_t rw, int32_t rh)
{
    const GLint zeroStencil = 0;
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    m_api.glScissor(x0, y0, rw, rh);
    m_api.glStencilMask(0xFFu);
    m_api.glClearBufferiv(GL_STENCIL, 0, &zeroStencil);
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_stateTarget = -1;
}

bool GlRenderer::ResolveActiveDepth(uint8_t *vram, GlStat reason)
{
    if (m_active < 0 || !IsOwnerThread() || !m_targets[static_cast<size_t>(m_active)].zWritten)
        return false;
    // Submit what is queued so the depth holds every draw.
    FlushPatch(vram);
    FlushPending();
    const Target &at = m_targets[static_cast<size_t>(m_active)];
    const Rect zr = at.zDirty;
    const GlStatClock start = GlStatStart();
    // Parked depth over these pages is older, so it reaches VRAM first.
    uint32_t lo = 0;
    uint32_t hi = 0;
    PageSpan(at.zbp, at.bw, at.zpsm, zr.y0, zr.y1, lo, hi);
    FlushParkedRange(vram, lo, hi, 5);
    ResolveDepth(vram, static_cast<size_t>(m_active), zr.x0, zr.y0, zr.x1 - zr.x0 + 1, zr.y1 - zr.y0 + 1);
    GlStatAdd(reason, start, static_cast<uint64_t>(zr.y1 - zr.y0 + 1), static_cast<uint64_t>(zr.x1 - zr.x0 + 1) * (zr.y1 - zr.y0 + 1) * 5u);
    return true;
}

bool GlRenderer::ReadbackActive(uint8_t *vram, GlStat reason, bool withDepth)
{
    // Owner thread only. Other threads never read the GPU: GSGlBackend::ResolveTarget
    // turns their reads into a request for the owner to resolve.
    if (m_active < 0 || !IsOwnerThread())
        return false;
    const bool depthRequested = withDepth && m_targets[static_cast<size_t>(m_active)].zWritten;
    if (pendingDirty.empty() && flushedDirty.empty() && !depthRequested)
        return false;
    // Submit what is queued, then read back the rows the GPU has drawn.
    FlushPatch(vram);
    FlushPending();
    // Colour rows written over pages that parked depth covers: that depth is older, so it reaches VRAM first.
    // Only the pages of the rows the readback writes matter, not the whole target.
    if (!flushedDirty.empty())
    {
        const Target &at = m_targets[static_cast<size_t>(m_active)];
        uint32_t lo = 0;
        uint32_t hi = 0;
        PageSpan(at.base, at.bw, GS_PSM_CT32, flushedDirty.y0, flushedDirty.y1, lo, hi);
        FlushParkedRange(vram, lo, hi, 4);
    }
    // The readback covers the dirty bounding box, which can include stale bands no draw reached.
    // Those must match VRAM before glReadPixels, or the scatter would write old texels back.
    if (!flushedDirty.empty())
        UploadStaleRowsIn(vram, flushedDirty.y0, flushedDirty.y1);
    const bool depthDue = withDepth && m_targets[static_cast<size_t>(m_active)].zWritten;
    if (flushedDirty.empty() && !depthDue)
        return false;

    const Target target = m_targets[static_cast<size_t>(m_active)];
    // Timed from the first GL call: includes the GPU work it waits for, the depth readback
    // when Z is pending, and the scatter into VRAM. Excludes FlushPending (SubmitFlush).
    const GlStatClock readStart = GlStatStart();
    uint64_t rows = 0;
    uint64_t bytes = 0;
    if (!flushedDirty.empty())
    {
        const int32_t x0 = flushedDirty.x0;
        const int32_t y0 = flushedDirty.y0;
        const int32_t y1 = flushedDirty.y1;
        const int32_t rw = flushedDirty.x1 - flushedDirty.x0 + 1;
        const int32_t rh = flushedDirty.y1 - flushedDirty.y0 + 1;
        const std::vector<uint32_t> &map = IndexMap(target.base, target.bw, target.width, target.height);
        m_staging.resize(static_cast<size_t>(rw) * rh);
        if (MmDbgOn())
        {
            MmDbgEntry e;
            e.framed = true;
            e.base = target.base;
            e.bw = target.bw;
            e.psm = GS_PSM_CT32;
            e.y0 = y0;
            e.y1 = y1;
            std::ostringstream os;
            os << "READBACK[" << kGlStatNames[static_cast<size_t>(reason)] << "] frame base=" << target.base << " bw=" << target.bw
               << " rows " << y0 << ".." << y1 << " zWritten=" << target.zWritten << " depthDue=" << depthDue;
            e.text = os.str();
            MmDbgPush(std::move(e));
        }
        m_api.glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
        m_api.glReadPixels(x0, y0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, m_staging.data());
        m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
        m_stateTarget = -1;
        Scatter(vram, m_staging.data(), static_cast<size_t>(rw), x0, y0, rw, rh, target.width, map);
        if (SwitchTrace::On())
            SwitchTrace::OnColourReadback(target.base, target.bw, x0, y0, x0 + rw - 1, y0 + rh - 1, static_cast<size_t>(reason));
        rows += static_cast<uint64_t>(rh);
        bytes += static_cast<uint64_t>(rw) * rh * sizeof(uint32_t);
        // The rows just written are now VRAM truth, so other cached frames over them are stale.
        InvalidateOverlapping(target.base, target.bw, GS_PSM_CT32, y0, y1, m_active);
        flushedDirty = Rect{};
    }
    if (depthDue)
    {
        // Parked depth is older than the active target's, so it reaches VRAM first.
        // Depth goes to VRAM over its own pending rectangle, which may be larger than the colour one.
        const Rect zr = m_targets[static_cast<size_t>(m_active)].zDirty;
        {
            const Target &at = m_targets[static_cast<size_t>(m_active)];
            uint32_t lo = 0;
            uint32_t hi = 0;
            PageSpan(at.zbp, at.bw, at.zpsm, zr.y0, zr.y1, lo, hi);
            FlushParkedRange(vram, lo, hi, 5);
        }
        ResolveDepth(vram, static_cast<size_t>(m_active), zr.x0, zr.y0, zr.x1 - zr.x0 + 1, zr.y1 - zr.y0 + 1);
    }
    GlStatAdd(reason, readStart, rows, bytes);
    return true;
}

void GlRenderer::UploadRect(uint8_t *vram, int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    // The upload reads VRAM over its rows, so parked depth over those pages reaches VRAM first.
    {
        const Target &uploaded = m_targets[static_cast<size_t>(m_active)];
        uint32_t lo = 0;
        uint32_t hi = 0;
        PageSpan(uploaded.base, uploaded.bw, GS_PSM_CT32, y0, y1, lo, hi);
        FlushParkedRange(vram, lo, hi, 6);
    }
    const GlStatClock start = GlStatStart();
    const Target &target = m_targets[static_cast<size_t>(m_active)];
    const int32_t rw = x1 - x0 + 1;
    const int32_t rh = y1 - y0 + 1;
    if (SwitchTrace::On())
        SwitchTrace::OnEntryUpload(target.base, target.bw, x0, y0, x1, y1);
    const std::vector<uint32_t> &map = IndexMap(target.base, target.bw, target.width, target.height);
    m_staging.resize(static_cast<size_t>(rw) * rh);
    for (int32_t r = 0; r < rh; ++r)
    {
        const size_t y = static_cast<size_t>(y0 + r);
        for (int32_t c = 0; c < rw; ++c)
        {
            const uint32_t index = map[y * target.width + static_cast<size_t>(x0 + c)];
            std::memcpy(&m_staging[static_cast<size_t>(r) * rw + c], vram + static_cast<size_t>(index) * sizeof(uint32_t),
                        sizeof(uint32_t));
        }
    }
    m_api.glBindTexture(GL_TEXTURE_2D, target.texture);
    m_api.glTexSubImage2D(GL_TEXTURE_2D, 0, x0, y0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, m_staging.data());
    m_api.glBindTexture(GL_TEXTURE_2D, 0);
    GlStatAdd(GlStat::UploadRect, start, static_cast<uint64_t>(rh), static_cast<uint64_t>(rw) * rh * sizeof(uint32_t));
    if (MmDbgOn())
    {
        MmDbgEntry e;
        e.framed = true;
        e.base = target.base;
        e.bw = target.bw;
        e.psm = GS_PSM_CT32;
        e.y0 = y0;
        e.y1 = y1;
        std::ostringstream os;
        os << "UPLOAD rect frame base=" << target.base << " rows " << y0 << ".." << y1 << " x " << x0 << ".." << x1;
        e.text = os.str();
        MmDbgPush(std::move(e));
    }
}

void GlRenderer::PatchActive(int32_t x0, int32_t y0, int32_t x1, int32_t y1)
{
    if (!m_patchPending)
    {
        m_patchPending = true;
        m_patchX0 = x0;
        m_patchX1 = x1;
        m_patchY0 = y0;
        m_patchY1 = y1;
    }
    else
    {
        m_patchX0 = std::min(m_patchX0, x0);
        m_patchX1 = std::max(m_patchX1, x1);
        m_patchY0 = std::min(m_patchY0, y0);
        m_patchY1 = std::max(m_patchY1, y1);
    }
    const Target &target = m_targets[static_cast<size_t>(m_active)];
    InvalidateOverlapping(target.base, target.bw, GS_PSM_CT32, y0, y1, m_active);
}

void GlRenderer::FlushPatch(uint8_t *vram)
{
    if (!m_patchPending)
        return;
    m_patchPending = false;
    UploadRect(vram, m_patchX0, m_patchY0, m_patchX1, m_patchY1);
}

bool GlRenderer::PatchOverlaps(int32_t x0, int32_t y0, int32_t x1, int32_t y1) const
{
    return m_patchPending && x0 <= m_patchX1 && x1 >= m_patchX0 && y0 <= m_patchY1 && y1 >= m_patchY0;
}

bool GlRenderer::InPendingPatch(int32_t x, int32_t y) const
{
    return m_patchPending && x >= m_patchX0 && x <= m_patchX1 && y >= m_patchY0 && y <= m_patchY1;
}

void GlRenderer::InvalidateOverlapping(uint32_t base, uint32_t bw, uint8_t psm, int32_t y0, int32_t y1, int32_t skip)
{
    uint32_t lo = 0;
    uint32_t hi = 0;
    PageSpan(base, bw, psm, y0, y1, lo, hi);
    InvalidatePageRange(lo, hi, skip, base, bw, psm, y0, y1);
}

void GlRenderer::InvalidatePageRange(uint32_t lo, uint32_t hi, int32_t skip)
{
    InvalidatePageRange(lo, hi, skip, 0, 0, GS_PSM_CT32, 0, -1);
}

void GlRenderer::InvalidatePageRange(uint32_t lo, uint32_t hi, int32_t skip, uint32_t base, uint32_t bw, uint8_t framePsm,
                                     int32_t y0, int32_t y1)
{
    const bool framed = bw != 0u && y1 >= y0;
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        if (static_cast<int32_t>(i) == skip)
            continue;
        Target &t = m_targets[i];
        // Only the page rows this write meets go stale; the rest of the texture still matches VRAM.
        t.staleRows |= FrameRowsMeeting(t.base, t.bw, GS_PSM_CT32, t.height, lo, hi);
        if (t.zValid)
        {
            // Only the Z pages inside [lo, hi) can have changed; the rest of the mirror still matches VRAM.
            const uint32_t zLo = std::max(lo, t.zPageLo);
            const uint32_t zHi = std::min(hi, t.zPageHi);
            for (uint32_t page = zLo; page < zHi; ++page)
                t.zStalePages[page - t.zPageLo] = 1u;
        }
    }
    if (framed)
    {
        for (CachedTexture &texture : m_textures)
        {
            if (texture.valid && FramePagesOverlap(base, bw, framePsm, y0, y1, texture.pageLo, texture.pageHi))
            {
                texture.valid = false;
                if (g_glStatsOn)
                    ++g_texStats.invalidated;
            }
        }
    }
    else
    {
        InvalidateTexturesOverlapping(lo, hi);
    }
    if (m_active >= 0 && !m_targets[static_cast<size_t>(m_active)].valid)
        m_patchPending = false;
}

void GlRenderer::InvalidateAll()
{
    for (Target &t : m_targets)
    {
        t.valid = false;
        t.zValid = false;
    }
    for (CachedTexture &t : m_textures)
        t.valid = false;
    m_patchPending = false;
}

// Texture cache section. Owner thread only.

size_t GlRenderer::UploadRing(GLuint vbo, const std::vector<float> &src, size_t floatsPerVertex, size_t ringVertices, size_t &used)
{
    if (src.empty())
        return used;
    const size_t count = src.size() / floatsPerVertex;
    m_api.glBindBuffer(GL_ARRAY_BUFFER, vbo);
    if (used + count > ringVertices)
    {
        // Orphan the buffer so draws still in flight keep the old contents.
        m_api.glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(ringVertices * floatsPerVertex * sizeof(float)),
                           nullptr, GL_STREAM_DRAW);
        used = 0;
    }
    const size_t base = used;
    m_api.glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(base * floatsPerVertex * sizeof(float)),
                          static_cast<GLsizeiptr>(src.size() * sizeof(float)), src.data());
    used += count;
    return base;
}

// Exact test for a texture laid out like the frame: CT32 at a page-aligned offset with the
// same pitch. Texel (x, y) is then frame pixel (x, y + rowShift). Returns false when the
// layout is not that simple, so the caller keeps the page-level answer.
static bool SampleMeetsDirtyExactly(const TextureKey &key, const GlRenderer::Target &target, const SampleRect &sr,
                                    const GlRenderer::Rect &dirty, bool &meets)
{
    if (key.psm != GS_PSM_CT32 || key.tbw != target.bw || target.bw == 0u)
        return false;
    if ((key.tbp0 & 31u) != (target.base & 31u))
        return false;
    const int64_t pagesFromFrame = static_cast<int64_t>(key.tbp0 >> 5u) - static_cast<int64_t>(target.base >> 5u);
    if (pagesFromFrame % target.bw != 0)
        return false;
    const int64_t rowShift = (pagesFromFrame / static_cast<int64_t>(target.bw)) * static_cast<int64_t>(kPageRows);
    const int64_t fy0 = static_cast<int64_t>(sr.v0) + rowShift;
    const int64_t fy1 = static_cast<int64_t>(sr.v1) + rowShift;
    const bool xHit = sr.u0 <= dirty.x1 && dirty.x0 <= sr.u1;
    const bool yHit = fy0 <= dirty.y1 && dirty.y0 <= fy1;
    meets = xHit && yHit;
    return true;
}

bool GlRenderer::ResolveIfDirtyOverlaps(uint8_t *vram, uint32_t lo, uint32_t hi, GlStat reason)
{
    // The caller reads or writes VRAM in pages [lo, hi): parked depth over them reaches VRAM first.
    FlushParkedRange(vram, lo, hi, 7);
    if (m_active < 0)
        return false;
    const Target &target = m_targets[static_cast<size_t>(m_active)];
    Rect dirty = pendingDirty;
    if (!flushedDirty.empty())
        UniteRect(dirty, flushedDirty.x0, flushedDirty.x1, flushedDirty.y0, flushedDirty.y1);
    // A write makes the rows it meets stale, and a stale row is re-uploaded from VRAM. So unwritten
    // GPU rows among them must reach VRAM first. The colour target is always CT32 (see
    // ClassifyGpuDraw).
    bool overlaps = !dirty.empty() && (FrameRowsMeeting(target.base, target.bw, GS_PSM_CT32, target.height, lo, hi) &
                                       PageRowMask(GS_PSM_CT32, dirty.y0, dirty.y1)) != 0u;
    // Depth uses its own psm's page rows, over the rectangle of depth not yet in VRAM. The Z
    // mirror's stale bits use the same geometry.
    if (!overlaps && target.zWritten)
        overlaps = (FrameRowsMeeting(target.zbp, target.bw, target.zpsm, target.height, lo, hi) &
                    PageRowMask(target.zpsm, target.zDirty.y0, target.zDirty.y1)) != 0u;
    return overlaps && ReadbackActive(vram, reason);
}

// True when a textured draw samples the active frame itself: CT32 at the frame's base and pitch,
// with the texture inside the target. Texel (x, y) is then the frame's pixel (x, y).
std::string GlRenderer::DescribeActive() const
{
    std::ostringstream os;
    if (m_active < 0)
        return "no active target";
    const Target &t = m_targets[static_cast<size_t>(m_active)];
    os << "active base=" << t.base << " bw=" << t.bw << " h=" << t.height << " zbp=" << t.zbp << " zpsm=" << int(t.zpsm)
       << " zValid=" << t.zValid << " zWritten=" << t.zWritten << " staleRows=0x" << std::hex << t.staleRows
       << " zStalePages=" << std::count(t.zStalePages.begin(), t.zStalePages.end(), uint8_t(1)) << std::dec << " pendingDirty=[" << pendingDirty.x0 << "," << pendingDirty.x1
       << "]x[" << pendingDirty.y0 << "," << pendingDirty.y1 << "] flushedDirty=[" << flushedDirty.x0 << ","
       << flushedDirty.x1 << "]x[" << flushedDirty.y0 << "," << flushedDirty.y1 << "]";
    return os.str();
}

bool GlRenderer::CanSampleActiveFrame(const TextureKey &key) const
{
    if (m_active < 0 || m_api.glCopyImageSubData == nullptr || key.psm != GS_PSM_CT32)
        return false;
    const Target &t = m_targets[static_cast<size_t>(m_active)];
    return key.tbp0 == t.base && key.tbw == t.bw && key.width != 0u && key.height != 0u &&
           key.width <= t.width && key.height <= t.height;
}

// Copies the frame's current pixels into a scratch texture on the GPU. Queued draws are
// submitted first, so the copy sees them, and it is ordered before the draw that samples it.
GLuint GlRenderer::CopyActiveForSampling(uint8_t *vram, const TextureKey &key)
{
    FlushPatch(vram);
    FlushPending();
    // The copy takes the frame's top-left key.width x key.height rows, so those must match VRAM.
    UploadStaleRowsIn(vram, 0, static_cast<int32_t>(key.height) - 1);
    const GlStatClock start = GlStatStart();
    const Target &t = m_targets[static_cast<size_t>(m_active)];
    GLuint name = 0;
    m_api.glGenTextures(1, &name);
    m_api.glBindTexture(GL_TEXTURE_2D, name);
    m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    m_api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(key.width), static_cast<GLsizei>(key.height), 0,
                       GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    m_api.glBindTexture(GL_TEXTURE_2D, 0);
    m_api.glCopyImageSubData(t.texture, GL_TEXTURE_2D, 0, 0, 0, 0, name, GL_TEXTURE_2D, 0, 0, 0, 0,
                             static_cast<GLsizei>(key.width), static_cast<GLsizei>(key.height), 1);
    m_scratch.push_back(name);
    GlStatAdd(GlStat::SampleCopy, start, key.height, static_cast<uint64_t>(key.width) * key.height * sizeof(uint32_t));
    return name;
}

// PS2X_GS_GL_SAMPLE_CHECK=1: debug only. Before a target's texture is copied for sampling, compares
// its sampled texels with VRAM (the decode path's source). Prints the first differing texels.
static bool SampleCheckOn()
{
    static const bool on = []()
    {
        const char *e = std::getenv("PS2X_GS_GL_SAMPLE_CHECK");
        return e != nullptr && std::strcmp(e, "0") != 0;
    }();
    return on;
}

void GlRenderer::CheckTargetAgainstVram(const Target &t, const SampleRect &sample, const uint8_t *vram)
{
    const int32_t w = sample.u1 - sample.u0 + 1;
    const int32_t h = sample.v1 - sample.v0 + 1;
    m_staging.resize(static_cast<size_t>(w) * h);
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    m_api.glReadPixels(sample.u0, sample.v0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, m_staging.data());
    m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
    m_stateTarget = -1;
    const std::vector<uint32_t> &map = IndexMap(t.base, t.bw, t.width, t.height);
    uint64_t diff = 0;
    int printed = 0;
    for (int32_t r = 0; r < h; ++r)
    {
        for (int32_t c = 0; c < w; ++c)
        {
            const int32_t x = sample.u0 + c;
            const int32_t y = sample.v0 + r;
            const uint32_t index = map[static_cast<size_t>(y) * t.width + static_cast<size_t>(x)];
            uint32_t vramWord = 0;
            std::memcpy(&vramWord, vram + static_cast<size_t>(index) * sizeof(uint32_t), sizeof(vramWord));
            const uint32_t texWord = m_staging[static_cast<size_t>(r) * w + c];
            if (texWord == vramWord)
                continue;
            ++diff;
            if (printed++ < 6)
                std::fprintf(stderr, "SAMPLECHECK target base=%u bw=%u texel=(%d,%d) word=%u vram=0x%08x target=0x%08x\n",
                             t.base, t.bw, x, y, index, vramWord, texWord);
        }
    }
    if (diff != 0)
        std::fprintf(stderr, "SAMPLECHECK target base=%u rect=%d..%d,%d..%d differing texels=%llu\n", t.base, sample.u0,
                     sample.u1, sample.v0, sample.v1, static_cast<unsigned long long>(diff));
}

static bool SampleTargetsOn()
{
    static const bool on = []()
    {
        const char *e = std::getenv("PS2X_GS_GL_SAMPLE_TARGETS");
        return e == nullptr || std::strcmp(e, "0") != 0;
    }();
    return on;
}

SampleWhy GlRenderer::ClassifySampleSource(const TextureKey &key, const SampleRect &sample) const
{
    if (key.psm != GS_PSM_CT32)
        return SampleWhy::Psm;
    SampleWhy result = SampleWhy::NoTarget;
    bool sawActive = false;
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        const Target &t = m_targets[i];
        if (t.base != key.tbp0 || t.bw != key.tbw)
            continue;
        if (static_cast<int>(i) == m_active)
        {
            sawActive = true;
            continue;
        }
        if (t.texture == 0)
            return SampleWhy::NoTexture;
        if (!t.valid)
            return SampleWhy::Invalid;
        if (sample.u0 < 0 || sample.v0 < 0 || sample.u1 >= static_cast<int32_t>(key.width) ||
            sample.v1 >= static_cast<int32_t>(key.height) || sample.u1 >= static_cast<int32_t>(t.width) ||
            sample.v1 >= static_cast<int32_t>(t.height))
            return SampleWhy::Size;
        const int32_t fullRows = std::min<int32_t>(static_cast<int32_t>(key.height), static_cast<int32_t>(t.height));
        for (int32_t band = 0; band <= (fullRows - 1) / 32; ++band)
        {
            if (((t.staleRows >> band) & 1u) != 0u)
                return SampleWhy::Stale;
        }
        return SampleWhy::Ok;
    }
    return sawActive ? SampleWhy::Active : result;
}

// Texels added on each side of the sampled rectangle when a non-active target is copied for sampling.
// PS2X_GS_GL_SAMPLE_MARGIN=n overrides it (debug and measurement only).
static int32_t SampleCopyMargin()
{
    static const int32_t margin = []()
    {
        const char *e = std::getenv("PS2X_GS_GL_SAMPLE_MARGIN");
        return e != nullptr ? static_cast<int32_t>(std::atoi(e)) : 0;
    }();
    return margin;
}

// PS2X_GS_GL_SAMPLE_LOG=1: prints the first copies (sample, copy rectangle, frame area, filter). Debug only.
static bool SampleLogOn()
{
    static const bool on = []()
    {
        const char *e = std::getenv("PS2X_GS_GL_SAMPLE_LOG");
        return e != nullptr && std::strcmp(e, "0") != 0;
    }();
    return on;
}

// Frame area of a target: the displayed size of the same frame, if a presentation has shown it.
static bool DisplayedFrameSize(const std::vector<std::array<uint32_t, 4>> &shown, const GlRenderer::Target &t, uint32_t &cols,
                               uint32_t &rows)
{
    for (const std::array<uint32_t, 4> &f : shown)
    {
        if (f[0] == t.base && f[1] == t.bw)
        {
            cols = f[2];
            rows = f[3];
            return true;
        }
    }
    return false;
}

// A non-active target is sampled from a copy of its GPU texture instead of a decode of VRAM. The copy rectangle
// is the sampled texels plus a margin (PS2X_GS_GL_SAMPLE_MARGIN). It must lie inside the target's frame area (its
// displayed size): rows and columns past it hold Z-buffer data and differ from the GPU texture, so a copy that
// reaches them falls back to the decode. No 32-row band of the rectangle may be stale.
bool GlRenderer::CanSampleTargetFor(const TextureKey &key, const SampleRect &sample, const std::vector<std::array<uint32_t, 4>> &shown,
                                    SampleRect &copy, int &outIndex) const
{
    if (!SampleTargetsOn() || m_api.glCopyImageSubData == nullptr || key.psm != GS_PSM_CT32)
        return false;
    if (sample.u0 < 0 || sample.v0 < 0 || sample.u1 < sample.u0 || sample.v1 < sample.v0)
        return false;
    if (sample.u1 >= static_cast<int32_t>(key.width) || sample.v1 >= static_cast<int32_t>(key.height))
        return false;
    const int32_t margin = SampleCopyMargin();
    // A wrap mode that reaches below 0 would read the far end of the texture: not expanded, so not copied.
    if ((sample.wrapU && sample.u0 - margin < 0) || (sample.wrapV && sample.v0 - margin < 0))
        return false;
    copy.u0 = std::max<int32_t>(sample.u0 - margin, 0);
    copy.v0 = std::max<int32_t>(sample.v0 - margin, 0);
    copy.u1 = sample.u1 + margin;
    copy.v1 = sample.v1 + margin;
    for (size_t i = 0; i < m_targets.size(); ++i)
    {
        if (static_cast<int>(i) == m_active)
            continue;
        const Target &t = m_targets[i];
        if (t.texture == 0 || !t.valid || t.base != key.tbp0 || t.bw != key.tbw)
            continue;
        // The frame area is the target's displayed size. A frame that was never displayed has none.
        uint32_t cols = 0;
        uint32_t rows = 0;
        if (!DisplayedFrameSize(shown, t, cols, rows))
            continue;
        const int32_t frameW = std::min<int32_t>(static_cast<int32_t>(cols), static_cast<int32_t>(t.width));
        const int32_t frameH = std::min<int32_t>(static_cast<int32_t>(rows), static_cast<int32_t>(t.height));
        if (copy.u1 >= frameW || copy.v1 >= frameH || copy.u1 >= static_cast<int32_t>(key.width) ||
            copy.v1 >= static_cast<int32_t>(key.height))
            continue;
        bool stale = false;
        for (int32_t band = copy.v0 / 32; band <= copy.v1 / 32; ++band)
            stale = stale || ((t.staleRows >> band) & 1u) != 0u;
        if (stale)
            continue;
        outIndex = static_cast<int>(i);
        return true;
    }
    return false;
}

// Copies the copy rectangle of a non-active target's GPU texture into a new texture laid out like the decoded
// texture (key.width x key.height), at the same texel coordinates. The copy holds only the rectangle; texels
// outside it are the new texture's initial contents, and under PS2X_GS_GL_SAMPLE_CHECK=1 a debug colour.
GLuint GlRenderer::CopyTargetForSampling(const TextureKey &key, const SampleRect &copy, int index, const uint8_t *vram)
{
    const GlStatClock start = GlStatStart();
    const Target &t = m_targets[static_cast<size_t>(index)];
    // A free copy of the same size is reused: the draw reads only the copy rectangle, which is rewritten here.
    GLuint name = 0;
    for (size_t i = 0; i < m_copyPool.size(); ++i)
    {
        if (m_copyPool[i].width == key.width && m_copyPool[i].height == key.height)
        {
            name = m_copyPool[i].name;
            m_copyPool[i] = m_copyPool.back();
            m_copyPool.pop_back();
            break;
        }
    }
    if (name == 0)
    {
        m_api.glGenTextures(1, &name);
        m_api.glBindTexture(GL_TEXTURE_2D, name);
        m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        // Integer texture, like the decoded textures: the shader samples it with usampler2D.
        m_api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, static_cast<GLsizei>(key.width), static_cast<GLsizei>(key.height), 0,
                           GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, nullptr);
    }
    if (SampleCheckOn())
    {
        // Debug colour in a reused copy too, so texels outside the rectangle cannot hold an earlier copy's values.
        m_api.glBindTexture(GL_TEXTURE_2D, name);
        m_staging.assign(static_cast<size_t>(key.width) * key.height, 0xFF00FFFFu);
        m_api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(key.width), static_cast<GLsizei>(key.height),
                              GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, m_staging.data());
    }
    m_api.glBindTexture(GL_TEXTURE_2D, 0);
    const GLsizei w = copy.u1 - copy.u0 + 1;
    const GLsizei h = copy.v1 - copy.v0 + 1;
    m_api.glCopyImageSubData(t.texture, GL_TEXTURE_2D, 0, copy.u0, copy.v0, 0, name, GL_TEXTURE_2D, 0, copy.u0, copy.v0, 0, w, h, 1);
    if (SampleCheckOn() && vram != nullptr)
    {
        // Reads the new copy back and compares it with VRAM over the copy rectangle (the copy holds no other texels).
        GLuint readFbo = 0;
        m_api.glGenFramebuffers(1, &readFbo);
        m_api.glBindFramebuffer(GL_FRAMEBUFFER, readFbo);
        m_api.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, name, 0);
        std::vector<uint32_t> readBack(static_cast<size_t>(w) * h);
        m_api.glReadPixels(copy.u0, copy.v0, w, h, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, readBack.data());
        m_api.glBindFramebuffer(GL_FRAMEBUFFER, 0);
        m_api.glDeleteFramebuffers(1, &readFbo);
        m_stateTarget = -1;
        uint64_t diff = 0;
        for (GLsizei r = 0; r < h; ++r)
        {
            for (GLsizei c = 0; c < w; ++c)
            {
                const uint32_t index = GSMem::CT32WordIndex(key.tbp0, key.tbw, static_cast<uint32_t>(copy.u0 + c), static_cast<uint32_t>(copy.v0 + r));
                uint32_t vramWord = 0;
                std::memcpy(&vramWord, vram + static_cast<size_t>(index) * sizeof(vramWord), sizeof(vramWord));
                if (readBack[static_cast<size_t>(r) * w + c] != vramWord)
                    ++diff;
            }
        }
        if (diff != 0)
            std::fprintf(stderr, "COPYCHECK copy rect %d..%d,%d..%d differing texels=%llu\n", copy.u0, copy.u1, copy.v0, copy.v1,
                         static_cast<unsigned long long>(diff));
    }
    m_copyUsed.push_back(CopyTexture{name, key.width, key.height});
    GlStatAdd(GlStat::SampleCopy, start, static_cast<uint64_t>(h), static_cast<uint64_t>(w) * h * sizeof(uint32_t));
    return name;
}

bool GlRenderer::ResolveActiveIfOverlapping(uint8_t *vram, const TextureKey &key, const SampleRect &sample)
{
    // A texture reads VRAM, so pixels or depth still on the GPU in pages it covers must reach
    // VRAM first. Only the dirty rows count: the target's full height would cover too much.
    if (m_active < 0)
        return false;
    const Target &target = m_targets[static_cast<size_t>(m_active)];
    Rect dirty = pendingDirty;
    if (!flushedDirty.empty())
        UniteRect(dirty, flushedDirty.x0, flushedDirty.x1, flushedDirty.y0, flushedDirty.y1);
    bool overlaps = false;
    if (!dirty.empty())
    {
        overlaps = TexturePagesMeetFrame(key, target.base, target.bw, GS_PSM_CT32, dirty.y0, dirty.y1);
        // Page granularity over-reports: when the texel rectangle is known exactly, use it.
        bool exact = false;
        if (overlaps && SampleMeetsDirtyExactly(key, target, sample, dirty, exact))
            overlaps = exact;
    }
    if (!overlaps && target.zWritten)
    {
        // Depth pages are a 24/16-bit format's own layout, so the frame-stripe test is used.
        uint32_t lo = 0;
        uint32_t hi = 0;
        TexturePageSpan(key, lo, hi);
        overlaps = FramePagesOverlap(target.zbp, target.bw, target.zpsm, target.zDirty.y0, target.zDirty.y1, lo, hi);
    }
    if (!overlaps)
        return false;
    return ReadbackActive(vram, GlStat::ReadTextureOverlap);
}

GLuint GlRenderer::FindValidTexture(const TextureKey &key)
{
    for (CachedTexture &texture : m_textures)
    {
        if (texture.valid && texture.key == key)
        {
            texture.lastUse = ++m_clock;
            return texture.name;
        }
    }
    return 0;
}

// Why FindValidTexture missed for key (PS2X_GS_GL_STATS only). See TexMiss.
TexMiss GlRenderer::ClassifyTextureMiss(const TextureKey &key) const
{
    TexMiss cause = TexMiss::New;
    for (const CachedTexture &texture : m_textures)
    {
        const TextureKey &have = texture.key;
        if (have.clutGen == key.clutGen && have == key)
        {
            if (!texture.valid)
                return TexMiss::Invalid;
            continue;
        }
        TextureKey sameClut = have;
        sameClut.clutGen = key.clutGen;
        if (sameClut == key)
        {
            cause = TexMiss::Clut;
            continue;
        }
        TextureKey sameTexa = sameClut;
        sameTexa.ta0 = key.ta0;
        sameTexa.ta1 = key.ta1;
        sameTexa.aem = key.aem;
        if (sameTexa == key && cause == TexMiss::New)
            cause = TexMiss::Texa;
    }
    return cause;
}

// Uploads freshly decoded texels for key. An entry with the same key is reused; a full
// cache evicts its least recently used entry.
// A texture whose pages were written since it was decoded is still exact when those bytes
// read back the same: the decode depends only on them, the palette id and the key. Such an
// entry is made valid again without a decode or an upload.
GLuint GlRenderer::RevalidateTexture(const TextureKey &key, const uint8_t *vram)
{
    for (CachedTexture &texture : m_textures)
    {
        if (texture.valid || !(texture.key == key))
            continue;
        if (texture.source.empty())
            return 0;
        const size_t bytes = static_cast<size_t>(texture.pageHi - texture.pageLo) * GSMem::GS_PAGE_SIZE;
        const bool same = std::memcmp(vram + static_cast<size_t>(texture.pageLo) * GSMem::GS_PAGE_SIZE,
                                      texture.source.data(), bytes) == 0;
        if (g_glStatsOn)
        {
            if (same)
                ++g_texStats.revalHit;
            else
                ++g_texStats.revalDiff;
        }
        if (!same)
            return 0;
        texture.valid = true;
        texture.lastUse = ++m_clock;
        return texture.name;
    }
    return 0;
}

GLuint GlRenderer::StoreTexture(const TextureKey &key, uint32_t pageLo, uint32_t pageHi, const uint8_t *texels, const uint8_t *vram)
{
    // Queued draws may still sample the texture object this call overwrites or
    // deletes, so they are submitted first.
    if (HasPendingDraws())
        FlushPending();
    const GlStatClock start = GlStatStart();

    CachedTexture *slot = nullptr;
    for (CachedTexture &texture : m_textures)
    {
        if (texture.key == key)
        {
            slot = &texture;
            break;
        }
    }
    const GLsizei width = static_cast<GLsizei>(key.width);
    const GLsizei height = static_cast<GLsizei>(key.height);
    if (slot == nullptr)
    {
        if (m_textures.size() >= kMaxTextures)
        {
            size_t victim = 0;
            for (size_t i = 1; i < m_textures.size(); ++i)
            {
                if (m_textures[i].lastUse < m_textures[victim].lastUse)
                    victim = i;
            }
            if (g_glStatsOn)
                ++g_texStats.evicted;
            m_api.glDeleteTextures(1, &m_textures[victim].name);
            m_textures.erase(m_textures.begin() + static_cast<std::ptrdiff_t>(victim));
        }

        CachedTexture fresh;
        fresh.key = key;
        m_api.glGenTextures(1, &fresh.name);
        m_api.glBindTexture(GL_TEXTURE_2D, fresh.name);
        m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        m_api.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        m_api.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, width, height, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, texels);
        m_textures.push_back(fresh);
        slot = &m_textures.back();
    }
    else
    {
        m_api.glBindTexture(GL_TEXTURE_2D, slot->name);
        m_api.glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, texels);
    }
    m_api.glBindTexture(GL_TEXTURE_2D, 0);

    slot->pageLo = pageLo;
    slot->pageHi = pageHi;
    slot->valid = true;
    slot->lastUse = ++m_clock;
    // Spans above kMaxSourceBytes are not kept, so their invalid entries always re-decode.
    constexpr size_t kMaxSourceBytes = size_t(1) << 20;
    const size_t spanBytes = static_cast<size_t>(pageHi - pageLo) * GSMem::GS_PAGE_SIZE;
    if (spanBytes <= kMaxSourceBytes)
        slot->source.assign(vram + static_cast<size_t>(pageLo) * GSMem::GS_PAGE_SIZE,
                            vram + static_cast<size_t>(pageLo) * GSMem::GS_PAGE_SIZE + spanBytes);
    else
        slot->source.clear();
    GlStatAdd(GlStat::TextureStore, start, key.height, static_cast<uint64_t>(key.width) * key.height * sizeof(uint32_t));
    return slot->name;
}

void GlRenderer::InvalidateTexturesOverlapping(uint32_t pageLo, uint32_t pageHi)
{
    for (CachedTexture &texture : m_textures)
    {
        if (pageLo < texture.pageHi && texture.pageLo < pageHi)
        {
            if (texture.valid && g_glStatsOn)
                ++g_texStats.invalidated;
            texture.valid = false;
        }
    }
}

// Mirrors passesAlphaTest() in gs_cpu_backend.cpp.
static bool AlphaTestPasses(uint64_t test, uint8_t alpha)
{
    const uint8_t atst = static_cast<uint8_t>((test >> 1) & 0x7u);
    const uint8_t aref = static_cast<uint8_t>((test >> 4) & 0xFFu);
    switch (atst)
    {
    case 0:
        return false;
    case 1:
        return true;
    case 2:
        return alpha < aref;
    case 3:
        return alpha <= aref;
    case 4:
        return alpha == aref;
    case 5:
        return alpha >= aref;
    case 6:
        return alpha > aref;
    case 7:
        return alpha != aref;
    default:
        return true;
    }
}

// Alpha as the CPU backend tests it. Flat triangles and sprites use one vertex's
// alpha; Gouraud triangles only have one value when all three vertices agree.
static bool UniformPrimitiveAlpha(const GSPrimitiveBatch &batch, uint8_t &alpha)
{
    if (batch.state.prim.type == GS_PRIM_SPRITE)
    {
        alpha = batch.vertices[1].a;
        return true;
    }
    if (!batch.state.prim.iip)
    {
        alpha = batch.vertices[2].a;
        return true;
    }
    alpha = batch.vertices[0].a;
    return batch.vertices[1].a == alpha && batch.vertices[2].a == alpha;
}

// What a GPU-eligible draw does to the target after the GS alpha test.
struct GpuDrawPolicy
{
    bool drawsNothing = false;
    bool rgbOnly = false;
    // FRAME.FBMSK as a channel write mask (bit 0 R .. 3 A); only whole-byte masks reach the GPU.
    uint8_t fbWrite = 0xFu;
    // The draw needs the depth mirror: ZTST other than ALWAYS, or Z writes.
    bool depthNeeded = false;
    bool blend = false;
    bool zWrite = false;
    uint32_t ztst = 1;
};

// Depth values the GPU mirror holds exactly: integers below the format's range, and
// Z24 and Z16 only. Z32 values need more than float precision.
static GpuReject DepthSupported(const GSPrimitiveBatch &batch)
{
    const GSContext &ctx = batch.state.context;
    double limit = 0.0;
    switch (ctx.zbuf.psm)
    {
    case GS_PSM_Z24:
        limit = 16777215.0;
        break;
    case GS_PSM_Z16:
    case GS_PSM_Z16S:
        limit = 65535.0;
        break;
    default:
        return GpuReject::ZbPsm;
    }
    // Sprites use only the second vertex's Z, as DrawSprite() does.
    const uint32_t first = batch.state.prim.type == GS_PRIM_SPRITE ? 1u : 0u;
    const uint32_t last = batch.state.prim.type == GS_PRIM_SPRITE ? 2u : 3u;
    for (uint32_t i = first; i < last && i < batch.vertexCount; ++i)
    {
        const double z = batch.vertices[i].z;
        if (!(z >= 0.0 && z < limit) || z != std::floor(z))
            return GpuReject::ZRange;
    }
    return GpuReject::Ok;
}

// GS ZTST to GL depth function (0 NEVER, 1 ALWAYS, 2 GEQUAL, 3 GREATER).
static GLenum DepthFuncFor(uint32_t ztst)
{
    switch (ztst)
    {
    case 0:
        return GL_NEVER;
    case 2:
        return GL_GEQUAL;
    case 3:
        return GL_GREATER;
    default:
        return GL_ALWAYS;
    }
}

// Textures the GPU path samples exactly. STQ coordinates stay on the CPU for now.
static GpuReject TextureSupported(const GSDrawState &state)
{
    const GSContext &ctx = state.context;
    // STQ triangles are sampled on the GPU; STQ sprites (a divide per corner, then a linear ramp) stay on the CPU.
    // PS2X_GS_GL_STQ_CPU=1 restores the old behaviour (all STQ draws and all ATE+Z draws on the CPU); measurement only.
    static const bool legacyCpu = []()
    {
        const char *e = std::getenv("PS2X_GS_GL_STQ_CPU");
        return e != nullptr && std::strcmp(e, "0") != 0;
    }();
    if (!state.prim.fst && (state.prim.type == GS_PRIM_SPRITE || legacyCpu))
        return GpuReject::Stq;
    switch (ctx.tex0.psm)
    {
    case GS_PSM_CT32:
    case GS_PSM_CT24:
    case GS_PSM_CT16:
    case GS_PSM_CT16S:
    case GS_PSM_Z32:
    case GS_PSM_Z24:
    case GS_PSM_Z16:
    case GS_PSM_Z16S:
    case GS_PSM_T8:
    case GS_PSM_T8H:
    case GS_PSM_T4:
    case GS_PSM_T4HL:
    case GS_PSM_T4HH:
        break;
    default:
        return GpuReject::TexPsm;
    }
    // Region wrap modes may reach texels past the texture; MakeTextureKey() decodes the
    // copy to cover them, so every mode is sampled on the GPU.
    return GpuReject::Ok;
}

// Returns false for draws that phase 1a leaves to the CPU backend. Every rule
// mirrors a branch of WritePixel() and classifyAlphaTest() in gs_cpu_backend.cpp.
static bool ClassifyGpuDraw(const GSPrimitiveBatch &batch, GpuDrawPolicy &policy)
{
    const GSDrawState &state = batch.state;
    const GSContext &ctx = state.context;
    const uint64_t test = ctx.test;

    if (state.prim.tme)
    {
        const GpuReject texWhy = TextureSupported(state);
        if (texWhy != GpuReject::Ok)
            return RejectGpu(texWhy);
    }
    if (ctx.frame.psm != GS_PSM_CT32)
        return RejectGpu(GpuReject::FrmPsm);
    // FBMSK keeps destination bits: whole-byte masks are a colour write mask on the GPU. Masks that split a
    // byte would need the shader to merge with the destination, so those stay on the CPU.
    uint8_t fbWrite = 0xFu;
    bool fbSplit = false;
    for (uint32_t c = 0; c < 4u && ctx.frame.fbmsk != 0u; ++c)
    {
        const uint32_t byteMask = (ctx.frame.fbmsk >> (8u * c)) & 0xFFu;
        if (byteMask == 0xFFu)
            fbWrite = static_cast<uint8_t>(fbWrite & ~(1u << c));
        else if (byteMask != 0u)
            fbSplit = true;
    }
    if (fbSplit)
    {
        if (g_glStatsOn)
        {
            const uint64_t sig = static_cast<uint64_t>(ctx.frame.fbmsk) | (state.prim.abe ? 1ull << 32 : 0) | (state.prim.tme ? 1ull << 33 : 0) |
                                 (ctx.zbuf.zmask ? 1ull << 34 : 0) | ((test & 1u) ? 1ull << 35 : 0) |
                                 (static_cast<uint64_t>(state.prim.type) << 36) | (state.prim.fge ? 1ull << 40 : 0) |
                                 (((test >> 14) & 1u) ? 1ull << 41 : 0) | ((ctx.fba & 1u) ? 1ull << 42 : 0) | (static_cast<uint64_t>((test >> 17) & 3u) << 43);
            ++g_gpuFallback.fbmskSig[sig];
        }
        return RejectGpu(GpuReject::FbMask);
    }
    // FBA would OR 0x80 into the alpha byte on the CPU side.
    if ((ctx.fba & 0x1u) != 0u)
        return RejectGpu(GpuReject::Fba);
    // DATE tests the destination alpha, which the GPU target does not expose.
    if (((test >> 14) & 0x1u) != 0u)
        return RejectGpu(GpuReject::Date);
    // The Z test runs on the depth mirror. ZTE is ignored, as in WritePixel().
    const uint32_t ztst = static_cast<uint32_t>((test >> 17) & 0x3u);
    // ATST=NEVER fails every fragment, so AFAIL decides the whole draw: FB_ONLY and RGB_ONLY never
    // write Z (the classic "colour only, depth tested" draw), whatever ZMSK says.
    const uint32_t afail = static_cast<uint32_t>((test >> 12) & 0x3u);
    static const unsigned neverMask = []() { const char *e = std::getenv("PS2X_GS_GL_NEVER"); return e ? static_cast<unsigned>(std::atoi(e)) : 3u; }();
    const bool neverNoZ = (test & 0x1u) != 0u && ((test >> 1) & 0x7u) == 0u &&
                          ((afail == 1u && (neverMask & 1u)) || (afail == 3u && (neverMask & 2u)));
    const bool zWrite = !ctx.zbuf.zmask && !neverNoZ;
    const bool depthNeeded = zWrite || ztst != 1u;
    if (depthNeeded)
    {
        const GpuReject depthWhy = DepthSupported(batch);
        if (depthWhy != GpuReject::Ok)
            return RejectGpu(depthWhy);
    }
    // Z is written only by fragments that pass alpha. AFAIL=KEEP discards failing fragments
    // (no colour, no Z), which the shader does. FB_ONLY, ZB_ONLY and RGB_ONLY would need the Z
    // or colour write suppressed per fragment, so such draws with a Z write stay on the CPU
    // (an untextured draw whose uniform alpha passes is still fine; checked below).
    const bool atezWrite = zWrite && (test & 0x1u) != 0u && ((test >> 1) & 0x7u) != 1u;
    if (g_glStatsOn && atezWrite)
    {
        static int logged = 0;
        if (logged++ < 12)
            std::fprintf(stderr, "[GS-GL-ATEZ] test=0x%llx tme=%d abe=%d prim=%d ztst=%u afail=%u verts=%u\n",
                         static_cast<unsigned long long>(test), state.prim.tme ? 1 : 0, state.prim.abe ? 1 : 0,
                         static_cast<int>(state.prim.type), static_cast<unsigned>((test >> 17) & 3u), afail, batch.vertexCount);
    }
    static const bool legacyAtez = std::getenv("PS2X_GS_GL_STQ_CPU") != nullptr;
    if (legacyAtez && atezWrite)
        return RejectGpu(GpuReject::AtezWrite);

    switch (state.prim.type)
    {
    case GS_PRIM_SPRITE:
        if (batch.vertexCount < 2u)
            return RejectGpu(GpuReject::Verts);
        break;
    case GS_PRIM_TRIANGLE:
    case GS_PRIM_TRISTRIP:
    case GS_PRIM_TRIFAN:
        if (batch.vertexCount < 3u)
            return RejectGpu(GpuReject::Verts);
        break;
    default:
        return RejectGpu(GpuReject::Prim);
    }

    policy = GpuDrawPolicy{};
    policy.fbWrite = fbWrite;
    policy.depthNeeded = depthNeeded;
    policy.blend = state.prim.abe;
    policy.zWrite = zWrite;
    policy.ztst = ztst;
    if (state.prim.tme)
    {
        // Textured fragments carry their own alpha, so the test runs per fragment in the
        // shader. RGB_ONLY keeps the target's old alpha, which the shader cannot write.
        // ATST=NEVER fails every fragment whatever the texel alpha is, so RGB_ONLY decides the whole draw: colour
        // without alpha and no Z write (neverNoZ), which the colour mask does.
        const bool neverRgb = (test & 0x1u) != 0u && ((test >> 1) & 0x7u) == 0u && afail == 3u && neverNoZ;
        if ((test & 0x1u) != 0u && afail == 3u && !neverRgb)
            return RejectGpu(GpuReject::TexAfail3);
        if (atezWrite && afail != 0u)
            return RejectGpu(GpuReject::AtezWrite);
        policy.rgbOnly = neverRgb;
        return true;
    }
    if ((test & 0x1u) == 0u || ((test >> 1) & 0x7u) == 1u)
        return true;

    // A failing alpha test only decides the whole draw when its alpha is uniform.
    // ATST=NEVER fails whatever the alpha is.
    uint8_t alpha = 0;
    if (((test >> 1) & 0x7u) != 0u && !UniformPrimitiveAlpha(batch, alpha))
        return RejectGpu(GpuReject::UntexAlpha);
    if (AlphaTestPasses(test, alpha))
        return true;
    if (atezWrite && afail != 0u)
        return RejectGpu(GpuReject::AtezWrite);

    // Failing fragments follow AFAIL: 0 KEEP, 1 FB_ONLY, 2 ZB_ONLY, 3 RGB_ONLY.
    // ZB_ONLY writes only Z, which ZMSK suppresses here, so it draws nothing too.
    switch ((test >> 12) & 0x3u)
    {
    case 0:
    case 2:
        policy.drawsNothing = true;
        return true;
    case 1:
        return true;
    default:
        policy.rgbOnly = true;
        return true;
    }
}

static void AppendVertex(std::vector<float> &out, float x, float y, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    constexpr float kInv255 = 1.0f / 255.0f;
    out.push_back(x);
    out.push_back(y);
    out.push_back(static_cast<float>(r) * kInv255);
    out.push_back(static_cast<float>(g) * kInv255);
    out.push_back(static_cast<float>(b) * kInv255);
    out.push_back(static_cast<float>(a) * kInv255);
}

// Sprite setup shared by the plain and textured paths. ax..by are the edges after the
// XYOFFSET shift and the swap that orders them; u0..v1 are the texture coordinates of
// those edges (texel units for FST sprites), swapped with the edges.
struct SpriteSetup
{
    float ax = 0.0f;
    float bx = 0.0f;
    float ay = 0.0f;
    float by = 0.0f;
    float u0 = 0.0f;
    float u1 = 0.0f;
    float v0 = 0.0f;
    float v1 = 0.0f;
};

// Mirrors the setup at the top of GSCpuBackend::DrawSprite().
static SpriteSetup MakeSpriteSetup(const GSPrimitiveBatch &batch, bool textured)
{
    const GSContext &ctx = batch.state.context;
    const GSVertex &v0 = batch.vertices[0];
    const GSVertex &v1 = batch.vertices[1];
    const float ofxF = static_cast<float>(ctx.xyoffset.ofx) / 16.0f;
    const float ofyF = static_cast<float>(ctx.xyoffset.ofy) / 16.0f;
    SpriteSetup s;
    s.ax = v0.x - ofxF;
    s.bx = v1.x - ofxF;
    s.ay = v0.y - ofyF;
    s.by = v1.y - ofyF;
    if (textured)
    {
        s.u0 = static_cast<float>(v0.u) / 16.0f;
        s.v0 = static_cast<float>(v0.v) / 16.0f;
        s.u1 = static_cast<float>(v1.u) / 16.0f;
        s.v1 = static_cast<float>(v1.v) / 16.0f;
    }
    if (s.ax > s.bx)
    {
        std::swap(s.ax, s.bx);
        std::swap(s.u0, s.u1);
    }
    if (s.ay > s.by)
    {
        std::swap(s.ay, s.by);
        std::swap(s.v0, s.v1);
    }
    return s;
}

// Sprite pixel edges, shared by both sprite paths. Same coverage as CPU DrawSprite: pixel x
// is covered when ax <= x < bx, with the colour taken from the second vertex.
static void SpriteEdges(const SpriteSetup &s, float &l, float &r, float &t, float &b)
{
    // CPU sprites sample integer coordinates while GL samples pixel centres at
    // x + 0.5, so the edges shift by +0.5 (see kSpriteEdgeBias).
    l = s.ax + 0.5f - kSpriteEdgeBias;
    r = s.bx + 0.5f - kSpriteEdgeBias;
    t = s.ay + 0.5f - kSpriteEdgeBias;
    b = s.by + 0.5f - kSpriteEdgeBias;
}

static void AppendSprite(std::vector<float> &out, const GSPrimitiveBatch &batch)
{
    const SpriteSetup s = MakeSpriteSetup(batch, false);
    float l, r, t, b;
    SpriteEdges(s, l, r, t, b);
    const GSVertex &v1 = batch.vertices[1];
    const uint8_t cr = v1.r;
    const uint8_t cg = v1.g;
    const uint8_t cb = v1.b;
    const uint8_t ca = v1.a;
    AppendVertex(out, l, t, cr, cg, cb, ca);
    AppendVertex(out, r, t, cr, cg, cb, ca);
    AppendVertex(out, r, b, cr, cg, cb, ca);
    AppendVertex(out, l, t, cr, cg, cb, ca);
    AppendVertex(out, r, b, cr, cg, cb, ca);
    AppendVertex(out, l, b, cr, cg, cb, ca);
}

// Textured sprite (FST). The fragment shader evaluates u = u0 + (x - ax) * dudx and
// v = v0 + (y - ay) * dvdy per pixel, exactly as DrawSprite() does.
static void AppendTexturedSprite(std::vector<float> &out, const GSPrimitiveBatch &batch)
{
    const SpriteSetup s = MakeSpriteSetup(batch, true);
    const float spanXF = std::max(s.bx - s.ax, 1.0f / 16.0f);
    const float spanYF = std::max(s.by - s.ay, 1.0f / 16.0f);
    const float dudx = (s.u1 - s.u0) / spanXF;
    const float dvdy = (s.v1 - s.v0) / spanYF;

    TexAttribs at;
    SetRecord(at, 0, s.ax, s.ay, dudx, dvdy);
    SetRecord(at, 1, s.u0, s.v0, 0.0f, 0.0f);
    const GSVertex &v1 = batch.vertices[1];
    SetRecord(at, 2, static_cast<float>(v1.r), static_cast<float>(v1.g), static_cast<float>(v1.b),
              static_cast<float>(v1.a));
    // DrawSprite() uses the integer Z of the second vertex.
    const float spriteZ = static_cast<float>(static_cast<uint32_t>(v1.z));
    SetRecord(at, 12, spriteZ, spriteZ, spriteZ, 0.0f);
    const float spriteFog = static_cast<float>(v1.fog);
    SetRecord(at, 13, spriteFog, spriteFog, spriteFog, batch.state.prim.fge ? 1.0f : 0.0f);
    FillTexState(at, batch.state, 0.0f, false);

    float l, r, t, b;
    SpriteEdges(s, l, r, t, b);
    AppendTexVertex(out, l, t, at);
    AppendTexVertex(out, r, t, at);
    AppendTexVertex(out, r, b, at);
    AppendTexVertex(out, l, t, at);
    AppendTexVertex(out, r, b, at);
    AppendTexVertex(out, l, b, at);
}

// Same geometry as CPU DrawTriangle: XYOFFSET is truncated to whole pixels, and
// flat shading takes the colour of the third vertex. Returns false for the
// near-degenerate triangles the CPU backend skips.
static bool AppendTriangle(std::vector<float> &out, const GSPrimitiveBatch &batch)
{
    const GSDrawState &state = batch.state;
    const GSContext &ctx = state.context;
    const GSVertex &v0 = batch.vertices[0];
    const GSVertex &v1 = batch.vertices[1];
    const GSVertex &v2 = batch.vertices[2];

    const float ofx = static_cast<float>(ctx.xyoffset.ofx >> 4);
    const float ofy = static_cast<float>(ctx.xyoffset.ofy >> 4);
    const float fx0 = v0.x - ofx;
    const float fy0 = v0.y - ofy;
    const float fx1 = v1.x - ofx;
    const float fy1 = v1.y - ofy;
    const float fx2 = v2.x - ofx;
    const float fy2 = v2.y - ofy;

    const float denom = (fy1 - fy2) * (fx0 - fx2) + (fx2 - fx1) * (fy0 - fy2);
    if (std::fabs(denom) < 0.001f)
        return false;

    const GSVertex &c0 = state.prim.iip ? v0 : v2;
    const GSVertex &c1 = state.prim.iip ? v1 : v2;
    const GSVertex &c2 = v2;
    // Triangle positions stay unshifted: GL centres are x + 0.5, the same
    // sample point CPU triangles use.
    AppendVertex(out, fx0, fy0, c0.r, c0.g, c0.b, c0.a);
    AppendVertex(out, fx1, fy1, c1.r, c1.g, c1.b, c1.a);
    AppendVertex(out, fx2, fy2, c2.r, c2.g, c2.b, c2.a);
    return true;
}
// Textured triangle (FST). The geometry is the same as AppendTriangle(); the shader
// evaluates barycentric weights, colours and texture coordinates per pixel as
// DrawTriangle() does, so the vertex records carry the raw inputs of that maths.
static bool AppendTexturedTriangle(std::vector<float> &out, const GSPrimitiveBatch &batch)
{
    const GSDrawState &state = batch.state;
    const GSContext &ctx = state.context;
    const GSVertex &v0 = batch.vertices[0];
    const GSVertex &v1 = batch.vertices[1];
    const GSVertex &v2 = batch.vertices[2];

    const float ofx = static_cast<float>(ctx.xyoffset.ofx >> 4);
    const float ofy = static_cast<float>(ctx.xyoffset.ofy >> 4);
    const float fx0 = v0.x - ofx;
    const float fy0 = v0.y - ofy;
    const float fx1 = v1.x - ofx;
    const float fy1 = v1.y - ofy;
    const float fx2 = v2.x - ofx;
    const float fy2 = v2.y - ofy;

    const float denom = (fy1 - fy2) * (fx0 - fx2) + (fx2 - fx1) * (fy0 - fy2);
    if (std::fabs(denom) < 0.001f)
        return false;
    const float winding = (denom < 0.0f) ? -1.0f : 1.0f;
    const float invAbsDenom = 1.0f / std::fabs(denom);

    TexAttribs at;
    SetRecord(at, 0, fx0, fy0, fx1, fy1);
    SetRecord(at, 1, fx2, fy2, invAbsDenom, winding);
    SetRecord(at, 2, static_cast<float>(v0.r), static_cast<float>(v0.g), static_cast<float>(v0.b), static_cast<float>(v0.a));
    SetRecord(at, 3, static_cast<float>(v1.r), static_cast<float>(v1.g), static_cast<float>(v1.b), static_cast<float>(v1.a));
    SetRecord(at, 4, static_cast<float>(v2.r), static_cast<float>(v2.g), static_cast<float>(v2.b), static_cast<float>(v2.a));
    if (state.prim.fst)
    {
        SetRecord(at, 5, static_cast<float>(v0.u), static_cast<float>(v0.v), static_cast<float>(v1.u), static_cast<float>(v1.v));
        SetRecord(at, 6, static_cast<float>(v2.u), static_cast<float>(v2.v), 0.0f, 0.0f);
    }
    else
    {
        // STQ: records 5 and 6 carry S and T, record 14 carries Q and the STQ flag.
        SetRecord(at, 5, v0.s, v0.t, v1.s, v1.t);
        SetRecord(at, 6, v2.s, v2.t, 0.0f, 0.0f);
        SetRecord(at, 14, v0.q, v1.q, v2.q, 1.0f);
    }
    SetRecord(at, 12, static_cast<float>(v0.z), static_cast<float>(v1.z), static_cast<float>(v2.z), 0.0f);
    SetRecord(at, 13, static_cast<float>(v0.fog), static_cast<float>(v1.fog), static_cast<float>(v2.fog),
              state.prim.fge ? 1.0f : 0.0f);
    FillTexState(at, state, 1.0f, state.prim.iip);

    AppendTexVertex(out, fx0, fy0, at);
    AppendTexVertex(out, fx1, fy1, at);
    AppendTexVertex(out, fx2, fy2, at);
    return true;
}

#else
class GlRenderer
{
};
#endif // _WIN32

void GSGlCaptureHostContext()
{
#if defined(_WIN32)
    std::lock_guard<std::mutex> lock(g_hostContextMutex);
    g_hostDc = wglGetCurrentDC();
    g_hostRc = wglGetCurrentContext();
#endif
}

GSGlBackend::GSGlBackend() = default;

GSGlBackend::~GSGlBackend()
{
#if defined(_WIN32)
    // Parked depth is VRAM truth that nothing else holds, so it reaches VRAM before the renderer goes.
    std::lock_guard<std::mutex> lock(m_glMutex);
    if (m_gl && m_vram != nullptr && m_gl->IsOwnerThread())
        m_gl->FlushParkedDepth(m_vram, 11);
#endif
}

// PS2X_GS_GL_MMDBG recorders and the mismatch dump (see MmDbgEntry).
static bool MmDbgTouches(const MmDbgEntry &e, uint32_t page)
{
    if (e.framed)
        return FramePagesOverlap(e.base, e.bw, e.psm, e.y0, e.y1, page, page + 1u);
    return e.lo <= page && page < e.hi;
}

static void MmDbgRecordSpan(uint32_t lo, uint32_t hi, const std::string &text)
{
    MmDbgEntry e;
    e.lo = lo;
    e.hi = hi;
    e.text = text;
    MmDbgPush(std::move(e));
}

// One entry per page span a draw can write or read: colour frame, depth and texture.
static void MmDbgRecordDraw(const GSPrimitiveBatch &batch, bool onGpu)
{
    const GSContext &ctx = batch.state.context;
    float minX = 0.0f;
    float maxX = 0.0f;
    float minY = 0.0f;
    float maxY = 0.0f;
    for (size_t i = 0; i < batch.vertexCount && i < batch.vertices.size(); ++i)
    {
        const GSVertex &v = batch.vertices[i];
        if (i == 0)
        {
            minX = maxX = v.x;
            minY = maxY = v.y;
        }
        minX = std::min(minX, v.x);
        maxX = std::max(maxX, v.x);
        minY = std::min(minY, v.y);
        maxY = std::max(maxY, v.y);
    }
    const uint32_t fbw = std::max<uint32_t>(ctx.frame.fbw, 1u);
    const uint32_t fbBlock = GSInternal::framePageBaseToBlock(ctx.frame.fbp);
    const uint32_t zBlock = GSInternal::framePageBaseToBlock(ctx.zbuf.zbp);
    const int32_t y0 = std::max<int32_t>(static_cast<int32_t>(std::floor(minY)), ctx.scissor.y0);
    const int32_t y1 = std::min<int32_t>(static_cast<int32_t>(std::ceil(maxY)), ctx.scissor.y1);
    std::ostringstream shape;
    shape << "prim=" << int(batch.state.prim.type) << " x=[" << minX << "," << maxX << "] y=[" << minY << "," << maxY
          << "] scissor=[" << ctx.scissor.x0 << "," << ctx.scissor.x1 << "]x[" << ctx.scissor.y0 << "," << ctx.scissor.y1
          << "] " << (onGpu ? "GPU" : "CPU");

    MmDbgEntry c;
    c.framed = true;
    c.base = fbBlock;
    c.bw = fbw;
    c.psm = ctx.frame.psm;
    c.y0 = y0;
    c.y1 = y1;
    std::ostringstream os;
    os << "DRAW colour fbp=" << ctx.frame.fbp << " (blk " << fbBlock << ") fbw=" << fbw << " psm=" << int(ctx.frame.psm) << " "
       << shape.str();
    c.text = os.str();
    MmDbgPush(c);

    MmDbgEntry z;
    z.framed = true;
    z.base = zBlock;
    z.bw = fbw;
    z.psm = ctx.zbuf.psm;
    z.y0 = y0;
    z.y1 = y1;
    std::ostringstream zs;
    zs << "DRAW depth zbp=" << ctx.zbuf.zbp << " (blk " << zBlock << ") zpsm=" << int(ctx.zbuf.psm)
       << " zmask=" << int(ctx.zbuf.zmask) << " " << shape.str();
    z.text = zs.str();
    MmDbgPush(z);

    if (batch.state.prim.tme)
    {
        TextureKey key;
        key.tbp0 = ctx.tex0.tbp0;
        key.tbw = ctx.tex0.tbw;
        key.psm = ctx.tex0.psm;
        key.width = static_cast<uint16_t>(1u << std::min<uint8_t>(ctx.tex0.tw, 12u));
        key.height = static_cast<uint16_t>(1u << std::min<uint8_t>(ctx.tex0.th, 12u));
        uint32_t lo = 0;
        uint32_t hi = 0;
        TexturePageSpan(key, lo, hi);
        std::ostringstream ts;
        ts << "DRAW texture tbp0=" << key.tbp0 << " tbw=" << int(key.tbw) << " psm=" << int(key.psm) << " " << key.width << "x"
           << key.height << " cbp=" << ctx.tex0.cbp << " " << shape.str();
        MmDbgRecordSpan(lo, hi, ts.str());
    }
}

// Lists the recorded operations after seq 'sinceSeq' that touched page 'page', oldest first.
static void MmDbgDumpPage(uint32_t page, uint64_t sinceSeq)
{
    std::lock_guard<std::mutex> lock(g_mmDbgMutex);
    const uint64_t oldest = g_mmDbgSeq > kMmDbgRing ? g_mmDbgSeq - kMmDbgRing + 1u : 1u;
    int shown = 0;
    for (uint64_t seq = std::max<uint64_t>(sinceSeq + 1u, oldest); seq <= g_mmDbgSeq && shown < 25; ++seq)
    {
        const MmDbgEntry &e = g_mmDbgRing[(seq - 1u) % kMmDbgRing];
        if (!MmDbgTouches(e, page))
            continue;
        std::cout << "[GS-GL]     #" << e.seq << " " << e.text << std::endl;
        ++shown;
    }
    if (shown == 0)
        std::cout << "[GS-GL]     (no recorded op touched page " << page << " since the last clean compare)" << std::endl;
}

void GSGlBackend::Initialize(uint8_t *vram, uint32_t vramSize)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ResolveTarget(true, GlStat::ReadInitReset);
    m_vram = vram;
    m_vramSize = vramSize;
    if (SwitchTrace::On())
        SwitchTrace::Reset(vramSize);
    m_cpu.Initialize(vram, vramSize);
    m_presentVram.assign(vramSize, 0u);
    m_presenter.Initialize(m_presentVram.data(), vramSize);
    m_presentValid = false;
    MirrorResetClut();

    // The shadow starts from a copy of the same VRAM and then sees every call.
    const char *shadow = std::getenv("PS2X_GS_GL_SHADOW");
    if (vram && shadow && std::strcmp(shadow, "1") == 0)
    {
        m_shadowVram.assign(vram, vram + vramSize);
        m_shadow = std::make_unique<GSCpuBackend>();
        m_shadow->Initialize(m_shadowVram.data(), vramSize);
        std::cout << "[GS-GL] shadow compare enabled" << std::endl;
    }
}

void GSGlBackend::Reset()
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ResolveTarget(true, GlStat::ReadInitReset);
    m_cpu.Reset();
    MirrorResetClut();
    if (m_shadow)
        m_shadow->Reset();
}

// Page ranges [lo, hi) a CPU draw reads or writes: [0] the frame's, [1] the Z buffer's. False unless the draw is untextured,
// owner-thread, into a CT24/CT16 frame with a plain Z format and a non-empty scissor (the cases the GPU has no target for).
bool GSGlBackend::NarrowCpuDrawPages(const GSPrimitiveBatch &batch, uint32_t (&lo)[2], uint32_t (&hi)[2]) const
{
#if defined(_WIN32)
    if (!m_gl || !m_gl->IsOwnerThread() || batch.state.prim.tme)
        return false;
    const GSContext &c = batch.state.context;
    if (c.frame.psm != GS_PSM_CT24 && c.frame.psm != GS_PSM_CT16 && c.frame.psm != GS_PSM_CT16S)
        return false;
    if (c.zbuf.psm != GS_PSM_Z32 && c.zbuf.psm != GS_PSM_Z24 && c.zbuf.psm != GS_PSM_Z16 && c.zbuf.psm != GS_PSM_Z16S)
        return false;
    if (c.scissor.x0 > c.scissor.x1 || c.scissor.y0 > c.scissor.y1)
        return false;
    const uint32_t bw = std::max<uint32_t>(c.frame.fbw, 1u);
    PageSpan(GSInternal::framePageBaseToBlock(c.frame.fbp), bw, c.frame.psm, c.scissor.y0, c.scissor.y1, lo[0], hi[0]);
    PageSpan(GSInternal::framePageBaseToBlock(c.zbuf.zbp), bw, c.zbuf.psm, c.scissor.y0, c.scissor.y1, lo[1], hi[1]);
    return true;
#else
    (void)batch;
    (void)lo;
    (void)hi;
    return false;
#endif
}

void GSGlBackend::Submit(const GSPrimitiveBatch &batch)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ApplyOwnerRequests();
    const bool onGpu = TryDrawOnGpu(batch);
    CountGpuRoute(onGpu);
    if (onGpu)
    {
        ++m_gpuDraws;
    }
    else
    {
        // A CPU draw confined to the active frame's pixels keeps the target: its
        // rectangle is re-uploaded afterwards instead of invalidating the frame.
        const bool patch = CanPatchTargetForCpuDraw(batch);
        // An untextured draw into a frame the GPU has no target for (CT24/CT16) reads and writes only the pages of its
        // scissor rows, in the frame and in the Z buffer: only GPU work over those pages must land, and only caches over
        // them go stale (as for ClearFramebuffer), not every target.
        uint32_t narrowLo[2] = {0, 0};
        uint32_t narrowHi[2] = {0, 0};
        const bool narrow = !patch && NarrowCpuDrawPages(batch, narrowLo, narrowHi);
        if (narrow)
        {
            for (int k = 0; k < 2; ++k)
            {
                if (narrowLo[k] < narrowHi[k] && m_gl->ResolveIfDirtyOverlaps(m_vram, narrowLo[k], narrowHi[k], GlStat::ReadCpuFallbackDraw))
                    ++m_resolves;
            }
        }
        else
        {
            ResolveTarget(false, GlStat::ReadCpuFallbackDraw);
        }
        ++m_cpuDraws;
        if (SwitchTrace::On())
            SwitchTrace::OnCpuDraw(batch);
        m_cpu.Submit(batch);
        if (narrow)
        {
            const GSContext &c = batch.state.context;
            const uint32_t bw = std::max<uint32_t>(c.frame.fbw, 1u);
            m_gl->InvalidatePageRange(narrowLo[0], narrowHi[0], -1, GSInternal::framePageBaseToBlock(c.frame.fbp), bw, c.frame.psm,
                                      c.scissor.y0, c.scissor.y1);
            if (!c.zbuf.zmask)
                m_gl->InvalidatePageRange(narrowLo[1], narrowHi[1], -1, GSInternal::framePageBaseToBlock(c.zbuf.zbp), bw, c.zbuf.psm,
                                          c.scissor.y0, c.scissor.y1);
        }
        else if (patch)
            PatchTargetFromVram(batch.state.context.scissor);
        else
            NoteCpuWrite(batch);
    }
    if (MmDbgOn())
        MmDbgRecordDraw(batch, onGpu);
    // The shadow takes the batch last: its comparisons in ResolveTarget must see VRAM
    // as it was before this batch.
    if (m_shadow)
        m_shadow->Submit(batch);
    LogCountersIfDue();
}

void GSGlBackend::LoadClut(const GSTex0Reg &tex0, const GSTexClutReg &texclut)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    // The CLUT is only read from VRAM, so just the GPU pixels in its own pages need to land.
    // Calls that read no CLUT (see ClutCallReads) need no resolve.
    if (MmDbgOn())
    {
        const uint32_t lo = tex0.cbp >> 5u;
        const uint32_t rows = tex0.csm == 0u ? 0u : texclut.cov / kPageRows;
        const uint32_t hi = std::min<uint32_t>(lo + (rows + 1u) * std::max<uint32_t>(texclut.cbw, 1u) + 2u, kVramPageCount);
        std::ostringstream os;
        os << "CLUT cbp=" << tex0.cbp << " cpsm=" << int(tex0.cpsm) << " csm=" << int(tex0.csm) << " cld=" << int(tex0.cld)
           << " tpsm=" << int(tex0.psm) << " reads=" << ClutCallReads(tex0, m_clutMirrorCbp);
        MmDbgRecordSpan(lo, hi, os.str());
    }
    if (m_vram && ClutCallReads(tex0, m_clutMirrorCbp))
    {
#if defined(_WIN32)
        if (m_gl && m_gl->IsOwnerThread())
        {
            const uint32_t lo = tex0.cbp >> 5u;
            // CSM2 reads row cov of a cbw-page-wide CLUT, so every page row up to it is covered.
            const uint32_t rows = tex0.csm == 0u ? 0u : texclut.cov / kPageRows;
            const uint32_t hi = std::min<uint32_t>(lo + (rows + 1u) * std::max<uint32_t>(texclut.cbw, 1u) + 2u, kVramPageCount);
            if (m_gl->ResolveIfDirtyOverlaps(m_vram, lo, hi, GlStat::ReadClutLoad))
                ++m_resolves;
        }
        else
#endif
        {
            ResolveTarget(false, GlStat::ReadClutLoad);
        }
    }
    m_cpu.LoadClut(tex0, texclut);
    if (m_shadow)
        m_shadow->LoadClut(tex0, texclut);
    MirrorLoadClut(tex0, texclut);
}

void GSGlBackend::BeginTransfer(const GSTransferCommand &command)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    if (command.direction == 0u)
    {
        // Host-to-local writes only the destination rectangle's pages, in the destination psm's
        // page layout. A rectangle wider than its pitch spills into the rows after it, and a
        // pitch that rounds to no pages has no row stride, so that case covers all of VRAM.
        uint32_t pageW = 0;
        uint32_t pageH = 0;
        PsmPageSize(command.bitbltbuf.dpsm, pageW, pageH);
        const uint32_t pitch = PagesAcross(command.bitbltbuf.dbw, pageW);
        const bool noStride = std::max<uint32_t>(command.bitbltbuf.dbw, 1u) * 64u / pageW == 0u;
        const uint32_t endX = uint32_t(command.trxpos.dsax) + std::max<uint32_t>(command.trxreg.rrw, 1u);
        const uint32_t spillRows = (endX - 1u) / (pitch * pageW);
        const uint32_t page0 = command.bitbltbuf.dbp >> 5u;
        const uint32_t rowFirst = command.trxpos.dsay / pageH;
        const uint32_t rowLast = (static_cast<uint32_t>(command.trxpos.dsay) + std::max<uint32_t>(command.trxreg.rrh, 1u) - 1u) / pageH + spillRows;
        m_uploadLo = noStride ? 0u : std::min<uint32_t>(page0 + rowFirst * pitch, kVramPageCount);
        m_uploadHi = noStride ? kVramPageCount : std::min<uint32_t>(page0 + (rowLast + 1u) * pitch, kVramPageCount);
        m_uploadSpanValid = true;
        if (MmDbgOn())
        {
            std::ostringstream os;
            os << "XFER host->local dbp=" << command.bitbltbuf.dbp << " dbw=" << int(command.bitbltbuf.dbw)
               << " dpsm=" << int(command.bitbltbuf.dpsm) << " at (" << command.trxpos.dsax << "," << command.trxpos.dsay
               << ") size " << command.trxreg.rrw << "x" << command.trxreg.rrh;
            MmDbgRecordSpan(m_uploadLo, m_uploadHi, os.str());
        }
        ResolveAndInvalidatePages(m_uploadLo, m_uploadHi, GlStat::ReadHostToLocal);
        if (SwitchTrace::On())
            SwitchTrace::OnHostWrite(command);
    }
    else
    {
        m_uploadSpanValid = false;
        if (MmDbgOn())
            MmDbgRecordSpan(0u, kVramPageCount, "XFER local->host (whole VRAM)");
        // Local->host (direction 1) only reads VRAM, so cached frames and textures stay valid.
        // Local->local (direction 2) keeps the full invalidation.
        ResolveTarget(command.direction != 1u, GlStat::ReadLocalToHost);
        if (SwitchTrace::On())
            SwitchTrace::OnLocalToHost(command);
    }
    m_cpu.BeginTransfer(command);
    if (m_shadow)
        m_shadow->BeginTransfer(command);
}

void GSGlBackend::UploadImage(const uint8_t *data, uint32_t sizeBytes)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    if (m_uploadSpanValid)
        ResolveAndInvalidatePages(m_uploadLo, m_uploadHi, GlStat::ReadHostToLocal);
    else
        ResolveTarget(true, GlStat::ReadHostToLocalAll);
    m_cpu.UploadImage(data, sizeBytes);
    if (m_shadow)
        m_shadow->UploadImage(data, sizeBytes);
}

void GSGlBackend::Flush()
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    PublishOwnerWork();
    m_cpu.Flush();
    if (m_shadow)
        m_shadow->Flush();
}

void GSGlBackend::TextureFlush()
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    // No GPU resolve: the target reaches VRAM at vblank and before every owner-side CPU read
    // of the pages it overlaps. A texture cache flush only concerns the CPU side.
    m_cpu.TextureFlush();
    if (m_shadow)
        m_shadow->TextureFlush();
}

void GSGlBackend::Sync(GSSyncReason reason)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    if (reason == GSSyncReason::VSync)
    {
        ResolveForVblank();
        CopyVramForPresentation();
        PrintGlStatsIfDue();
    }
    else
    {
        PublishOwnerWork();
    }
    m_cpu.Sync(reason);
    if (m_shadow)
        m_shadow->Sync(reason);
}

// Records the CT32 frames of a presentation in shown, so that sampling knows each frame's real size. Both
// circuits are recorded whatever PMODE says: the presenter's circuit choice is not checked here. A later
// presentation of the same frame replaces its size.
static void NoteDisplayedFrames(std::vector<std::array<uint32_t, 4>> &shown, const GSPresentationRequest &r)
{
    for (int c = 0; c < 2; ++c)
    {
        const uint64_t dispfb = c == 0 ? r.dispfb1 : r.dispfb2;
        const uint64_t display = c == 0 ? r.display1 : r.display2;
        if (((dispfb >> 15) & 0x1Fu) != 0u)
            continue; // CT32 only
        const uint32_t fbw = static_cast<uint32_t>((dispfb >> 9) & 0x3Fu);
        if (fbw == 0u)
            continue;
        const uint32_t base = GSInternal::framePageBaseToBlock(static_cast<uint32_t>(dispfb & 0x1FFu));
        const uint32_t cols = static_cast<uint32_t>((display >> 32) & 0xFFFu) + 1u;
        const uint32_t rows = static_cast<uint32_t>((display >> 44) & 0x7FFu) + 1u;
        bool found = false;
        for (std::array<uint32_t, 4> &f : shown)
        {
            if (f[0] == base && f[1] == fbw)
            {
                f[2] = cols;
                f[3] = rows;
                found = true;
                break;
            }
        }
        if (!found)
            shown.push_back(std::array<uint32_t, 4>{base, fbw, cols, rows});
    }
}

PresentationFrame GSGlBackend::Present(const GSPresentationRequest &request)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ResolveTarget(false, GlStat::ReadPresent);
    // Before the first vblank there is no scan-out copy yet, so the live VRAM is used once.
    if (!m_presentValid)
        CopyVramForPresentation();
    // Displayed pages that parked depth covers: that depth reaches VRAM now, and the scan-out copy is refreshed
    // over those pages (the copy was taken at vblank, before this request was known).
    if (m_gl && m_gl->AnyParkedDepth() && m_presentVram.size() == m_vramSize)
    {
        for (int c = 0; c < 2; ++c)
        {
            const uint64_t dispfb = c == 0 ? request.dispfb1 : request.dispfb2;
            const uint64_t display = c == 0 ? request.display1 : request.display2;
            if (((dispfb >> 15) & 0x1Fu) != 0u)
                continue;
            const uint32_t fbw = static_cast<uint32_t>((dispfb >> 9) & 0x3Fu);
            if (fbw == 0u)
                continue;
            const uint32_t base = GSInternal::framePageBaseToBlock(static_cast<uint32_t>(dispfb & 0x1FFu));
            const int32_t rows = static_cast<int32_t>((display >> 44) & 0x7FFu) + 1;
            uint32_t lo = 0;
            uint32_t hi = 0;
            PageSpan(base, fbw, GS_PSM_CT32, 0, rows - 1, lo, hi);
            if (!m_gl->ParkedDepthOverlaps(lo, hi))
                continue;
            m_gl->FlushParkedRange(m_vram, lo, hi, 10);
            const size_t begin = static_cast<size_t>(lo) * kVramPageBytes;
            const size_t end = std::min<size_t>(static_cast<size_t>(hi) * kVramPageBytes, m_vramSize);
            if (begin < end)
                std::memcpy(m_presentVram.data() + begin, m_vram + begin, end - begin);
        }
    }
    if (SwitchTrace::On())
        SwitchTrace::OnPresent(request);
    NoteDisplayedFrames(m_displayedFrames, request);
    const GlStatClock start = GlStatStart();
    // m_presenter owns m_presentVram and only runs here, under m_glMutex, so it can decode in place.
    PresentationFrame frame = m_presenter.PresentInPlace(request);
    if (SwitchTrace::On())
        SwitchTrace::FrameEnd();
    GlStatAdd(GlStat::PresenterPresent, start, 0, 0);
    return frame;
}

// Copies VRAM for presentation. Called on the owner at vblank, after ResolveForVblank.
void GSGlBackend::CopyVramForPresentation()
{
    if (m_vram == nullptr || m_presentVram.size() != m_vramSize)
        return;
    const GlStatClock start = GlStatStart();
    std::memcpy(m_presentVram.data(), m_vram, m_vramSize);
    m_presentValid = true;
    GlStatAdd(GlStat::PresentCopy, start, 0, m_vramSize);
}

bool GSGlBackend::ClearFramebuffer(const GSContext &context, uint32_t rgba)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    // A clear writes only its scissor rows of the frame, so only those pages are touched.
    const bool colour = context.frame.psm == GS_PSM_CT32 || context.frame.psm == GS_PSM_CT24 ||
                        context.frame.psm == GS_PSM_CT16 || context.frame.psm == GS_PSM_CT16S;
    const bool rect = colour && context.scissor.x0 <= context.scissor.x1 && context.scissor.y0 <= context.scissor.y1;
    if (rect && m_gl)
    {
        const uint32_t base = GSInternal::framePageBaseToBlock(context.frame.fbp);
        const uint32_t bw = std::max<uint32_t>(context.frame.fbw, 1u);
        const int32_t y0 = static_cast<int32_t>(context.scissor.y0);
        const int32_t y1 = static_cast<int32_t>(context.scissor.y1);
        uint32_t lo = 0;
        uint32_t hi = 0;
        PageSpan(base, bw, context.frame.psm, y0, y1, lo, hi);
        if (m_gl->ResolveIfDirtyOverlaps(m_vram, lo, hi, GlStat::ReadClearRect))
            ++m_resolves;
        m_gl->InvalidatePageRange(lo, hi, -1, base, bw, context.frame.psm, y0, y1);
        if (MmDbgOn())
        {
            MmDbgEntry e;
            e.framed = true;
            e.base = base;
            e.bw = bw;
            e.psm = context.frame.psm;
            e.y0 = y0;
            e.y1 = y1;
            e.text = "CLEAR colour rect (scissor rows)";
            MmDbgPush(std::move(e));
        }
    }
    else
    {
        ResolveTarget(true, GlStat::ReadClearAll);
    }
    if (m_shadow)
        m_shadow->ClearFramebuffer(context, rgba);
    return m_cpu.ClearFramebuffer(context, rgba);
}

uint32_t GSGlBackend::ConsumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    // Reads VRAM only: no cache invalidation (see BeginTransfer).
    ResolveTarget(false, GlStat::ReadConsume);
    if (m_shadow)
    {
        // The shadow must consume the same bytes so its transfer state stays in step.
        std::vector<uint8_t> scratch(maxBytes);
        m_shadow->ConsumeLocalToHostBytes(scratch.data(), maxBytes);
    }
    return m_cpu.ConsumeLocalToHostBytes(dst, maxBytes);
}

uint32_t GSGlBackend::ReadVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y) const
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ResolveTarget(false, GlStat::ReadVramRead);
    return m_cpu.ReadVram(psm, base, bw, x, y);
}

void GSGlBackend::WriteVram(uint32_t psm, uint32_t base, uint32_t bw, uint32_t x, uint32_t y, uint32_t value)
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ResolveTarget(true, GlStat::ReadWriteVram);
    m_cpu.WriteVram(psm, base, bw, x, y, value);
    if (m_shadow)
        m_shadow->WriteVram(psm, base, bw, x, y, value);
}

void GSGlBackend::SnapshotVram(std::vector<uint8_t> &out) const
{
    std::lock_guard<std::mutex> lock(m_glMutex);
    ResolveTarget(false, GlStat::ReadSnapshot);
    if (SwitchTrace::On())
        SwitchTrace::OnWordRange(0u, static_cast<uint32_t>(SwitchTrace::S().owner.size()), SwitchTrace::kOther);
    m_cpu.SnapshotVram(out);
}

GSTransferSnapshot GSGlBackend::GetTransferSnapshot() const
{
    // Reads only backend bookkeeping, not VRAM, so the GPU target can stay as it is.
    return m_cpu.GetTransferSnapshot();
}

bool GSGlBackend::EnsureRenderer()
{
#if defined(_WIN32)
    if (m_gl)
        return true;
    if (m_glDisabled)
        return false;

    auto renderer = std::make_unique<GlRenderer>();
    std::string reason;
    if (!renderer->Create(reason))
    {
        std::cout << "[GS-GL] init failed: " << reason << std::endl;
        const std::string warning = "[GS-GL] WARNING: OpenGL renderer unavailable (" + reason +
                                    "); using the CPU renderer (slow)";
        std::cout << warning << std::endl;
        std::cerr << warning << std::endl;
        m_glDisabled = true;
        return false;
    }
    std::cout << "[GS-GL] context ready on owner thread" << std::endl;
    m_gl = std::move(renderer);
    return true;
#else
    m_glDisabled = true;
    return false;
#endif
}

uint32_t GSGlBackend::TargetHeightFor(uint32_t base, uint32_t bw) const
{
    // A CT32 frame is laid out in 8 KiB pages, each 64 x 32 pixels, and the
    // target can only cover rows whose pages fit inside VRAM.
    const uint32_t firstPage = base >> 5u;
    const uint64_t totalPages = m_vramSize / kVramPageBytes;
    if (firstPage >= totalPages || bw == 0u)
        return 0u;
    const uint64_t pageRows = (totalPages - firstPage) / bw;
    return static_cast<uint32_t>(std::min<uint64_t>(kMaxTargetRows, pageRows * kPageRows));
}

// The texture a textured draw samples. CLUT state only matters for indexed formats.
static TextureKey MakeTextureKey(const GSDrawState &state, uint32_t clutGen)
{
    const GSTex0Reg &tex = state.context.tex0;
    TextureKey key;
    key.tbp0 = tex.tbp0;
    key.psm = tex.psm;
    key.tbw = tex.tbw;
    uint32_t decodedWidth = 0;
    uint32_t decodedHeight = 0;
    DecodedTextureSize(state, decodedWidth, decodedHeight);
    key.width = static_cast<uint16_t>(decodedWidth);
    key.height = static_cast<uint16_t>(decodedHeight);
    key.ta0 = state.texa.ta0;
    key.ta1 = state.texa.ta1;
    key.aem = state.texa.aem;
    if (IsFourBitIndexedPsm(tex.psm) || IsEightBitIndexedPsm(tex.psm))
    {
        key.cpsm = tex.cpsm;
        key.csm = tex.csm;
        key.csa = tex.csa;
        key.clutGen = clutGen;
    }
    return key;
}

// CLUT mirror: the same latch and reads as GSCpuBackend::LoadClut(), so decoded
// textures see the palette the CPU backend would hold.
void GSGlBackend::MirrorLoadClut(const GSTex0Reg &tex0, const GSTexClutReg &texclut)
{
    if (!m_vram || (!IsFourBitIndexedPsm(tex0.psm) && !IsEightBitIndexedPsm(tex0.psm)))
        return;
    switch (tex0.cld)
    {
    case 0u:
    case 6u:
    case 7u:
        return;
    case 1u:
        break;
    case 2u:
        m_clutMirrorCbp[0] = tex0.cbp;
        break;
    case 3u:
        m_clutMirrorCbp[1] = tex0.cbp;
        break;
    case 4u:
        if (m_clutMirrorCbp[0] == tex0.cbp)
            return;
        m_clutMirrorCbp[0] = tex0.cbp;
        break;
    case 5u:
        if (m_clutMirrorCbp[1] == tex0.cbp)
            return;
        m_clutMirrorCbp[1] = tex0.cbp;
        break;
    default:
        return;
    }

    // Mirrors LoadClutUnlocked() in gs_cpu_backend.cpp.
    const std::array<uint16_t, 512> before = m_clutMirror;
    const bool fourBit = IsFourBitIndexedPsm(tex0.psm);
    const bool sixteenBit = tex0.cpsm == GS_PSM_CT16 || tex0.cpsm == GS_PSM_CT16S;
    const bool thirtyTwoBit = tex0.cpsm == GS_PSM_CT32 || tex0.cpsm == GS_PSM_CT24;
    if (!sixteenBit && !thirtyTwoBit)
        return;

    if (g_glStatsOn)
        ++g_texStats.clutLoads;
    const uint32_t entryCount = fourBit ? 16u : 256u;
    const uint32_t csaMask = sixteenBit ? 0x1Fu : 0x0Fu;
    const uint32_t destinationBase = (static_cast<uint32_t>(tex0.csa) & csaMask) << 4u;
    const bool loadCsm1Suffix = tex0.csm == 0u && thirtyTwoBit && !fourBit;
    const uint32_t firstEntry = loadCsm1Suffix ? destinationBase : 0u;

    for (uint32_t entry = firstEntry; entry < entryCount; ++entry)
    {
        uint32_t sourceX = 0u;
        uint32_t sourceY = 0u;
        uint32_t sourceWidth = 1u;
        if (tex0.csm == 0u)
        {
            const uint32_t sourceIndex = SwizzleClutIndexCsm1(entry);
            sourceX = sourceIndex & 0x0Fu;
            sourceY = sourceIndex >> 4u;
        }
        else
        {
            sourceWidth = texclut.cbw != 0u ? static_cast<uint32_t>(texclut.cbw) : 1u;
            sourceX = (static_cast<uint32_t>(texclut.cou) << 4u) + entry;
            sourceY = static_cast<uint32_t>(texclut.cov);
        }

        const uint32_t raw = GSMem::ReadTexture(m_texPages, m_vram, tex0.cpsm, tex0.cbp, sourceWidth, sourceX, sourceY);
        const uint32_t destination = (loadCsm1Suffix ? entry : destinationBase + entry) & (sixteenBit ? 0x1FFu : 0x0FFu);
        if (sixteenBit)
        {
            m_clutMirror[destination] = static_cast<uint16_t>(raw);
        }
        else
        {
            m_clutMirror[destination] = static_cast<uint16_t>(raw & 0xFFFFu);
            m_clutMirror[destination + 256u] = static_cast<uint16_t>(raw >> 16u);
        }
    }
    if (m_clutMirror != before)
    {
        m_clutGen = InternClutPalette();
        if (g_glStatsOn)
            ++g_texStats.clutChanges;
    }
}

// Returns the id of the current palette entries. A palette seen before gets its old id,
// so textures decoded with it are still cached. The table is cleared when it grows large;
// ids are never reused, so cleared palettes just stop matching.
uint32_t GSGlBackend::InternClutPalette()
{
    constexpr size_t kMaxPalettes = 4096;
    if (m_clutIds.size() >= kMaxPalettes)
        m_clutIds.clear();
    const auto found = m_clutIds.find(m_clutMirror);
    if (found != m_clutIds.end())
        return found->second;
    const uint32_t id = m_clutNextId++;
    m_clutIds.emplace(m_clutMirror, id);
    return id;
}

void GSGlBackend::MirrorResetClut()
{
    m_clutMirror.fill(0u);
    m_clutMirrorCbp.fill(0u);
    m_clutGen = InternClutPalette();
    if (g_glStatsOn)
        ++g_texStats.clutChanges;
}


bool GSGlBackend::TryDrawOnGpu(const GSPrimitiveBatch &batch)
{
#if defined(_WIN32)
    SwitchTrace::CoverScope coverScope;
    GpuDrawPolicy policy;
    if (m_glDisabled)
        return RejectGpu(GpuReject::Disabled);
    // An empty scissor rectangle draws nothing, as WritePixel() rejects every pixel, whatever the frame format is.
    if (batch.state.context.scissor.x0 > batch.state.context.scissor.x1 || batch.state.context.scissor.y0 > batch.state.context.scissor.y1)
        return true;
    if (!ClassifyGpuDraw(batch, policy))
        return false;

    const GSDrawState &state = batch.state;
    const GSContext &ctx = state.context;
    const uint32_t base = GSInternal::framePageBaseToBlock(ctx.frame.fbp);
    const uint32_t bw = std::max<uint32_t>(ctx.frame.fbw, 1u);
    const uint32_t width = bw * 64u;
    const uint32_t height = TargetHeightFor(base, bw);
    const GSScissorReg &scissor = ctx.scissor;
    // An empty scissor rectangle draws nothing, as WritePixel() rejects every pixel.
    if (scissor.x0 > scissor.x1 || scissor.y0 > scissor.y1)
        return true;
    // Draws that reach outside the target fall back to the CPU backend.
    if (scissor.x0 > scissor.x1 || scissor.y0 > scissor.y1 || scissor.x1 >= width || scissor.y1 >= height)
        return RejectGpu(GpuReject::Scissor);
    if (policy.drawsNothing)
        return true;
    if (!EnsureRenderer())
        return RejectGpu(GpuReject::Renderer);

    GlRenderer &gl = *m_gl;
    // Only the owner thread holds the GS context.
    if (!gl.IsOwnerThread())
        return RejectGpu(GpuReject::NotOwner);
    if (SwitchTrace::On())
        SwitchTrace::SetCover(batch, base, bw, scissor);
    if (!gl.ActivateTarget(m_vram, base, bw, width, height))
    {
        std::cout << "[GS-GL] target create failed, falling back to cpu" << std::endl;
        m_glDisabled = true;
        return RejectGpu(GpuReject::Target);
    }

    if (gl.PatchOverlaps(scissor.x0, scissor.y0, scissor.x1, scissor.y1))
        gl.FlushPatch(m_vram);
    // The draw writes and (for blending) reads only scissor rows, so their stale bands must match VRAM first.
    gl.UploadStaleRowsIn(m_vram, scissor.y0, scissor.y1);

    GLuint texture = 0;
    const bool textured = state.prim.tme;
    // Draws with depth use the textured stream: its shader computes exact Z per pixel.
    // Blended and fogged draws also use the shader stream, which reads the destination.
    if (policy.blend && !gl.BlendSupported())
        return RejectGpu(GpuReject::Blend);
    const bool useTexStream = textured || policy.depthNeeded || policy.blend || state.prim.fge;
    if (policy.depthNeeded &&
        !gl.PrepareDepth(m_vram, GSInternal::framePageBaseToBlock(ctx.zbuf.zbp), ctx.zbuf.psm, policy.ztst != 1u,
                         GlRenderer::Rect{scissor.x0, scissor.x1, scissor.y0, scissor.y1}))
        return RejectGpu(GpuReject::DepthPrep);
    if (textured)
    {
        const TextureKey key = MakeTextureKey(state, m_clutGen);
        uint32_t pageLo = 0;
        uint32_t pageHi = 0;
        TexturePageSpan(key, pageLo, pageHi);
        if (gl.CanSampleActiveFrame(key))
        {
            texture = gl.CopyActiveForSampling(m_vram, key);
        }
        else
        {
            if (gl.ResolveActiveIfOverlapping(m_vram, key, SampledTexels(state, batch)))
                ++m_resolves;
            int sourceTarget = -1;
            const SampleRect sample = SampledTexels(state, batch);
            const size_t sampleWhy = g_glStatsOn ? static_cast<size_t>(gl.ClassifySampleSource(key, sample)) : 0u;
            if (g_glStatsOn)
                ++g_sampleFilter[state.linearFilter ? 1 : 0];
            SampleRect copy;
            if (gl.CanSampleTargetFor(key, sample, m_displayedFrames, copy, sourceTarget))
            {
                if (SampleLogOn() && g_sampleLogged++ < 400)
                    std::fprintf(stderr, "[GS-GL-SAMPLELOG] key=%ux%u tbp0=%u tbw=%u linear=%d sample=%d..%d,%d..%d copy=%d..%d,%d..%d\n",
                                 key.width, key.height, key.tbp0, key.tbw, state.linearFilter ? 1 : 0, sample.u0, sample.u1,
                                 sample.v0, sample.v1, copy.u0, copy.u1, copy.v0, copy.v1);
                texture = gl.CopyTargetForSampling(key, copy, sourceTarget, m_vram);
                if (g_glStatsOn)
                    ++g_sampleWhy[sampleWhy][static_cast<size_t>(SampleOutcome::Copy)];
            }
            else
            {
                texture = gl.FindValidTexture(key);
                if (g_glStatsOn)
                    ++g_sampleWhy[sampleWhy][static_cast<size_t>(texture != 0 ? SampleOutcome::Cache : SampleOutcome::Decode)];
            }
            if (SwitchTrace::On() && texture == 0)
            {
                SwitchTrace::OnWordRange(pageLo * 2048u, pageHi * 2048u, SwitchTrace::kTexture);
                {
                    const SampleRect sr = SampledTexels(state, batch);
                    SwitchTrace::OnTextureMiss(key.tbp0, key.tbw, key.psm, key.width, key.height, pageLo, pageHi, sr.u0, sr.u1, sr.v0, sr.v1, ctx.clamp);
                }
            }
            if (texture == 0)
            {
                // Revalidating or decoding reads VRAM over the key's pages, so parked rows there reach VRAM first.
                // A copy or a cached texture reads no VRAM and leaves parked rows parked.
                gl.FlushParkedRange(m_vram, pageLo, pageHi, 8);
                texture = gl.RevalidateTexture(key, m_vram);
            }
            if (g_glStatsOn)
            {
                ++g_texStats.lookups;
                if (texture != 0)
                    ++g_texStats.hits;
                else
                    ++g_texStats.miss[static_cast<size_t>(gl.ClassifyTextureMiss(key))];
            }
            if (texture == 0)
            {
                const GlStatClock decodeStart = GlStatStart();
                if (g_glStatsOn)
                {
                    ++g_texStats.decodes;
                    g_texStats.texels += static_cast<uint64_t>(key.width) * key.height;
                }
                DecodeTexture(m_texPages, m_vram, key, state.texa, m_clutMirror, m_texStaging);
                GlStatAdd(GlStat::TextureDecode, decodeStart, key.height,
                          static_cast<uint64_t>(key.width) * key.height * sizeof(uint32_t));
                texture = gl.StoreTexture(key, pageLo, pageHi, m_texStaging.data(), m_vram);
            }
        }
        if (texture == 0)
            return RejectGpu(GpuReject::TexId0);
    }

    // Textured draws queue into their own stream; plain draws keep the narrow one.
    std::vector<float> &stream = useTexStream ? gl.pendingTexVertices : gl.pendingVertices;
    const size_t floatsPerVertex = useTexStream ? kTexFloatsPerVertex : kFloatsPerVertex;
    const size_t firstFloat = stream.size();
    bool drawn = false;
    if (useTexStream)
    {
        if (batch.state.prim.type == GS_PRIM_SPRITE)
        {
            AppendTexturedSprite(stream, batch);
            drawn = true;
        }
        else
        {
            drawn = AppendTexturedTriangle(stream, batch);
        }
    }
    else if (batch.state.prim.type == GS_PRIM_SPRITE)
    {
        AppendSprite(stream, batch);
        drawn = true;
    }
    else
    {
        drawn = AppendTriangle(stream, batch);
    }
    if (!drawn)
    {
        // Nothing covers a pixel, so there is nothing to queue.
        stream.resize(firstFloat);
        return true;
    }

    GlRenderer::DrawRange range{};
    range.first = static_cast<GLint>(firstFloat / floatsPerVertex);
    range.count = static_cast<GLsizei>((stream.size() - firstFloat) / floatsPerVertex);
    range.x = scissor.x0;
    range.y = scissor.y0;
    range.width = scissor.x1 - scissor.x0 + 1;
    range.height = scissor.y1 - scissor.y0 + 1;
    range.colorMask = static_cast<uint8_t>(policy.fbWrite & (policy.rgbOnly ? 0x7u : 0xFu));
    range.textured = useTexStream;
    range.texture = texture;
    range.depthTest = policy.depthNeeded;
    range.depthFunc = DepthFuncFor(policy.ztst);
    range.depthMask = policy.zWrite;
    range.stencilWrite = policy.zWrite;
    range.blend = policy.blend;
    if (policy.zWrite)
        gl.MarkZWritten(scissor.x0, scissor.x1, scissor.y0, scissor.y1);
    if (SwitchTrace::On())
        SwitchTrace::OnGpuDraw();
    gl.pendingRanges.push_back(range);
    gl.MarkDirty(scissor.x0, scissor.x1, scissor.y0, scissor.y1);

    // Flush and publish on every GPU draw. Nothing stays pending once this call
    // returns, so another thread that resolves afterwards sees the draw through
    // the owner's fence.
    // Draws are batched: they are submitted on owner readbacks, target switches,
    // Flush/Sync, a publish request, or every kMaxPendingDraws draws.
    if (gl.pendingRanges.size() >= kMaxPendingDraws ||
        gl.pendingVertices.size() + gl.pendingTexVertices.size() >= kMaxPendingFloats)
        gl.FlushPending();
    return true;
#else
    (void)batch;
    return false;
#endif
}

bool GSGlBackend::CanPatchTargetForCpuDraw(const GSPrimitiveBatch &batch) const
{
#if defined(_WIN32)
    if (!m_gl || !m_gl->IsOwnerThread())
        return false;
    const GlRenderer::Target *target = m_gl->ActiveTarget();
    if (target == nullptr)
        return false;
    const GSContext &ctx = batch.state.context;
    // Only writes into the active CT32 frame, with no Z writes, stay inside the
    // target's pixels; anything else could touch memory the target does not mirror.
    if (ctx.frame.psm != GS_PSM_CT32 || !ctx.zbuf.zmask)
        return false;
    if (GSInternal::framePageBaseToBlock(ctx.frame.fbp) != target->base ||
        std::max<uint32_t>(ctx.frame.fbw, 1u) != target->bw)
        return false;
    const GSScissorReg &scissor = ctx.scissor;
    return scissor.x0 <= scissor.x1 && scissor.y0 <= scissor.y1 && scissor.x1 < target->width &&
           scissor.y1 < target->height;
#else
    (void)batch;
    return false;
#endif
}

void GSGlBackend::PatchTargetFromVram(const GSScissorReg &scissor)
{
#if defined(_WIN32)
    if (m_gl && m_gl->ActiveTarget() != nullptr)
        m_gl->PatchActive(scissor.x0, scissor.y0, scissor.x1, scissor.y1);
#else
    (void)scissor;
#endif
}

void GSGlBackend::NoteCpuWrite(const GSPrimitiveBatch &batch)
{
#if defined(_WIN32)
    if (!m_gl)
        return;
    const GSContext &ctx = batch.state.context;
    const GSScissorReg &scissor = ctx.scissor;
    const bool zWrite = !ctx.zbuf.zmask;
    // CPU writes stay within the scissor rows of their frame. Z writes go to the Z
    // buffer's pages, which only Z32 frames with the frame's pitch are tracked for.
    // Anything else (other formats, empty scissor) invalidates every cached frame.
    if (ctx.frame.psm != GS_PSM_CT32 || (zWrite && ctx.zbuf.psm != GS_PSM_Z32) ||
        scissor.x0 > scissor.x1 || scissor.y0 > scissor.y1)
    {
        m_gl->InvalidateAll();
        return;
    }
    const uint32_t bw = std::max<uint32_t>(ctx.frame.fbw, 1u);
    m_gl->InvalidateOverlapping(GSInternal::framePageBaseToBlock(ctx.frame.fbp), bw, GS_PSM_CT32, scissor.y0, scissor.y1, -1);
    if (zWrite)
        m_gl->InvalidateOverlapping(GSInternal::framePageBaseToBlock(ctx.zbuf.zbp), bw, ctx.zbuf.psm, scissor.y0, scissor.y1, -1);
#else
    (void)batch;
#endif
}

// Owner: submits pending draws. Other threads cannot submit, so they only ask the owner to resolve.
void GSGlBackend::PublishOwnerWork()
{
#if defined(_WIN32)
    if (m_gl && m_gl->IsOwnerThread())
    {
        if (m_gl->HasPendingDraws())
            m_gl->FlushPending();
        return;
    }
#endif
    // Non-owner: only a request is recorded; the owner's ApplyOwnerRequests does the readback.
    ResolveTarget(false, GlStat::ReadOwnerRequest);
}

void GSGlBackend::ResolveAndInvalidatePages(uint32_t lo, uint32_t hi, GlStat reason)
{
#if defined(_WIN32)
    if (!m_gl)
        return;
    if (m_gl->ResolveIfDirtyOverlaps(m_vram, lo, hi, reason))
        ++m_resolves;
    m_gl->InvalidatePageRange(lo, hi, -1);
#else
    (void)lo;
    (void)hi;
#endif
}

// Owner: writes the active target's dirty rows into VRAM, and invalidates the cached
// frames when asked. Other threads: no GL access at all; the request is applied later.
void GSGlBackend::ResolveTarget(bool invalidate, GlStat reason) const
{
#if defined(_WIN32)
    if (!m_gl)
        return;
    if (!m_gl->IsOwnerThread())
    {
        RequestOwnerResolve(invalidate);
        return;
    }
    // Presentation scans out colour only, so Present leaves the pending Z rectangle alone.
    // Every other reader may look at VRAM Z, so parked depth reaches VRAM first.
    if (reason != GlStat::ReadPresent)
        m_gl->FlushParkedDepth(m_vram, 9);
    if (m_gl->ReadbackActive(m_vram, reason, reason != GlStat::ReadPresent))
    {
        ++m_resolves;
        // Only a fully resolved target can be compared: pending draws are not in VRAM yet.
        if (!m_gl->HasDirtyActive())
            CompareWithShadow(reason);
    }
    if (invalidate)
        m_gl->InvalidateAll();
#else
    (void)invalidate;
#endif
}

// Non-owner threads cannot touch GPU state, so they only record what the owner must do.
// The owner applies it at its next Submit or at vblank, whichever comes first.
void GSGlBackend::RequestOwnerResolve(bool invalidate) const
{
    if (invalidate)
        m_invalidateRequested.store(true, std::memory_order_release);
    m_resolveRequested.store(true, std::memory_order_release);
}

// Owner only: applies a request made by another thread. Runs at the start of Submit so the
// request lands before this batch touches VRAM or the GPU target.
void GSGlBackend::ApplyOwnerRequests() const
{
#if defined(_WIN32)
    if (!m_gl || !m_gl->IsOwnerThread())
        return;
    const bool resolve = m_resolveRequested.exchange(false, std::memory_order_acq_rel);
    const bool invalidate = m_invalidateRequested.exchange(false, std::memory_order_acq_rel);
    if (resolve || invalidate)
        ResolveTarget(invalidate, GlStat::ReadOwnerRequest);
#endif
}

// Owner only, once per vblank. The dirty rows of the active target go to VRAM before the
// displayed field is captured. The GPU target stays valid, so drawing continues from it.
// Compared with the shadow on every vblank that finds the target fully resolved, not only
// after a readback, so an unchanged VRAM is checked as well.
void GSGlBackend::ResolveForVblank() const
{
#if defined(_WIN32)
    if (!m_gl)
        return;
    if (!m_gl->IsOwnerThread())
    {
        RequestOwnerResolve(false);
        return;
    }
    // This resolve covers every request made so far.
    m_resolveRequested.store(false, std::memory_order_release);
    const bool invalidate = m_invalidateRequested.exchange(false, std::memory_order_acq_rel);
    // Scan-out reads colour only: pending Z stays in the target until a depth reader needs it.
    if (m_gl->ReadbackActive(m_vram, GlStat::ReadVSync, false))
        ++m_resolves;
    if (!m_gl->HasDirtyActive())
    {
        // The shadow compare reads all of VRAM, so parked depth reaches VRAM first.
        if (m_shadow)
            m_gl->FlushParkedDepth(m_vram, 12);
        CompareWithShadow(GlStat::ReadVSync);
    }
    if (invalidate)
    {
        // Invalidation would make a target re-upload from VRAM, so parked rows reach VRAM first.
        m_gl->FlushParkedDepth(m_vram, 0);
        m_gl->InvalidateAll();
    }
#endif
}

void GSGlBackend::CompareWithShadow(GlStat reason) const
{
#if defined(_WIN32)
    if (!m_shadow || m_vram == nullptr)
        return;
    ++m_shadowCompares;
    const size_t bytes = std::min<size_t>(m_shadowVram.size(), m_vramSize);
    if (std::memcmp(m_vram, m_shadowVram.data(), bytes) == 0)
    {
        g_mmDbgCleanSeq = g_mmDbgSeq;
        g_mmDbgInEpisode = false;
        return;
    }
    // Print the first few differing words; count them all.
    constexpr uint64_t kPrintLimit = 16;
    for (size_t at = 0; at + sizeof(uint32_t) <= bytes; at += sizeof(uint32_t))
    {
        uint32_t got = 0;
        uint32_t want = 0;
        std::memcpy(&got, m_vram + at, sizeof(got));
        std::memcpy(&want, m_shadowVram.data() + at, sizeof(want));
        if (got == want)
            continue;
    if (m_shadowMismatchWords < kPrintLimit)
        {
            std::cout << "[GS-GL] shadow mismatch byte=0x" << std::hex << at << " gpu=0x" << got << " cpu=0x" << want
                      << std::dec << std::endl;
        }
        ++m_shadowMismatchWords;
    }
    // PS2X_GS_GL_MMDBG: for the first mismatching compare of each run (since the last clean compare),
    // the first differing word per page and the recorded operations since that clean compare.
    if (!MmDbgOn() || g_mmDbgInEpisode)
        return;
    g_mmDbgInEpisode = true;
    if (++g_mmDbgEpisodes > 3)
        return;
    std::cout << "[GS-GL] mismatch episode " << g_mmDbgEpisodes << " compare #" << m_shadowCompares << " ops since seq "
              << g_mmDbgCleanSeq << " (now " << g_mmDbgSeq << ") reason=" << kGlStatNames[static_cast<size_t>(reason)];
    if (m_gl)
        std::cout << " " << m_gl->DescribeActive();
    std::cout << std::endl;
    const size_t pageCount = bytes / 8192u + 1u;
    std::vector<uint32_t> pageWords(pageCount, 0u);
    std::vector<size_t> pageFirst(pageCount, static_cast<size_t>(-1));
    for (size_t at = 0; at + sizeof(uint32_t) <= bytes; at += sizeof(uint32_t))
    {
        uint32_t got = 0;
        uint32_t want = 0;
        std::memcpy(&got, m_vram + at, sizeof(got));
        std::memcpy(&want, m_shadowVram.data() + at, sizeof(want));
        if (got == want)
            continue;
        const size_t page = at / 8192u;
        if (pageWords[page]++ == 0u)
            pageFirst[page] = at;
    }
    int listed = 0;
    for (size_t page = 0; page < pageCount && listed < 3; ++page)
    {
        if (pageWords[page] == 0u)
            continue;
        ++listed;
        const size_t at = pageFirst[page];
        uint32_t got = 0;
        uint32_t want = 0;
        std::memcpy(&got, m_vram + at, sizeof(got));
        std::memcpy(&want, m_shadowVram.data() + at, sizeof(want));
        std::cout << "[GS-GL]   page " << page << " (VRAM 0x" << std::hex << (page * 8192u) << std::dec << "): " << pageWords[page]
                  << " words, first at byte 0x" << std::hex << at << std::dec << " gpu=0x" << std::hex << got << " (lo16 0x"
                  << (got & 0xffffu) << " hi16 0x" << (got >> 16u) << ") cpu=0x" << want << " (lo16 0x" << (want & 0xffffu)
                  << " hi16 0x" << (want >> 16u) << ")" << std::dec << std::endl;
        MmDbgDumpPage(static_cast<uint32_t>(page), g_mmDbgCleanSeq);
    }
#endif
}

void GSGlBackend::LogCountersIfDue()
{
#if defined(_WIN32)
    PrintGlStatsIfDue();
    ++m_submitsSinceLog;
    const auto now = std::chrono::steady_clock::now();
    if (m_submitsSinceLog < 600u || now - m_lastLog < std::chrono::seconds(5))
        return;
    m_submitsSinceLog = 0;
    m_lastLog = now;
    std::cout << "[GS-GL] gpu=" << m_gpuDraws << " cpu=" << m_cpuDraws << " resolves=" << m_resolves;
    if (m_shadow)
        std::cout << " shadowCompares=" << m_shadowCompares << " shadowMismatchWords=" << m_shadowMismatchWords;
    std::cout << std::endl;
#endif
}
