#pragma once
// Scripted pad input, the native twin of the oracle's PS2X_INPUT_SCRIPT with PS2X_INPUT_SCRIPT_VSYNC=1
// (PS2Recomp/ps2xRuntime/src/lib/ps2_pad_script.cpp). Same syntax, same comparisons, same double arithmetic:
//   <startSec>:<button>:<holdMs>[:<repeatEverySec>[:<count>]]   entries separated by ','
//   buttons: start cross circle square triangle up down left right select l1 r1 l2 r2
// Native only (the oracle has no analogue input): lx=<0..255> holds the left stick (0 left, 127 centre, 255 right),
//   l2=<1..255> and r2=<1..255> hold the button with that pressure.
// Time of logic tick n is n / 60.0 seconds (the oracle's vsync counter / 60). See native/docs/DESIGN.md.
#include <cstdint>
#include <string>
#include <vector>

#include "input/pad_state.h"

class InputScript {
public:
    // Parses the script. Bad entries are reported on stderr and skipped, as the oracle does.
    // Returns the number of accepted entries.
    size_t parse(const std::string& text);

    // Pad state scripted for logic tick `tick`.
    PadInput at_tick(uint64_t tick) const;

    size_t entry_count() const { return entries_.size(); }

private:
    struct Entry {
        double start_sec = 0.0;
        uint16_t mask = 0;
        int analog = -1;          // value of lx= / l2= / r2= (mask 0 = the stick)
        double hold_sec = 0.0;
        double repeat_sec = 0.0;  // 0 = single press
        uint32_t count = 1;       // presses (ignored when repeat_sec == 0)
    };
    std::vector<Entry> entries_;
};
