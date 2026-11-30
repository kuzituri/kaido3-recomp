#include "iop_libsd.h"

#include "../core/iop_cpu.h"
#include "../core/iop_memory.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ps2x::iop::detail
{
    namespace
    {

        // libsd export ordinals.
        constexpr uint16_t kInit = 4u;
        constexpr uint16_t kSetParam = 5u;
        constexpr uint16_t kGetParam = 6u;
        constexpr uint16_t kSetSwitch = 7u;
        constexpr uint16_t kGetSwitch = 8u;
        constexpr uint16_t kSetAddr = 9u;
        constexpr uint16_t kGetAddr = 10u;
        constexpr uint16_t kSetCoreAttr = 11u;
        constexpr uint16_t kGetCoreAttr = 12u;
        constexpr uint16_t kNote2Pitch = 13u;
        constexpr uint16_t kPitch2Note = 14u;
        constexpr uint16_t kProcBatch = 15u;
        constexpr uint16_t kProcBatchEx = 16u;
        constexpr uint16_t kVoiceTrans = 17u;
        constexpr uint16_t kBlockTrans = 18u;
        constexpr uint16_t kVoiceTransStatus = 19u;
        constexpr uint16_t kBlockTransStatus = 20u;
        constexpr uint16_t kSetTransCallback = 21u;
        constexpr uint16_t kSetIrqCallback = 22u;
        constexpr uint16_t kSetEffectAttr = 23u;
        constexpr uint16_t kGetEffectAttr = 24u;
        constexpr uint16_t kClearEffectWorkArea = 25u;
        constexpr uint16_t kSetTransIntrHandler = 26u;
        constexpr uint16_t kSetSpu2IntrHandler = 27u;
        constexpr uint16_t kGetTransIntrHandlerArgument = 28u;
        constexpr uint16_t kGetSpu2IntrHandlerArgument = 29u;
        constexpr uint16_t kStopTrans = 30u;
        constexpr uint16_t kCleanEffectWorkArea = 31u;
        constexpr uint16_t kSetEffectMode = 32u;
        constexpr uint16_t kSetEffectModeParams = 33u;

        // sceSdBatch function codes.
        constexpr uint16_t kBatchSetParam = 0x01u;
        constexpr uint16_t kBatchSetSwitch = 0x02u;
        constexpr uint16_t kBatchSetAddr = 0x03u;
        constexpr uint16_t kBatchSetCore = 0x04u;
        constexpr uint16_t kBatchWriteIop = 0x05u;
        constexpr uint16_t kBatchWriteEe = 0x06u;
        constexpr uint16_t kBatchEeReturn = 0x07u;
        constexpr uint16_t kBatchGetParam = 0x10u;
        constexpr uint16_t kBatchGetParamAlt = 0x11u;
        constexpr uint16_t kBatchGetSwitch = 0x12u;
        constexpr uint16_t kBatchGetAddr = 0x13u;
        constexpr uint16_t kBatchGetCore = 0x14u;

        constexpr uint32_t kTransModeMask = 3u;
        constexpr uint32_t kTransWrite = 0u;
        constexpr uint32_t kTransRead = 1u;
        constexpr uint32_t kTransStop = 2u;
        constexpr uint32_t kTransWriteFrom = 3u;
        constexpr uint32_t kBlockLoop = 0x10u;

        bool isVoiceEntryFunction(uint16_t function)
        {
            return function == kBatchSetParam || function == kBatchSetAddr ||
                   function == kBatchGetParam || function == kBatchGetParamAlt || function == kBatchGetAddr;
        }
    }

    IopLibSd::IopLibSd(IopMemory &memory)
        : m_memory(memory), m_spu(memory.ram().data(), IopMemory::RamSize)
    {
    }

    void IopLibSd::reset()
    {
        m_spu.reset();
        m_transHandlers = {};
        m_spu2Handler = {};
    }

    uint32_t IopLibSd::applyBatchEntry(uint16_t function, uint16_t entry, uint32_t value)
    {
        switch (function)
        {
        case kBatchSetParam:
            m_spu.setParam(entry, static_cast<uint16_t>(value));
            return 0u;
        case kBatchSetSwitch:
            m_spu.setSwitch(entry, value);
            return 0u;
        case kBatchSetAddr:
            m_spu.setAddr(entry, value);
            return 0u;
        case kBatchSetCore:
            m_spu.setCoreAttr(entry, static_cast<uint16_t>(value));
            return 0u;
        case kBatchWriteIop:
            m_memory.write32(value, entry);
            return 0u;
        case kBatchWriteEe:
        case kBatchEeReturn:
            return 0u;
        case kBatchGetParam:
        case kBatchGetParamAlt:
            return m_spu.getParam(entry);
        case kBatchGetSwitch:
            return m_spu.getSwitch(entry);
        case kBatchGetAddr:
            return m_spu.getAddr(entry);
        case kBatchGetCore:
            return m_spu.getCoreAttr(entry);
        default:
            return 0u;
        }
    }

    uint32_t IopLibSd::procBatch(uint32_t batch, uint32_t returns, uint32_t count, uint32_t voiceMask, bool extended)
    {
        uint32_t written = 0u;
        for (uint32_t i = 0; i < std::min<uint32_t>(count, 4096u); ++i)
        {
            const uint32_t record = batch + i * 8u;
            const uint16_t function = m_memory.read16(record);
            const uint16_t entry = m_memory.read16(record + 2u);
            const uint32_t value = m_memory.read32(record + 4u);
            if (extended && isVoiceEntryFunction(function))
            {
                for (uint32_t voice = 0; voice < NativeSpu::kVoicesPerCore; ++voice)
                {
                    if ((voiceMask & (1u << voice)) == 0u)
                        continue;
                    const uint16_t voiceEntry = static_cast<uint16_t>((entry & 0xFFC1u) | (voice << 1u));
                    const uint32_t result = applyBatchEntry(function, voiceEntry, value);
                    if (returns)
                        m_memory.write32(returns + written * 4u, result);
                    ++written;
                }
                continue;
            }
            const uint32_t result = applyBatchEntry(function, entry, value);
            if (returns)
                m_memory.write32(returns + written * 4u, result);
            ++written;
        }
        return written;
    }

    bool IopLibSd::dispatchImport(uint16_t ordinal, IopCpuState &cpu)
    {
        const uint32_t a0 = cpu.gpr[4];
        const uint32_t a1 = cpu.gpr[5];
        const uint32_t a2 = cpu.gpr[6];
        const uint32_t a3 = cpu.gpr[7];
        auto setV0 = [&](uint32_t value)
        { cpu.gpr[2] = value; };

        switch (ordinal)
        {
        case kInit:
            m_spu.reset();
            setV0(0u);
            return true;
        case kSetParam:
            m_spu.setParam(a0 & 0xFFFFu, static_cast<uint16_t>(a1));
            setV0(0u);
            return true;
        case kGetParam:
            setV0(m_spu.getParam(a0 & 0xFFFFu));
            return true;
        case kSetSwitch:
            m_spu.setSwitch(a0 & 0xFFFFu, a1);
            setV0(0u);
            return true;
        case kGetSwitch:
            setV0(m_spu.getSwitch(a0 & 0xFFFFu));
            return true;
        case kSetAddr:
            m_spu.setAddr(a0 & 0xFFFFu, a1);
            setV0(0u);
            return true;
        case kGetAddr:
            setV0(m_spu.getAddr(a0 & 0xFFFFu));
            return true;
        case kSetCoreAttr:
            m_spu.setCoreAttr(a0 & 0xFFFFu, static_cast<uint16_t>(a1));
            setV0(0u);
            return true;
        case kGetCoreAttr:
            setV0(m_spu.getCoreAttr(a0 & 0xFFFFu));
            return true;
        case kNote2Pitch:
        {
            // sceSdNote2Pitch(center_note, center_fine, note, fine): 0x1000 == 48 kHz
            // at center_note; fine values are 1/128 semitone.
            const int32_t centerNote = static_cast<int32_t>(a0 & 0xFFFFu);
            const int32_t centerFine = static_cast<int32_t>(a1 & 0xFFFFu);
            const int32_t note = static_cast<int32_t>(a2 & 0xFFFFu);
            const int32_t fine = static_cast<int16_t>(a3 & 0xFFFFu);
            const double semitones = static_cast<double>(note - centerNote) +
                                     static_cast<double>(fine + centerFine) / 128.0;
            const double pitch = 4096.0 * std::pow(2.0, semitones / 12.0);
            setV0(static_cast<uint32_t>(std::clamp(pitch + 0.5, 0.0, 65535.0)));
            return true;
        }
        case kPitch2Note:
        {
            const int32_t centerNote = static_cast<int32_t>(a0 & 0xFFFFu);
            const int32_t centerFine = static_cast<int32_t>(a1 & 0xFFFFu);
            const double pitch = std::max(1.0, static_cast<double>(a2 & 0xFFFFu));
            const double total = 12.0 * std::log2(pitch / 4096.0) - static_cast<double>(centerFine) / 128.0;
            const int32_t fine128 = static_cast<int32_t>(std::lround(total * 128.0));
            const int32_t note = centerNote + static_cast<int32_t>(std::floor(fine128 / 128.0));
            const int32_t fine = fine128 - static_cast<int32_t>(std::floor(fine128 / 128.0)) * 128;
            setV0(static_cast<uint32_t>(((note & 0xFF) << 8) | (fine & 0x7F)));
            return true;
        }
        case kProcBatch:
            setV0(procBatch(a0, a1, a2, 0u, false));
            return true;
        case kProcBatchEx:
            setV0(procBatch(a0, a1, a2, a3, true));
            return true;
        case kVoiceTrans:
        {
            // sceSdVoiceTrans(chan, mode, iopaddr, spuaddr, size)
            const uint32_t channel = a0 & 1u;
            const uint32_t size = m_memory.read32(cpu.gpr[29] + 16u);
            const uint32_t iopAddress = IopMemory::physicalAddress(a2);
            if ((a1 & kTransModeMask) == kTransRead)
            {
                std::vector<uint8_t> buffer(std::min<uint32_t>(size, NativeSpu::kSpuRamSize));
                m_spu.readSpuRam(a3, buffer.data(), static_cast<uint32_t>(buffer.size()));
                (void)m_memory.writeRam(iopAddress, buffer.data(), buffer.size());
            }
            else if (iopAddress < IopMemory::RamSize)
            {
                const uint32_t copy = std::min<uint32_t>(size, IopMemory::RamSize - iopAddress);
                m_spu.writeSpuRam(channel, a3, m_memory.ram().data() + iopAddress, copy);
            }
            m_spu.pushEvent(NativeSpu::Event::Kind::TransferDone, channel);
            setV0(size);
            return true;
        }
        case kBlockTrans:
        {
            // sceSdBlockTrans(chan, mode, iopaddr, size[, startaddr])
            const uint32_t channel = a0 & 1u;
            const uint32_t direction = a1 & kTransModeMask;
            if (direction == kTransStop)
            {
                m_spu.stopBlock(channel);
                setV0(0u);
                return true;
            }
            uint32_t startOffset = 0u;
            if (direction == kTransWriteFrom)
            {
                const uint32_t start = m_memory.read32(cpu.gpr[29] + 16u);
                startOffset = start >= a2 ? start - a2 : 0u;
            }
            if (direction == kTransWrite || direction == kTransWriteFrom)
                m_spu.startBlock(channel, IopMemory::physicalAddress(a2), a3, (a1 & kBlockLoop) != 0u, startOffset);
            setV0(0u);
            return true;
        }
        case kVoiceTransStatus:
            setV0(1u);
            return true;
        case kBlockTransStatus:
            setV0(m_spu.blockStatus(a0 & 1u));
            return true;
        case kSetTransCallback:
        case kSetIrqCallback:
            setV0(0u);
            return true;
        case kSetEffectAttr:
        case kClearEffectWorkArea:
        case kCleanEffectWorkArea:
        case kSetEffectMode:
        case kSetEffectModeParams:
        case kStopTrans:
            setV0(0u);
            return true;
        case kGetEffectAttr:
            if (a1)
                (void)m_memory.zeroRam(IopMemory::physicalAddress(a1), 20u);
            setV0(0u);
            return true;
        case kSetTransIntrHandler:
        {
            Handler &handler = m_transHandlers[a0 & 1u];
            const uint32_t previous = handler.function;
            handler = Handler{a1, a2, cpu.gpr[28]};
            setV0(previous);
            return true;
        }
        case kSetSpu2IntrHandler:
        {
            const uint32_t previous = m_spu2Handler.function;
            m_spu2Handler = Handler{a0, a1, cpu.gpr[28]};
            setV0(previous);
            return true;
        }
        case kGetTransIntrHandlerArgument:
            setV0(m_transHandlers[a0 & 1u].argument);
            return true;
        case kGetSpu2IntrHandlerArgument:
            setV0(m_spu2Handler.argument);
            return true;
        default:
            return false;
        }
    }

    std::vector<IopLibSd::PendingCallback> IopLibSd::takeCallbacks()
    {
        std::vector<PendingCallback> callbacks;
        for (const NativeSpu::Event &event : m_spu.takeEvents())
        {
            if (event.kind == NativeSpu::Event::Kind::TransferDone)
            {
                const Handler &handler = m_transHandlers[event.core & 1u];
                if (handler.function)
                    callbacks.push_back(PendingCallback{handler.function, handler.gp, event.core, handler.argument});
            }
            else if (m_spu2Handler.function)
            {
                callbacks.push_back(PendingCallback{m_spu2Handler.function, m_spu2Handler.gp, 1u << event.core, m_spu2Handler.argument});
            }
        }
        return callbacks;
    }
}
