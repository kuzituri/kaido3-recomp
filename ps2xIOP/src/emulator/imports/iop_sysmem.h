#pragma once

#include <string>

#include <cstdint>

namespace ps2x::iop
{
    class IopHost;
}

namespace ps2x::iop::detail
{
    struct IopCpuState;
    class IopMemory;

    class IopSysmem
    {
    public:
        IopSysmem(IopHost &host, IopMemory &memory) noexcept;

        [[nodiscard]] bool dispatchImport(uint16_t ordinal, IopCpuState &cpu);

    private:
        [[nodiscard]] std::string formatGuestPrintf(const std::string &format, const IopCpuState &cpu) const;

    private:
        IopHost &m_host;
        IopMemory &m_memory;
    };
}
