#pragma once
// Scripted pad input, the native twin of the oracle's PS2X_INPUT_SCRIPT with PS2X_INPUT_SCRIPT_VSYNC=1
// (PS2Recomp/ps2xRuntime/src/lib/ps2_pad_script.cpp). Same syntax, same comparisons, same double arithmetic:
//   <startSec>:<button>:<holdMs>[:<repeatEverySec>[:<count>]]   entries separated by ','
//   buttons: start cross circle square triangle up down left right select l1 r1 l2 r2
// Time of logic tick n is n / 60.0 seconds (the oracle's vsync counter / 60). See native/docs/DESIGN.md.
#include <cstdint>
#include <string>
#include <vector>

class InputScript {
public:
    // Parses the script. Bad entries are reported on stderr and skipped, as the oracle does.
    // Returns the number of accepted entries.
    size_t parse(const std::string& text);

    // Buttons scripted as pressed at logic tick `tick` (PS2 pad bit layout, bit set = pressed).
    uint16_t pressed_at_tick(uint64_t tick) const;

    size_t entry_count() const { return entries_.size(); }

private:
    struct Entry {
        double start_sec = 0.0;
        uint16_t mask = 0;
        double hold_sec = 0.0;
        double repeat_sec = 0.0;  // 0 = single press
        uint32_t count = 1;       // presses (ignored when repeat_sec == 0)
    };
    std::vector<Entry> entries_;
};
