// Stub for sub_00391D00_0x391d00 - the original 342K-line runner file
// cannot be compiled by MSVC due to heap exhaustion (C1002).
// This stub satisfies the linker. If the game never executes code
// at 0x391d00-0x3cf760, this stub will never be invoked.
#include <stdint.h>
#include "ps2_runtime.h"

void sub_00391D00_0x391d00(uint8_t* rdram, R5900Context* ctx, PS2Runtime* runtime)
{
    // Intentionally empty stub
    (void)rdram;
    (void)ctx;
    (void)runtime;
}
