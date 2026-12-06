#!/usr/bin/env python3
"""Reference implementation of the EE tyre/rim vertex rewrite of KAIDO3 (FUN_0017d2b0, FUN_0017dcb0)
and of the wheel placement (FUN_00361030) for the GARAGE car.  Reads everything from the game data at
run time (car DB TOC 2870, tyre / rim packages); nothing is stored.  Spec: native/docs/oracle_3d_audit.md 12.

  python -I native/tools/tyre_rewrite.py [--car 247] [--game game]     # prints the parameters + the placement
"""
import argparse
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_model as km  # noqa: E402

DB_TOC, REC = 2870, 0x1C00
FRONT, REAR = 0xBD4, 0x1360          # tyre records inside a car DB record (FUN_00185e90)


def game_sincos(a):
    """The game's own sin/cos (FUN_00141660 behind FUN_00141870 / FUN_00141950, rotation matrices), float32:
    cos = odd polynomial of x = pi/2 - |a| (coefficients = 4 floats at VA 0x395600 of SLPM_660.22, the sine series),
    sin = sqrt(1 - cos^2) (sign of a).  For |a| < ~1e-3 rad the cancellation in 1 - cos^2 quantises the result:
    a = 0.022529 deg -> sin = 0 exactly, a = 0.067587 deg -> 0.068528 deg.  This is the cause of the oracle toe values
    (rear 0, front 0.068528 deg instead of 0.0225 / 0.0676, audit 13.6).  Returns (sin, cos).
    FACT for the toe values (both reproduced); the exact term order of the VU0 macro code is approximated (camber 2 deg
    comes out 1.9998 instead of 2.0001, below 6e-6 rad)."""
    import numpy as np
    f = np.float32
    C0, C1, C2, C3 = (f(1.0) * f(v) for v in struct.unpack('<4f', _elf_read(0x395600, 16)))
    pih = f(1.5707964)
    a = f(a)
    x = f(a + pih) if a < 0 else f(pih - a)
    z = f(x * x)
    t3 = f(C3 * z)
    t2 = f(f(C2 * z) * z)
    t1 = f(f(f(C1 * z) * z) * z)
    t0 = f(f(f(f(C0 * z) * z) * z) * z)
    c = f(f(f(f(f(1) + t3) + t2) + t1) + t0)
    c = f(c * x)
    s = f(np.sqrt(f(f(1) - f(c * c))))
    return (float(-s) if a < 0 else float(s)), float(c)


_ELF = None


def _elf_read(va, n, path='game/SLPM_660.22'):
    """Read n bytes at virtual address va of the game ELF (PT_LOAD segments)."""
    global _ELF
    if _ELF is None:
        d = open(path, 'rb').read()
        phoff, phes, phnum = struct.unpack_from('<I', d, 0x1c)[0], struct.unpack_from('<H', d, 0x2a)[0], struct.unpack_from('<H', d, 0x2c)[0]
        _ELF = (d, [struct.unpack_from('<8I', d, phoff + i * phes) for i in range(phnum)])
    d, segs = _ELF
    for t, off, v, _p, fsz, msz, _fl, _al in segs:
        if t == 1 and v <= va < v + fsz:
            return d[off + va - v: off + va - v + n]
    raise KeyError(hex(va))


def car_record(car, game='game'):
    d, _ = km.load(DB_TOC, game)
    return d[car * REC:(car + 1) * REC]


def tyre_params(rec, rear=False):
    """P = (rim inch, tyre width m, rim width inch, aspect) from the tyre record (+0x50, +0x30, +0x58, +0x54)."""
    b = REAR if rear else FRONT
    f = lambda o: struct.unpack_from('<f', rec, b + o)[0]
    return (f(0x50), f(0x30), f(0x58), f(0x54))


