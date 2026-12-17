// VU1 replay test bed. Reads <dir>/runs.bin written by the oracle with PS2X_TRACE_VU_STATE=<dir>, re-runs every
// VU1Interpreter::run from its recorded entry state and checks exit state, scheduler scalars, 16 KB data memory and
// the XGKICK packets bit for bit. Compiles the oracle's VU1 interpreter sources directly (stubs/ replaces GS/PS2Memory).
//
// Record layout (little endian), see ps2VuStateRunStart/End in lib/ps2_vif1_interpreter.cpp:
//   file header: u32 magic 'VST1', u32 version, u32 stateSize (sizeof(VU1State)), u32 schedSize (64), u32 dataSize,
//                u32 codeSize, u32 0, u32 0
//   per run:     u32 'RUN1', u32 runIdx, u64 vsync, u64 codeHash (file code_<hash>.bin), u32 maxCycles, u32 nPackets,
//                u32 packetBytes, u32 0, entry{state, sched[8 x u64], data}, exit{state, sched, data},
//                packets: nPackets x {u32 len, bytes}
//   sched: [0] m_cycle [1] m_nextWriteSequence [2] m_efuResourceReady [3] workingClip | viBranchBackupValue<<32
//          [4] bits: 0 viBackupReg, 8 viBackupValid, 16 stopRequested, 24 pendingHaltD, 32 pendingHaltT,
//              40 pipelinesPending, 48 xgkick.active
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <iostream>
#include <sstream>
// Unity build: ps2_vu1.h is included with private=public (after the std headers, so the STL is untouched) so the
// harness can set/read the interpreter's scheduler state; the three interpreter .cpp files are then included below.
#include <algorithm>
#include <cfenv>
#include <cmath>
#include <filesystem>
#include <limits>
#include <array>
#define private public
#include "runtime/ps2_vu1.h"
#undef private
#include "runtime/gs/gs_frontend.h"
#include "runtime/ps2_memory.h"
#include "ps2_log.h"
#include "ps2_vu1_core.cpp"
#include "ps2_vu1_lower.cpp"
#include "ps2_vu1_upper.cpp"

bool g_ps2VuTraceOn = false;
bool g_ps2VuStateTraceOn = false;
void ps2VuTraceXgkick(uint32_t, uint64_t, const uint8_t *, uint32_t) {}
void ps2VuTraceRunEnd(uint32_t, uint64_t, uint64_t, uint64_t, const char *, bool, bool, int32_t) {}
void ps2VuTraceRunStart(uint32_t, int32_t, const float *, const uint8_t *, uint32_t) {}
void ps2VuTraceRunEndRegs(uint32_t, const float *) {}
void ps2VuTracePc(uint32_t, const int32_t *) {}
bool ps2VuStateRunStart(const void *, uint32_t, const uint64_t *, const uint8_t *, uint32_t, const uint8_t *, uint32_t, uint32_t) { return false; }
void ps2VuStateXgkick(const uint8_t *, uint32_t) {}
void ps2VuStateRunEnd(const void *, uint32_t, const uint64_t *, const uint8_t *) {}

static uint64_t fnv(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = static_cast<const uint8_t *>(p);
    for (size_t i = 0; i < n; ++i)
    {
        h ^= b[i];
        h *= 1099511628211ull;
    }
    return h;
}

