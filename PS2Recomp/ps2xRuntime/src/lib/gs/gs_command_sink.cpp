#include "runtime/gs/gs_command_sink.h"

#include <cstdlib>
#include <cstring>
#include <exception>
#include <iostream>

#include "ThreadNaming.h"
#include "runtime/gs/gs_frontend.h"

namespace
{
// Queued payload bytes before the EE side waits for the GS thread.
constexpr size_t kMaxQueuedBytes = 32u * 1024u * 1024u;
constexpr size_t kMaxPooledPayloads = 64u;

// On by default; PS2X_GS_THREAD=0 runs GS work inline on the EE thread.
bool threadEnabledFromEnv()
{
    const char *value = std::getenv("PS2X_GS_THREAD");
    return !(value && std::strcmp(value, "0") == 0);
}

uint32_t vsyncAheadFromEnv()
{
    const char *value = std::getenv("PS2X_GS_THREAD_VSYNC_AHEAD");
    if (!value)
        return 2u;
    const long parsed = std::strtol(value, nullptr, 10);
    return parsed < 1 ? 1u : static_cast<uint32_t>(parsed);
}
} // namespace

GSCommandSink::GSCommandSink(GS &gs)
    : m_gs(gs), m_threadEnabled(threadEnabledFromEnv()), m_vsyncAhead(vsyncAheadFromEnv())
{
}

GSCommandSink::~GSCommandSink()
{
    stopThread();
}

void GSCommandSink::submitGifPacket(const uint8_t *data, uint32_t sizeBytes)
{
    if (!m_threadEnabled)
    {
        m_gs.processGIFPacket(data, sizeBytes);
        return;
    }
    Command cmd;
    cmd.op = Op::Gif;
    cmd.payload = acquirePayload(data, sizeBytes);
    enqueue(std::move(cmd));
}

bool GSCommandSink::submitNativePackedPacket(const uint8_t *data, uint32_t sizeBytes)
{
    // Same early-outs as GS::processNativePackedGIFPacket, checked before copying.
    if (!data || sizeBytes < 16u)
        return false;

    if (!m_threadEnabled)
    {
        m_syncPayload.assign(data, data + sizeBytes);
        return m_gs.processNativePackedGIFPacket(m_syncPayload.data(), sizeBytes);
    }

    // Validation decides the EE-side fallback, so it stays synchronous. Only processing is queued.
    if (!m_gs.validateNativePackedGIFPacket(data, sizeBytes))
        return false;
    Command cmd;
    cmd.op = Op::Packed;
    cmd.payload = acquirePayload(data, sizeBytes);
    enqueue(std::move(cmd));
    return true;
}

void GSCommandSink::submitNativeImageUpload(uint64_t bitbltbuf,
                                            uint64_t trxpos,
                                            uint64_t trxreg,
                                            uint64_t trxdir,
                                            const uint8_t *data,
                                            uint32_t sizeBytes)
{
    // Same early-out as GS::uploadImageNativeUnlocked, checked before copying.
    if (!data || sizeBytes == 0u)
        return;

    if (!m_threadEnabled)
    {
        m_syncPayload.assign(data, data + sizeBytes);
        m_gs.uploadImageNative(bitbltbuf, trxpos, trxreg, trxdir, m_syncPayload.data(), sizeBytes);
        return;
    }
    Command cmd;
    cmd.op = Op::Image;
    cmd.q[0] = bitbltbuf;
    cmd.q[1] = trxpos;
    cmd.q[2] = trxreg;
    cmd.q[3] = trxdir;
    cmd.payload = acquirePayload(data, sizeBytes);
    enqueue(std::move(cmd));
}

void GSCommandSink::writeRegister(uint8_t regAddr, uint64_t value)
{
    if (!m_threadEnabled)
    {
        m_gs.writeRegister(regAddr, value);
        return;
    }
    Command cmd;
    cmd.op = Op::WriteReg;
    cmd.reg = regAddr;
    cmd.q[0] = value;
    enqueue(std::move(cmd));
}

void GSCommandSink::clearFramebufferContext(uint32_t contextIndex, uint32_t rgba)
{
    if (!m_threadEnabled)
    {
        m_gs.clearFramebufferContext(contextIndex, rgba);
        return;
    }
    Command cmd;
    cmd.op = Op::ClearCtx;
    cmd.u32a = contextIndex;
    cmd.u32b = rgba;
    enqueue(std::move(cmd));
}

void GSCommandSink::vblankStart(const GSDisplayRegs &regs, uint32_t parity, uint64_t guestTick)
{
    if (!m_threadEnabled)
    {
        m_gs.onVblank();
        m_gs.captureDisplayedField(regs, parity);
        m_gs.produceVblankPresentationFrame(regs, guestTick);
        return;
    }
    Command cmd;
    cmd.op = Op::Vblank;
    cmd.regs = regs;
    cmd.u32a = parity;
    cmd.q[0] = guestTick;
    enqueue(std::move(cmd));
}

void GSCommandSink::syncDrain()
{
    if (!m_threadEnabled)
        return;
    runOnGsAndWait([]() {});
}

uint32_t GSCommandSink::consumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes)
{
    uint32_t copied = 0;
    runOnGsAndWait([&]() { copied = m_gs.consumeLocalToHostBytes(dst, maxBytes); });
    return copied;
}

void GSCommandSink::startThread()
{
    if (!m_threadEnabled)
        return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_thread.joinable())
        return;
    m_stopRequested = false;
    m_threadRunning = true;
    m_thread = std::thread([this]() { workerMain(); });
    m_gsThreadId = m_thread.get_id();
    std::cout << "[GS] GS thread enabled" << std::endl;
}

