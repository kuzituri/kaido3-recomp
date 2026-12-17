// Based on Blackline Interactive implementation
#include "runtime/ps2_memory.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <vector>

// PS2X_TRACE_VU=1 (off by default). Zero cost when off: every hot-path hook is guarded by g_ps2VuTraceOn,
// which is read once at static init. Text records "VUTRACE <KIND> ..." go to PS2X_TRACE_VU_FILE (stderr if
// unset). Only guest vsyncs in [PS2X_TRACE_VU_FROM, PS2X_TRACE_VU_TO] (inclusive; default 0..all) are logged.
// Binary data goes to PS2X_TRACE_VU_DIR (default "."): unpack.bin, xgkick.bin and memsnap.bin (appended; the
// text record gives off=/len=), and micro_<fnv1a64>.bin once per distinct MPG microprogram.
// PS2X_TRACE_VU_MEMSNAP=N copies the 16 KB VU1 data memory of the first N MSCAL/MSCNT of each vsync into
// memsnap.bin. XGKICK and the VU1 run-end record are emitted from vu/ps2_vu1_core.cpp.
// PS2X_TRACE_VU_RUNMEM=1 (6.x extension): VUTRACE RUNSTART is emitted at each VU1 run start (startpc, vi09, vf01..vf04
// as 4 floats each, %.9g), and the first 2048 bytes (qw 0..127) of VU1 data memory are appended to runmem.bin
// (off/len in the record). The VU1 run-end record gains vi09end=.
// Spec: native/docs/oracle_3d_audit.md section 6.

// Vsync counter shared with the GS trace (defined in gs/gs_frontend.cpp).
uint64_t ps2DmaSrcVsync();

namespace
{
    bool vuTraceEnvOn()
    {
        const char *v = std::getenv("PS2X_TRACE_VU");
        return v != nullptr && v[0] != '\0' && v[0] != '0';
    }

    uint64_t vuTraceEnvU64(const char *name, uint64_t def)
    {
        const char *v = std::getenv(name);
        return (v != nullptr && v[0] != '\0') ? std::strtoull(v, nullptr, 10) : def;
    }

    constexpr int kBlobUnpack = 0;
    constexpr int kBlobXgkick = 1;
    constexpr int kBlobMemsnap = 2;
    constexpr int kBlobRunmem = 3;
    constexpr uint32_t kRunmemBytes = 2048u; // VU1 data qw 0..127
    constexpr int kBlobCount = 4;
    constexpr const char *kBlobNames[kBlobCount] = {"unpack.bin", "xgkick.bin", "memsnap.bin", "runmem.bin"};

    struct VuTraceState
    {
        std::mutex mu;
        uint64_t from = 0;
        uint64_t to = UINT64_MAX;
        uint32_t memsnap = 0;
        bool runmem = false;
        std::FILE *text = nullptr;
        bool ownsText = false;
        std::string dir = ".";
        std::FILE *blob[kBlobCount] = {nullptr, nullptr, nullptr, nullptr};
        uint64_t blobOff[kBlobCount] = {0, 0, 0, 0};
        std::set<uint64_t> micro;
        uint64_t lastVsync = UINT64_MAX;
        uint64_t snapVsync = UINT64_MAX;
        uint32_t snapCount = 0;

        VuTraceState()
        {
            from = vuTraceEnvU64("PS2X_TRACE_VU_FROM", 0);
            to = vuTraceEnvU64("PS2X_TRACE_VU_TO", UINT64_MAX);
            memsnap = static_cast<uint32_t>(vuTraceEnvU64("PS2X_TRACE_VU_MEMSNAP", 0));
            runmem = vuTraceEnvU64("PS2X_TRACE_VU_RUNMEM", 0) != 0;
            if (const char *d = std::getenv("PS2X_TRACE_VU_DIR"))
                dir = d;
            if (const char *f = std::getenv("PS2X_TRACE_VU_FILE"))
            {
                text = std::fopen(f, "w");
                ownsText = text != nullptr;
            }
            if (!text)
                text = stderr;
        }

        ~VuTraceState()
        {
            for (std::FILE *f : blob)
                if (f)
                    std::fclose(f);
            if (ownsText && text)
                std::fclose(text);
        }
    };

    VuTraceState &vuTraceState()
    {
        static VuTraceState st;
        return st;
    }

    // Called with st.mu held. Returns false when the record is outside the window.
    bool vuTraceBegin(VuTraceState &st, uint64_t vs)
    {
        if (vs < st.from || vs > st.to)
            return false;
        if (vs != st.lastVsync)
        {
            // Flush once per vsync so the text log survives an abrupt exit.
            std::fflush(st.text);
            for (std::FILE *f : st.blob)
                if (f)
                    std::fflush(f);
            st.lastVsync = vs;
        }
        return true;
    }

    // Appends bytes to blob file idx; returns the byte offset of the data in that file.
    uint64_t vuTraceAppend(VuTraceState &st, int idx, const uint8_t *p, size_t n)
    {
        if (!st.blob[idx])
        {
            std::error_code ec;
            std::filesystem::create_directories(st.dir, ec);
            const std::string path = (std::filesystem::path(st.dir) / kBlobNames[idx]).string();
            st.blob[idx] = std::fopen(path.c_str(), "wb");
            if (!st.blob[idx])
                return UINT64_MAX;
        }
        const uint64_t off = st.blobOff[idx];
        std::fwrite(p, 1, n, st.blob[idx]);
        st.blobOff[idx] += n;
        return off;
    }

    void vuTracePayload(VuTraceState &st, int idx, const char *name, const uint8_t *p, size_t n)
    {
        if (n == 0)
        {
            std::fprintf(st.text, " payload=none");
            return;
        }
        if (n < 256)
        {
            std::fprintf(st.text, " payload=hex:");
            for (size_t i = 0; i < n; ++i)
                std::fprintf(st.text, "%02x", static_cast<unsigned>(p[i]));
            return;
        }
        const uint64_t off = vuTraceAppend(st, idx, p, n);
        std::fprintf(st.text, " payload=blob:%s:off=%llu:len=%zu", name, static_cast<unsigned long long>(off), n);
    }

