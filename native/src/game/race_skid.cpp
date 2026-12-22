#include "game/race_skid.h"

#include <algorithm>
#include <cmath>

namespace game {
namespace {

constexpr float kSlipThresholdMs = 30.0f / 3.6f;  // 0x3CB570 +0x98 = 30 km/h (8.3333 m/s)
constexpr int kSlipFramesMin = 15;                // +0x9C: the mark starts after this many slipping frames in a row
constexpr int kSlipFramesMax = 250;               // +0xA0: and stops after this many
constexpr float kMinStepDistSq = 0.02f * 0.02f;   // the game stores one node per frame; only skip a standing wheel
constexpr float kSurfaceLiftM = 0.015f;           // lift along road normal to prevent Z-fighting with asphalt

void cross3(const float a[3], const float b[3], float o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

bool normalize3(float v[3]) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len < 1e-6f) return false;
    v[0] /= len;
    v[1] /= len;
    v[2] /= len;
    return true;
}

}  // namespace

void RaceSkidMarks::reset() {
    for (int w = 0; w < 4; ++w) {
        wheels_[w].clear();
        active_[w] = false;
        slip_frames_[w] = 0;
    }
}

bool RaceSkidMarks::empty() const {
    for (int w = 0; w < 4; ++w)
        if (wheels_[w].size() >= 2) return false;
    return true;
}

void RaceSkidMarks::step(int64_t tick, const float contact[4][3], const float slip[4], const bool grounded[4],
                         const uint8_t kind[4], const float car_right[3], const float road_n[3]) {
    // Decrement lifetime of existing nodes (FUN_0037b2b0); keep a 64-frame tail so display-lagged rendering never
    // loses nodes before they expire on screen.
    for (int w = 0; w < 4; ++w) {
        auto& q = wheels_[w];
        for (SkidNode& n : q) --n.life;
        while (!q.empty() && q.front().life <= -64) {
            q.pop_front();
            if (!q.empty()) q.front().start = true;
        }
    }

    float nrm[3] = {road_n[0], road_n[1], road_n[2]};
    if (!normalize3(nrm)) {
        nrm[0] = 0.0f;
        nrm[1] = 1.0f;
        nrm[2] = 0.0f;
    }

    // Emitter (FUN_00371cf0): grounded + asphalt (kind != 1, 2, 8) + |slip| > 30 km/h.
    for (int w = 0; w < 4; ++w) {
        const uint8_t k = kind[w];
        const bool is_asphalt = (k != 1 && k != 2 && k != 8);
        const bool slipping = grounded[w] && is_asphalt && (std::fabs(slip[w]) > kSlipThresholdMs);
        if (!slipping) {
            slip_frames_[w] = 0;
            active_[w] = false;
            continue;
        }
        const int held = slip_frames_[w];
        slip_frames_[w] = std::min(held + 1, 2 * kSlipFramesMax);
        if (held < kSlipFramesMin || held > kSlipFramesMax) {
            active_[w] = false;
            continue;
        }
        // The ring takes no new node while it is full (FUN_0037B1D0).
        size_t alive = 0;
        for (const SkidNode& n : wheels_[w]) alive += n.life > 0;
        if (alive >= kMaxNodesPerWheel) {
            active_[w] = false;
            continue;
        }

        float pos[3];
        for (int i = 0; i < 3; ++i) pos[i] = contact[w][i] + kSurfaceLiftM * nrm[i];

        auto& q = wheels_[w];
        const bool start_new = !active_[w] || q.empty();
        if (!start_new) {
            const float dx = pos[0] - q.back().pos[0];
            const float dy = pos[1] - q.back().pos[1];
            const float dz = pos[2] - q.back().pos[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < kMinStepDistSq) continue;
            // Break strip if wheel teleported (e.g. reset).
            if (d2 > 25.0f) {
                active_[w] = false;
                continue;
            }
        }

        // Compute lateral vector on road plane perpendicular to travel direction (or car_right on strip start).
        float lat[3] = {car_right[0], car_right[1], car_right[2]};
        if (!start_new) {
            float dir[3] = {pos[0] - q.back().pos[0], pos[1] - q.back().pos[1], pos[2] - q.back().pos[2]};
            if (normalize3(dir)) {
                cross3(dir, nrm, lat);
                if (!normalize3(lat)) {
                    lat[0] = car_right[0];
                    lat[1] = car_right[1];
                    lat[2] = car_right[2];
                } else if (q.back().start) {
                    // Align the strip-start node's lateral vector to the first segment direction.
                    for (int i = 0; i < 3; ++i) q.back().right[i] = lat[i];
                } else {
                    // Keep lateral orientation continuous so sharp spins/reversals never twist a quad into a bowtie.
                    const float dp = lat[0] * q.back().right[0] + lat[1] * q.back().right[1] + lat[2] * q.back().right[2];
                    if (dp < 0.0f) {
                        lat[0] = -lat[0];
                        lat[1] = -lat[1];
                        lat[2] = -lat[2];
                    }
                }
            }
        } else {
            // Project car_right onto road plane.
            const float d = lat[0] * nrm[0] + lat[1] * nrm[1] + lat[2] * nrm[2];
            for (int i = 0; i < 3; ++i) lat[i] -= d * nrm[i];
            if (!normalize3(lat)) {
                lat[0] = 1.0f;
                lat[1] = 0.0f;
                lat[2] = 0.0f;
            }
        }

        SkidNode node;
        for (int i = 0; i < 3; ++i) {
            node.pos[i] = pos[i];
            node.right[i] = lat[i];
        }
        node.alpha = kPeakAlpha;
        node.tick = tick;
        node.life = kLifeFrames;
        node.start = start_new;

        q.push_back(node);
        active_[w] = true;
    }
}

}  // namespace game
