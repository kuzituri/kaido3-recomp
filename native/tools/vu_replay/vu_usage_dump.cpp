// Prints the interpreter's own decode (decodeInstructionPair) for every pair of a VU1 code image, one line per
// pair, in the format produced by vu1_translate.py --verify-usage. Used to prove that the generator's usage
// tables match the interpreter.  usage: vu_usage_dump <code.bin>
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
#include <algorithm>
#include <cfenv>
#include <cmath>
#include <filesystem>
#include <limits>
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

static void usage(const VU1Interpreter::InstructionUsage &u, char *out, size_t n)
{
    int r0 = u.vfReadCount > 0 ? u.vfRead[0].reg : -1, l0 = u.vfReadCount > 0 ? u.vfRead[0].lanes : 0;
    int r1 = u.vfReadCount > 1 ? u.vfRead[1].reg : -1, l1 = u.vfReadCount > 1 ? u.vfRead[1].lanes : 0;
    std::snprintf(out, n, "R=%d:%d,%d:%d W=%d:%d vi=%x/%x acc=%d/%d lat=%d/%d/%d pipe=%d fl=%d%d%d%d%d%d", r0, l0, r1, l1,
                  u.vfWrite.reg, u.vfWrite.lanes, u.viRead, u.viWrite, u.accRead, u.accWrite, u.latency, u.vfLatency,
                  u.viLatency, (int)u.pipeline, u.waitQ, u.waitP, u.readsClip, u.writesClip, u.delaysNextBranchRead,
                  u.reserved);
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    FILE *f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    std::vector<uint8_t> code(16384);
    if (std::fread(code.data(), 1, code.size(), f) != code.size()) return 2;
    std::fclose(f);
    VU1Interpreter vu(VU1Interpreter::Unit::VU1);
    for (uint32_t pc = 0; pc + 8 <= code.size(); pc += 8)
    {
        auto d = vu.decodeInstructionPair(code.data(), pc);
        char a[200], b[200];
        usage(d.upperUsage, a, sizeof a);
        usage(d.lowerUsage, b, sizeof b);
        std::printf("%04x U[%s] L[%s] sh=%d sup=%d\n", pc, a, b, d.upperVfShadowReg, d.suppressedLowerVf);
    }
    return 0;
}
