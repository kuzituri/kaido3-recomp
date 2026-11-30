#include "native_spu.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ps2x::iop::detail
{
    namespace
    {
        // libsd register numbers (entry >> 8).
        constexpr uint32_t kVpVolL = 0x00u;
        constexpr uint32_t kVpVolR = 0x01u;
        constexpr uint32_t kVpPitch = 0x02u;
        constexpr uint32_t kVpAdsr1 = 0x03u;
        constexpr uint32_t kVpAdsr2 = 0x04u;
        constexpr uint32_t kVpEnvx = 0x05u;
        constexpr uint32_t kVpVolXL = 0x06u;
        constexpr uint32_t kVpVolXR = 0x07u;
        constexpr uint32_t kPMmix = 0x08u;
        constexpr uint32_t kPMvolL = 0x09u;
        constexpr uint32_t kPMvolR = 0x0Au;
        constexpr uint32_t kPEvolL = 0x0Bu;
        constexpr uint32_t kPEvolR = 0x0Cu;
        constexpr uint32_t kPAvolL = 0x0Du;
        constexpr uint32_t kPAvolR = 0x0Eu;
        constexpr uint32_t kPBvolL = 0x0Fu;
        constexpr uint32_t kPBvolR = 0x10u;
        constexpr uint32_t kPMvolXL = 0x11u;
        constexpr uint32_t kPMvolXR = 0x12u;
        constexpr uint32_t kSPmon = 0x13u;
        constexpr uint32_t kSNon = 0x14u;
        constexpr uint32_t kSKon = 0x15u;
        constexpr uint32_t kSKoff = 0x16u;
        constexpr uint32_t kSEndx = 0x17u;
        constexpr uint32_t kSVmixL = 0x18u;
        constexpr uint32_t kSVmixEL = 0x19u;
        constexpr uint32_t kSVmixR = 0x1Au;
        constexpr uint32_t kSVmixER = 0x1Bu;
        constexpr uint32_t kAEsa = 0x1Cu;
        constexpr uint32_t kAEea = 0x1Du;
        constexpr uint32_t kATsa = 0x1Eu;
        constexpr uint32_t kAIrqa = 0x1Fu;
        constexpr uint32_t kVaSsa = 0x20u;
        constexpr uint32_t kVaLsax = 0x21u;
        constexpr uint32_t kVaNax = 0x22u;

        constexpr uint32_t kAttrIrqEnable = 2u;
        constexpr uint32_t kAttrMuteEnable = 3u;

        constexpr uint32_t kVoiceMask = 0x00FFFFFFu;

        constexpr std::array<int32_t, 5> kFilterPos{0, 60, 115, 98, 122};
        constexpr std::array<int32_t, 5> kFilterNeg{0, 0, -52, -55, -60};

        uint32_t entryCore(uint32_t entry) { return entry & 1u; }
        uint32_t entryVoice(uint32_t entry) { return ((entry >> 1u) & 0x1Fu) % NativeSpu::kVoicesPerCore; }
        uint32_t entryRegister(uint32_t entry) { return (entry >> 8u) & 0xFFu; }

        int32_t clamp16(int32_t value)
        {
            return std::clamp(value, -0x8000, 0x7FFF);
        }

        // Fixed volumes are 15-bit signed values. Sweep mode is approximated by
        // its end point (full scale when increasing, silence when decreasing).
        int32_t decodeVolume(uint16_t value)
        {
            if ((value & 0x8000u) == 0u)
                return static_cast<int16_t>(static_cast<uint16_t>(value << 1u));
            const bool decrease = (value & 0x2000u) != 0u;
            const bool inverted = (value & 0x1000u) != 0u;
            const int32_t level = decrease ? 0 : 0x7FFF;
            return inverted ? -level : level;
        }

        // EVOL/AVOL/BVOL are plain 16-bit signed volumes (no sweep mode).
        int32_t decodePlainVolume(uint16_t value)
        {
            return static_cast<int16_t>(value);
        }
    }

    NativeSpu::NativeSpu(const uint8_t *iopRam, uint32_t iopRamSize)
        : m_iopRam(iopRam), m_iopRamSize(iopRamSize), m_ram(kSpuRamSize, 0u)
    {
        reset();
    }

    void NativeSpu::reset()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            std::fill(m_ram.begin(), m_ram.end(), uint8_t{0});
            for (Core &core : m_cores)
                core = Core{};
            // Mirrors sceSdInit(): core 0 routes voices and sound-data input,
            // core 1 additionally takes core 0's output as its external input.
            m_cores[0].mmix = 0x0FF0u;
            m_cores[1].mmix = 0x0FFCu;
            for (Core &core : m_cores)
            {
                // sceSdInit leaves every voice routed to the dry and effect mixes;
                // games such as KAIDO only ever clear bits (e.g. VMIXEL/ER for
                // their stream voices) and rely on this default for BGM voices.
                core.vmixL = core.vmixR = 0xFFFFFFu;
                core.vmixEL = core.vmixER = 0xFFFFFFu;
                core.avolL = core.avolR = 0x7FFFu;
                core.bvolL = core.bvolR = 0x7FFFu;
            }
        }
        for (Core &core : m_cores)
            core.streamFrac = 0u;
        m_streamCredit.store(0, std::memory_order_relaxed);
        m_creditAvg = static_cast<double>(kTargetCredit);
        m_step = 65536u;
        std::lock_guard<std::mutex> lock(m_eventMutex);
        m_events.clear();
    }

    void NativeSpu::setParam(uint32_t entry, uint16_t value)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Core &core = m_cores[entryCore(entry)];
        Voice &voice = core.voices[entryVoice(entry)];
        switch (entryRegister(entry))
        {
        case kVpVolL: voice.volL = value; break;
        case kVpVolR: voice.volR = value; break;
        case kVpPitch: voice.pitch = value; break;
        case kVpAdsr1: voice.adsr1 = value; break;
        case kVpAdsr2: voice.adsr2 = value; break;
        case kVpEnvx: voice.envLevel = std::min<int32_t>(value, 0x7FFF); break;
        case kPMmix: core.mmix = value; break;
        case kPMvolL: core.mvolL = value; break;
        case kPMvolR: core.mvolR = value; break;
        case kPEvolL: core.evolL = value; break;
        case kPEvolR: core.evolR = value; break;
        case kPAvolL: core.avolL = value; break;
        case kPAvolR: core.avolR = value; break;
        case kPBvolL: core.bvolL = value; break;
        case kPBvolR: core.bvolR = value; break;
        default: break;
        }
    }

    uint16_t NativeSpu::getParam(uint32_t entry)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Core &core = m_cores[entryCore(entry)];
        const Voice &voice = core.voices[entryVoice(entry)];
        switch (entryRegister(entry))
        {
        case kVpVolL: return voice.volL;
        case kVpVolR: return voice.volR;
        case kVpPitch: return voice.pitch;
        case kVpAdsr1: return voice.adsr1;
        case kVpAdsr2: return voice.adsr2;
        case kVpEnvx: return static_cast<uint16_t>(voice.envLevel);
        case kVpVolXL: return static_cast<uint16_t>(decodeVolume(voice.volL));
        case kVpVolXR: return static_cast<uint16_t>(decodeVolume(voice.volR));
        case kPMmix: return core.mmix;
        case kPMvolL: return core.mvolL;
        case kPMvolR: return core.mvolR;
        case kPEvolL: return core.evolL;
        case kPEvolR: return core.evolR;
        case kPAvolL: return core.avolL;
        case kPAvolR: return core.avolR;
        case kPBvolL: return core.bvolL;
        case kPBvolR: return core.bvolR;
        case kPMvolXL: return static_cast<uint16_t>(decodeVolume(core.mvolL));
        case kPMvolXR: return static_cast<uint16_t>(decodeVolume(core.mvolR));
        default: return 0u;
        }
    }

    void NativeSpu::setSwitch(uint32_t entry, uint32_t value)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const uint32_t coreIndex = entryCore(entry);
        Core &core = m_cores[coreIndex];
        value &= kVoiceMask;
        switch (entryRegister(entry))
        {
        case kSPmon: core.pmon = value; break;
        case kSNon: core.non = value; break;
        case kSKon:
            for (uint32_t v = 0; v < kVoicesPerCore; ++v)
                if (value & (1u << v))
                    keyOn(core, coreIndex, v);
            break;
        case kSKoff:
            for (uint32_t v = 0; v < kVoicesPerCore; ++v)
                if (value & (1u << v))
                    keyOff(core.voices[v]);
            break;
        case kSEndx: core.endx = value; break;
        case kSVmixL: core.vmixL = value; break;
        case kSVmixEL: core.vmixEL = value; break;
        case kSVmixR: core.vmixR = value; break;
        case kSVmixER: core.vmixER = value; break;
        default: break;
        }
    }

    uint32_t NativeSpu::getSwitch(uint32_t entry)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const Core &core = m_cores[entryCore(entry)];
        switch (entryRegister(entry))
        {
        case kSPmon: return core.pmon;
        case kSNon: return core.non;
        case kSEndx: return core.endx;
        case kSVmixL: return core.vmixL;
        case kSVmixEL: return core.vmixEL;
        case kSVmixR: return core.vmixR;
        case kSVmixER: return core.vmixER;
        default: return 0u;
        }
    }

    void NativeSpu::setAddr(uint32_t entry, uint32_t value)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Core &core = m_cores[entryCore(entry)];
        Voice &voice = core.voices[entryVoice(entry)];
        value &= kSpuRamSize - 1u;
        switch (entryRegister(entry))
        {
        case kAEsa: core.esa = value; break;
        case kAEea: core.eea = value; break;
        case kATsa: core.tsa = value; break;
        case kAIrqa: core.irqa = value; break;
        case kVaSsa: voice.ssa = value & ~15u; break;
        case kVaLsax:
            voice.lsa = value & ~15u;
            voice.lsaFromGame = true;
            voice.lsaWrittenSinceKeyOn = true;
            break;
        case kVaNax: voice.nax = value & ~15u; break;
        default: break;
        }
    }

    uint32_t NativeSpu::getAddr(uint32_t entry)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const Core &core = m_cores[entryCore(entry)];
        const Voice &voice = core.voices[entryVoice(entry)];
        switch (entryRegister(entry))
        {
        case kAEsa: return core.esa;
        case kAEea: return core.eea;
        case kATsa: return core.tsa;
        case kAIrqa: return core.irqa;
        case kVaSsa: return voice.ssa;
        case kVaLsax: return voice.lsa;
        case kVaNax: return voice.nax;
        default: return 0u;
        }
    }

    void NativeSpu::setCoreAttr(uint32_t entry, uint16_t value)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const uint32_t attribute = (entry >> 1u) & 7u;
        if (attribute < m_cores[0].attributes.size())
            m_cores[entryCore(entry)].attributes[attribute] = value;
    }

    uint16_t NativeSpu::getCoreAttr(uint32_t entry)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const uint32_t attribute = (entry >> 1u) & 7u;
        if (attribute < m_cores[0].attributes.size())
            return m_cores[entryCore(entry)].attributes[attribute];
        return 0u;
    }

    void NativeSpu::writeSpuRam(uint32_t core, uint32_t spuAddress, const uint8_t *source, uint32_t size)
    {
        (void)core;
        if (!source)
            return;
        std::lock_guard<std::mutex> lock(m_mutex);
        spuAddress &= kSpuRamSize - 1u;
        size = std::min(size, kSpuRamSize - spuAddress);
        std::memcpy(m_ram.data() + spuAddress, source, size);
        checkIrq(spuAddress, size);
    }

    void NativeSpu::readSpuRam(uint32_t spuAddress, uint8_t *destination, uint32_t size)
    {
        if (!destination)
            return;
        std::lock_guard<std::mutex> lock(m_mutex);
        spuAddress &= kSpuRamSize - 1u;
        size = std::min(size, kSpuRamSize - spuAddress);
        std::memcpy(destination, m_ram.data() + spuAddress, size);
    }

    void NativeSpu::startBlock(uint32_t coreIndex, uint32_t iopAddress, uint32_t size, bool loop, uint32_t startOffset)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Core &core = m_cores[coreIndex & 1u];
        core.blockIop = iopAddress & 0x1FFFFFu;
        core.blockSize = size & ~0x3FFu;
        core.blockLoop = loop;
        core.blockPos = std::min(startOffset & ~0x3FFu, core.blockSize);
        core.blockActive = core.blockSize != 0u && core.blockPos < core.blockSize;
        core.chunkHash.assign(core.blockSize / 0x400u, 0u);
        core.chunkEntryPending = core.blockActive;
        core.stalled = false;
        core.creditWait = false;
        core.streamFrac = 0u;
        m_creditAvg = static_cast<double>(kTargetCredit);
    }

    void NativeSpu::stopBlock(uint32_t coreIndex)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Core &core = m_cores[coreIndex & 1u];
        core.blockActive = false;
        core.chunkEntryPending = false;
        core.stalled = false;
        core.creditWait = false;
        core.streamFrac = 0u;
        std::fill(core.chunkHash.begin(), core.chunkHash.end(), uint64_t{0});
    }

    uint32_t NativeSpu::blockStatus(uint32_t coreIndex)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const Core &core = m_cores[coreIndex & 1u];
        if (core.blockSize == 0u)
            return 0u;
        const uint32_t chunk = core.blockPos & ~0x3FFu;
        const uint32_t half = (core.blockLoop && chunk >= core.blockSize / 2u) ? 1u : 0u;
        return (half << 24u) | ((core.blockIop + chunk) & 0x00FFFFFFu);
    }

    std::vector<NativeSpu::Event> NativeSpu::takeEvents()
    {
        std::lock_guard<std::mutex> lock(m_eventMutex);
        std::vector<Event> events;
        events.swap(m_events);
        return events;
    }

    void NativeSpu::pushEvent(Event::Kind kind, uint32_t core)
    {
        std::lock_guard<std::mutex> lock(m_eventMutex);
        if (m_events.size() < 256u)
            m_events.push_back(Event{kind, core});
    }

    void NativeSpu::checkIrq(uint32_t address, uint32_t size)
    {
        for (uint32_t c = 0; c < m_cores.size(); ++c)
        {
            const Core &core = m_cores[c];
            if (core.attributes[kAttrIrqEnable] == 0u)
                continue;
            if (core.irqa >= address && core.irqa < address + size)
                pushEvent(Event::Kind::Irq, c);
        }
    }

    void NativeSpu::keyOn(Core &core, uint32_t coreIndex, uint32_t voiceIndex)
    {
        Voice &voice = core.voices[voiceIndex];
        voice.nax = voice.ssa;
        voice.lsaFromGame = voice.lsaWrittenSinceKeyOn;
        voice.lsaWrittenSinceKeyOn = false;
        voice.phase = EnvPhase::Attack;
        voice.envLevel = 0;
        voice.envCounter = 0u;
        voice.counter = 0u;
        voice.hist1 = voice.hist2 = 0;
        voice.previousSample = voice.currentSample = 0;
        core.endx &= ~(1u << voiceIndex);
        loadBlock(core, coreIndex, voice);
    }

    void NativeSpu::keyOff(Voice &voice)
    {
        if (voice.phase != EnvPhase::Off)
        {
            voice.phase = EnvPhase::Release;
            voice.envCounter = 0u;
        }
    }

    void NativeSpu::loadBlock(Core &core, uint32_t coreIndex, Voice &voice)
    {
        (void)core;
        (void)coreIndex;
        const uint32_t address = voice.nax & (kSpuRamSize - 1u) & ~15u;
        voice.blockAddress = address;
        const uint8_t header = m_ram[address];
        voice.blockFlags = m_ram[address + 1u];
        if ((voice.blockFlags & 4u) != 0u && !voice.lsaFromGame)
            voice.lsa = address;
        checkIrq(address, 16u);

        uint32_t shift = header & 0x0Fu;
        if (shift > 12u)
            shift = 9u;
        const uint32_t filter = std::min<uint32_t>((header >> 4u) & 7u, 4u);
        const int32_t f0 = kFilterPos[filter];
        const int32_t f1 = kFilterNeg[filter];
        for (uint32_t i = 0; i < 28u; ++i)
        {
            const uint8_t byte = m_ram[address + 2u + i / 2u];
            const int32_t nibble = (i & 1u) ? (byte >> 4u) : (byte & 0x0Fu);
            int32_t sample = static_cast<int16_t>(static_cast<uint16_t>(nibble << 12u)) >> shift;
            sample += (voice.hist1 * f0 + voice.hist2 * f1 + 32) >> 6;
            sample = clamp16(sample);
            voice.hist2 = voice.hist1;
            voice.hist1 = sample;
            voice.decoded[i] = static_cast<int16_t>(sample);
        }
        voice.decodedIndex = 0u;
    }

    int32_t NativeSpu::nextVoiceSample(Core &core, uint32_t coreIndex, uint32_t voiceIndex)
    {
        Voice &voice = core.voices[voiceIndex];
        if (voice.phase == EnvPhase::Off)
            return 0;

        const int32_t frac = static_cast<int32_t>(voice.counter & 0xFFFu);
        const int32_t sample = voice.previousSample + (((voice.currentSample - voice.previousSample) * frac) >> 12);

        voice.counter += std::min<uint32_t>(voice.pitch, 0x3FFFu);
        while (voice.counter >= 0x1000u && voice.phase != EnvPhase::Off)
        {
            voice.counter -= 0x1000u;
            if (voice.decodedIndex >= 28u)
            {
                const uint8_t flags = voice.blockFlags;
                if ((flags & 1u) != 0u)
                {
                    core.endx |= 1u << voiceIndex;
                    voice.nax = voice.lsa;
                    if ((flags & 2u) == 0u)
                    {
                        voice.phase = EnvPhase::Off;
                        voice.envLevel = 0;
                        break;
                    }
                }
                else
                {
                    voice.nax = (voice.blockAddress + 16u) & (kSpuRamSize - 1u);
                }
                loadBlock(core, coreIndex, voice);
            }
            voice.previousSample = voice.currentSample;
            voice.currentSample = voice.decoded[voice.decodedIndex++];
        }

        tickEnvelope(voice);
        return (sample * voice.envLevel) >> 15;
    }

    void NativeSpu::tickEnvelope(Voice &voice)
    {
        uint32_t rate = 0u;
        bool exponential = false;
        bool decrease = false;
        switch (voice.phase)
        {
        case EnvPhase::Off:
            return;
        case EnvPhase::Attack:
            rate = (voice.adsr1 >> 8u) & 0x7Fu;
            exponential = (voice.adsr1 & 0x8000u) != 0u;
            break;
        case EnvPhase::Decay:
            rate = ((voice.adsr1 >> 4u) & 0x0Fu) << 2u;
            exponential = true;
            decrease = true;
            break;
        case EnvPhase::Sustain:
            rate = (voice.adsr2 >> 6u) & 0x7Fu;
            exponential = (voice.adsr2 & 0x8000u) != 0u;
            decrease = (voice.adsr2 & 0x4000u) != 0u;
            break;
        case EnvPhase::Release:
            rate = (voice.adsr2 & 0x1Fu) << 2u;
            exponential = (voice.adsr2 & 0x0020u) != 0u;
            decrease = true;
            break;
        }

        const int32_t shift = static_cast<int32_t>(rate >> 2u);
        int32_t step = decrease ? (-8 + static_cast<int32_t>(rate & 3u)) : (7 - static_cast<int32_t>(rate & 3u));
        uint32_t cycles = 1u << std::max(0, shift - 11);
        step <<= std::max(0, 11 - shift);
        if (exponential && !decrease && voice.envLevel > 0x6000)
            cycles *= 4u;
        if (exponential && decrease)
            step = (step * voice.envLevel) >> 15;

        if (++voice.envCounter >= cycles)
        {
            voice.envCounter = 0u;
            voice.envLevel = std::clamp(voice.envLevel + step, 0, 0x7FFF);
        }

        switch (voice.phase)
        {
        case EnvPhase::Attack:
            if (voice.envLevel >= 0x7FFF)
            {
                voice.phase = EnvPhase::Decay;
                voice.envCounter = 0u;
            }
            break;
        case EnvPhase::Decay:
        {
            const int32_t sustainLevel = static_cast<int32_t>(((voice.adsr1 & 0x0Fu) + 1u) * 0x800u);
            if (voice.envLevel <= sustainLevel)
            {
                voice.phase = EnvPhase::Sustain;
                voice.envCounter = 0u;
            }
            break;
        }
        case EnvPhase::Release:
            if (voice.envLevel <= 0)
            {
                voice.envLevel = 0;
                voice.phase = EnvPhase::Off;
            }
            break;
        default:
            break;
        }
    }

    namespace
    {
        // Stereo frame of the AutoDMA block at `pos`. A 0x400-byte chunk holds 256
        // left samples followed by 256 right samples; pos steps 2 bytes per frame.
        bool readBlockFrame(const uint8_t *ram, uint32_t ramSize, uint32_t blockIop, uint32_t pos, int32_t &l, int32_t &r)
        {
            const uint32_t chunk = pos & ~0x3FFu;
            const uint32_t frame = (pos & 0x3FFu) >> 1u;
            const uint32_t addressL = blockIop + chunk + frame * 2u;
            const uint32_t addressR = addressL + 0x200u;
            if (addressR + 2u > ramSize)
                return false;
            int16_t sl = 0;
            int16_t sr = 0;
            std::memcpy(&sl, ram + addressL, sizeof(sl));
            std::memcpy(&sr, ram + addressR, sizeof(sr));
            l = sl;
            r = sr;
            return true;
        }

        // Position of the frame after `pos`; false at the end of a non-looping block.
        bool nextBlockPos(uint32_t pos, uint32_t blockSize, bool loop, uint32_t &next)
        {
            next = pos + 2u;
            if ((next & 0x3FFu) < 0x200u)
                return true;
            next = (pos & ~0x3FFu) + 0x400u;
            if (next < blockSize)
                return true;
            if (!loop)
                return false;
            next = 0u;
            return true;
        }
    }

    void NativeSpu::mixFrame(int32_t &outL, int32_t &outR)
    {
        const int64_t credit = m_streamCredit.load(std::memory_order_acquire);
        // Reader step for this host call, set once per render() from the smoothed
        // credit (see render()). Pitch follows the step, so it must not jump per frame.
        const uint32_t step = m_step;
        // Guest credit consumed this host frame: the largest number of whole frames
        // any core advanced (one guest-time frame per host frame when cores agree).
        uint32_t advanced = 0u;
        int32_t extL = 0;
        int32_t extR = 0;
        for (uint32_t c = 0; c < m_cores.size(); ++c)
        {
            Core &core = m_cores[c];
            int32_t voiceL = 0;
            int32_t voiceR = 0;
            for (uint32_t v = 0; v < kVoicesPerCore; ++v)
            {
                Voice &voice = core.voices[v];
                if (voice.phase == EnvPhase::Off)
                    continue;
                const int32_t sample = nextVoiceSample(core, c, v);
                if (core.vmixL & (1u << v))
                    voiceL += (sample * decodeVolume(voice.volL)) >> 15;
                if (core.vmixR & (1u << v))
                    voiceR += (sample * decodeVolume(voice.volR)) >> 15;
            }

            int32_t inputL = 0;
            int32_t inputR = 0;
            // Guest-time pacing: the reader advances only while guest credit is
            // available. The game refills the ring relative to blockPos at its own
            // (possibly slowed) rate, so a host-clocked reader overtakes it and
            // replays stale data. While waiting, the reader holds its position and
            // outputs silence; it resumes once kResumeCredit has accumulated.
            if (core.blockActive && m_iopRam)
            {
                if (!core.creditWait && credit <= 0)
                    core.creditWait = true;
                else if (core.creditWait && credit >= kResumeCredit)
                    core.creditWait = false;
            }
            if (core.blockActive && m_iopRam && !core.creditWait)
            {
                const bool muted = updateChunkGuard(core);
                if (!muted)
                {
                    int32_t curL = 0;
                    int32_t curR = 0;
                    if (readBlockFrame(m_iopRam, m_iopRamSize, core.blockIop, core.blockPos, curL, curR))
                    {
                        // Linear interpolation toward the next frame by the fractional position.
                        uint32_t nextPos = 0u;
                        if (core.streamFrac != 0u && nextBlockPos(core.blockPos, core.blockSize, core.blockLoop, nextPos))
                        {
                            int32_t nextL = curL;
                            int32_t nextR = curR;
                            if (readBlockFrame(m_iopRam, m_iopRamSize, core.blockIop, nextPos, nextL, nextR))
                            {
                                const int64_t frac = core.streamFrac;
                                curL += static_cast<int32_t>((static_cast<int64_t>(nextL - curL) * frac) >> 16);
                                curR += static_cast<int32_t>((static_cast<int64_t>(nextR - curR) * frac) >> 16);
                            }
                        }
                        inputL = (curL * decodePlainVolume(core.avolL)) >> 15;
                        inputR = (curR * decodePlainVolume(core.avolR)) >> 15;
                    }
                }
                core.streamFrac += step;
                uint32_t steps = 0u;
                while (core.streamFrac >= 0x10000u && core.blockActive)
                {
                    core.streamFrac -= 0x10000u;
                    advanceBlockFrame(core, c);
                    ++steps;
                }
                if (!core.blockActive)
                    core.streamFrac = 0u;
                advanced = std::max(advanced, steps);
            }

            int32_t mixL = 0;
            int32_t mixR = 0;
            if (core.mmix & 0x800u) mixL += voiceL;
            if (core.mmix & 0x400u) mixR += voiceR;
            if (core.mmix & 0x080u) mixL += inputL;
            if (core.mmix & 0x040u) mixR += inputR;
            if (core.mmix & 0x008u) mixL += (extL * decodePlainVolume(core.bvolL)) >> 15;
            if (core.mmix & 0x004u) mixR += (extR * decodePlainVolume(core.bvolR)) >> 15;

            if (core.attributes[kAttrMuteEnable] != 0u)
                mixL = mixR = 0;

            extL = clamp16((mixL * decodeVolume(core.mvolL)) >> 15);
            extR = clamp16((mixR * decodeVolume(core.mvolR)) >> 15);
        }
        if (advanced != 0u)
            m_streamCredit.fetch_sub(advanced, std::memory_order_acq_rel);
        outL = extL;
        outR = extR;
    }

    // Moves the block reader one frame forward: crosses chunk, half-block and
    // end-of-block boundaries and raises the matching events (m_mutex held).
    void NativeSpu::advanceBlockFrame(Core &core, uint32_t coreIndex)
    {
        const uint32_t chunk = core.blockPos & ~0x3FFu;
        core.blockPos += 2u;
        if ((core.blockPos & 0x3FFu) >= 0x200u)
        {
            const uint32_t nextChunk = chunk + 0x400u;
            core.blockPos = nextChunk;
            core.chunkEntryPending = true;
            const uint32_t half = core.blockSize / 2u;
            if (core.blockLoop && nextChunk == half)
                pushEvent(Event::Kind::TransferDone, coreIndex);
            if (nextChunk >= core.blockSize)
            {
                pushEvent(Event::Kind::TransferDone, coreIndex);
                if (core.blockLoop)
                {
                    core.blockPos = 0u;
                    core.chunkEntryPending = true;
                }
                else
                    core.blockActive = false;
            }
        }
    }

    // Underrun guard (called from mixFrame, m_mutex held). The mixer is paced by
    // the host audio clock, so when the game falls behind, the reader can overtake
    // the writer and would replay the previous lap of the ring (audible as a
    // rollback). A chunk whose bytes are unchanged since the previous lap has not
    // been refilled yet, so it is output as silence instead. The reader keeps its
    // position and pace (the game refills relative to blockPos, so holding the
    // reader would stop the refill), and the stream resumes once a chunk is fresh.
    // Each chunk is checked when the reader enters it. Returns true when the
    // current chunk must be muted.
    bool NativeSpu::updateChunkGuard(Core &core)
    {
        if (!core.chunkEntryPending)
            return core.stalled;
        core.chunkEntryPending = false;

        const uint32_t chunk = core.blockPos & ~0x3FFu;
        const uint32_t index = chunk >> 10u;
        const uint32_t addr = core.blockIop + chunk;
        bool stale = false;
        if (index < core.chunkHash.size() && addr + 0x400u <= m_iopRamSize)
        {
            // 64-bit FNV-1a over the 0x400-byte chunk.
            const uint8_t *p = m_iopRam + addr;
            uint64_t hash = 1469598103934665603ull;
            bool nonZero = false;
            for (uint32_t i = 0; i < 0x400u; ++i)
            {
                hash ^= p[i];
                hash *= 1099511628211ull;
                nonZero = nonZero || p[i] != 0u;
            }
            stale = nonZero && core.chunkHash[index] != 0u && core.chunkHash[index] == hash;
            if (!stale)
                core.chunkHash[index] = hash;
        }

        core.stalled = stale;
        return core.stalled;
    }

    void NativeSpu::advanceGuestTime(uint32_t frames) noexcept
    {
        int64_t current = m_streamCredit.load(std::memory_order_relaxed);
        int64_t next = 0;
        do
        {
            next = std::min<int64_t>(current + static_cast<int64_t>(frames), kMaxStreamCredit);
        } while (!m_streamCredit.compare_exchange_weak(current, next, std::memory_order_acq_rel, std::memory_order_relaxed));
    }

    void NativeSpu::render(int16_t *output, uint32_t frames)
    {
        if (!output)
            return;
        std::lock_guard<std::mutex> lock(m_mutex);

        // Rate control, once per host call. The credit is smoothed with a ~1 s
        // exponential moving average so that bursty guest refills (credit added
        // 800 at a time per vsync, consumed by the host) do not modulate the rate.
        // The reader moves step/65536 frames per host frame; the ratio stays within
        // +/-0.5% (about 9 cents), so the rate change is inaudible.
        const double alpha = std::min(1.0, static_cast<double>(frames) / 48000.0);
        const double credit = static_cast<double>(m_streamCredit.load(std::memory_order_acquire));
        m_creditAvg += alpha * (credit - m_creditAvg);
        const double ratio = std::clamp(1.0 + 0.005 * (m_creditAvg - static_cast<double>(kTargetCredit)) / static_cast<double>(kTargetCredit), 0.995, 1.005);
        m_step = static_cast<uint32_t>(std::lround(ratio * 65536.0));

        for (uint32_t i = 0; i < frames; ++i)
        {
            int32_t l = 0;
            int32_t r = 0;
            mixFrame(l, r);
            output[i * 2u] = static_cast<int16_t>(l);
            output[i * 2u + 1u] = static_cast<int16_t>(r);
        }
    }
}
