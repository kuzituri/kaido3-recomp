remote\ - remote test requests for kaido3 (used with run_watch.bat)

Start run_watch.bat once and leave its window open. It checks this folder every 3 s.

Request files: remote\req-<id>.txt, one KEY=VALUE per line. The oldest one is taken, renamed to
req-<id>.running and run. Only keys matching ^PS2X_[A-Z0-9_]+$ are applied; other lines are ignored.
PS2X_GS_BACKEND defaults to gl and PS2X_FPS_LOG is always 1. PS2X_EXIT_AFTER_VSYNC or
PS2X_EXIT_AFTER_SECONDS is required (default: 120 s wall clock).

Results: remote\<id>\ holds request.txt, run.log, run_err.log and done.txt (exit code, killed flag,
start/end time, applied env, ignored lines, and BUILD_INFO). done.txt is written last.
Hard timeout: EXIT_AFTER_SECONDS + 60 s, or 180 s with only EXIT_AFTER_VSYNC; the game is killed then.

Normally you do not write these files yourself: scripts\haswell_run.ps1 on the development PC does.