    uint64_t vuTraceFnv1a(const uint8_t *p, size_t n)
    {
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < n; ++i)
        {
            h ^= p[i];
            h *= 1099511628211ull;
        }
        return h;
    }

    void vuTraceUnpack(uint32_t cmd, uint32_t num, uint32_t imm, uint32_t vuAddr, uint32_t cl, uint32_t wl,
                       uint32_t mode, uint32_t tops, uint32_t bpv, uint32_t totalBytes, uint32_t srcVectors,
                       uint32_t avail, const uint8_t *payload, bool hasVuData)
    {
        VuTraceState &st = vuTraceState();
        std::lock_guard<std::mutex> lock(st.mu);
        const uint64_t vs = ps2DmaSrcVsync();
        if (!vuTraceBegin(st, vs))
            return;
        const uint32_t opcode = (cmd >> 24) & 0x7Fu;
        const uint32_t vn = (opcode >> 2) & 3u;
        const uint32_t vl = opcode & 3u;
        const uint32_t m = (opcode >> 4) & 1u;
        const bool complete = totalBytes == 0u || avail >= totalBytes;
        std::fprintf(st.text,
                     "VUTRACE UNPACK vsync=%llu vifcode=0x%08x op=0x%02x num=%u addr=%u flg=%u usn=%u m=%u vn=%u vl=%u "
                     "bpv=%u cl=%u wl=%u mode=%u tops=%u dest_qw=%u srcvec=%u total=%u",
                     static_cast<unsigned long long>(vs), cmd, opcode, num, imm & 0x3FFu, (imm >> 15) & 1u,
                     (imm >> 14) & 1u, m, vn, vl, bpv, cl, wl, mode, tops, vuAddr, srcVectors, totalBytes);
        if (complete)
            vuTracePayload(st, kBlobUnpack, "unpack.bin", payload, totalBytes);
        else
            std::fprintf(st.text, " payload=none");
        std::fprintf(st.text, "\n");
        if (!hasVuData || (totalBytes > 0u && !complete))
        {
            std::fprintf(st.text,
                         "VUTRACE DROPPED kind=UNPACK vsync=%llu vifcode=0x%08x total=%u avail=%u reason=%s\n",
                         static_cast<unsigned long long>(vs), cmd, totalBytes, avail,
                         hasVuData ? "split" : "novudata");
        }
    }

    void vuTraceMpg(uint32_t cmd, uint32_t destByte, uint32_t count, uint64_t codeGen, const uint8_t *payload,
                    uint32_t avail, uint32_t codeSize, bool hasCode)
    {
        VuTraceState &st = vuTraceState();
        std::lock_guard<std::mutex> lock(st.mu);
        const uint64_t vs = ps2DmaSrcVsync();
        if (!vuTraceBegin(st, vs))
            return;
        const uint32_t bytes = count * 8u;
        const char *drop = nullptr;
        if (!hasCode || destByte >= codeSize)
            drop = "range";
        else if (avail < bytes)
            drop = "split";
        std::fprintf(st.text,
                     "VUTRACE MPG vsync=%llu vifcode=0x%08x dest=0x%05x count=%u bytes=%u codegen=%llu",
                     static_cast<unsigned long long>(vs), cmd, destByte, count, bytes,
                     static_cast<unsigned long long>(codeGen));
        if (drop)
        {
            std::fprintf(st.text, " hash=none\n");
            std::fprintf(st.text, "VUTRACE DROPPED kind=MPG vsync=%llu vifcode=0x%08x bytes=%u avail=%u reason=%s\n",
                         static_cast<unsigned long long>(vs), cmd, bytes, avail, drop);
            return;
        }
        const uint64_t h = vuTraceFnv1a(payload, bytes);
        std::fprintf(st.text, " hash=0x%016llx\n", static_cast<unsigned long long>(h));
        if (st.micro.insert(h).second)
        {
            std::error_code ec;
            std::filesystem::create_directories(st.dir, ec);
            char name[64];
            std::snprintf(name, sizeof(name), "micro_%016llx.bin", static_cast<unsigned long long>(h));
            const std::string path = (std::filesystem::path(st.dir) / name).string();
            if (std::FILE *f = std::fopen(path.c_str(), "wb"))
            {
                std::fwrite(payload, 1, bytes, f);
                std::fclose(f);
            }
            std::fprintf(st.text, "VUTRACE MICRO vsync=%llu hash=0x%016llx dest=0x%05x bytes=%u file=%s\n",
                         static_cast<unsigned long long>(vs), static_cast<unsigned long long>(h), destByte, bytes,
                         name);
        }
    }

    // startPC == UINT32_MAX marks MSCNT (resume at the current PC).
    void vuTraceStart(uint32_t opcode, uint32_t startPC, uint32_t top, uint32_t itop, uint32_t tops, bool dbfBefore,
                      uint64_t codeGen, const uint8_t *code, uint32_t codeSize, const uint8_t *data, uint32_t dataSize)
    {
        VuTraceState &st = vuTraceState();
        std::lock_guard<std::mutex> lock(st.mu);
        const uint64_t vs = ps2DmaSrcVsync();
        if (!vuTraceBegin(st, vs))
            return;
        const char *kind = opcode == 0x14u ? "MSCAL" : (opcode == 0x15u ? "MSCALF" : "MSCNT");
        std::fprintf(st.text, "VUTRACE MSCAL vsync=%llu kind=%s", static_cast<unsigned long long>(vs), kind);
        if (startPC == UINT32_MAX)
            std::fprintf(st.text, " startpc=resume");
        else
            std::fprintf(st.text, " startpc=0x%05x", startPC);
        std::fprintf(st.text, " top=%u itop=%u tops_after=%u dbf_before=%u codegen=%llu", top, itop, tops,
                     dbfBefore ? 1u : 0u, static_cast<unsigned long long>(codeGen));
        if (code && codeSize > 0)
            std::fprintf(st.text, " codehash=0x%016llx",
                         static_cast<unsigned long long>(vuTraceFnv1a(code, codeSize)));
        else
            std::fprintf(st.text, " codehash=none");
        if (st.memsnap == 0u || !data)
        {
            std::fprintf(st.text, " memsnap=none\n");
            return;
        }
        if (vs != st.snapVsync)
        {
            st.snapVsync = vs;
            st.snapCount = 0;
        }
        if (st.snapCount >= st.memsnap)
        {
            std::fprintf(st.text, " memsnap=none\n");
            return;
        }
        ++st.snapCount;
        const uint64_t off = vuTraceAppend(st, kBlobMemsnap, data, dataSize);
        std::fprintf(st.text, " memsnap=off:%llu:len=%u\n", static_cast<unsigned long long>(off), dataSize);
    }
}

bool g_ps2VuTraceOn = vuTraceEnvOn();

// XGKICK source (VU1 data byte address), issue cycle and the GIF packet, from VU1Interpreter::finishXgkick.
void ps2VuTraceXgkick(uint32_t srcByte, uint64_t issueCycle, const uint8_t *packet, uint32_t bytes)
{
    VuTraceState &st = vuTraceState();
    std::lock_guard<std::mutex> lock(st.mu);
    const uint64_t vs = ps2DmaSrcVsync();
    if (!vuTraceBegin(st, vs))
        return;
    std::fprintf(st.text, "VUTRACE XGKICK vsync=%llu src=0x%05x srcqw=%u bytes=%u issue_cycle=%llu",
                 static_cast<unsigned long long>(vs), srcByte, srcByte / 16u, bytes,
                 static_cast<unsigned long long>(issueCycle));
    if (bytes >= 16u)
    {
        uint64_t lo = 0;
        std::memcpy(&lo, packet, sizeof(lo));
        const uint32_t nloop = static_cast<uint32_t>(lo & 0x7FFFu);
        const uint32_t eop = static_cast<uint32_t>((lo >> 15) & 1u);
        const uint32_t pre = static_cast<uint32_t>((lo >> 46) & 1u);
        const uint32_t prim = static_cast<uint32_t>((lo >> 47) & 0x7FFu);
        const uint32_t flg = static_cast<uint32_t>((lo >> 58) & 3u);
        const uint32_t nreg = static_cast<uint32_t>((lo >> 60) & 0xFu);
        std::fprintf(st.text, " tag0=nloop:%u,eop:%u,pre:%u,prim:0x%03x,flg:%u,nreg:%u", nloop, eop, pre, prim,
                     flg, nreg == 0u ? 16u : nreg);
    }
    vuTracePayload(st, kBlobXgkick, "xgkick.bin", packet, bytes);
    std::fprintf(st.text, "\n");
}

