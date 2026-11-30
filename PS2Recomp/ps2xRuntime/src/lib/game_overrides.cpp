#include "game_overrides.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "ps2_runtime_calls.h"
#include "ps2_stubs.h"
#include "Kernel/Stubs/MPEG.h"
#include "Kernel/Stubs/Pad.h"
#include "ps2_syscalls.h"
#include "ps2_log.h"
#include "runtime/ee_scheduler.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "host_sampling_profiler.inc"

namespace
{
    std::mutex &registryMutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    std::vector<ps2_game_overrides::Descriptor> &descriptorRegistry()
    {
        static std::vector<ps2_game_overrides::Descriptor> registry;
        return registry;
    }

    bool equalsIgnoreCaseAscii(std::string_view lhs, std::string_view rhs)
    {
        if (lhs.size() != rhs.size())
        {
            return false;
        }

        for (size_t i = 0; i < lhs.size(); ++i)
        {
            const auto l = static_cast<unsigned char>(lhs[i]);
            const auto r = static_cast<unsigned char>(rhs[i]);
            if (std::tolower(l) != std::tolower(r))
            {
                return false;
            }
        }

        return true;
    }

    std::string basenameFromPath(const std::string &path)
    {
        std::error_code ec;
        const std::filesystem::path fsPath(path);
        const std::filesystem::path leaf = fsPath.filename();
        if (leaf.empty())
        {
            return path;
        }
        return leaf.string();
    }

