// Contact of two car boxes, as the original finds it (FUN_0015E280 swept corners, FUN_0015E340 penetration).
#pragma once
#include "game/course_collision.h"

namespace game {

struct BoxContact {
    ee::V3 point;   // where the impulse acts
    ee::V3 normal;  // direction of the impulse on box a
    ee::V3 push;    // direction in which box a is pushed out
    float depth = 0.0f;
};

// The boxes stay apart: one face has all of the other box outside, now and in the frame before.
bool boxes_kept_apart(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b);
bool boxes_overlap(const Obb& a, const Obb& b);
// A corner that came through a face of the other box since the last frame.
bool swept_box_contact(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b, BoxContact& out);
// Boxes that lie in each other: the way out along `dir` (unit vector from b to a), else the nearest pair of crossing edges.
bool deep_box_contact(const Obb& a, const Obb& b, const ee::V3& dir, BoxContact& out);

}  // namespace game
