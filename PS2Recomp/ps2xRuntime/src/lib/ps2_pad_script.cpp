#include "runtime/ps2_pad_script.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace
{
    // Same bit layout as the PS2 pad status words (ps2_pad.cpp / Pad.cpp).
    constexpr uint16_t kSelect = 0x0001u;
    constexpr uint16_t kStart = 0x0008u;
    constexpr uint16_t kUp = 0x0010u;
    constexpr uint16_t kRight = 0x0020u;
    constexpr uint16_t kDown = 0x0040u;
    constexpr uint16_t kLeft = 0x0080u;
    constexpr uint16_t kL2 = 0x0100u;
    constexpr uint16_t kR2 = 0x0200u;
    constexpr uint16_t kL1 = 0x0400u;
    constexpr uint16_t kR1 = 0x0800u;
    constexpr uint16_t kTriangle = 0x1000u;
    constexpr uint16_t kCircle = 0x2000u;
    constexpr uint16_t kCross = 0x4000u;
    constexpr uint16_t kSquare = 0x8000u;

    struct ScriptEntry
    {
        double startSec = 0.0;
        uint16_t mask = 0u;
        double holdSec = 0.0;
        double repeatSec = 0.0; // 0 = single press
        uint32_t count = 1u;    // number of presses (ignored when repeatSec == 0)
        int64_t lastReportedOccurrence = -1;
    };

    struct ScriptState
    {
        bool parsed = false;
        std::vector<ScriptEntry> entries;
        std::chrono::steady_clock::time_point origin;
        // PS2X_INPUT_SCRIPT_VSYNC=1: times count emulated seconds (vsync ticks / 60).
        bool vsyncTime = false;
        const std::atomic<uint64_t> *vsyncTick = nullptr;
        // Analysis trace (PS2X_TRACE_FRAME_VSYNC=1): last mask printed by pressedMask().
        uint16_t tracedMask = 0u;
        bool tracedValid = false;
        std::mutex mutex;
    };

    ScriptState &state()
    {
        static ScriptState s;
        return s;
    }

    bool parseButton(const std::string &name, uint16_t &mask)
    {
        static const struct
        {
            const char *name;
            uint16_t mask;
        } kTable[] = {
            {"start", kStart}, {"cross", kCross}, {"circle", kCircle}, {"square", kSquare},
            {"triangle", kTriangle}, {"up", kUp}, {"down", kDown}, {"left", kLeft},
            {"right", kRight}, {"select", kSelect}, {"l1", kL1}, {"r1", kR1},
            {"l2", kL2}, {"r2", kR2},
        };
        for (const auto &entry : kTable)
        {
            if (name == entry.name)
            {
                mask = entry.mask;
                return true;
            }
        }
        return false;
    }

    std::vector<std::string> split(const std::string &text, char sep)
    {
        std::vector<std::string> out;
        std::string current;
        for (char c : text)
        {
            if (c == sep)
            {
                out.push_back(current);
                current.clear();
            }
            else
            {
                current.push_back(c);
            }
        }
        out.push_back(current);
        return out;
    }

    void parseScript(ScriptState &s)
    {
        s.parsed = true;
        s.origin = std::chrono::steady_clock::now();
        const char *vsync = std::getenv("PS2X_INPUT_SCRIPT_VSYNC");
        s.vsyncTime = vsync && std::strcmp(vsync, "1") == 0;
        const char *env = std::getenv("PS2X_INPUT_SCRIPT");
        if (!env || !*env)
            return;

        for (const std::string &item : split(env, ','))
        {
            if (item.empty())
                continue;
            const std::vector<std::string> f = split(item, ':');
            ScriptEntry e;
            uint16_t mask = 0u;
            bool ok = f.size() >= 3 && f.size() <= 5 && parseButton(f[1], mask);
            if (ok)
            {
                e.mask = mask;
                e.startSec = std::atof(f[0].c_str());
                e.holdSec = std::atof(f[2].c_str()) / 1000.0;
                if (f.size() >= 4)
                    e.repeatSec = std::atof(f[3].c_str());
                if (f.size() == 5)
                    e.count = static_cast<uint32_t>(std::max(1, std::atoi(f[4].c_str())));
                ok = e.holdSec > 0.0 && e.startSec >= 0.0 && e.repeatSec >= 0.0;
            }
            if (!ok)
            {
                std::fprintf(stderr, "[pad-script] ignoring bad entry '%s'\n", item.c_str());
                continue;
            }
            std::fprintf(stderr, "[pad-script] entry start=%.2fs button_mask=0x%04x hold=%.3fs repeat=%.2fs count=%u\n",
                         e.startSec, e.mask, e.holdSec, e.repeatSec, e.count);
            s.entries.push_back(e);
        }
    }
}

namespace ps2_pad_script
{
    void setVsyncCounter(const std::atomic<uint64_t> *vsyncTick)
    {
        ScriptState &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.vsyncTick = vsyncTick;
    }

    bool traceFrameVsync()
    {
        static const bool on = []()
        {
            const char *env = std::getenv("PS2X_TRACE_FRAME_VSYNC");
            return env && std::strcmp(env, "1") == 0;
        }();
        return on;
    }

    uint64_t currentVsync()
    {
        ScriptState &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        return s.vsyncTick ? s.vsyncTick->load(std::memory_order_acquire) : 0u;
    }

    uint16_t pressedMask()
    {
        ScriptState &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.parsed)
            parseScript(s);
        if (s.entries.empty())
            return 0u;

        // Vsync time advances only with emulated frames, so input timing does not depend on host speed.
        const double now = s.vsyncTime
                               ? (s.vsyncTick ? static_cast<double>(s.vsyncTick->load(std::memory_order_acquire)) / 60.0 : 0.0)
                               : std::chrono::duration<double>(std::chrono::steady_clock::now() - s.origin).count();
        uint16_t pressed = 0u;
        for (ScriptEntry &e : s.entries)
        {
            if (now < e.startSec)
                continue;
            // Index of the most recent press occurrence that started at or before now.
            uint32_t k = 0u;
            if (e.repeatSec > 0.0)
            {
                k = static_cast<uint32_t>((now - e.startSec) / e.repeatSec);
                if (k >= e.count)
                    k = e.count - 1u;
            }
            const double occStart = e.startSec + k * e.repeatSec;
            if (now - occStart < e.holdSec)
            {
                pressed |= e.mask;
                if (e.lastReportedOccurrence != static_cast<int64_t>(k))
                {
                    e.lastReportedOccurrence = static_cast<int64_t>(k);
                    std::fprintf(stderr, "[pad-script] pressed mask=0x%04x at t=%.2fs (occurrence %u)\n",
                                 e.mask, now, k);
                }
            }
        }
        if (traceFrameVsync() && (!s.tracedValid || s.tracedMask != pressed))
        {
            s.tracedValid = true;
            s.tracedMask = pressed;
            std::fprintf(stderr, "[PADSCRIPT] vsync=%llu mask=0x%04x\n",
                         static_cast<unsigned long long>(s.vsyncTick ? s.vsyncTick->load(std::memory_order_acquire) : 0u),
                         static_cast<unsigned>(pressed));
        }
        return pressed;
    }
}
