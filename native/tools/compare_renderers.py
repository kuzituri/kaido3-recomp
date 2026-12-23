"""Runs kaido_native twice (two exes and / or two option sets) over fixed cases and compares the captured frames byte by byte.

Used to check a renderer change against the build before it, or Direct3D 12 against Vulkan (--driver); no PCSX2 needed:
  python -I native/tools/compare_renderers.py --work DIR --a "EXE [options]" --b "EXE [options]" [--cases test,movie,...]
Captures go to DIR/<label>/<case>/. A finished capture (DONE file) with the same label is reused, so give a new --a-label or
--b-label when the exe changes. Exit code 0 = every case is within --max-diff (default 0) and has the expected frames.
"""
import argparse
import shlex
import subprocess
import sys
from pathlib import Path

import numpy as np

REPO = Path(__file__).resolve().parents[2]
MEMCARD = "build/native_ref/save_snapshot/mc0"
GARAGE = "20:start:150,26:cross:150,31:cross:150,34:cross:150"
RACE = (GARAGE + ",38:right:150,40:cross:150,43:right:150,45:right:150,47:right:150,49:right:150,52:cross:150,57:cross:150,"
        "63:cross:150,68:cross:150,72:r2=255:30000,82:lx=0:2500,86:lx=255:2500,90:l2=255:3000,94:r2=255:8000")
# name: (options, first captured frame, frame count)
CASES = {
    "test": (["--scene", "test"], 0, 20),
    "movie": ([], 0, 400),
    "menus": (["--input-script", GARAGE], 1150, 2272),
    "garage3d": (["--dev-garage3d"], 0, 10),
    "devrace": (["--dev-race"], 0, 6),
    "devraceraw": (["--dev-race-raw"], 0, 6),
    "tuneup": (["--input-script", RACE], 2272, 4600),
    "drive": (["--input-script", RACE], 4600, 6100),
}


def capture(cmd, label, case, work, timeout):
    opts, first, end = CASES[case]
    out = work / label / case
    done = out / "DONE"
    if done.exists():
        return out
    out.mkdir(parents=True, exist_ok=True)
    words = shlex.split(cmd, posix=False)
    args = [str((REPO / words[0]).resolve())] + words[1:] + ["--fixed-step", "--no-audio", "--frames", str(end), "--capture-from",
                                                             str(first), "--capture-dir", str(out), "--memcard", MEMCARD] + opts
    log = work / label / (case + ".log")
    with open(log, "w", encoding="utf-8") as f:
        rc = subprocess.run(args, cwd=REPO, stdout=f, stderr=subprocess.STDOUT, timeout=timeout).returncode
    if rc != 0:
        raise SystemExit(f"{label}/{case}: exit code {rc}, see {log}")
    done.write_text("ok")
    return out


def pixels(path):
    return np.frombuffer(path.read_bytes()[-640 * 448 * 3:], np.uint8)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--work", required=True, type=Path)
    p.add_argument("--a", required=True)
    p.add_argument("--b", required=True)
    p.add_argument("--a-label", default="a")
    p.add_argument("--b-label", default="b")
    p.add_argument("--cases", default=",".join(CASES))
    p.add_argument("--max-diff", type=int, default=0)
    p.add_argument("--timeout", type=int, default=900)
    a = p.parse_args()
    ok = True
    for case in a.cases.split(","):
        da = capture(a.a, a.a_label, case, a.work, a.timeout)
        db = capture(a.b, a.b_label, case, a.work, a.timeout)
        na = sorted(x.name for x in da.glob("*.ppm"))
        nb = sorted(x.name for x in db.glob("*.ppm"))
        want = CASES[case][2] - CASES[case][1]
        same = 0
        worst = (0, 0, "-")   # max difference, bytes that differ, frame
        over1 = 0
        distinct = set()
        for n in na:
            if n not in nb:
                continue
            x, y = pixels(da / n), pixels(db / n)
            distinct.add(hash(x.tobytes()))
            d = np.abs(x.astype(np.int16) - y)
            m = int(d.max())
            same += m == 0
            over1 += int((d > 1).sum())
            worst = max(worst, (m, int((d > 0).sum()), n))
        good = na == nb and len(na) == want and worst[0] <= a.max_diff
        ok &= good
        print(f"{case}: {'OK' if good else 'DIFF'} frames {len(na)}/{len(nb)} (want {want}, {len(distinct)} distinct), identical {same}, "
              f"worst max {worst[0]} in {worst[1]} bytes at {worst[2]}, bytes over 1 LSB {over1}", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
