#include "runtime/gs/gs_command_sink.h"
#include "runtime/gs/gs_frontend.h"

void GSCommandSink::submitGifPacket(const uint8_t *data, uint32_t sizeBytes)
{
    m_gs.processGIFPacket(data, sizeBytes);
}

bool GSCommandSink::submitNativePackedPacket(const uint8_t *data, uint32_t sizeBytes)
{
    // Same early-outs as GS::processNativePackedGIFPacket, checked before copying.
    if (!data || sizeBytes < 16u)
        return false;

    m_payload.assign(data, data + sizeBytes);
    return m_gs.processNativePackedGIFPacket(m_payload.data(), sizeBytes);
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

    m_payload.assign(data, data + sizeBytes);
    m_gs.uploadImageNative(bitbltbuf, trxpos, trxreg, trxdir, m_payload.data(), sizeBytes);
}

void GSCommandSink::writeRegister(uint8_t regAddr, uint64_t value)
{
    m_gs.writeRegister(regAddr, value);
}

void GSCommandSink::clearFramebufferContext(uint32_t contextIndex, uint32_t rgba)
{
    m_gs.clearFramebufferContext(contextIndex, rgba);
}

void GSCommandSink::vblankStart(const GSDisplayRegs &regs, uint32_t parity)
{
    m_gs.onVblank();
    m_gs.captureDisplayedField(regs, parity);
}

void GSCommandSink::syncDrain()
{
    // A1: every command has already completed when it returns, so there is nothing to wait for.
}

uint32_t GSCommandSink::consumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes)
{
    syncDrain();
    return m_gs.consumeLocalToHostBytes(dst, maxBytes);
}
