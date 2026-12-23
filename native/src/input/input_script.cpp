#include "input/input_script.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "input/pad_state.h"

namespace {

bool parse_button(const std::string& name, uint16_t& mask) {
    static const struct {
        const char* name;
        uint16_t mask;
    } kTable[] = {
        {"start", pad::kStart},       {"cross", pad::kCross},     {"circle", pad::kCircle},
        {"square", pad::kSquare},     {"triangle", pad::kTriangle}, {"up", pad::kUp},
        {"down", pad::kDown},         {"left", pad::kLeft},       {"right", pad::kRight},
        {"select", pad::kSelect},     {"l1", pad::kL1},           {"r1", pad::kR1},
        {"l2", pad::kL2},             {"r2", pad::kR2},
        {"l3", pad::kL3},             {"r3", pad::kR3},
    };
    for (const auto& entry : kTable) {
        if (name == entry.name) {
            mask = entry.mask;
            return true;
        }
    }
    return false;
}

std::vector<std::string> split(const std::string& text, char sep) {
    std::vector<std::string> out;
    std::string current;
    for (char c : text) {
        if (c == sep) {
            out.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    out.push_back(current);
    return out;
}

}  // namespace

size_t InputScript::parse(const std::string& text) {
    entries_.clear();
    for (const std::string& item : split(text, ',')) {
        if (item.empty()) continue;
        const std::vector<std::string> f = split(item, ':');
        Entry e;
        uint16_t mask = 0;
        std::string name = f.size() >= 2 ? f[1] : std::string();
        const size_t eq = name.find('=');
        if (eq != std::string::npos) {
            e.analog = std::clamp(std::atoi(name.c_str() + eq + 1), 0, 255);
            name.resize(eq);
        }
        const bool named = name == "lx" ? e.analog >= 0
                                        : parse_button(name, mask) && (e.analog < 0 || mask == pad::kL2 || mask == pad::kR2);
        bool ok = f.size() >= 3 && f.size() <= 5 && named;
        if (ok) {
            e.mask = mask;
            e.start_sec = std::atof(f[0].c_str());
            e.hold_sec = std::atof(f[2].c_str()) / 1000.0;
            if (f.size() >= 4) e.repeat_sec = std::atof(f[3].c_str());
            if (f.size() == 5) e.count = static_cast<uint32_t>(std::max(1, std::atoi(f[4].c_str())));
            ok = e.hold_sec > 0.0 && e.start_sec >= 0.0 && e.repeat_sec >= 0.0;
        }
        if (!ok) {
            std::fprintf(stderr, "[input-script] ignoring bad entry '%s'\n", item.c_str());
            continue;
        }
        std::fprintf(stderr, "[input-script] entry start=%.2fs button_mask=0x%04x hold=%.3fs repeat=%.2fs count=%u\n",
                     e.start_sec, e.mask, e.hold_sec, e.repeat_sec, e.count);
        entries_.push_back(e);
    }
    return entries_.size();
}

PadInput InputScript::at_tick(uint64_t tick) const {
    // Same expression as the oracle's vsync time: vsync ticks / 60.
    const double now = static_cast<double>(tick) / 60.0;
    PadInput out;
    for (const Entry& e : entries_) {
        if (now < e.start_sec) continue;
        // Index of the most recent press occurrence that started at or before now.
        uint32_t k = 0;
        if (e.repeat_sec > 0.0) {
            k = static_cast<uint32_t>((now - e.start_sec) / e.repeat_sec);
            if (k >= e.count) k = e.count - 1u;
        }
        const double occ_start = e.start_sec + k * e.repeat_sec;
        if (now - occ_start >= e.hold_sec) continue;
        out.pressed |= e.mask;
        const uint8_t v = static_cast<uint8_t>(e.analog < 0 ? 0xFF : e.analog);
        if (e.mask == 0) out.lx = v;
        if (e.mask == pad::kL2) out.l2 = v;
        if (e.mask == pad::kR2) out.r2 = v;
    }
    out.dpad = out.pressed & (pad::kUp | pad::kDown | pad::kLeft | pad::kRight);
    return out;
}