    std::optional<PS2Runtime::RecompiledFunction> resolveHandlerByName(std::string_view handlerName)
    {
        const std::string_view resolvedSyscall = ps2_runtime_calls::resolveSyscallName(handlerName);
        if (!resolvedSyscall.empty())
        {
#define PS2_RESOLVE_SYSCALL(name)                   \
    if (resolvedSyscall == std::string_view{#name}) \
    {                                               \
        return &ps2_syscalls::name;                 \
    }
            PS2_SYSCALL_LIST(PS2_RESOLVE_SYSCALL)
#undef PS2_RESOLVE_SYSCALL
        }

        const std::string_view resolvedStub = ps2_runtime_calls::resolveStubName(handlerName);
        if (!resolvedStub.empty())
        {
#define PS2_RESOLVE_STUB(name)                   \
    if (resolvedStub == std::string_view{#name}) \
    {                                            \
        return &ps2_stubs::name;                 \
    }
            PS2_STUB_LIST(PS2_RESOLVE_STUB)
#undef PS2_RESOLVE_STUB
        }

        return std::nullopt;
    }
}
namespace ps2_game_overrides
{
    AutoRegister::AutoRegister(const Descriptor &descriptor)
    {
        registerDescriptor(descriptor);
    }

    void registerDescriptor(const Descriptor &descriptor)
    {
        if (!descriptor.apply)
        {
            std::cerr << "[game_overrides] ignoring descriptor with null apply callback." << std::endl;
            return;
        }

        std::lock_guard<std::mutex> lock(registryMutex());
        descriptorRegistry().push_back(descriptor);
    }

    bool bindAddressHandler(PS2Runtime &runtime, uint32_t address, std::string_view handlerName)
    {
        const auto resolved = resolveHandlerByName(handlerName);
        if (!resolved.has_value())
        {
            std::cerr << "[game_overrides] unresolved handler '" << handlerName
                      << "' for address 0x" << std::hex << address << std::dec << std::endl;
            return false;
        }

        return runtime.replaceFunction(address, resolved.value());
    }

    void applyMatching(PS2Runtime &runtime,
                       const std::string &elfPath,
                       uint32_t entry,
                       uint32_t fileCrc32,
                       bool fileCrcValid)
    {

        std::vector<Descriptor> descriptors;
        {
            std::lock_guard<std::mutex> lock(registryMutex());
            descriptors = descriptorRegistry();
        }

        if (descriptors.empty())
        {
            return;
        }

        const std::string elfName = basenameFromPath(elfPath);
        size_t appliedCount = 0;
        for (const Descriptor &descriptor : descriptors)
        {
            if (!descriptor.apply)
            {
                continue;
            }

            if (descriptor.elfName && descriptor.elfName[0] != '\0')
            {
                if (!equalsIgnoreCaseAscii(descriptor.elfName, elfName))
                {
                    continue;
                }
            }

            if (descriptor.entry != 0u && descriptor.entry != entry)
            {
                continue;
            }

            if (descriptor.crc32 != 0u)
            {
                if (!fileCrcValid || fileCrc32 != descriptor.crc32)
                {
                    continue;
                }
            }

            const char *name = (descriptor.name && descriptor.name[0] != '\0')
                                   ? descriptor.name
                                   : "unnamed";
            RUNTIME_LOG("[game_overrides] applying '" << name << "'");
            descriptor.apply(runtime);
            ++appliedCount;
        }

        if (appliedCount > 0)
        {
            RUNTIME_LOG("[game_overrides] applied " << appliedCount << " matching override(s).");
        }
    }
}

// ---------------------------------------------------------------------------
// kaido3.elf (SLPM-66022): revive the CD management thread (entry 0x149fe0).
//
// The generated sub_00149FE0 has a stray `return;` right after its prologue
// (before 0x14a020). The thread therefore returns to the EE scheduler with
// ctx->pc == 0x14a01c, which has no resume entry, and the scheduler kills the
// thread ("guest-branch:missing-target ... target=0x14a01c"). With the CD
// thread dead the game never loads its logo/movie data.
//
// This shim registers a function at 0x14a01c that executes the instructions
// skipped by that return (0x14a01c..0x14a028, ending in `jal 0x14CF40`) and
// hands control back to the scheduler. 0x14CF40 returns to 0x14a02c, which
// is a valid resume label inside sub_00149FE0, so the thread continues.
namespace
{
    // 0x14a020 is also the head of the thread's main loop, so it needs the
    // same treatment: the generated label for it lands on the stray return.
    void kaido3CdThreadLoop_14a020(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // 0x14a020: lui $a0, 0x3F
        SET_GPR_S32(ctx, 4, (int32_t)(0x3Fu << 16));
        // 0x14a024: jal 0x14CF40 ; delay slot 0x14a028: addiu $a0, $a0, 0x1350
        SET_GPR_U32(ctx, 31, 0x14A02Cu);
        SET_GPR_S32(ctx, 4, (int32_t)ADD32(GPR_U32(ctx, 4), 0x1350u));
        ctx->pc = 0x14CF40u;
    }

    void kaido3CdThreadResume_14a01c(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        // 0x14a01c: addiu $s1, $sp, 0x9F
        SET_GPR_S32(ctx, 17, (int32_t)ADD32(GPR_U32(ctx, 29), 0x9Fu));
        kaido3CdThreadLoop_14a020(rdram, ctx, runtime);
    }

    PS2Runtime::RecompiledFunction g_kaido3OrigEnqueue = nullptr;

    // Diagnostic: CD request enqueue (0x14ac10). a0 = request record.
    struct Kaido3EnqRecord
    {
        uint32_t lsn = 0, size = 0, dst = 0, serial = 0;
    } g_kaido3LastEnq;

    struct
    {
        bool pending = false;
        uint32_t lsn = 0, dst = 0;
    } g_kaido3SyncDone;

    void kaido3Enqueue_14ac10(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t s_count = 0;
        const uint32_t req = GPR_U32(ctx, 4);
        if (s_count++ < 64u && ctx->pc == 0x14AC10u)
        {
            std::cerr << "[KAIDO-ENQ] req=0x" << std::hex << req
                      << " type=" << (uint32_t)runtime->Load8(rdram, ctx, req + 0x38u)
                      << " lsn=0x" << runtime->Load32(rdram, ctx, req + 0x0Cu)
                      << " size=0x" << runtime->Load32(rdram, ctx, req + 0x14u)
                      << " dst=0x" << runtime->Load32(rdram, ctx, req + 0x20u)
                      << " ra=0x" << GPR_U32(ctx, 31) << std::dec << std::endl;
        }
        if (ctx->pc == 0x14AC10u)
        {
            g_kaido3LastEnq.lsn = runtime->Load32(rdram, ctx, req + 0x0Cu);
            g_kaido3LastEnq.size = runtime->Load32(rdram, ctx, req + 0x14u);
            g_kaido3LastEnq.dst = runtime->Load32(rdram, ctx, req + 0x20u);
            ++g_kaido3LastEnq.serial;
        }
        if (g_kaido3OrigEnqueue)
        {
            g_kaido3OrigEnqueue(rdram, ctx, runtime);
        }
    }

    PS2Runtime::RecompiledFunction g_kaido3OrigSyncLoad = nullptr;

    // 0x14ad90 = "load whole file synchronously" (path a0, dst a1). On hardware
    // the caller blocks on a mutex until the CD thread finished the read; that
    // WaitSema was patched out in the generated code, so the caller validated
    // BUILD.TOC before the data arrived and skipped the movie LSN table.
    // Perform the queued read immediately so the data is present on return.
    void kaido3SyncLoad_14ad90(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const bool entry = ctx->pc == 0x14AD90u;
        const uint32_t before = g_kaido3LastEnq.serial;
        g_kaido3OrigSyncLoad(rdram, ctx, runtime);
        if (!entry || g_kaido3LastEnq.serial == before || GPR_U32(ctx, 2) == 0u)
            return;
        R5900Context tmp = *ctx;
        SET_GPR_U32(&tmp, 4, g_kaido3LastEnq.lsn);
        SET_GPR_U32(&tmp, 5, (g_kaido3LastEnq.size + 0x7FFu) / 0x800u);
        SET_GPR_U32(&tmp, 6, g_kaido3LastEnq.dst);
        SET_GPR_U32(&tmp, 7, 0u);
        ps2_stubs::sceCdRead(rdram, &tmp, runtime);
        g_kaido3SyncDone.pending = true;
        g_kaido3SyncDone.lsn = g_kaido3LastEnq.lsn;
        g_kaido3SyncDone.dst = g_kaido3LastEnq.dst;
        std::cerr << "[KAIDO-SYNCLOAD] lsn=0x" << std::hex << g_kaido3LastEnq.lsn << " size=0x"
                  << g_kaido3LastEnq.size << " dst=0x" << g_kaido3LastEnq.dst << std::dec << std::endl;
    }

    // Diagnostic: sceCdRead issued by the CD thread (0x1243d0 is a sceCdRead stub).
    void kaido3CdRead_1243d0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t s_count = 0;
        if (s_count++ < 256u)
        {
            std::cerr << "[KAIDO-CDREAD] lsn=0x" << std::hex << GPR_U32(ctx, 4)
                      << " sectors=0x" << GPR_U32(ctx, 5) << " buf=0x" << GPR_U32(ctx, 6)
                      << " ra=0x" << GPR_U32(ctx, 31) << std::dec << std::endl;
        }
        ctx->pc = GPR_U32(ctx, 31);
        if (g_kaido3SyncDone.pending && g_kaido3SyncDone.lsn == GPR_U32(ctx, 4) &&
            g_kaido3SyncDone.dst == GPR_U32(ctx, 6))
        {
            // Already satisfied synchronously by kaido3SyncLoad_14ad90; re-reading
            // would clobber data the game patched in meanwhile (movie LSNs in BUILD.TOC).
            g_kaido3SyncDone.pending = false;
            SET_GPR_U32(ctx, 2, 1u);
            std::cerr << "[KAIDO-CDREAD] skipped (already loaded synchronously)" << std::endl;
            return;
        }
        ps2_stubs::sceCdRead(rdram, ctx, runtime);
    }

    PS2Runtime::RecompiledFunction g_kaido3OrigVsync = nullptr;

    // Diagnostic: VSync callback (0x152820): counter 0x3f26a0, target 0x3f2660, tid 0x3f26e8.
    template <uint32_t Addr>
    struct Kaido3Counter
    {
        static inline PS2Runtime::RecompiledFunction original = nullptr;
        static inline uint32_t calls = 0;
        static inline int32_t lastRet = 0;
        static void hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            const bool entry = ctx->pc == Addr;
            original(rdram, ctx, runtime);
            if (entry)
            {
                ++calls;
                lastRet = GPR_S32(ctx, 2);
            }
        }
        static void install(PS2Runtime &runtime)
        {
            original = runtime.lookupFunction(Addr);
            if (original)
                runtime.replaceFunction(Addr, &hook);
        }
    };

    std::atomic<bool> g_kaido3VsyncSeen{false}; // set once the game's vsync handler runs

    void kaido3Vsync_152820(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t s_count = 0;
        if (ctx->pc == 0x152820u)
        {
            g_kaido3VsyncSeen.store(true, std::memory_order_release);
        }
        // Diagnostic: dump decoded movie ring slots as PPM.
        if (ctx->pc == 0x152820u && (s_count % 300u) == 0u)
        {
            const char *dir = std::getenv("PS2X_FRAME_DUMP_DIR");
            const uint32_t base = runtime->Load32(rdram, ctx, 0x7E9EB0u + 0xE0u);
            const uint32_t stride = runtime->Load32(rdram, ctx, 0x7E9EB0u + 0xE4u);
            if (dir && base && stride == 640u * 448u * 4u)
            {
                for (uint32_t slot = 0; slot < 2u; ++slot)
                {
                    const std::string path = std::string(dir) + "/ring_" + std::to_string(s_count) + "_" + std::to_string(slot) + ".ppm";
                    if (FILE *f = std::fopen(path.c_str(), "wb"))
                    {
                        std::fprintf(f, "P6\n640 448\n255\n");
                        const uint8_t *src = rdram + ((base + slot * stride) & PS2_RAM_MASK);
                        for (uint32_t i = 0; i < 640u * 448u; ++i)
                            std::fwrite(src + i * 4u, 1, 3, f);
                        std::fclose(f);
                    }
                }
            }
        }
        if (ctx->pc == 0x152820u && ((s_count++ % 60u) == 0u) && s_count < 6000u)
        {
            std::cerr << "[KAIDO-VSYNC] n=" << s_count
                      << " cnt=" << runtime->Load32(rdram, ctx, 0x3F26A0u)
                      << " target=" << runtime->Load32(rdram, ctx, 0x3F2660u)
                      << " tid=" << runtime->Load32(rdram, ctx, 0x3F26E8u)
                      << " sel=" << runtime->Load32(rdram, ctx, 0x3F2690u)
                      << " fld=" << runtime->Load32(rdram, ctx, 0x3F2698u)
                      << " getPic=" << Kaido3Counter<0x10E758u>::calls << "/" << Kaido3Counter<0x10E758u>::lastRet
                      << " demux=" << Kaido3Counter<0x112950u>::calls << "/" << Kaido3Counter<0x112950u>::lastRet
                      << " stRead=" << Kaido3Counter<0x124C98u>::calls << "/" << Kaido3Counter<0x124C98u>::lastRet
                      << std::hex << " mv[0]=0x" << runtime->Load32(rdram, ctx, 0x7E9EB0u);
            for (uint32_t off = 0xE0u; off <= 0xFCu; off += 4u)
                std::cerr << " " << off << "=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + off);
            std::cerr << " 140=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x140u)
                      << " 15c=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x15Cu)
                      << " 198=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x198u)
                      << " 154=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x154u) << std::dec
                      << " draw4600=" << Kaido3Counter<0x1A4600u>::calls
                      << " vid38f0=" << Kaido3Counter<0x1A38F0u>::calls
                      << " aud34f0=" << Kaido3Counter<0x1A34F0u>::calls
                      << " q2f0=" << Kaido3Counter<0x14E2F0u>::calls << "/" << Kaido3Counter<0x14E2F0u>::lastRet
                      << " q590=" << Kaido3Counter<0x14E590u>::calls << "/" << Kaido3Counter<0x14E590u>::lastRet
                      << " f6c0=" << Kaido3Counter<0x14F6C0u>::calls << "/" << Kaido3Counter<0x14F6C0u>::lastRet
                      << " eb70=" << Kaido3Counter<0x14EB70u>::calls << "/" << Kaido3Counter<0x14EB70u>::lastRet
                      << " cons690=" << Kaido3Counter<0x14F690u>::calls
                      << " gs12e0=" << Kaido3Counter<0x1A12E0u>::calls
                      << std::hex << " 174=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x174u)
                      << " 1d4=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x1D4u)
                      << " 16c=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x16Cu)
                      << " 168=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x168u)
                      << " 1e4=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x1E4u)
                      << " 1e8+1c=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x1E8u + 0x1Cu)
                      << " 1e8+c=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x1E8u + 0xCu)
                      << " 1e8+18=" << runtime->Load32(rdram, ctx, 0x7E9EB0u + 0x1E8u + 0x18u) << std::dec
                      << std::endl;
            if (s_count <= 121u)
            {
                for (uint32_t base = 0x3F2440u; base < 0x3F2640u; base += 0x40u)
                {
                    std::cerr << "[KAIDO-DISPENV] 0x" << std::hex << base << ":";
                    for (uint32_t o = 0; o < 0x40u; o += 8u)
                    {
                        const uint64_t lo = runtime->Load32(rdram, ctx, base + o);
                        const uint64_t hi = runtime->Load32(rdram, ctx, base + o + 4u);
                        std::cerr << " " << ((hi << 32) | lo);
                    }
                    std::cerr << std::dec << std::endl;
                }
            }
        }
        if (g_kaido3OrigVsync)
        {
            g_kaido3OrigVsync(rdram, ctx, runtime);
        }
    }

    // Generic entry tracer for diagnostics.
    template <uint32_t Addr>
    struct Kaido3Trace
    {
        static inline PS2Runtime::RecompiledFunction original = nullptr;
        static void hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            static uint32_t s_count = 0;
            if (ctx->pc == Addr && s_count++ < 8u)
            {
                std::cerr << "[KAIDO-TRACE] enter 0x" << std::hex << Addr
                          << " ra=0x" << GPR_U32(ctx, 31) << " a0=0x" << GPR_U32(ctx, 4)
                          << " a1=0x" << GPR_U32(ctx, 5) << std::dec << " n=" << s_count << std::endl;
            }
            original(rdram, ctx, runtime);
        }
        static void install(PS2Runtime &runtime)
        {
            original = runtime.lookupFunction(Addr);
            if (original)
            {
                runtime.replaceFunction(Addr, &hook);
            }
        }
    };

    PS2Runtime::RecompiledFunction g_kaido3OrigStreamStart = nullptr;

    // Diagnostic: stream open wrapper (0x149b90). a0 = {path*, lbn, size, ...}
    void kaido3StreamStart_149b90(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t s_count = 0;
        if (ctx->pc == 0x149B90u && s_count++ < 12u)
        {
            const uint32_t rec = GPR_U32(ctx, 4);
            const uint32_t pathAddr = runtime->Load32(rdram, ctx, rec);
            std::string path;
            for (uint32_t i = 0; pathAddr != 0u && i < 96u; ++i)
            {
                const char c = static_cast<char>(runtime->Load8(rdram, ctx, pathAddr + i));
                if (!c)
                    break;
                path.push_back(c);
            }
            std::cerr << "[KAIDO-STREAM] rec=0x" << std::hex << rec << " path=0x" << pathAddr
                      << " \"" << path << "\" [4]=0x" << runtime->Load32(rdram, ctx, rec + 4u)
                      << " [8]=0x" << runtime->Load32(rdram, ctx, rec + 8u)
                      << " [c]=0x" << runtime->Load32(rdram, ctx, rec + 12u)
                      << " ra=0x" << GPR_U32(ctx, 31) << std::dec << std::endl;
        }
        g_kaido3OrigStreamStart(rdram, ctx, runtime);
    }

    std::string kaido3ReadGuestString(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t addr)
    {
        std::string out;
        for (uint32_t i = 0; addr != 0u && i < 96u; ++i)
        {
            const char c = static_cast<char>(runtime->Load8(rdram, ctx, addr + i));
            if (!c)
                break;
            out.push_back(c);
        }
        return out;
    }

    template <uint32_t Addr>
    struct Kaido3RetTrace
    {
        static inline PS2Runtime::RecompiledFunction original = nullptr;
        static void hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            static uint32_t s_count = 0;
            const bool entry = ctx->pc == Addr;
            const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), a2 = GPR_U32(ctx, 6), ra = GPR_U32(ctx, 31);
            if (entry && Addr == 0x1437D0u && a1 == 0x3B1B70u)
            {
                std::cerr << "[KAIDO-MEMCMP] a0 bytes:";
                for (uint32_t i = 0; i < 16u; ++i)
                    std::cerr << " " << std::hex << (unsigned)runtime->Load8(rdram, ctx, a0 + i);
                std::cerr << " | a1 bytes:";
                for (uint32_t i = 0; i < 16u; ++i)
                    std::cerr << " " << std::hex << (unsigned)runtime->Load8(rdram, ctx, a1 + i);
                std::cerr << std::dec << std::endl;
            }
            original(rdram, ctx, runtime);
            if (entry && s_count++ < 16u)
            {
                std::cerr << "[KAIDO-RET] 0x" << std::hex << Addr << " a0=0x" << a0 << " a1=0x" << a1
                          << " a2=0x" << a2 << " ra=0x" << ra << " -> v0=0x" << GPR_U32(ctx, 2)
                          << " pcAfter=0x" << ctx->pc << std::dec << std::endl;
            }
        }
        static void install(PS2Runtime &runtime)
        {
            original = runtime.lookupFunction(Addr);
            if (original)
                runtime.replaceFunction(Addr, &hook);
        }
    };

    // Diagnostic: semaphore wrappers. Logs sema id / call site; for CreateSema
    // dumps the ee_sema_t init/max counts.
    template <uint32_t Addr>
    struct Kaido3SemaTrace
    {
        static inline PS2Runtime::RecompiledFunction original = nullptr;
        static void hook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            static uint32_t s_count = 0;
            const bool entry = ctx->pc == Addr;
            const uint32_t a0 = GPR_U32(ctx, 4), ra = GPR_U32(ctx, 31);
            if (entry && s_count < 120u)
            {
                ++s_count;
                std::cerr << "[KAIDO-SEMA] 0x" << std::hex << Addr << " a0=0x" << a0 << " ra=0x" << ra;
                if (Addr == 0x113BA0u)
                {
                    std::cerr << " count=" << std::dec << runtime->Load32(rdram, ctx, a0)
                              << " max=" << runtime->Load32(rdram, ctx, a0 + 4u)
                              << " init=" << runtime->Load32(rdram, ctx, a0 + 8u);
                }
                std::cerr << std::dec << std::endl;
            }
            original(rdram, ctx, runtime);
            if (entry && Addr == 0x113BA0u && s_count <= 120u)
            {
                std::cerr << "[KAIDO-SEMA] CreateSema -> id=" << GPR_S32(ctx, 2) << std::endl;
            }
        }
        static void install(PS2Runtime &runtime)
        {
            original = runtime.lookupFunction(Addr);
            if (original)
                runtime.replaceFunction(Addr, &hook);
        }
    };

    PS2Runtime::RecompiledFunction g_kaido3OrigFileSearch = nullptr;

    // Diagnostic: game file search (0x14aef0): a0=path, a1=&out0, a2=&out1.
    void kaido3FileSearch_14aef0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t s_count = 0;
        const bool entry = ctx->pc == 0x14AEF0u;
        const uint32_t path = GPR_U32(ctx, 4);
        const uint32_t out0 = GPR_U32(ctx, 5);
        const uint32_t out1 = GPR_U32(ctx, 6);
        const uint32_t ra = GPR_U32(ctx, 31);
        g_kaido3OrigFileSearch(rdram, ctx, runtime);
        if (entry && s_count++ < 40u)
        {
            std::cerr << "[KAIDO-SEARCH] \"" << kaido3ReadGuestString(rdram, ctx, runtime, path)
                      << "\" ret=" << GPR_S32(ctx, 2) << " pcAfter=0x" << std::hex << ctx->pc
                      << " out0=0x" << (out0 ? runtime->Load32(rdram, ctx, out0) : 0u)
                      << " out1=0x" << (out1 ? runtime->Load32(rdram, ctx, out1) : 0u)
                      << " ra=0x" << ra << std::dec << std::endl;
        }
    }

    PS2Runtime::RecompiledFunction g_kaido3OrigDequeue = nullptr;

    // Idle-loop skip: the CD thread polls its request queue (0x14a820) in a
    // tight loop. When the queue is empty, charge extra guest cycles so
    // cycle-gated events (VBlank, alarms) are not starved by the slow host
    // execution of the spin loop.
    void kaido3Dequeue_14a820(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t entryPc = ctx->pc;
        g_kaido3OrigDequeue(rdram, ctx, runtime);
        if (entryPc == 0x14A820u && GPR_U32(ctx, 2) == 0u &&
            ctx->pc == 0x14A034u)
        {
            runtime->eeScheduler().accountCycles(2000000u);
        }
    }


    // 0x14aaf0 = "wait until every queued CD request is finished". If the
    // pending-request counter (0x3f12e8) is non-zero it sets the "waiter" flag
    // (0x3f1310) and blocks on the completion semaphore (id at 0x3f1308) via
    // 0x14cf40; the CD thread signals that semaphore once its queue drains.
    // The WaitSema inside 0x14cf40 is nop'd in this build (restoring it
    // globally deadlocks, it is also the lock routine), so the call returned at
    // once and callers parsed files the CD thread had not finished
    // decompressing yet -- e.g. the square Genki logo TIM2s were registered as
    // 0x0 textures and never drawn. Perform just this completion wait for real
    // and re-check the counter after every wake-up (the semaphore can hold a
    // stale count from earlier non-blocking waits).
    PS2Runtime::RecompiledFunction g_kaido3OrigWaitIdle = nullptr;

    void kaido3WaitIdle_14aaf0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint32_t s_waits = 0;
        constexpr uint32_t kPendingCounter = 0x3F12E8u;
        constexpr uint32_t kDoneSemaSlot = 0x3F1308u;
        constexpr uint32_t kWaiterFlag = 0x3F1310u;
        constexpr uint32_t kMaxWaits = 64u; // safety valve against a lost signal
        if (ctx->pc == 0x14AAF0u && g_kaido3VsyncSeen.load(std::memory_order_acquire) &&
            runtime->Load32(rdram, ctx, kPendingCounter) != 0u && s_waits < kMaxWaits)
        {
            const int semaId = static_cast<int>(runtime->Load32(rdram, ctx, kDoneSemaSlot));
            if (semaId > 0)
            {
                ++s_waits;
                runtime->Store32(rdram, ctx, kWaiterFlag, 1u);
                ctx->pc = 0x14AAF0u; // re-run the check after waking up
                runtime->eeScheduler().waitSemaphore(semaId);
                return; // stale count consumed without blocking: check again
            }
        }
        if (ctx->pc == 0x14AAF0u)
            s_waits = 0;
        g_kaido3OrigWaitIdle(rdram, ctx, runtime);
    }

    // kaido3.elf: sceSifInitIopHeap (0x11be50) is mapped to the runtime stub, which
    // never sets the SDK's "heap bound" flag (0x390eb8), so the recompiled
    // sceSifAllocIopHeap (0x11bed8) / sceSifFreeIopHeap (0x11bfc8) bail out and
    // return 0. The sound setup then treats IOP address 0 as its buffer base and
    // overwrites LIBSD's code at 0x2xxxx. Route both to the runtime IOP allocator.
    void kaido3AllocIopHeap_11bed8(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = GPR_U32(ctx, 31);
        ps2_stubs::sceSifAllocIopHeap(rdram, ctx, runtime);
    }

    void kaido3FreeIopHeap_11bfc8(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = GPR_U32(ctx, 31);
        ps2_stubs::sceSifFreeIopHeap(rdram, ctx, runtime);
    }

    // kaido3.elf statically links libpad2. Its device info comes from DBCMAN over RPC,
    // which the runtime does not answer, so the game never sees a controller. These
    // replace the libpad2 entry points with the HLE in Kernel/Stubs/Pad.cpp (socket 0 = pad 0).
    void kaido3Pad2GetState_1af998(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = GPR_U32(ctx, 31);
        ps2_stubs::scePad2GetState(rdram, ctx, runtime);
    }

    void kaido3Pad2GetButtonProfile_1af8c8(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = GPR_U32(ctx, 31);
        ps2_stubs::scePad2GetButtonProfile(rdram, ctx, runtime);
    }

    void kaido3Pad2Read_1af7f0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = GPR_U32(ctx, 31);
        ps2_stubs::scePad2Read(rdram, ctx, runtime);
    }

    void kaido3Pad2GetButtonValue_1afad8(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ctx->pc = GPR_U32(ctx, 31);
        ps2_stubs::scePad2GetButtonValue(rdram, ctx, runtime);
    }

    // Unidentified libpad2 call made once after GetButtonProfile; its result is ignored.
    void kaido3Pad2Unknown_1afea0(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        ctx->pc = GPR_U32(ctx, 31);
        setReturnS32(ctx, 0);
    }

    void applyKaido3Overrides(PS2Runtime &runtime)
    {
        runtime.replaceFunction(0x11BED8u, &kaido3AllocIopHeap_11bed8);
        runtime.replaceFunction(0x11BFC8u, &kaido3FreeIopHeap_11bfc8);
        runtime.replaceFunction(0x14FF10u, &kaido3AllocIopHeap_11bed8); // `j 0x11bed8` tail-call wrapper
        runtime.replaceFunction(0x1AF998u, &kaido3Pad2GetState_1af998);
        runtime.replaceFunction(0x1AF8C8u, &kaido3Pad2GetButtonProfile_1af8c8);
        runtime.replaceFunction(0x1AF7F0u, &kaido3Pad2Read_1af7f0);
        runtime.replaceFunction(0x1AFAD8u, &kaido3Pad2GetButtonValue_1afad8);
        runtime.replaceFunction(0x1AFEA0u, &kaido3Pad2Unknown_1afea0);
        maybeStartHostSamplingProfiler();
        // Functions the recompiler merged into sub_0020A4F0 (only reachable
        // through function pointers). sub_0020A4F0 has entry labels for them.
        {
            static constexpr uint32_t kMergedEntries[][2] = {
#include "kaido3_merged_entries.inc"
            };
            uint32_t registeredCount = 0;
            for (const auto &pair : kMergedEntries)
            {
                if (runtime.hasFunction(pair[0]))
                {
                    continue;
                }
                if (PS2Runtime::RecompiledFunction host = runtime.lookupFunction(pair[1]))
                {
                    runtime.registerFunction(pair[0], host);
                    ++registeredCount;
                }
            }
            std::cerr << "[KAIDO-OVR] merged entries registered=" << registeredCount << std::endl;

        }
        Kaido3Trace<0x1A3B30u>::install(runtime);
        Kaido3Trace<0x1A3F40u>::install(runtime);
        Kaido3Trace<0x1A46A0u>::install(runtime);
        Kaido3Trace<0x1A40C0u>::install(runtime);
        Kaido3Trace<0x14E2F0u>::install(runtime);
        Kaido3Trace<0x14E340u>::install(runtime);
        Kaido3Trace<0x14E6F0u>::install(runtime);
        Kaido3Trace<0x14E9E0u>::install(runtime);
        g_kaido3OrigWaitIdle = runtime.lookupFunction(0x14AAF0u);
        if (g_kaido3OrigWaitIdle)
        {
            runtime.replaceFunction(0x14AAF0u, &kaido3WaitIdle_14aaf0);
        }
        Kaido3Counter<0x10E758u>::install(runtime);
        Kaido3Counter<0x1A4600u>::install(runtime);
        Kaido3Counter<0x14E2F0u>::install(runtime);
        Kaido3Counter<0x14E590u>::install(runtime);
        Kaido3Counter<0x14F6C0u>::install(runtime);
        Kaido3Counter<0x14EB70u>::install(runtime);
        Kaido3Counter<0x14F690u>::install(runtime);
        // Stage 2: the reader's drain loop polls 0x10E888; bind the MPEG-aware query.
        runtime.replaceFunction(0x10E888u, &ps2_stubs::kaido3MpegDrainQuery);
        Kaido3Counter<0x1A12E0u>::install(runtime);
        Kaido3Counter<0x1A38F0u>::install(runtime);
        Kaido3Counter<0x1A34F0u>::install(runtime);
        Kaido3Counter<0x112950u>::install(runtime);
        Kaido3Counter<0x124C98u>::install(runtime);
        Kaido3SemaTrace<0x113BA0u>::install(runtime);
        Kaido3SemaTrace<0x113BC0u>::install(runtime);
        Kaido3SemaTrace<0x113BD0u>::install(runtime);
        Kaido3SemaTrace<0x113BE0u>::install(runtime);
        Kaido3RetTrace<0x1437D0u>::install(runtime);
        g_kaido3OrigSyncLoad = runtime.lookupFunction(0x14AD90u);
        if (g_kaido3OrigSyncLoad)
        {
            runtime.replaceFunction(0x14AD90u, &kaido3SyncLoad_14ad90);
        }
        Kaido3RetTrace<0x14B0B0u>::install(runtime);
        g_kaido3OrigFileSearch = runtime.lookupFunction(0x14AEF0u);
        if (g_kaido3OrigFileSearch)
        {
            runtime.replaceFunction(0x14AEF0u, &kaido3FileSearch_14aef0);
        }
        g_kaido3OrigStreamStart = runtime.lookupFunction(0x149B90u);
        if (g_kaido3OrigStreamStart)
        {
            runtime.replaceFunction(0x149B90u, &kaido3StreamStart_149b90);
        }
        g_kaido3OrigDequeue = runtime.lookupFunction(0x14A820u);
        if (g_kaido3OrigDequeue)
        {
            runtime.replaceFunction(0x14A820u, &kaido3Dequeue_14a820);
        }
        g_kaido3OrigVsync = runtime.lookupFunction(0x152820u);
        if (g_kaido3OrigVsync)
        {
            runtime.replaceFunction(0x152820u, &kaido3Vsync_152820);
        }
        g_kaido3OrigEnqueue = runtime.lookupFunction(0x14AC10u);
        std::cerr << "[KAIDO-OVR] orig enqueue=" << (void *)g_kaido3OrigEnqueue << std::endl;
        if (g_kaido3OrigEnqueue)
        {
            runtime.replaceFunction(0x14AC10u, &kaido3Enqueue_14ac10);
        }
        runtime.replaceFunction(0x1243D0u, &kaido3CdRead_1243d0);
        runtime.replaceFunction(0x14A01Cu, &kaido3CdThreadResume_14a01c);
        runtime.replaceFunction(0x14A020u, &kaido3CdThreadLoop_14a020);
    }
}

PS2_REGISTER_GAME_OVERRIDE("kaido3 CD thread resume", "kaido3.elf", 0u, 0u, &applyKaido3Overrides)
// The same ELF under its original disc name (SYSTEM.CNF BOOT2), as config/kaido3.toml uses.
PS2_REGISTER_GAME_OVERRIDE("kaido3 CD thread resume (disc name)", "SLPM_660.22", 0u, 0u, &applyKaido3Overrides)