// VU1 run start (VU1Interpreter::run, only when tracing). vf16 = vf01..vf04 (16 floats, row-major), vi09 = VU1 integer
// register 9 (program flag word). data = VU1 data memory (dataSize bytes); qw 0..127 go to runmem.bin when enabled.
void ps2VuTraceRunStart(uint32_t startPc, int32_t vi09, const float *vf16, const uint8_t *data, uint32_t dataSize)
{
    VuTraceState &st = vuTraceState();
    std::lock_guard<std::mutex> lock(st.mu);
    const uint64_t vs = ps2DmaSrcVsync();
    if (!vuTraceBegin(st, vs))
        return;
    std::fprintf(st.text, "VUTRACE RUNSTART vsync=%llu startpc=0x%05x vi09=%d", static_cast<unsigned long long>(vs),
                 startPc, vi09);
    for (uint32_t r = 0; r < 4u; ++r)
    {
        std::fprintf(st.text, " vf%02u=%.9g,%.9g,%.9g,%.9g", r + 1u, vf16[r * 4u + 0u], vf16[r * 4u + 1u],
                     vf16[r * 4u + 2u], vf16[r * 4u + 3u]);
    }
    if (!st.runmem || !data || dataSize < kRunmemBytes)
    {
        std::fprintf(st.text, " runmem=none\n");
        return;
    }
    const uint64_t off = vuTraceAppend(st, kBlobRunmem, data, kRunmemBytes);
    std::fprintf(st.text, " runmem=off:%llu:len=%u\n", static_cast<unsigned long long>(off), kRunmemBytes);
}

// VU1 run end (VU1Interpreter::run). endWhy: end | stopreq | budget | pcend | reserved.
void ps2VuTraceRunEnd(uint32_t startPc, uint64_t cycles, uint64_t budget, uint64_t eatan, const char *endWhy,
                      bool stoppedByD, bool stoppedByT, int32_t vi09End)
{
    VuTraceState &st = vuTraceState();
    std::lock_guard<std::mutex> lock(st.mu);
    const uint64_t vs = ps2DmaSrcVsync();
    if (!vuTraceBegin(st, vs))
        return;
    std::fprintf(st.text,
                 "VUTRACE RUN vsync=%llu startpc=0x%05x cycles=%llu budget=%llu exhausted=%d eatan=%llu end=%s "
                 "stopD=%d stopT=%d vi09end=%d\n",
                 static_cast<unsigned long long>(vs), startPc, static_cast<unsigned long long>(cycles),
                 static_cast<unsigned long long>(budget), std::strcmp(endWhy, "budget") == 0 ? 1 : 0,
                 static_cast<unsigned long long>(eatan), endWhy, stoppedByD ? 1 : 0, stoppedByT ? 1 : 0, vi09End);
}

// VU1 run end registers (analysis only, PS2X_TRACE_VU): PC and vf01..04 when the run stops, to find who clobbers them.
void ps2VuTraceRunEndRegs(uint32_t endPc, const float *vf16)
{
    VuTraceState &st = vuTraceState();
    std::lock_guard<std::mutex> lock(st.mu);
    const uint64_t vs = ps2DmaSrcVsync();
    if (!vuTraceBegin(st, vs))
        return;
    std::fprintf(st.text, "VUTRACE RUNEND vsync=%llu endpc=0x%05x", static_cast<unsigned long long>(vs), endPc);
    for (uint32_t r = 0; r < 4u; ++r)
        std::fprintf(st.text, " vf%02u=%.9g,%.9g,%.9g,%.9g", r + 1u, vf16[r * 4u + 0u], vf16[r * 4u + 1u],
                     vf16[r * 4u + 2u], vf16[r * 4u + 3u]);
    std::fprintf(st.text, "\n");
}

// Per executed instruction pair PC (+ vi01..vi15) when PS2X_TRACE_VU_PC=1 (analysis only; very verbose).
void ps2VuTracePc(uint32_t pc, const int32_t *vi)
{
    static const bool on = std::getenv("PS2X_TRACE_VU_PC") != nullptr;
    if (!on)
        return;
    VuTraceState &st = vuTraceState();
    std::lock_guard<std::mutex> lock(st.mu);
    const uint64_t vs = ps2DmaSrcVsync();
    if (!vuTraceBegin(st, vs))
        return;
    std::fprintf(st.text, "VUPC %05x vi=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", pc, vi[1], vi[2], vi[3], vi[4], vi[5],
                 vi[6], vi[7], vi[8], vi[9], vi[10], vi[11], vi[12], vi[13], vi[14], vi[15]);
}

// PS2X_TRACE_VU_STATE=<dir> (off by default; replay test bed for a VU1 translator). One binary record per
// VU1Interpreter::run in <dir>/runs.bin (layout: native/tools/vu_replay/README or vu_replay.cpp): full entry and
// exit VU1State + scheduler scalars + 16 KB data memory + the XGKICK packets submitted during the run. Each distinct
// 16 KB code image goes once to <dir>/code_<fnv1a64>.bin. Window: PS2X_TRACE_VU_STATE_FROM/_TO (guest vsync,
// inclusive) and PS2X_TRACE_VU_STATE_LIMIT (max runs recorded). One cached bool test per run when off.
namespace
{
    struct VuStateTrace
    {
        std::string dir;
        std::FILE *runs = nullptr;
        uint64_t from = 0, to = UINT64_MAX, limit = UINT64_MAX, count = 0;
        std::vector<uint8_t> lastCode;
        uint64_t lastHash = 0;
        std::set<uint64_t> codeSeen;
        bool active = false;
        bool pendingSeen = false;
        std::vector<uint8_t> entry, packets; // entry block (state+sched+data); packets [u32 len][bytes]...
        uint32_t nPackets = 0;
        uint32_t maxCycles = 0, dataSize = 0, codeSize = 0;
        uint64_t vsync = 0, runIdx = 0;
        ~VuStateTrace()
        {
            if (runs)
                std::fclose(runs);
        }
    };

    VuStateTrace &vuStateTrace()
    {
        static VuStateTrace st;
        return st;
    }

    bool vuStateEnvOn()
    {
        const char *v = std::getenv("PS2X_TRACE_VU_STATE");
        if (v == nullptr || v[0] == '\0')
            return false;
        VuStateTrace &st = vuStateTrace();
        st.dir = v;
        st.from = vuTraceEnvU64("PS2X_TRACE_VU_STATE_FROM", 0);
        st.to = vuTraceEnvU64("PS2X_TRACE_VU_STATE_TO", UINT64_MAX);
        st.limit = vuTraceEnvU64("PS2X_TRACE_VU_STATE_LIMIT", UINT64_MAX);
        return true;
    }
}

bool g_ps2VuStateTraceOn = vuStateEnvOn();