void GSCommandSink::stopThread()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_thread.joinable())
            return;
        m_stopRequested = true;
    }
    m_workCv.notify_all();
    m_thread.join();
}

void GSCommandSink::runOnGsAndWait(const std::function<void()> &fn)
{
    if (!m_threadEnabled)
    {
        fn();
        return;
    }
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        if (m_threadRunning && std::this_thread::get_id() != m_gsThreadId)
        {
            Waiter waiter;
            Command cmd;
            cmd.op = Op::Run;
            cmd.run = &fn;
            cmd.waiter = &waiter;
            m_queue.push_back(std::move(cmd));
            m_workCv.notify_one();
            lock.unlock();

            std::unique_lock<std::mutex> waitLock(waiter.mutex);
            waiter.cv.wait(waitLock, [&]() { return waiter.done; });
            return;
        }
    }
    // No GS thread running, or already on it: run inline.
    fn();
}

void GSCommandSink::runOnGsAsync(std::function<void()> fn)
{
    if (!m_threadEnabled)
    {
        fn();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_threadRunning)
        {
            // No GS thread (not started or already stopped): run inline.
            fn();
            return;
        }
    }
    Command cmd;
    cmd.op = Op::RunAsync;
    cmd.asyncRun = std::move(fn);
    enqueue(std::move(cmd));
}

void GSCommandSink::execute(Command &cmd)
{
    try
    {
        switch (cmd.op)
        {
        case Op::Gif:
            m_gs.processGIFPacket(cmd.payload.data(), static_cast<uint32_t>(cmd.payload.size()));
            break;
        case Op::Packed:
            m_gs.processNativePackedGIFPacket(cmd.payload.data(), static_cast<uint32_t>(cmd.payload.size()));
            break;
        case Op::Image:
            m_gs.uploadImageNative(cmd.q[0], cmd.q[1], cmd.q[2], cmd.q[3],
                                   cmd.payload.data(), static_cast<uint32_t>(cmd.payload.size()));
            break;
        case Op::WriteReg:
            m_gs.writeRegister(cmd.reg, cmd.q[0]);
            break;
        case Op::ClearCtx:
            m_gs.clearFramebufferContext(cmd.u32a, cmd.u32b);
            break;
        case Op::Vblank:
            m_gs.onVblank();
            m_gs.captureDisplayedField(cmd.regs, cmd.u32a);
            m_gs.produceVblankPresentationFrame(cmd.regs, cmd.q[0]);
            break;
        case Op::Run:
            (*cmd.run)();
            break;
        case Op::RunAsync:
            cmd.asyncRun();
            break;
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << "[GS] command failed: " << e.what() << std::endl;
    }
    catch (...)
    {
        std::cerr << "[GS] command failed: unknown exception" << std::endl;
    }
}

void GSCommandSink::workerMain()
{
    ThreadNaming::SetCurrentThreadName("GS");
    for (;;)
    {
        Command cmd;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_workCv.wait(lock, [this]() { return !m_queue.empty() || m_stopRequested; });
            if (m_queue.empty())
            {
                // Stop requested and everything has run.
                m_threadRunning = false;
                m_spaceCv.notify_all();
                return;
            }
            cmd = std::move(m_queue.front());
            m_queue.pop_front();
            m_queuedBytes -= cmd.payload.size();
            if (cmd.op == Op::Vblank)
                --m_pendingVblanks;
            m_spaceCv.notify_all();
        }

        execute(cmd);

        if (cmd.op == Op::Run)
        {
            std::lock_guard<std::mutex> waitLock(cmd.waiter->mutex);
            cmd.waiter->done = true;
            cmd.waiter->cv.notify_one();
        }
        else if (!cmd.payload.empty())
        {
            recyclePayload(std::move(cmd.payload));
        }
    }
}

void GSCommandSink::enqueue(Command &&cmd)
{
    const size_t bytes = cmd.payload.size();
    const bool isVblank = cmd.op == Op::Vblank;
    std::unique_lock<std::mutex> lock(m_mutex);
    m_spaceCv.wait(lock, [&]()
                   {
                       if (!m_threadRunning)
                           return true;
                       const bool bytesFit = m_queuedBytes == 0u || m_queuedBytes + bytes <= kMaxQueuedBytes;
                       const bool vsyncFit = !isVblank || m_pendingVblanks <= m_vsyncAhead;
                       return bytesFit && vsyncFit; });
    if (!m_threadRunning)
    {
        // No GS thread (not started, or already stopped): run on this thread.
        lock.unlock();
        execute(cmd);
        if (!cmd.payload.empty())
            recyclePayload(std::move(cmd.payload));
        return;
    }
    if (isVblank)
        ++m_pendingVblanks;
    m_queuedBytes += bytes;
    m_queue.push_back(std::move(cmd));
    m_workCv.notify_one();
}

std::vector<uint8_t> GSCommandSink::acquirePayload(const uint8_t *data, uint32_t sizeBytes)
{
    std::vector<uint8_t> payload;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_payloadPool.empty())
        {
            payload = std::move(m_payloadPool.back());
            m_payloadPool.pop_back();
        }
    }
    if (data && sizeBytes != 0u)
        payload.assign(data, data + sizeBytes);
    else
        payload.clear();
    return payload;
}

void GSCommandSink::recyclePayload(std::vector<uint8_t> &&payload)
{
    payload.clear();
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_payloadPool.size() < kMaxPooledPayloads)
        m_payloadPool.push_back(std::move(payload));
}
