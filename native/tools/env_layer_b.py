#!/usr/bin/env python3
"""GARAGE env layer B (GS 16128, CT32 128x128): procedural 3-light Phong (exponent 32) sphere map of FUN_001A22E0.

Everything comes from the game ELF at run time: light directions 0x3CA9D0.. (unnormalised, 3 x qw), light colours
0x3CAA00.. (3 x qw), camera preset A 0x3CAB00 (eye, target).  Per pixel (FUN_001A1EA0 / FUN_001A1D80, VU0 macro code):
  N = (u, v, -sqrt(1-u^2-v^2)) inside the unit disc (u, v accumulate in float32 from -1 in steps 1/((w-1)/2+1), added BEFORE
  each pixel); N1 = N . Mrot; d_j = N1 . Lcol_j; all d < 0 -> black; lit_j = clamp(10000 d_j, 0, 1);
  R_j = L_j - 2 d_j N1; s_j = clamp((R_j . E) lit_j, 0, 1)^32; rgb = trunc(min(255, 255 sum s_j C_j)); word alpha 0x80.
How the effective vectors follow from the game data (found by fitting the host dump, then matched to the tables, FACT within
the fit tolerance; the ctx+0x40/0x130/0xB0/0x180 writers were NOT located statically):
  L_j = normalize(-table_dir_j) (the 'toward the light' vectors of the VU light matrix), M = diag(1,-1,1) x ViewRot(preset A),
  E = (0, 0, 1) in the same space, C_j = light colour rows (0.5, 0.5, 0.0).
Alpha: the dump has A = 128 everywhere including outside the disc (FUN_001A2640 writes 0 there); the pass that sets it was not
found, this tool writes 0x80 for every pixel (matches the dump).
  python -I native/tools/env_layer_b.py [--compare]   # --compare needs build/native_ref/trace_garage_gt5 (host dump)
"""
import argparse
import os
import struct
import sys

import numpy as np

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
f32 = np.float32


def elf_reader(path):
    d = open(path, 'rb').read()
    phoff, phes, phnum = struct.unpack_from('<I', d, 0x1c)[0], struct.unpack_from('<H', d, 0x2a)[0], struct.unpack_from('<H', d, 0x2c)[0]
    segs = [struct.unpack_from('<8I', d, phoff + i * phes) for i in range(phnum)]

    def rd(va, n):
        for t, off, v, _p, fsz, _m, _fl, _al in segs:
            if t == 1 and v <= va < v + fsz:
                return d[off + va - v: off + va - v + n]
        raise KeyError(hex(va))
    return rd


def scene_vectors(rd):
    fl = lambda va, n: struct.unpack('<%df' % n, rd(va, 4 * n))
    dirs = [np.array(fl(0x3CA9D0 + 16 * i, 3), float) for i in range(3)]
    cols = [np.array(fl(0x3CAA00 + 16 * i, 3), float) for i in range(3)]
    eye, tgt = np.array(fl(0x3CAB00, 3), float), np.array(fl(0x3CAB10, 3), float)
    L = [-x / np.linalg.norm(x) for x in dirs]
    # view rotation (row vectors): z = forward-flipped as in the VU view matrix (qw17..20): rows x, y, z with y,z negated
    fwd = (tgt - eye) / np.linalg.norm(tgt - eye)
    zax = -fwd
    xax = np.cross(np.array([0, 1.0, 0]), zax)
    xax /= np.linalg.norm(xax)
    yax = np.cross(zax, xax)
    V = np.stack([xax, -yax, -zax]).T        # rows: (1,0,0), (0,-0.9938,-0.1113), (0,0.1113,-0.9938)
    return L, cols, V


def render(L, cols, V, w=128, h=128):
    F = np.diag([1.0, -1.0, 1.0])
    Leff = [(F @ V @ l).astype(np.float32) for l in L]
    E = np.array([0, 0, 1], np.float32)
    C = [c.astype(np.float32) for c in cols]
    s = f32(1) / (f32((w - 1) / 2.0) + f32(1))
    u = np.empty(w, np.float32)
    acc = f32(-1)
    for i in range(w):
        acc = f32(acc + s)
        u[i] = acc
    U, Vv = np.meshgrid(u, u)
    q = f32(1) - (U * U + Vv * Vv)
    inside = q >= 0
    N = np.stack([U, Vv, -np.sqrt(np.where(inside, q, 0)).astype(np.float32)], -1)
    d = [N @ l for l in Leff]
    black = (d[0] < 0) & (d[1] < 0) & (d[2] < 0)
    rgb = np.zeros((h, w, 3), np.float32)
    for j in range(3):
        lit = np.clip(d[j] * f32(10000), 0, 1)
        R = Leff[j][None, None, :] - f32(2) * d[j][..., None] * N
        x = np.clip((R @ E) * lit, 0, 1)
        x = x ** 32
        rgb += x[..., None] * C[j][None, None, :]
    out = np.zeros((h, w, 4), np.uint8)
    val = np.minimum(rgb * f32(255), f32(255)).astype(np.uint8)
    out[..., :3] = np.where((inside & ~black)[..., None], val, 0)
    out[..., 3] = 0x80
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--elf', default=os.path.join(REPO, 'game', 'SLPM_660.22'))
    ap.add_argument('--compare', action='store_true')
    a = ap.parse_args()
    L, cols, V = scene_vectors(elf_reader(a.elf))
    img = render(L, cols, V)
    print('rendered 128x128, max rgb', img[..., :3].max(), 'non-zero', int((img[..., 0] > 0).sum()))
    if a.compare:
        D = os.path.join(REPO, 'build', 'native_ref', 'trace_garage_gt5')
        host = open(os.path.join(D, 'host.bin'), 'rb').read()
        r = [tuple(map(int, l.split())) for l in open(os.path.join(D, 'host_index.txt'))]
        r = [x for x in r if x[1] == 2158 and x[2] == 16128][0]
        t = np.frombuffer(host[r[9]:r[9] + r[10]], np.uint8).reshape(128, 128, 4)
        dif = np.abs(img.astype(int) - t.astype(int))
        print('exact bytes %d of %d, max diff %d, pixels with diff>1: %d' % ((dif == 0).sum(), dif.size, dif.max(), int((dif.max(-1) > 1).sum())))
    return 0


if __name__ == '__main__':
    sys.exit(main())
