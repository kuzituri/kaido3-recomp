#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace ps2x::iop::detail
{
    // Native (host-side) sound voice mixer driven directly by the libsd HLE.
    //
    // This is not a register-level SPU2 emulator: nothing in the IOP touches
    // SPU2 hardware registers. libsd calls (sceSdSetParam, sceSdSetSwitch, ...)
    // are translated into voice state here and the host audio thread pulls
    // mixed 48 kHz stereo PCM via render().
    class NativeSpu
    {
    public:
        static constexpr uint32_t kSpuRamSize = 2u * 1024u * 1024u;
        static constexpr uint32_t kVoicesPerCore = 24u;
        static constexpr uint32_t kSampleRate = 48000u;
        // Guest-time pacing of the block stream: credit in host frames.
        // Guest vsync delivery is bursty and the guest may run slightly slow, so
        // the reader tracks credit with a rate controller (see render) instead
        // of stopping. The window absorbs bursts; kResumeCredit is the last resort.
        static constexpr int64_t kMaxStreamCredit = 19200; // 0.4 s
        static constexpr int64_t kTargetCredit = 4800;     // 0.1 s; the rate controller aims here
        static constexpr int64_t kResumeCredit = 1600;     // two guest fields; hysteresis against clicks

        struct Event
        {
            enum class Kind : uint8_t
            {
                TransferDone,
                Irq,
            };
            Kind kind = Kind::TransferDone;
            uint32_t core = 0u;
        };

        NativeSpu(const uint8_t *iopRam, uint32_t iopRamSize);

        void reset();

        // libsd register-entry API. `entry` uses the libsd encoding
        // (core in bit 0, voice in bits 1-5, register in bits 8-15).
        void setParam(uint32_t entry, uint16_t value);
        [[nodiscard]] uint16_t getParam(uint32_t entry);
        void setSwitch(uint32_t entry, uint32_t value);
        [[nodiscard]] uint32_t getSwitch(uint32_t entry);
        void setAddr(uint32_t entry, uint32_t value);
        [[nodiscard]] uint32_t getAddr(uint32_t entry);
        void setCoreAttr(uint32_t entry, uint16_t value);
        [[nodiscard]] uint16_t getCoreAttr(uint32_t entry);

        void writeSpuRam(uint32_t core, uint32_t spuAddress, const uint8_t *source, uint32_t size);
        void readSpuRam(uint32_t spuAddress, uint8_t *destination, uint32_t size);

        // AutoDMA ("block transfer") PCM input stream for a core.
        void startBlock(uint32_t core, uint32_t iopAddress, uint32_t size, bool loop, uint32_t startOffset);
        void stopBlock(uint32_t core);
        [[nodiscard]] uint32_t blockStatus(uint32_t core);

        // Host audio thread: interleaved stereo s16.
        void render(int16_t *output, uint32_t frames);

        // EE thread: one guest vsync worth of host frames has elapsed. The block
        // stream may only advance while credit is available.
        void advanceGuestTime(uint32_t frames) noexcept;

        // Transfer-complete / IRQ notifications produced by render() or by
        // transfers; consumed on the IOP thread.
        [[nodiscard]] std::vector<Event> takeEvents();
        void pushEvent(Event::Kind kind, uint32_t core);

    private:
        enum class EnvPhase : uint8_t
        {
            Off,
            Attack,
            Decay,
            Sustain,
            Release,
        };

        struct Voice
        {
            uint16_t volL = 0u;
            uint16_t volR = 0u;
            uint16_t pitch = 0u;
            uint16_t adsr1 = 0u;
            uint16_t adsr2 = 0u;
            uint32_t ssa = 0u;
            uint32_t lsa = 0u;
            uint32_t nax = 0u;
            bool lsaFromGame = false;
            bool lsaWrittenSinceKeyOn = false;

            EnvPhase phase = EnvPhase::Off;
            int32_t envLevel = 0;
            uint32_t envCounter = 0u;

            uint32_t counter = 0u; // 12-bit fractional sample position
            std::array<int16_t, 28> decoded{};
            uint32_t decodedIndex = 28u;
            uint32_t blockAddress = 0u;
            uint8_t blockFlags = 0u;
            int32_t hist1 = 0;
            int32_t hist2 = 0;
            int32_t previousSample = 0;
            int32_t currentSample = 0;
        };

        struct Core
        {
            std::array<Voice, kVoicesPerCore> voices{};
            uint16_t mmix = 0u;
            uint16_t mvolL = 0u;
            uint16_t mvolR = 0u;
            uint16_t evolL = 0u;
            uint16_t evolR = 0u;
            uint16_t avolL = 0u;
            uint16_t avolR = 0u;
            uint16_t bvolL = 0u;
            uint16_t bvolR = 0u;
            uint32_t pmon = 0u;
            uint32_t non = 0u;
            uint32_t endx = 0u;
            uint32_t vmixL = 0u;
            uint32_t vmixR = 0u;
            uint32_t vmixEL = 0u;
            uint32_t vmixER = 0u;
            uint32_t esa = 0u;
            uint32_t eea = 0u;
            uint32_t tsa = 0u;
            uint32_t irqa = 0u;
            std::array<uint16_t, 6> attributes{};

            bool blockActive = false;
            bool blockLoop = false;
            uint32_t blockIop = 0u;
            uint32_t blockSize = 0u;
            uint32_t blockPos = 0u;
            // Underrun guard state (see updateChunkGuard).
            std::vector<uint64_t> chunkHash; // FNV-1a of each 0x400 chunk as the reader last consumed it
            bool chunkEntryPending = false; // reader entered a new chunk; check it on the next frame
            bool stalled = false; // current chunk is stale; its frames are output as silence
            bool creditWait = false; // block reader is waiting for guest-time credit
            uint32_t streamFrac = 0u; // Q16 fractional position between blockPos and the next frame
        };

        void keyOn(Core &core, uint32_t coreIndex, uint32_t voiceIndex);
        void keyOff(Voice &voice);
        void loadBlock(Core &core, uint32_t coreIndex, Voice &voice);
        int32_t nextVoiceSample(Core &core, uint32_t coreIndex, uint32_t voiceIndex);
        void tickEnvelope(Voice &voice);
        void checkIrq(uint32_t address, uint32_t size);
        void mixFrame(int32_t &outL, int32_t &outR);
        bool updateChunkGuard(Core &core);
        void advanceBlockFrame(Core &core, uint32_t coreIndex);

        const uint8_t *m_iopRam = nullptr;
        uint32_t m_iopRamSize = 0u;
        std::vector<uint8_t> m_ram;
        std::array<Core, 2> m_cores{};
        std::mutex m_mutex;
        std::mutex m_eventMutex;
        std::atomic<int64_t> m_streamCredit{0}; // host frames the block stream may consume
        double m_creditAvg = 4800.0;  // ~1 s EMA of m_streamCredit, drives the rate controller
        uint32_t m_step = 65536u;     // Q16 reader step for the current host call
        std::vector<Event> m_events;
    };
}