// Called at VU1 run entry. sched = 8 u64 scheduler scalars (see ps2_vu1_core.cpp). Returns true when this run is recorded.
bool ps2VuStateRunStart(const void *state, uint32_t stateSize, const uint64_t *sched, const uint8_t *code,
                        uint32_t codeSize, const uint8_t *data, uint32_t dataSize, uint32_t maxCycles)
{
    VuStateTrace &st = vuStateTrace();
    st.active = false;
    const uint64_t vs = ps2DmaSrcVsync();
    if (vs < st.from || vs > st.to || st.count >= st.limit || !code || !data)
        return false;
    if (!st.runs)
    {
        std::error_code ec;
        std::filesystem::create_directories(st.dir, ec);
        st.runs = std::fopen((std::filesystem::path(st.dir) / "runs.bin").string().c_str(), "wb");
        if (!st.runs)
            return false;
        const uint32_t hdr[8] = {0x31545356u /* "VST1" */, 1u, stateSize, 64u, dataSize, codeSize, 0u, 0u};
        std::fwrite(hdr, sizeof(hdr), 1, st.runs);
    }
    if (st.lastCode.size() != codeSize || std::memcmp(st.lastCode.data(), code, codeSize) != 0)
    {
        st.lastCode.assign(code, code + codeSize);
        st.lastHash = vuTraceFnv1a(code, codeSize);
        if (st.codeSeen.insert(st.lastHash).second)
        {
            char name[64];
            std::snprintf(name, sizeof(name), "code_%016llx.bin", static_cast<unsigned long long>(st.lastHash));
            if (std::FILE *f = std::fopen((std::filesystem::path(st.dir) / name).string().c_str(), "wb"))
            {
                std::fwrite(code, 1, codeSize, f);
                std::fclose(f);
            }
        }
    }
    st.entry.resize(stateSize + 64u + dataSize);
    std::memcpy(st.entry.data(), state, stateSize);
    std::memcpy(st.entry.data() + stateSize, sched, 64u);
    std::memcpy(st.entry.data() + stateSize + 64u, data, dataSize);
    st.packets.clear();
    st.nPackets = 0;
    st.maxCycles = maxCycles;
    st.dataSize = dataSize;
    st.codeSize = codeSize;
    st.vsync = vs;
    st.runIdx = st.count++;
    st.active = true;
    return true;
}

// XGKICK packet submitted to the GIF (VU1Interpreter::finishXgkick), attributed to the run in progress.
void ps2VuStateXgkick(const uint8_t *packet, uint32_t bytes)
{
    VuStateTrace &st = vuStateTrace();
    if (!st.active)
        return;
    st.packets.insert(st.packets.end(), reinterpret_cast<const uint8_t *>(&bytes),
                      reinterpret_cast<const uint8_t *>(&bytes) + 4);
    st.packets.insert(st.packets.end(), packet, packet + bytes);
    ++st.nPackets;
}

// Called at VU1 run exit; writes the record. Header: u32 magic "RUN1", u32 runIdx, u64 vsync, u64 codeHash,
// u32 maxCycles, u32 nPackets, u32 packetBytes, u32 reserved; then entry block, exit block, packets.
void ps2VuStateRunEnd(const void *state, uint32_t stateSize, const uint64_t *sched, const uint8_t *data)
{
    VuStateTrace &st = vuStateTrace();
    if (!st.active)
        return;
    st.active = false;
    struct
    {
        uint32_t magic, runIdx;
        uint64_t vsync, codeHash;
        uint32_t maxCycles, nPackets, packetBytes, reserved;
    } h = {0x314E5552u, static_cast<uint32_t>(st.runIdx), st.vsync, st.lastHash, st.maxCycles, st.nPackets,
           static_cast<uint32_t>(st.packets.size()), 0u};
    std::fwrite(&h, sizeof(h), 1, st.runs);
    std::fwrite(st.entry.data(), 1, st.entry.size(), st.runs);
    std::fwrite(state, 1, stateSize, st.runs);
    std::fwrite(sched, 1, 64u, st.runs);
    std::fwrite(data, 1, st.dataSize, st.runs);
    if (!st.packets.empty())
        std::fwrite(st.packets.data(), 1, st.packets.size(), st.runs);
    if ((st.runIdx & 255u) == 255u)
        std::fflush(st.runs);
}

enum VIFCmd : uint8_t
{
    VIF_NOP = 0x00,
    VIF_STCYCL = 0x01,
    VIF_OFFSET = 0x02,
    VIF_BASE = 0x03,
    VIF_ITOP = 0x04,
    VIF_STMOD = 0x05,
    VIF_MSKPATH3 = 0x06,
    VIF_MARK = 0x07,
    VIF_FLUSHE = 0x10,
    VIF_FLUSH = 0x11,
    VIF_FLUSHA = 0x13,
    VIF_MSCAL = 0x14,
    VIF_MSCALF = 0x15,
    VIF_MSCNT = 0x17,
    VIF_STMASK = 0x20,
    VIF_STROW = 0x30,
    VIF_STCOL = 0x31,
    VIF_MPG = 0x4A,
    VIF_DIRECT = 0x50,
    VIF_DIRECTHL = 0x51,
};

namespace
{
    constexpr uint8_t kGifFmtImage = 2u;

    uint32_t pendingGifImageQwc(const uint8_t *data, uint32_t sizeBytes)
    {
        if (!data || sizeBytes < 16u)
            return 0u;

        uint32_t offset = 0u;
        while (offset + 16u <= sizeBytes)
        {
            uint64_t tagLo = 0u;
            std::memcpy(&tagLo, data + offset, sizeof(tagLo));
            offset += 16u;

            const uint32_t nloop = static_cast<uint32_t>(tagLo & 0x7FFFu);
            const uint8_t flg = static_cast<uint8_t>((tagLo >> 58) & 0x3u);
            uint32_t nreg = static_cast<uint32_t>((tagLo >> 60) & 0xFu);
            if (nreg == 0u)
                nreg = 16u;

            uint64_t payloadBytes = 0u;
            if (flg == 0u) // PACKED
            {
                payloadBytes = static_cast<uint64_t>(nloop) * nreg * 16ull;
            }
            else if (flg == 1u) // REGLIST, padded to a quadword
            {
                payloadBytes = static_cast<uint64_t>(nloop) * nreg * 8ull;
                payloadBytes = (payloadBytes + 15ull) & ~15ull;
            }
            else if (flg == kGifFmtImage || flg == 3u) // FLG=3 ("disabled" in the GS manual) behaves exactly like IMAGE: NLOOP qwords of image data.
            {
                payloadBytes = static_cast<uint64_t>(nloop) * 16ull;
                const uint64_t availableBytes = sizeBytes - offset;
                if (payloadBytes > availableBytes)
                {
                    return static_cast<uint32_t>((payloadBytes - availableBytes) / 16ull);
                }
            }
            else
            {
                return 0u;
            }

            if (payloadBytes > static_cast<uint64_t>(sizeBytes - offset))
                return 0u;
            offset += static_cast<uint32_t>(payloadBytes);
        }

        return 0u;
    }

    // Returns how many leading bytes of a PATH2 GIF stream form complete
    // GIF packets. A trailing PACKED/REGLIST tag whose payload continues in a
    // later DIRECT transfer is excluded (its bytes start at the returned
    // offset). Incomplete IMAGE payloads count as complete: those continue via
    // the pending-image path.
    uint32_t completeGifPacketPrefixBytes(const uint8_t *data, uint32_t sizeBytes)
    {
        uint32_t offset = 0u;
        while (offset + 16u <= sizeBytes)
        {
            uint64_t tagLo = 0u;
            std::memcpy(&tagLo, data + offset, sizeof(tagLo));
            const uint32_t nloop = static_cast<uint32_t>(tagLo & 0x7FFFu);
            const uint8_t flg = static_cast<uint8_t>((tagLo >> 58) & 0x3u);
            uint32_t nreg = static_cast<uint32_t>((tagLo >> 60) & 0xFu);
            if (nreg == 0u)
                nreg = 16u;

            uint64_t payloadBytes = 0u;
            if (flg == 0u)
            {
                payloadBytes = static_cast<uint64_t>(nloop) * nreg * 16ull;
            }
            else if (flg == 1u)
            {
                payloadBytes = static_cast<uint64_t>(nloop) * nreg * 8ull;
                payloadBytes = (payloadBytes + 15ull) & ~15ull;
            }
            else
            {
                // IMAGE / FLG=3: handled by the pending-image continuation.
                return sizeBytes;
            }

            const uint64_t available = static_cast<uint64_t>(sizeBytes - offset - 16u);
            if (payloadBytes > available)
                return offset;
            offset += 16u + static_cast<uint32_t>(payloadBytes);
        }
        return sizeBytes;
    }
}

