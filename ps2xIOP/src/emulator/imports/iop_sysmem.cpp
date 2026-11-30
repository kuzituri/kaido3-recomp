#include "iop_sysmem.h"

#include "../core/iop_cpu.h"
#include "../core/iop_memory.h"
#include "ps2x/iop/iop_host.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace ps2x::iop::detail
{
    IopSysmem::IopSysmem(IopHost &host, IopMemory &memory) noexcept
        : m_host(host), m_memory(memory)
    {
    }

    // Minimal printf formatter for IOP Kprintf: arguments come from a1..a3,
    // then from the caller's stack (sp + 16 onwards), as in the MIPS o32 ABI.
    std::string IopSysmem::formatGuestPrintf(const std::string &format, const IopCpuState &cpu) const
    {
        std::string out;
        uint32_t argIndex = 1u;
        auto nextArg = [&]() -> uint32_t
        {
            const uint32_t index = argIndex++;
            if (index < 4u)
                return cpu.gpr[4u + index];
            return m_memory.read32(cpu.gpr[29] + 16u + (index - 4u) * 4u);
        };
        for (size_t i = 0; i < format.size(); ++i)
        {
            if (format[i] != '%')
            {
                out.push_back(format[i]);
                continue;
            }
            std::string spec = "%";
            size_t j = i + 1u;
            while (j < format.size() && std::strchr("-+ #0123456789.lh", format[j]) != nullptr)
            {
                if (format[j] != 'l' && format[j] != 'h')
                    spec.push_back(format[j]);
                ++j;
            }
            if (j >= format.size())
                break;
            const char conv = format[j];
            char buffer[256];
            buffer[0] = 0;
            switch (conv)
            {
            case '%':
                out.push_back('%');
                break;
            case 'd':
            case 'i':
                std::snprintf(buffer, sizeof(buffer), (spec + "d").c_str(), static_cast<int32_t>(nextArg()));
                break;
            case 'u':
            case 'x':
            case 'X':
            case 'o':
                std::snprintf(buffer, sizeof(buffer), (spec + conv).c_str(), nextArg());
                break;
            case 'p':
                std::snprintf(buffer, sizeof(buffer), "0x%08x", nextArg());
                break;
            case 'c':
                buffer[0] = static_cast<char>(nextArg());
                buffer[1] = 0;
                break;
            case 's':
                std::snprintf(buffer, sizeof(buffer), (spec + "s").c_str(), m_memory.readString(nextArg(), 200u).c_str());
                break;
            default:
                out.append(format, i, j - i + 1u);
                break;
            }
            out += buffer;
            i = j;
        }
        return out;
    }

    bool IopSysmem::dispatchImport(uint16_t ordinal, IopCpuState &cpu)
    {
        const uint32_t a0 = cpu.gpr[4];
        const uint32_t a1 = cpu.gpr[5];
        const uint32_t a2 = cpu.gpr[6];
        const auto setV0 = [&](uint32_t value)
        {
            cpu.gpr[2] = value;
        };

        switch (ordinal)
        {
        case 4: // AllocSysMemory
        {
            const uint32_t address = a0 == 2u
                                         ? m_memory.allocate(a1, 16u, a2)
                                         : m_memory.allocate(a1, 16u);
            setV0(address);
            return true;
        }
        case 5: // FreeSysMemory
            setV0(m_memory.freeAllocation(a0) ? 0u : 0xFFFFFFFFu);
            return true;
        case 6: // QueryMemSize
            setV0(IopMemory::RamSize);
            return true;
        case 7: // QueryMaxFreeMemSize
        case 8: // QueryTotalFreeMemSize
            setV0(m_memory.maxFreeMemory());
            return true;
        case 9: // QueryBlockTopAddress
            if (const auto block = m_memory.allocationContaining(a0))
                setV0(block->address);
            else
                setV0(0u);
            return true;
        case 10: // QueryBlockSize
            if (const auto block = m_memory.allocationContaining(a0))
                setV0(block->size);
            else
                setV0(0xFFFFFFFFu);
            return true;
        case 14: // Kprintf
        {
            const std::string format = m_memory.readString(a0, 512u);
            const std::string text = formatGuestPrintf(format, cpu);
            m_host.log(LogLevel::Info, std::string("[IOP Kprintf] ") + text);
            setV0(static_cast<uint32_t>(text.size()));
            return true;
        }
        case 15:
            setV0(0u);
            return true;
        default:
            return false;
        }
    }
}
