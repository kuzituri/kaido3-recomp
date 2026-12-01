#ifndef PS2_GS_COMMAND_SINK_H
#define PS2_GS_COMMAND_SINK_H

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "runtime/gs/gs_types.h"

class GS;

// Every EE/VU-side call into the GS goes through this sink.
// Default (PS2X_GS_THREAD unset or 0): each command runs synchronously on the calling thread.
// PS2X_GS_THREAD=1: commands are queued in order and executed on a dedicated "GS" thread, which
// is then the only thread that touches GS state and the GL owner. Inputs that point into guest
// memory are copied at submit time. Validation that decides an EE-side fallback is done before
// queueing. Synchronous queries go through runOnGsAndWait, which waits for the queue to drain.
class GSCommandSink
{
public:
    explicit GSCommandSink(GS &gs);
    ~GSCommandSink();

    // GIF packet from the arbiter (already copied by GifArbiter::submit).
    void submitGifPacket(const uint8_t *data, uint32_t sizeBytes);
    // Direct-path GIF packet; returns false when the EE side must fall back to the generic path.
    bool submitNativePackedPacket(const uint8_t *data, uint32_t sizeBytes);
    // Image upload from a DMA chain: setup registers plus payload.
    void submitNativeImageUpload(uint64_t bitbltbuf,
                                 uint64_t trxpos,
                                 uint64_t trxreg,
                                 uint64_t trxdir,
                                 const uint8_t *data,
                                 uint32_t sizeBytes);
    void writeRegister(uint8_t regAddr, uint64_t value);
    void clearFramebufferContext(uint32_t contextIndex, uint32_t rgba);
    // Start of vblank. regs is the privileged display state snapshot taken on the EE side.
    void vblankStart(const GSDisplayRegs &regs, uint32_t parity, uint64_t guestTick);
    // Sync point: returns once every queued command has run.
    void syncDrain();
    uint32_t consumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes);

    // Threaded mode only. startThread is a no-op when PS2X_GS_THREAD is off.
    // stopThread drains the queue and joins the GS thread.
    void startThread();
    void stopThread();
    // Runs fn synchronously on the GS thread (inline when no GS thread runs, or when called
    // from it). Used for GS work that must see or touch finished state.
    void runOnGsAndWait(const std::function<void()> &fn);
    // Threaded mode only: queues fn to run on the GS thread in order and returns without waiting.
    // Inline when no GS thread runs.
    void runOnGsAsync(std::function<void()> fn);
    bool threadEnabled() const { return m_threadEnabled; }

private:
    enum class Op : uint8_t
    {
        Gif,
        Packed,
        Image,
        WriteReg,
        ClearCtx,
        Vblank,
        Run,
        RunAsync,
    };

    struct Waiter
    {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
    };

    struct Command
    {
        Op op = Op::Gif;
        uint8_t reg = 0;
        uint32_t u32a = 0; // context index / parity
        uint32_t u32b = 0; // clear colour
        uint64_t q[4] = {0, 0, 0, 0}; // image setup registers, or the register value in q[0]
        GSDisplayRegs regs{};
        std::vector<uint8_t> payload;
        const std::function<void()> *run = nullptr;
        std::function<void()> asyncRun;
        Waiter *waiter = nullptr;
    };

    void execute(Command &cmd);
    void workerMain();
    void enqueue(Command &&cmd);
    std::vector<uint8_t> acquirePayload(const uint8_t *data, uint32_t sizeBytes);
    void recyclePayload(std::vector<uint8_t> &&payload);

    GS &m_gs;
    const bool m_threadEnabled;
    const uint32_t m_vsyncAhead;

    std::mutex m_mutex;
    std::condition_variable m_workCv;
    std::condition_variable m_spaceCv;
    std::deque<Command> m_queue;
    size_t m_queuedBytes = 0;
    uint32_t m_pendingVblanks = 0;
    std::vector<std::vector<uint8_t>> m_payloadPool;
    // Synchronous mode: keeps the last packed/image payload alive during processing.
    std::vector<uint8_t> m_syncPayload;
    bool m_threadRunning = false;
    bool m_stopRequested = false;
    std::thread m_thread;
    std::thread::id m_gsThreadId{};
};

#endif