def rewrite(pos, flags, P, side, variant):
    """FUN_0017d2b0 on one sub-part: pos = [(x,y,z)], flags = per-vertex u16 (extended header).
    side: 1 -> z offsets are added, 0 -> subtracted.  variant: 0 = rim model (ref 13 in), 1 = tyre model (ref 10 in)."""
    W = P[1] * 1000.0
    rim = P[0] * 2.54
    f19 = ((W - 135) / 2) / 1000
    f18 = (((P[2] - 4) / 2) * 2.54) / 100
    f27 = rim + (((W / 10) * P[3] * 100) / 100) * 2
    f20, f24, f21, f22 = f27 - 4, rim - 8, rim - 2, rim + 4
    v = variant
    out = []
    for (x, y, z), fl in zip(pos, flags):
        if fl & 2:
            z = z + f19 if side == 1 else z - f19
        if fl & 4:
            z *= W / 135
        if fl & 8:
            z = z + f18 if side == 1 else z - f18
        if fl & 0x10:
            z *= P[2] / 4
        s = 1.0
        if fl & 0x20:
            s *= f27 / (50.57 if v == 0 else 42.95)
        if fl & 0x40:
            s *= f20 / (46.57 if v == 0 else 38.95)
        if fl & 0x80:
            s *= f24 / (25.02 if v == 0 else 17.4)
        if fl & 0x100:
            s *= f21 / (31.02 if v == 0 else 23.4)
        if fl & 0x200:
            s *= P[0] / (13 if v == 0 else 10)
        if fl & 0x400:
            s *= f22 / (37.02 if v == 0 else 29.4)
        out.append((x * s, y * s, z))
    return out


def sub_flags(d, sub):
    """Per-vertex flag u16 array of a sub-part with the extended header (sequential over all batches)."""
    q = sub.off
    ex = struct.unpack_from('<I', d, q + 0xA0)[0]
    return struct.unpack_from('<%dH' % (ex // 2), d, q + 0xB0)


def sub_positions(sub):
    return [p for b in sub.batches for p in b.pos]


def tyre_mesh(toc, mesh, P, side, game='game'):
    """Rewritten vertices of every sub-part of a tyre mesh (tyre packages 2578..2581)."""
    d, _ = km.load(toc, game)
    mo = km.parse_model(d, km.Package(d).offs[0])
    me = next(m for m in mo['meshes'] if m.index == mesh)
    res = []
    for sp in me.subs:
        pos = sub_positions(sp)
        res.append(rewrite(pos, sub_flags(d, sp)[:len(pos)], P, side, 1))
    return res


def rim_mesh(toc, P, side=0, game='game'):
    """Rim: lerp(mesh0, mesh1, (P0-13)/7) per vertex (FUN_0017dcb0) and then the rewrite with variant 0."""
    d, _ = km.load(toc, game)
    mo = km.parse_model(d, km.Package(d).offs[0])
    m0, m1 = mo['meshes'][0], mo['meshes'][1]
    t = (P[0] - 13) / 7
    res = []
    for s0, s1 in zip(m0.subs, m1.subs):
        a, b = sub_positions(s0), sub_positions(s1)
        mix = [tuple(p[i] * (1 - t) + q[i] * t for i in range(3)) for p, q in zip(a, b)]
        res.append(rewrite(mix, sub_flags(d, s0)[:len(mix)], P, side, 0))
    return res


def placement(rec, ride=(0, 0), camber_steps=(0, 0), toe_steps=(0, 0)):
    """FUN_00361030: hub positions / camber / toe in degrees.  ride = save-car bytes 0x62,0x63;
    camber_steps = bytes 0x5a,0x5b; toe_steps = bytes 0x58,0x59 (signed)."""
    f = lambda o: struct.unpack_from('<f', rec, o)[0]
    wb, trA, trB = f(0x218), f(0x21C), f(0x220)
    Rf, Rr = f(FRONT + 0x2C), f(REAR + 0x2C)
    cam0 = camber_steps[0] * 0.25 + f(0x60)
    cam1 = camber_steps[1] * 0.25 + f(0xA0)
    toe0 = f(0x64) + math.degrees(math.atan((toe_steps[0] / 2) / (Rf * 2 * 1000)))
    toe1 = f(0xA4) + math.degrees(math.atan((toe_steps[1] / 2) / (Rr * 2 * 1000)))
    # what the game's float32 sin/cos actually produces for those angles (the oracle values): see game_sincos
    toe_game = tuple(math.degrees(math.atan2(*game_sincos(math.radians(t)))) for t in (toe0, toe1))
    return {'wheelbase': wb, 'track_axle0': trA, 'track_axle1': trB, 'R_front': Rf, 'R_rear': Rr,
            'hub_x': (wb / 2, -wb / 2), 'hub_z': (trA / 2, trB / 2), 'hub_y_car': (Rf, Rr),
            'camber_deg': (cam0, cam1), 'toe_deg': (toe0, toe1), 'toe_deg_game': toe_game,
            'body_y': ((ride[0] * 0.006 + Rf) + (ride[1] * 0.006 + Rr)) / 2}


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--car', type=int, default=247)
    ap.add_argument('--game', default='game')
    a = ap.parse_args()
    rec = car_record(a.car, a.game)
    print('front P', tyre_params(rec), 'rear P', tyre_params(rec, True))
    print(placement(rec, camber_steps=(-4, -7)))
