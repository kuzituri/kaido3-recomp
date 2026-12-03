#ifndef PS2_PAD_SCRIPT_H
#define PS2_PAD_SCRIPT_H

#include <atomic>
#include <cstdint>

// Scripted pad input for unattended testing.
// Env PS2X_INPUT_SCRIPT: comma-separated entries
//   <startSec>:<button>:<holdMs>[:<repeatEverySec>[:<count>]]
// buttons: start cross circle square triangle up down left right select l1 r1 l2 r2
// Times are host seconds since the first call into this module. Unset env = no effect.
// Env PS2X_INPUT_SCRIPT_VSYNC=1: times are emulated seconds (vsync ticks / 60) instead.
namespace ps2_pad_script
{
    // Binds the emulated vsync counter used by PS2X_INPUT_SCRIPT_VSYNC=1.
    void setVsyncCounter(const std::atomic<uint64_t> *vsyncTick);

    // Returns the buttons scripted as pressed right now, in the PS2 pad status bit
    // layout (bit set = pressed). Returns 0 when PS2X_INPUT_SCRIPT is unset.
    uint16_t pressedMask();

    // Analysis trace, enabled by PS2X_TRACE_FRAME_VSYNC=1 (getenv cached, zero-cost otherwise).
    bool traceFrameVsync();
    // Current emulated vsync counter (0 when not bound yet).
    uint64_t currentVsync();
}

#endif