void PS2Memory::processVIF0Data(uint32_t srcPhys, uint32_t sizeBytes)
{
    if (sizeBytes == 0u || srcPhys >= PS2_RAM_SIZE)
        return;

    const uint64_t requestedEnd = static_cast<uint64_t>(srcPhys) + static_cast<uint64_t>(sizeBytes);
    if (requestedEnd > static_cast<uint64_t>(PS2_RAM_SIZE))
        sizeBytes = PS2_RAM_SIZE - srcPhys;

    processVIF0Data(m_rdram + srcPhys, sizeBytes);
}

void PS2Memory::processVIF0Data(const uint8_t *data, uint32_t sizeBytes)
{
    if (sizeBytes == 0u)
        return;

    uint32_t pos = 0;
    while (pos + 4 <= sizeBytes)
    {
        uint32_t cmd = 0u;
        std::memcpy(&cmd, data + pos, sizeof(cmd));
        pos += 4u;

        const uint8_t opcode = static_cast<uint8_t>((cmd >> 24) & 0x7Fu);
        const uint16_t imm = static_cast<uint16_t>(cmd & 0xFFFFu);
        const uint8_t num = static_cast<uint8_t>((cmd >> 16) & 0xFFu);
        const bool irq = (cmd & 0x80000000u) != 0u;

        vif0_regs.code = cmd;
        vif0_regs.num = num;
        if (irq)
            vif0_regs.stat |= (1u << 11);

        if (opcode == VIF_NOP)
        {
            continue;
        }
        else if (opcode == VIF_STCYCL)
        {
            vif0_regs.cycle = imm;
            continue;
        }
        else if (opcode == VIF_ITOP)
        {
            vif0_regs.itops = imm & 0x3FFu;
            continue;
        }
        else if (opcode == VIF_STMOD)
        {
            vif0_regs.mode = imm & 3u;
            continue;
        }
        else if (opcode == VIF_MARK)
        {
            vif0_regs.mark = imm;
            vif0_regs.stat |= (1u << 6);
            continue;
        }
        else if (opcode == VIF_FLUSHE || opcode == VIF_FLUSH || opcode == VIF_FLUSHA)
        {
            continue;
        }
        else if (opcode == VIF_STMASK)
        {
            if (pos + 4u > sizeBytes)
                break;
            std::memcpy(&vif0_regs.mask, data + pos, sizeof(vif0_regs.mask));
            pos += 4u;
            continue;
        }
        else if (opcode == VIF_STROW)
        {
            if (pos + 16u > sizeBytes)
                break;
            std::memcpy(vif0_regs.row, data + pos, 16u);
            pos += 16u;
            continue;
        }
        else if (opcode == VIF_STCOL)
        {
            if (pos + 16u > sizeBytes)
                break;
            std::memcpy(vif0_regs.col, data + pos, 16u);
            pos += 16u;
            continue;
        }
        else if (opcode == VIF_MPG)
        {
            const uint32_t destAddr = static_cast<uint32_t>(imm & 0x1FFu) * 8u;
            const uint32_t instructionCount = (num == 0u) ? 256u : static_cast<uint32_t>(num);
            const uint32_t mpgBytes = instructionCount * 8u;
            uint32_t copyBytes = 0u;
            if (m_vu0Code && destAddr < PS2_VU0_CODE_SIZE && mpgBytes > 0u)
            {
                copyBytes = mpgBytes;
                if (destAddr + copyBytes > PS2_VU0_CODE_SIZE)
                    copyBytes = PS2_VU0_CODE_SIZE - destAddr;
                if (pos + copyBytes <= sizeBytes)
                {
                    std::memcpy(m_vu0Code + destAddr, data + pos, copyBytes);
                    markVU0CodeModified();
                }
            }

            pos += mpgBytes;
            if (pos > sizeBytes)
                break;
            continue;
        }
        else if ((opcode & 0x60u) == 0x60u)
        {
            const uint8_t vn = static_cast<uint8_t>((opcode >> 2) & 0x3u);
            const uint8_t vl = static_cast<uint8_t>(opcode & 0x3u);
            const int components = static_cast<int>(vn) + 1;
            int bitsPerComponent = 32;
            switch (vl)
            {
            case 0:
                bitsPerComponent = 32;
                break;
            case 1:
                bitsPerComponent = 16;
                break;
            case 2:
                bitsPerComponent = 8;
                break;
            case 3:
                bitsPerComponent = (vn == 3u) ? 4 : 16;
                break;
            default:
                break;
            }
            const int bitsPerVector = (vl == 3u && vn == 3u) ? 16 : (components * bitsPerComponent);
            uint32_t bytesPerVector = static_cast<uint32_t>((bitsPerVector + 7) / 8);
            const uint32_t writeVectorCount = (num == 0u) ? 256u : static_cast<uint32_t>(num);
            uint32_t cl = vif0_regs.cycle & 0xFFu;
            uint32_t wl = (vif0_regs.cycle >> 8) & 0xFFu;
            if (cl == 0u)
                cl = 1u;
            if (wl == 0u)
                wl = 1u;
            uint32_t sourceVectorCount = writeVectorCount;
            if (cl < wl)
            {
                const uint32_t fullBlocks = writeVectorCount / wl;
                uint32_t remainder = writeVectorCount % wl;
                if (remainder > cl)
                    remainder = cl;
                sourceVectorCount = fullBlocks * cl + remainder;
            }
            uint32_t totalBytes = sourceVectorCount * bytesPerVector;
            totalBytes = (totalBytes + 3u) & ~3u;

            if (m_vu0Data && pos + totalBytes <= sizeBytes && vl == 0u)
            {
                uint32_t vuAddr = static_cast<uint32_t>(imm & 0x3FFu);
                if ((imm & 0x8000u) != 0u)
                    vuAddr = (vuAddr + (vif0_regs.tops & 0x3FFu)) & 0x3FFu;
                const uint8_t *srcBase = data + pos;
                uint32_t srcIndex = 0u;
                for (uint32_t writeIndex = 0; writeIndex < writeVectorCount; ++writeIndex)
                {
                    const uint32_t cyclePos = writeIndex % wl;
                    const bool sourceAvailable = (cl >= wl) || (cyclePos < cl);
                    uint32_t destVec = (cl >= wl) ? ((vuAddr + (writeIndex / wl) * cl + cyclePos) & 0x3FFu)
                                                  : ((vuAddr + writeIndex) & 0x3FFu);
                    const uint32_t destOff = destVec * 16u;
                    if (destOff + 16u > PS2_VU0_DATA_SIZE)
                    {
                        if (sourceAvailable && srcIndex < sourceVectorCount)
                            ++srcIndex;
                        continue;
                    }
                    if (!sourceAvailable || srcIndex >= sourceVectorCount)
                        continue;
                    const uint8_t *srcVec = srcBase + srcIndex * bytesPerVector;
                    ++srcIndex;
                    uint32_t lanes[4] = {0u, 0u, 0u, 0u};
                    std::memcpy(lanes, m_vu0Data + destOff, sizeof(lanes));
                    const uint32_t limit = (components > 4) ? 4u : static_cast<uint32_t>(components);
                    for (uint32_t c = 0; c < limit; ++c)
                    {
                        uint32_t scalar = 0u;
                        std::memcpy(&scalar, srcVec + c * 4u, sizeof(scalar));
                        lanes[c] = scalar;
                    }
                    _mm_storeu_si128(reinterpret_cast<__m128i *>(m_vu0Data + destOff), _mm_loadu_si128(reinterpret_cast<const __m128i *>(lanes)));
                }
            }
            pos += totalBytes;
            if (pos > sizeBytes)
                break;
            continue;
        }
        else
        {
            break;
        }
    }
}

