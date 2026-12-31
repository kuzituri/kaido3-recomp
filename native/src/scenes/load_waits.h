#pragma once
// Loading times of the original. The game shows black screens, a ring or a still picture while it reads the disc; the native
// build has its data at once or a few frames later. Comparison runs keep the times of the original, so that their frames meet
// those of PCSX2_ref; a normal run goes on as soon as the data is there. Fades and entry animations are not waits.
#include <cstdint>

namespace load_waits {

// Set once at the start (main.cpp): --fixed-step and --input-script runs keep the waits, --load-waits on|off overrides it.
inline bool reference = true;

// --film-delay N (comparison runs only): the preview film of a course starts N frames later (earlier when negative). Its start in
// PCSX2_ref differs by a few frames from run to run; N brings the film of one capture in step with the page over it.
inline int film_delay = 0;

// A time in frames: that of the original, or the shortest one that a normal run needs.
inline int64_t frames(int64_t original, int64_t shortest = 0) { return reference ? original : shortest; }

}  // namespace load_waits
