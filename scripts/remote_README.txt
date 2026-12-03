remote\ - remote test requests for kaido3 (used with run_watch.bat)

Start run_watch.bat once and leave its window open. It checks this folder every 3 s.

Request files: remote\req-<id>.txt, one KEY=VALUE per line. The oldest one is taken, renamed to
req-<id>.running and run. Only keys matching ^PS2X_[A-Z0-9_]+$ are applied; other lines are ignored.
PS2X_GS_BACKEND defaults to gl and PS2X_FPS_LOG is always 1. PS2X_EXIT_AFTER_VSYNC or
PS2X_EXIT_AFTER_SECONDS is required (default: 120 s wall clock).

Results: remote\<id>\ holds request.txt, run.log, run_err.log and done.txt (exit code, killed flag,
start/end time, applied env, ignored lines, and BUILD_INFO). done.txt is written last.
Hard timeout: EXIT_AFTER_SECONDS + 60 s, or 180 s with only EXIT_AFTER_VSYNC; the game is killed then.

CPU fields in done.txt (both runners): cpu_sec = user+kernel CPU time of the game process (all threads),
wall_sec = start to exit, cpu_pct_core, cpu_pct_machine, cores. WATCHER_VERSION=<n> is the first line
(version 2 and later have the native runner and CPU fields; a done.txt without it comes from an old watcher).

Native runner: add PS2X_RUN_NATIVE=1 to a request. The watcher then runs kaido_native.exe from this folder:
kaido_native.exe --game <folder>\game --frames N --stats, with N = PS2X_EXIT_AFTER_FRAMES (default 992).
Its stdout (fps lines and the summary) goes to run.log. No other PS2X_ variables are passed to it.
Haswell PC: after haswell_watch.ps1 is updated, restart run_watch.bat, or the old watcher is still running.

PS2X_PROBE=1 writes done.txt at once without running anything (it reports WATCHER_VERSION). Old watchers
ignore it and run the game, so send it with PS2X_EXIT_AFTER_SECONDS=1.

Normally you do not write these files yourself: scripts\haswell_run.ps1 on the development PC does
(-Native for the native runner).
