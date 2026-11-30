// Diagnostic host sampling profiler (Windows only).
// Enabled with env PS2X_PROFILE_SECONDS=<n> (optional PS2X_PROFILE_DELAY=<s>, default 20).
// Periodically suspends every other thread of the process, captures a short
// stack, and prints the hottest leaf / caller functions to stderr.
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#include <map>
#include <thread>
#include <unordered_map>

namespace
{
    std::string profilerSymbolName(DWORD64 addr)
    {
        char buf[sizeof(SYMBOL_INFO) + 256] = {};
        auto *sym = reinterpret_cast<SYMBOL_INFO *>(buf);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 disp = 0;
        if (SymFromAddr(GetCurrentProcess(), addr, &disp, sym))
            return sym->Name;
        char tmp[32];
        std::snprintf(tmp, sizeof(tmp), "0x%llx", static_cast<unsigned long long>(addr));
        return tmp;
    }

    void runHostSamplingProfiler(unsigned delaySeconds, unsigned seconds)
    {
        std::this_thread::sleep_for(std::chrono::seconds(delaySeconds));
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
        SymInitialize(GetCurrentProcess(), nullptr, TRUE);

        const DWORD self = GetCurrentThreadId();
        const DWORD pid = GetCurrentProcessId();
        std::vector<std::pair<DWORD, HANDLE>> threads;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 te{};
        te.dwSize = sizeof(te);
        if (Thread32First(snap, &te))
        {
            do
            {
                if (te.th32OwnerProcessID == pid && te.th32ThreadID != self)
                {
                    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
                    if (h)
                        threads.emplace_back(te.th32ThreadID, h);
                }
            } while (Thread32Next(snap, &te));
        }
        CloseHandle(snap);

        // per-thread: leaf address counts and caller-chain (depth<=6) function counts
        std::unordered_map<DWORD, std::unordered_map<DWORD64, uint32_t>> leaf;
        std::unordered_map<DWORD, std::unordered_map<DWORD64, uint32_t>> inclusive;
        std::unordered_map<DWORD, uint32_t> totals;

        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
        while (std::chrono::steady_clock::now() < end)
        {
            for (auto &[tid, h] : threads)
            {
                if (SuspendThread(h) == static_cast<DWORD>(-1))
                    continue;
                // No heap allocation while the target is suspended (it may hold the heap lock).
                DWORD64 frames[12] = {};
                int frameCount = 0;
                CONTEXT c{};
                c.ContextFlags = CONTEXT_FULL;
                if (GetThreadContext(h, &c))
                {
                    for (int depth = 0; depth < 12 && c.Rip; ++depth)
                    {
                        DWORD64 imageBase = 0;
                        auto *fe = RtlLookupFunctionEntry(c.Rip, &imageBase, nullptr);
                        frames[frameCount++] = fe ? imageBase + fe->BeginAddress : c.Rip;
                        if (!fe)
                            break;
                        void *handlerData = nullptr;
                        DWORD64 establisher = 0;
                        RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, c.Rip, fe, &c, &handlerData, &establisher, nullptr);
                    }
                }
                ResumeThread(h);
                if (frameCount > 0)
                {
                    ++totals[tid];
                    ++leaf[tid][frames[0]];
                    for (int i = 0; i < frameCount; ++i)
                    {
                        bool dup = false;
                        for (int j = 0; j < i; ++j)
                            dup = dup || frames[j] == frames[i];
                        if (!dup)
                            ++inclusive[tid][frames[i]];
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::microseconds(500));
        }

        for (auto &[tid, total] : totals)
        {
            if (total < 200u)
                continue;
            auto dump = [&](const char *label, std::unordered_map<DWORD64, uint32_t> &m, size_t n)
            {
                std::vector<std::pair<uint32_t, DWORD64>> v;
                for (auto &[a, cnt] : m)
                    v.emplace_back(cnt, a);
                std::sort(v.rbegin(), v.rend());
                std::fprintf(stderr, "[PROFILE] thread %lu %s (samples=%u)\n", static_cast<unsigned long>(tid), label, total);
                for (size_t i = 0; i < v.size() && i < n; ++i)
                    std::fprintf(stderr, "[PROFILE]   %5.1f%%  %s\n", 100.0 * v[i].first / total, profilerSymbolName(v[i].second).c_str());
            };
            dump("self", leaf[tid], 25);
            dump("inclusive", inclusive[tid], 35);
        }
        std::fflush(stderr);
        for (auto &[tid, h] : threads)
            CloseHandle(h);
    }

    void maybeStartHostSamplingProfiler()
    {
        const char *secs = std::getenv("PS2X_PROFILE_SECONDS");
        if (!secs)
            return;
        const unsigned seconds = static_cast<unsigned>(std::max(1, std::atoi(secs)));
        const char *delay = std::getenv("PS2X_PROFILE_DELAY");
        const unsigned delaySeconds = delay ? static_cast<unsigned>(std::max(0, std::atoi(delay))) : 20u;
        std::thread(runHostSamplingProfiler, delaySeconds, seconds).detach();
    }
}
#else
namespace
{
    void maybeStartHostSamplingProfiler() {}
}
#endif
