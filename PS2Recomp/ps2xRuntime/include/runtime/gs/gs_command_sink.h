#ifndef PS2_GS_COMMAND_SINK_H
#define PS2_GS_COMMAND_SINK_H

#include <cstdint>
#include <vector>

#include "runtime/gs/gs_types.h"

class GS;

// Every EE/VU-side call into the GS goes through this sink. Stage A1: each command runs
// synchronously on the calling thread, so behaviour is identical to calling GS directly.
// Stage A2 queues these commands for a GS thread. Inputs that point into guest memory are
// copied here at submit time so a queued command never reads guest memory later.
// Validation that decides an EE-side fallback (for example the packed GIF result) must stay
// synchronous and is performed before anything is queued.
class GSCommandSink
{
public:
    explicit GSCommandSink(GS &gs) : m_gs(gs) {}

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
    void vblankStart(const GSDisplayRegs &regs, uint32_t parity);
    // Sync point: waits for queued commands before reading GS-owned state (A2).
    void syncDrain();
    uint32_t consumeLocalToHostBytes(uint8_t *dst, uint32_t maxBytes);

private:
    GS &m_gs;
    // Copy of the last guest-memory payload. A2 replaces this with owned, pooled storage per command.
    std::vector<uint8_t> m_payload;
};

#endif