static bool readAll(const std::string &path, std::vector<uint8_t> &out)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(static_cast<size_t>(n));
    size_t got = n ? std::fread(out.data(), 1, out.size(), f) : 0;
    std::fclose(f);
    return got == out.size();
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: vu_replay <state_dir> [max_mismatch_prints]\n");
        return 2;
    }
    const std::string dir = argv[1];
    const int maxPrint = argc > 2 ? std::atoi(argv[2]) : 10;
    FILE *f = std::fopen((dir + "/runs.bin").c_str(), "rb");
    if (!f)
    {
        std::fprintf(stderr, "cannot open %s/runs.bin\n", dir.c_str());
        return 2;
    }
    uint32_t hdr[8];
    if (std::fread(hdr, sizeof(hdr), 1, f) != 1 || hdr[0] != 0x31545356u)
    {
        std::fprintf(stderr, "bad header\n");
        return 2;
    }
    const uint32_t stateSize = hdr[2], dataSize = hdr[4], codeSize = hdr[5];
    if (stateSize != sizeof(VU1State))
    {
        std::fprintf(stderr, "VU1State size mismatch: file %u, build %zu\n", stateSize, sizeof(VU1State));
        return 2;
    }
    std::map<uint64_t, std::vector<uint8_t>> codes;
    VU1Interpreter vu(VU1Interpreter::Unit::VU1);
    GS gs;
    PS2Memory mem;
    uint64_t lastHash = 0;
    uint64_t runs = 0, ok = 0, bad = 0, skipped = 0, runsWithPipeAtExit = 0, packetsTotal = 0, cyclesTotal = 0;
    uint64_t total = 1469598103934665603ull;
    std::map<uint32_t, std::pair<uint64_t, uint64_t>> byStartPc; // startpc -> {runs, ok}
    std::vector<uint8_t> entry(stateSize + 64u + dataSize), exitb(stateSize + 64u + dataSize), data(dataSize);
    while (true)
    {
        struct
        {
            uint32_t magic, runIdx;
            uint64_t vsync, codeHash;
            uint32_t maxCycles, nPackets, packetBytes, reserved;
        } h;
        if (std::fread(&h, sizeof(h), 1, f) != 1)
            break;
        if (h.magic != 0x314E5552u)
        {
            std::fprintf(stderr, "bad run magic at run %llu\n", (unsigned long long)runs);
            return 2;
        }
        std::vector<uint8_t> pk(h.packetBytes + 0u);
        bool rd = std::fread(entry.data(), 1, entry.size(), f) == entry.size() &&
                  std::fread(exitb.data(), 1, exitb.size(), f) == exitb.size() &&
                  (pk.empty() || std::fread(pk.data(), 1, pk.size(), f) == pk.size());
        if (!rd)
        {
            std::fprintf(stderr, "truncated record %u (ignored)\n", h.runIdx);
            break;
        }
        ++runs;
        if (!codes.count(h.codeHash))
        {
            char name[64];
            std::snprintf(name, sizeof(name), "/code_%016llx.bin", (unsigned long long)h.codeHash);
            if (!readAll(dir + name, codes[h.codeHash]) || codes[h.codeHash].size() != codeSize)
            {
                std::fprintf(stderr, "missing code image %s\n", name);
                return 2;
            }
        }
        std::vector<uint8_t> &code = codes[h.codeHash];
        const uint64_t *eSched = reinterpret_cast<const uint64_t *>(entry.data() + stateSize);
        const uint64_t *xSched = reinterpret_cast<const uint64_t *>(exitb.data() + stateSize);
        if (((eSched[4] >> 40) & 1u) || ((eSched[4] >> 48) & 1u))
        {
            ++skipped; // pipelines/XGKICK pending at entry: cannot be restored
            continue;
        }
        if (((xSched[4] >> 40) & 1u) || ((xSched[4] >> 48) & 1u))
            ++runsWithPipeAtExit;

        vu.resetScheduler();
        std::memcpy(&vu.m_state, entry.data(), stateSize);
        vu.m_cycle = eSched[0];
        vu.m_nextWriteSequence = eSched[1];
        vu.m_efuResourceReady = eSched[2];
        vu.m_workingClip = static_cast<uint32_t>(eSched[3]);
        vu.m_viBranchBackupValue = static_cast<int32_t>(eSched[3] >> 32);
        vu.m_viBranchBackupReg = static_cast<uint8_t>(eSched[4]);
        vu.m_viBranchBackupValid = ((eSched[4] >> 8) & 1u) != 0;
        vu.m_stopRequested = ((eSched[4] >> 16) & 1u) != 0;
        vu.m_pendingHaltD = ((eSched[4] >> 24) & 1u) != 0;
        vu.m_pendingHaltT = ((eSched[4] >> 32) & 1u) != 0;
        std::memcpy(data.data(), entry.data() + stateSize + 64u, dataSize);
        if (lastHash != h.codeHash)
        {
            mem.gen++;
            lastHash = h.codeHash;
        }
        mem.vu1code = code.data();
        mem.packets.clear();
        const uint32_t startPc = vu.m_state.pc;
        vu.run(code.data(), codeSize, data.data(), dataSize, gs, &mem, h.maxCycles);

        // Compare.
        std::string why;
        if (std::memcmp(&vu.m_state, exitb.data(), stateSize) != 0)
        {
            why += " state";
            const uint8_t *a = reinterpret_cast<const uint8_t *>(&vu.m_state), *b = exitb.data();
            for (uint32_t i = 0; i < stateSize; ++i)
                if (a[i] != b[i])
                {
                    char t[48];
                    std::snprintf(t, sizeof(t), "(off %u: %02x!=%02x)", i, a[i], b[i]);
                    why += t;
                    break;
                }
        }
        uint64_t cur[8] = {vu.m_cycle, vu.m_nextWriteSequence, vu.m_efuResourceReady,
                           (uint64_t)vu.m_workingClip | ((uint64_t)(uint32_t)vu.m_viBranchBackupValue << 32),
                           (uint64_t)vu.m_viBranchBackupReg | ((uint64_t)vu.m_viBranchBackupValid << 8) |
                               ((uint64_t)vu.m_stopRequested << 16) | ((uint64_t)vu.m_pendingHaltD << 24) |
                               ((uint64_t)vu.m_pendingHaltT << 32) | ((uint64_t)vu.pipelinesPending() << 40) |
                               ((uint64_t)vu.m_xgkick.active << 48),
                           0, 0, 0};
        if (std::memcmp(cur, xSched, 64) != 0)
            why += " sched";
        if (std::memcmp(data.data(), exitb.data() + stateSize + 64u, dataSize) != 0)
            why += " data";
        {
            // packets: oracle record is [u32 len][bytes]... in order
            bool pOk = mem.packets.size() == h.nPackets;
            size_t off = 0;
            for (size_t i = 0; pOk && i < mem.packets.size(); ++i)
            {
                uint32_t len;
                std::memcpy(&len, pk.data() + off, 4);
                off += 4;
                if (len != mem.packets[i].size() || std::memcmp(pk.data() + off, mem.packets[i].data(), len) != 0)
                    pOk = false;
                off += len;
            }
            if (!pOk)
                why += " packets";
        }
        auto &bp = byStartPc[startPc];
        ++bp.first;
        // digest of the replayed result (translator replays must produce the same total)
        uint64_t d = 1469598103934665603ull;
        d = fnv(d, &vu.m_state, stateSize);
        d = fnv(d, cur, 64);
        d = fnv(d, data.data(), dataSize);
        for (auto &p : mem.packets)
            d = fnv(d, p.data(), p.size());
        total = fnv(total, &d, 8);
        packetsTotal += mem.packets.size();
        cyclesTotal += vu.m_cycle - eSched[0];
        if (why.empty())
        {
            ++ok;
            ++bp.second;
        }
        else
        {
            ++bad;
            if (bad <= (uint64_t)maxPrint)
                std::printf("MISMATCH run %u vsync %llu startpc 0x%x:%s\n", h.runIdx, (unsigned long long)h.vsync,
                            startPc, why.c_str());
        }
    }
    std::printf("runs=%llu match=%llu mismatch=%llu skipped(pending at entry)=%llu pipelines_pending_at_exit=%llu "
                "code_images=%zu packets=%llu cycles=%llu digest=%016llx\n",
                (unsigned long long)runs, (unsigned long long)ok, (unsigned long long)bad,
                (unsigned long long)skipped, (unsigned long long)runsWithPipeAtExit, codes.size(),
                (unsigned long long)packetsTotal, (unsigned long long)cyclesTotal, (unsigned long long)total);
    for (auto &kv : byStartPc)
        std::printf("  startpc 0x%05x: runs=%llu match=%llu\n", kv.first, (unsigned long long)kv.second.first,
                    (unsigned long long)kv.second.second);
    std::fclose(f);
    return bad == 0 && skipped == 0 ? 0 : 1;
}
