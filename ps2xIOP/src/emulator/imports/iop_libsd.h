#pragma once

#include "../audio/native_spu.h"

#include <array>
#include <cstdint>
#include <vector>

namespace ps2x::iop::detail
{
    class IopMemory;
    struct IopCpuState;

    // HLE replacement for Sony's libsd IRX exports. Sound drivers running in the
    // IOP (modhsyn, game drivers, ...) keep executing as guest code; only their
    // calls into libsd are serviced natively and rendered by NativeSpu.
    class IopLibSd
    {
    public:
        struct PendingCallback
        {
            uint32_t function = 0u;
            uint32_t gp = 0u;
            uint32_t a0 = 0u;
            uint32_t a1 = 0u;
        };

        explicit IopLibSd(IopMemory &memory);

        void reset();
        [[nodiscard]] bool dispatchImport(uint16_t ordinal, IopCpuState &cpu);
        [[nodiscard]] std::vector<PendingCallback> takeCallbacks();
        [[nodiscard]] NativeSpu &spu() noexcept { return m_spu; }

    private:
        struct Handler
        {
            uint32_t function = 0u;
            uint32_t argument = 0u;
            uint32_t gp = 0u;
        };

        uint32_t procBatch(uint32_t batch, uint32_t returns, uint32_t count, uint32_t voiceMask, bool extended);
        uint32_t applyBatchEntry(uint16_t function, uint16_t entry, uint32_t value);

        IopMemory &m_memory;
        NativeSpu m_spu;
        std::array<Handler, 2> m_transHandlers{};
        Handler m_spu2Handler{};
    };
}
