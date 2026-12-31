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

// Two car boxes, each in the frame of the other one, at the end of the last frame and now (object 0x3F28B0 of the game).
class BoxPair {
public:
    struct Local {
        ee::F v[3];
        unsigned out;   // bits 1, 2: beyond +x, -x; 4, 8: y; 16, 32: z
    };
    struct Relation {   // a box in the frame of another one whose faces lie at -1 and 1
        ee::F centre[3], half[3][3];
        Local corners[8];
        unsigned faces;   // faces with all of the box outside
    };
    bool start(const Obb& a_prev, const Obb& a, const Obb& b_prev, const Obb& b);   // FUN_0015DD90; false: a face keeps them apart
    bool moved(const Obb& a, const Obb& b);   // FUN_0015DB80, after a push; false: apart now
    bool swept(const Obb& a, const Obb& b, BoxContact& out) const;   // FUN_0015E280: a corner went through a face in this frame
    bool deep(const Obb& a, const Obb& b, const ee::V3& dir, BoxContact& out) const;   // FUN_0015E340: the boxes overlap

private:
    bool apart() const;
    Relation b_in_a_[2], a_in_b_[2];   // [0] last frame, [1] now
};

}  // namespace game