// Hands one DIRECT/DIRECTHL payload (or a piece of one) to the PATH2 GIF.
// The GIF keeps its packet state between DIRECTs, so:
//  - if an IMAGE packet is still waiting for data, the payload's leading qwords
//    are that image data (a DMA chain often sends "BITBLT + IMAGE tag" with one
//    DIRECT and the pixels with a following DIRECT taken from a REF tag);
//  - a GIFtag whose PACKED/REGLIST payload continues in a later DIRECT is held
//    back and joined with the next piece.
void PS2Memory::feedVif1Path2Direct(const uint8_t *data, uint32_t sizeBytes, bool directHl)
{
    if (!data || sizeBytes < 16u)
        return;

    if (m_vif1PendingPath2ImageQwc != 0u)
    {
        const uint32_t chunkQw = std::min<uint32_t>(m_vif1PendingPath2ImageQwc, sizeBytes / 16u);
        std::vector<uint8_t> imagePacket(16u + static_cast<size_t>(chunkQw) * 16u, 0u);
        const uint64_t imageTag =
            static_cast<uint64_t>(chunkQw & 0x7FFFu) |
            ((m_vif1PendingPath2ImageQwc == chunkQw) ? (1ull << 15) : 0ull) |
            (static_cast<uint64_t>(kGifFmtImage) << 58);
        std::memcpy(imagePacket.data(), &imageTag, sizeof(imageTag));
        std::memcpy(imagePacket.data() + 16u, data, static_cast<size_t>(chunkQw) * 16u);
        submitGifPacket(GifPathId::Path2, imagePacket.data(), static_cast<uint32_t>(imagePacket.size()), true, m_vif1PendingPath2DirectHl);

        m_vif1PendingPath2ImageQwc -= chunkQw;
        if (m_vif1PendingPath2ImageQwc == 0u)
            m_vif1PendingPath2DirectHl = false;

        data += chunkQw * 16u;
        sizeBytes -= chunkQw * 16u;
        if (sizeBytes < 16u)
            return;
    }

    const uint8_t *chunk = data;
    uint32_t chunkBytes = sizeBytes & ~15u;
    std::vector<uint8_t> merged;
    if (!m_vif1Path2PartialPacket.empty())
    {
        merged.swap(m_vif1Path2PartialPacket);
        merged.insert(merged.end(), chunk, chunk + chunkBytes);
        chunk = merged.data();
        chunkBytes = static_cast<uint32_t>(merged.size());
    }

    const uint32_t completeBytes = completeGifPacketPrefixBytes(chunk, chunkBytes);
    if (completeBytes < chunkBytes)
    {
        constexpr uint32_t kMaxPartialBytes = 4u * 1024u * 1024u;
        if (chunkBytes - completeBytes <= kMaxPartialBytes)
            m_vif1Path2PartialPacket.assign(chunk + completeBytes, chunk + chunkBytes);
    }

    if (completeBytes > 0u)
    {
        submitGifPacket(GifPathId::Path2, chunk, completeBytes, true, directHl);

        const uint32_t pendingImageQw = pendingGifImageQwc(chunk, completeBytes);
        if (pendingImageQw != 0u)
        {
            m_vif1PendingPath2ImageQwc = pendingImageQw;
            m_vif1PendingPath2DirectHl = directHl;
        }
    }
}

void PS2Memory::processVIF1Data(uint32_t srcPhys, uint32_t sizeBytes)
{
    if (sizeBytes == 0u || srcPhys >= PS2_RAM_SIZE)
        return;

    const uint64_t requestedEnd = static_cast<uint64_t>(srcPhys) + static_cast<uint64_t>(sizeBytes);
    if (requestedEnd > static_cast<uint64_t>(PS2_RAM_SIZE))
        sizeBytes = PS2_RAM_SIZE - srcPhys;

    processVIF1Data(m_rdram + srcPhys, sizeBytes);
}

