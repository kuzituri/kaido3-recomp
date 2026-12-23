#include "input/pad_state.h"

namespace {
struct Name {
    uint16_t bit;
    const char* name;
};
// Bit order follows the PS2 pad status word: low byte first, then high byte.
constexpr Name kNames[] = {
    {pad::kSelect, "select"}, {pad::kL3, "l3"},           {pad::kR3, "r3"},           {pad::kStart, "start"},     {pad::kUp, "up"},         {pad::kRight, "right"},
    {pad::kDown, "down"},     {pad::kLeft, "left"},       {pad::kL2, "l2"},         {pad::kR2, "r2"},
    {pad::kL1, "l1"},         {pad::kR1, "r1"},           {pad::kTriangle, "triangle"}, {pad::kCircle, "circle"},
    {pad::kCross, "cross"},   {pad::kSquare, "square"},
};
}  // namespace

std::string pad_mask_names(uint16_t mask) {
    std::string out;
    for (const Name& n : kNames) {
        if ((mask & n.bit) == 0) continue;
        if (!out.empty()) out += '+';
        out += n.name;
    }
    return out.empty() ? "-" : out;
}