void PS2Memory::processVIF1Data(const uint8_t *data, uint32_t sizeBytes)
{
    if (sizeBytes == 0u)
        return;

    uint32_t pos = 0;

    while (pos + 4 <= sizeBytes)
    {
        // The rest of a DIRECT/DIRECTHL payload that did not fit in the previous
        // VIF1 chunk: these bytes are GIF data, not VIFcodes.
        if (m_vif1PendingDirectQwc != 0u)
        {
            const uint32_t availableQw = (sizeBytes - pos) / 16u;
            if (availableQw == 0u)
            {
                break;
            }

            const uint32_t chunkQw = std::min<uint32_t>(m_vif1PendingDirectQwc, availableQw);
            feedVif1Path2Direct(data + pos, chunkQw * 16u, m_vif1PendingDirectHl);
            pos += chunkQw * 16u;
            m_vif1PendingDirectQwc -= chunkQw;
            continue;
        }

        uint32_t cmd;
        memcpy(&cmd, data + pos, 4);
        pos += 4;

        uint8_t opcode = (cmd >> 24) & 0x7F;
        uint16_t imm = cmd & 0xFFFF;
        uint8_t num = (cmd >> 16) & 0xFF;
        const bool irq = (cmd & 0x80000000u) != 0u;

        // Track most-recent command for VIFn_CODE emulation.
        vif1_regs.code = cmd;
        vif1_regs.num = num;
        if (irq)
            vif1_regs.stat |= (1u << 11); // INT

        if (opcode == VIF_NOP)
        {
            continue;
        }
        else if (opcode == VIF_STCYCL)
        {
            vif1_regs.cycle = imm;
            continue;
        }
        else if (opcode == VIF_OFFSET)
        {
            // VIF double-buffer setup. OFFSET clears DBF and resets TOPS to BASE.
            // Do not rewrite BASE from the previous TOPS value.
            vif1_regs.ofst = imm & 0x3FFu;
            vif1_regs.tops = vif1_regs.base & 0x3FFu;
            vif1_regs.stat &= ~(1u << 7); // clear DBF
            continue;
        }
        else if (opcode == VIF_BASE)
        {
            // BASE only updates the base register. TOPS changes on OFFSET/MSCAL.
            vif1_regs.base = imm & 0x3FFu;
            continue;
        }
        else if (opcode == VIF_ITOP)
        {
            // ITOP VIFcode writes pending ITOPS; VU XITOP observes it after MSCAL/MSCNT.
            vif1_regs.itops = imm & 0x3FFu;
            continue;
        }
        else if (opcode == VIF_STMOD)
        {
            vif1_regs.mode = imm & 3u;
            continue;
        }
        else if (opcode == VIF_MSKPATH3)
        {
            // VIF command docs: MSKPATH3 uses IMMEDIATE bit 15.
            const bool wasMasked = m_path3Masked;
            m_path3Masked = (imm & 0x8000u) != 0u;
            if (wasMasked && !m_path3Masked)
                flushMaskedPath3Packets();
            continue;
        }
        else if (opcode == VIF_MARK)
        {
            vif1_regs.mark = imm;
            vif1_regs.stat |= (1u << 6); // MRK
            continue;
        }
        else if (opcode == VIF_FLUSHE || opcode == VIF_FLUSH || opcode == VIF_FLUSHA)
        {
            continue;
        }
        else if (opcode == VIF_MSCAL || opcode == VIF_MSCALF)
        {
            uint32_t startPC = (uint32_t)imm * 8u;

            const uint32_t runTop = vif1_regs.tops & 0x3FFu;
            const uint32_t runItop = vif1_regs.itops & 0x3FFu;
            vif1_regs.top = runTop;
            vif1_regs.itop = runItop;

            const bool dbf = (vif1_regs.stat & (1u << 7)) != 0u;
            if (dbf)
                vif1_regs.tops = vif1_regs.base & 0x3FFu;
            else
                vif1_regs.tops = (vif1_regs.base + vif1_regs.ofst) & 0x3FFu;
            vif1_regs.stat ^= (1u << 7); // toggle DBF

            if (g_ps2VuTraceOn)
                vuTraceStart(opcode, startPC, runTop, runItop, vif1_regs.tops & 0x3FFu, dbf,
                             m_vu1CodeGeneration.load(std::memory_order_relaxed), m_vu1Code, PS2_VU1_CODE_SIZE,
                             m_vu1Data, PS2_VU1_DATA_SIZE);
            if (m_vu1MscalCallback)
                m_vu1MscalCallback(startPC, runTop, runItop);
            continue;
        }
        else if (opcode == VIF_MSCNT)
        {
            const uint32_t runTop = vif1_regs.tops & 0x3FFu;
            const uint32_t runItop = vif1_regs.itops & 0x3FFu;
            vif1_regs.top = runTop;
            vif1_regs.itop = runItop;

            const bool dbf = (vif1_regs.stat & (1u << 7)) != 0u;
            if (dbf)
                vif1_regs.tops = vif1_regs.base & 0x3FFu;
            else
                vif1_regs.tops = (vif1_regs.base + vif1_regs.ofst) & 0x3FFu;
            vif1_regs.stat ^= (1u << 7); // toggle DBF

            if (g_ps2VuTraceOn)
                vuTraceStart(opcode, UINT32_MAX, runTop, runItop, vif1_regs.tops & 0x3FFu, dbf,
                             m_vu1CodeGeneration.load(std::memory_order_relaxed), m_vu1Code, PS2_VU1_CODE_SIZE,
                             m_vu1Data, PS2_VU1_DATA_SIZE);
            if (m_vu1MscntCallback)
                m_vu1MscntCallback(runTop, runItop);
            continue;
        }
        else if (opcode == VIF_STMASK)
        {
            if (pos + 4 > sizeBytes)
                break;
            uint32_t maskValue = 0;
            std::memcpy(&maskValue, data + pos, sizeof(maskValue));
            vif1_regs.mask = maskValue;
            pos += 4;
            continue;
        }
        else if (opcode == VIF_STROW)
        {
            if (pos + 16 > sizeBytes)
                break;
            std::memcpy(vif1_regs.row, data + pos, 16);
            pos += 16;
            continue;
        }
        else if (opcode == VIF_STCOL)
        {
            if (pos + 16 > sizeBytes)
                break;
            std::memcpy(vif1_regs.col, data + pos, 16);
            pos += 16;
            continue;
        }
        else if (opcode == VIF_MPG)
        {
            uint32_t destAddr = (uint32_t)imm * 8u;
            const uint32_t instructionCount = (num == 0u) ? 256u : static_cast<uint32_t>(num);
            const uint32_t mpgBytes = instructionCount * 8u;
            if (g_ps2VuTraceOn)
                vuTraceMpg(cmd, destAddr, instructionCount, m_vu1CodeGeneration.load(std::memory_order_relaxed),
                           data + pos, sizeBytes - pos, PS2_VU1_CODE_SIZE, m_vu1Code != nullptr);
            if (m_vu1Code && destAddr < PS2_VU1_CODE_SIZE && mpgBytes > 0)
            {
                uint32_t copyBytes = mpgBytes;
                if (destAddr + copyBytes > PS2_VU1_CODE_SIZE)
                    copyBytes = PS2_VU1_CODE_SIZE - destAddr;
                if (pos + copyBytes <= sizeBytes)
                {
                    std::memcpy(m_vu1Code + destAddr, data + pos, copyBytes);
                    markVU1CodeModified();
                }
            }
            pos += mpgBytes;
            if (pos > sizeBytes)
                break;
            continue;
        }
        else if (opcode == VIF_DIRECT || opcode == VIF_DIRECTHL)
        {
            uint32_t qwCount = imm;
            if (qwCount == 0)
                qwCount = 65536;
            const uint32_t availableQw = (sizeBytes - pos) / 16u;
            const bool truncated = qwCount > availableQw;
            const bool directHl = (opcode == VIF_DIRECTHL);
            if (truncated)
            {
                // The payload continues in the next VIF1 chunk.
                m_vif1PendingDirectQwc = qwCount - availableQw;
                m_vif1PendingDirectHl = directHl;
                qwCount = availableQw;
            }

            if (qwCount > 0)
            {
                feedVif1Path2Direct(data + pos, qwCount * 16u, directHl);
            }

            pos += qwCount * 16;
            if (truncated)
            {
                pos = sizeBytes;
                break;
            }
            continue;
        }
        else if ((opcode & 0x60) == 0x60)
        {
            uint8_t vn = (opcode >> 2) & 0x3;
            uint8_t vl = opcode & 0x3;
            const bool maskEnable = (opcode & 0x10u) != 0u;
            int components = vn + 1;
            int bitsPerComponent = 32;
            switch (vl)
            {
            case 0:
                bitsPerComponent = 32;
                break;
            case 1:
                bitsPerComponent = 16;
                break;
            case 2:
                bitsPerComponent = 8;
                break;
            case 3:
                bitsPerComponent = (vn == 3) ? 4 : 16;
                break;
            default:
                break;
            }
            int bitsPerVector = (vl == 3 && vn == 3) ? 16 : (components * bitsPerComponent);
            uint32_t bytesPerVector = (bitsPerVector + 7) / 8;
            // UNPACK semantics: NUM is 8-bit and NUM==0 means 256 vectors (writes).
            const uint32_t writeVectorCount = (num == 0u) ? 256u : static_cast<uint32_t>(num);

            // STCYCL controls write cycles for UNPACK.
            uint32_t cl = vif1_regs.cycle & 0xFFu;
            uint32_t wl = (vif1_regs.cycle >> 8) & 0xFFu;
            if (cl == 0u)
                cl = 1u;
            if (wl == 0u)
                wl = 1u;

            uint32_t sourceVectorCount = writeVectorCount;
            if (cl < wl)
            {
                const uint32_t fullBlocks = writeVectorCount / wl;
                uint32_t remainder = writeVectorCount % wl;
                if (remainder > cl)
                    remainder = cl;
                sourceVectorCount = fullBlocks * cl + remainder;
            }

            uint32_t totalBytes = sourceVectorCount * bytesPerVector;
            totalBytes = (totalBytes + 3) & ~3u;

            uint32_t vuAddr = (uint32_t)imm & 0x3FFu;
            if ((imm & 0x8000u) != 0u)
                vuAddr = (vuAddr + (vif1_regs.tops & 0x3FFu)) & 0x3FFu;

            const bool zeroExtend = (imm & 0x4000u) != 0u;

            if (g_ps2VuTraceOn)
                vuTraceUnpack(cmd, num, imm, vuAddr, cl, wl, vif1_regs.mode, vif1_regs.tops & 0x3FFu, bytesPerVector,
                              totalBytes, sourceVectorCount, sizeBytes - pos, data + pos, m_vu1Data != nullptr);
            if (m_vu1Data && totalBytes > 0 && pos + totalBytes <= sizeBytes)
            {
                const uint8_t *srcBase = data + pos;
                uint32_t srcIndex = 0u;
                for (uint32_t writeIndex = 0; writeIndex < writeVectorCount; ++writeIndex)
                {
                    const uint32_t cyclePos = writeIndex % wl;
                    const bool sourceAvailable = (cl >= wl) || (cyclePos < cl);

                    uint32_t destVec = 0;
                    if (cl >= wl)
                    {
                        destVec = (vuAddr + (writeIndex / wl) * cl + cyclePos) & 0x3FFu;
                    }
                    else
                    {
                        destVec = (vuAddr + writeIndex) & 0x3FFu;
                    }

                    uint32_t destOff = destVec * 16u;
                    if (destOff + 16u > PS2_VU1_DATA_SIZE)
                    {
                        if (sourceAvailable && srcIndex < sourceVectorCount)
                            ++srcIndex;
                        continue;
                    }

                    uint32_t lanes[4] = {0u, 0u, 0u, 0u};
                    std::memcpy(lanes, m_vu1Data + destOff, sizeof(lanes));
                    uint32_t decompressed[4] = {lanes[0], lanes[1], lanes[2], lanes[3]};
                    bool decoded = false;

                    const uint8_t *srcVec = nullptr;
                    if (sourceAvailable && srcIndex < sourceVectorCount)
                    {
                        srcVec = srcBase + srcIndex * bytesPerVector;
                        ++srcIndex;
                        decoded = true;
                    }

                    auto extend16 = [&](uint16_t raw) -> uint32_t
                    {
                        if (zeroExtend)
                            return static_cast<uint32_t>(raw);
                        return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(raw)));
                    };

                    auto extend8 = [&](uint8_t raw) -> uint32_t
                    {
                        if (zeroExtend)
                            return static_cast<uint32_t>(raw);
                        return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(raw)));
                    };

                    bool handledFormat = true;
                    if (!decoded)
                    {
                        handledFormat = false;
                    }
                    else if (vl == 0u)
                    {
                        if (components == 1)
                        {
                            uint32_t scalar = 0;
                            std::memcpy(&scalar, srcVec, sizeof(scalar));
                            decompressed[0] = scalar;
                            decompressed[1] = scalar;
                            decompressed[2] = scalar;
                            decompressed[3] = scalar;
                        }
                        else
                        {
                            const uint32_t limit = (components > 4) ? 4u : static_cast<uint32_t>(components);
                            for (uint32_t c = 0; c < limit; ++c)
                            {
                                uint32_t scalar = 0;
                                std::memcpy(&scalar, srcVec + c * 4u, sizeof(scalar));
                                decompressed[c] = scalar;
                            }
                        }
                    }
                    else if (vl == 1u)
                    {
                        if (components == 1)
                        {
                            uint16_t raw = 0;
                            std::memcpy(&raw, srcVec, sizeof(raw));
                            const uint32_t scalar = extend16(raw);
                            decompressed[0] = scalar;
                            decompressed[1] = scalar;
                            decompressed[2] = scalar;
                            decompressed[3] = scalar;
                        }
                        else
                        {
                            const uint32_t limit = (components > 4) ? 4u : static_cast<uint32_t>(components);
                            for (uint32_t c = 0; c < limit; ++c)
                            {
                                uint16_t raw = 0;
                                std::memcpy(&raw, srcVec + c * 2u, sizeof(raw));
                                decompressed[c] = extend16(raw);
                            }
                        }
                    }
                    else if (vl == 2u)
                    {
                        if (components == 1)
                        {
                            const uint32_t scalar = extend8(srcVec[0]);
                            decompressed[0] = scalar;
                            decompressed[1] = scalar;
                            decompressed[2] = scalar;
                            decompressed[3] = scalar;
                        }
                        else
                        {
                            const uint32_t limit = (components > 4) ? 4u : static_cast<uint32_t>(components);
                            for (uint32_t c = 0; c < limit; ++c)
                            {
                                decompressed[c] = extend8(srcVec[c]);
                            }
                        }
                    }
                    else if (vl == 3u && vn == 3u)
                    {
                        // V4-5: packed color-like format in a single 16-bit value.
                        uint16_t packed = 0;
                        std::memcpy(&packed, srcVec, sizeof(packed));
                        decompressed[0] = packed & 0x1Fu;
                        decompressed[1] = (packed >> 5) & 0x1Fu;
                        decompressed[2] = (packed >> 10) & 0x1Fu;
                        decompressed[3] = (packed >> 15) & 0x01u;
                    }
                    else
                    {
                        handledFormat = false;
                    }

                    // Unknown compressed format fallback: preserve legacy raw-copy behavior.
                    if (!handledFormat && decoded && !maskEnable && (vif1_regs.mode == 0u || vif1_regs.mode == 3u))
                    {
                        uint32_t copyBytes = (bytesPerVector < 16u) ? bytesPerVector : 16u;
                        std::memcpy(m_vu1Data + destOff, srcVec, copyBytes);
                        continue;
                    }

                    const bool canAdd = (vl != 3u || vn != 3u);
                    const uint32_t mode = vif1_regs.mode & 3u;
                    const uint32_t colIdx = (cyclePos > 3u) ? 3u : cyclePos;
                    const uint32_t maskCycle = (cyclePos > 3u) ? 3u : cyclePos;

                    for (uint32_t field = 0u; field < 4u; ++field)
                    {
                        uint32_t maskSpec = 0u;
                        if (maskEnable)
                        {
                            const uint32_t shift = ((maskCycle * 4u) + field) * 2u;
                            maskSpec = (vif1_regs.mask >> shift) & 0x3u;
                        }

                        // In fill-write cycles with suspended source reads, treat raw-data selections as row-fill.
                        if (!decoded && maskSpec == 0u)
                            maskSpec = 1u;

                        uint32_t writeVal = lanes[field];
                        if (maskSpec == 0u)
                        {
                            if (handledFormat)
                            {
                                writeVal = decompressed[field];
                                if (canAdd && (mode == 1u || mode == 2u))
                                {
                                    writeVal = writeVal + vif1_regs.row[field];
                                    if (mode == 2u)
                                        vif1_regs.row[field] = writeVal;
                                }
                            }
                        }
                        else if (maskSpec == 1u)
                        {
                            writeVal = vif1_regs.row[field];
                        }
                        else if (maskSpec == 2u)
                        {
                            writeVal = vif1_regs.col[colIdx];
                        }
                        else
                        {
                            continue; // write-protect
                        }

                        lanes[field] = writeVal;
                    }

                    std::memcpy(m_vu1Data + destOff, lanes, sizeof(lanes));
                }
            }
            pos += totalBytes;

            if (pos > sizeBytes)
                break;
            continue;
        }
        else
        {
            continue;
        }
    }
}
