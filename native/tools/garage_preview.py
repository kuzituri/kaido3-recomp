#!/usr/bin/env python3
"""GARAGE car placement preview with the game's own camera presets (no oracle data, read-only).

Reads the car model packages from BUILD.TOC / BUILD.DAT (through kaido_model.py), builds the
view / projection of camera preset A or B (garage.md section 6), applies the model matrix
(car Y offset -0.1756, turntable angle) and writes a flat-shaded PNG at 640x448.

Approximations (say so when quoting the output):
- triangles come from kaido_model.strips_to_tris (plain alternating strips per batch, GUESS for strip breaks);
- painter's algorithm (per-triangle sort by depth), no z-buffer, no clipping against the near plane;
- shading is a fixed Lambert term from the disc normals, not the game's light block;
- wheels: TOC 2579 tyre meshes 0/1 at GUESSED corners (x +-1.4, y 0.21, z +-0.80); the disc has them centred
  on the origin and the real corner placement is not decoded yet.

Conventions (switchable, see --help): the transform is applied in column form, handedness of the view basis (--mirror), sign of screen Y (--ydown / --yup),
and the projection scale (--fov-fy).

Usage (run from the repo root):
  python -I native/tools/garage_preview.py --cam A --angle 0
  python -I native/tools/garage_preview.py --cam A --angle 1.5708 --out build/garage_scratch
Output: build/garage_scratch/preview_<cam>_<angle>[_<tag>].png, nothing else is written.
"""
import argparse
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_model as km  # noqa: E402

from PIL import Image, ImageDraw  # noqa: E402

W, H = 640, 448
CX, CY = 2048 - 1728, 2048 - 1824.5          # screen centre from XYOFFSET (1728, 1824.5) = 2048 - centre
FX, FY = 1080.3, 985.775                      # projection row 0 / row 1 (garage.md 6)
CAMS = {
    'A': ((0.0, 1.65, 10.0), (0.0, 0.53, 0.0), 33.0),
    'B': ((0.0, 1.65, 10.0), (0.0, 0.45, 0.0), 40.0),
}
CAR_Y_OFFSET = -0.1756
WHEEL_X, WHEEL_R, WHEEL_TRACK = 1.4, 0.21, 0.80   # GUESS: wheel corners (body x -2.33..2.23, z +-0.98; wheel radius 0.21 from the disc)
LIGHT = (0.3, 0.8, 0.5)                       # fixed preview light (approximation)


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    l = math.sqrt(dot(a, a)) or 1.0
    return (a[0] / l, a[1] / l, a[2] / l)


def view_basis(eye, target, mirror):
    """Camera basis: forward f (view +Z), right r, up u. mirror flips only r (handedness test)."""
    f = norm(sub(target, eye))
    r = norm(cross((0.0, 1.0, 0.0), f))
    u = cross(f, r)                     # up from the un-mirrored basis
    if mirror:                          # mirror image: flip the right vector only (not a screen rotation)
        r = (-r[0], -r[1], -r[2])
    return f, r, u


def model_matrix_apply(p, angle):
    """Model transform: p' = Ry(angle) * (p + (0, -0.1756, 0)). Rotation about Y leaves y unchanged, so the
    order of the offset and the turn does not matter for this matrix."""
    x, y, z = p
    y = y + CAR_Y_OFFSET
    c, s = math.cos(angle), math.sin(angle)
    return (c * x + s * z, y, -s * x + c * z)


def project(p, eye, f, r, u, ydown, fx, fy):
    d = sub(p, eye)
    xv, yv, zv = dot(d, r), dot(d, u), dot(d, f)
    if zv <= 0.05:
        return None
    sx = CX + fx * xv / zv
    sy = (CY - fy * yv / zv) if not ydown else (CY + fy * yv / zv)
    return sx, sy, zv


def gather(game):
    """Return list of (positions, normals, triangles-as-index-tuples, group) for the body and wheels."""
    groups = []
    tocs = [('body', 2474), ('shared', 2479)] + [('wheel', t) for t in range(2576, 2583)]
    for label, t in tocs:
        data, _ = km.load(t, game)
        pk = km.Package(data)
        mo = km.parse_model(data, pk.offs[0])
        for m in mo['meshes']:
            for si, sp in enumerate(m.subs):
                for b in sp.batches:
                    if not b.pos:
                        continue
                    tris = km.strips_to_tris(b)
                    nrm = [(c[0] / 127.0, c[1] / 127.0, c[2] / 127.0) for c in b.nrm] if b.nrm else None
                    if label != 'wheel':
                        groups.append((label, t, m.index, si, b.pos, nrm, tris))
                        continue
                    # Wheel packages are centred on their own origin (disc); the game places them per corner
                    # (not in the disc). Only one tyre mesh per side (TOC 2579 mesh 0 = -z side, 1 = +z side),
                    # placed at GUESSED corners: x = +-WHEEL_X, y = WHEEL_R, z = side * WHEEL_TRACK.
                    if t != 2579 or m.index not in (0, 1):
                        continue
                    zside = -WHEEL_TRACK if m.index == 0 else WHEEL_TRACK
                    for xx in (-WHEEL_X, WHEEL_X):
                        shifted = [(p[0] + xx, p[1] + WHEEL_R, p[2] + zside) for p in b.pos]
                        groups.append((label, t, m.index, si, shifted, nrm, tris))
    return groups


def render(groups, cam, angle, mirror, ydown, fx, fy, wire, tag, out_dir, parts, maxedge):
    eye, target, fov = CAMS[cam]
    f, r, u = view_basis(eye, target, mirror)
    tris_draw = []
    ymin_body, ymin_wheel = None, None
    for label, t, mi, si, pos, nrm, tris in groups:
        if parts != 'all' and parts != label and not (parts == 'body' and label == 'shared'):
            continue
        wp = [model_matrix_apply(p, angle) for p in pos]
        if label == 'wheel':
            ymin_wheel = min([ymin_wheel] + [p[1] for p in wp]) if ymin_wheel is not None else min(p[1] for p in wp)
        else:
            ymin_body = min([ymin_body] + [p[1] for p in wp]) if ymin_body is not None else min(p[1] for p in wp)
        sp = [project(p, eye, f, r, u, ydown, fx, fy) for p in wp]
        for a, b, c in tris:
            if a >= len(sp) or b >= len(sp) or c >= len(sp):
                continue
            va, vb, vc = sp[a], sp[b], sp[c]
            if va is None or vb is None or vc is None:
                continue
            # strip-join artifacts: a triangle with an edge far longer than the batch's typical edge is dropped
            if maxedge > 0 and max(math.dist(pos[a], pos[b]), math.dist(pos[b], pos[c]), math.dist(pos[a], pos[c])) > maxedge:
                continue
            # flat normal from the model-space triangle, rotated like the vertices
            e1, e2 = sub(wp[b], wp[a]), sub(wp[c], wp[a])
            n = norm(cross(e1, e2))
            lam = abs(dot(n, norm(LIGHT)))
            shade = int(255 * min(1.0, 0.25 + 0.75 * lam))
            depth = (va[2] + vb[2] + vc[2]) / 3.0
            tris_draw.append((depth, [(va[0], va[1]), (vb[0], vb[1]), (vc[0], vc[1])], shade, label))
    img = Image.new('RGB', (W, H), (16, 16, 24))
    d = ImageDraw.Draw(img)
    tris_draw.sort(key=lambda x: -x[0])      # far first
    for depth, pts, shade, label in tris_draw:
        col = (shade, shade, int(shade * 0.9)) if label != 'wheel' else (shade, int(shade * 0.7), int(shade * 0.3))
        if wire:
            d.line(pts + [pts[0]], fill=col, width=1)
        else:
            d.polygon(pts, fill=col)
    # reference: image centre cross and the lowest body / wheel points (ground check)
    d.line([(W // 2 - 6, CY), (W // 2 + 6, CY)], fill=(255, 0, 0))
    d.line([(CX, H // 2 - 6), (CX, H // 2 + 6)], fill=(255, 0, 0))
    os.makedirs(out_dir, exist_ok=True)
    name = 'preview_%s_%s%s.png' % (cam, ('%.4f' % angle).rstrip('0').rstrip('.'), ('_' + tag) if tag else '')
    path = os.path.join(out_dir, name)
    img.save(path)
    xs = [p[0] for _, pts, _, _ in tris_draw for p in pts]
    ys = [p[1] for _, pts, _, _ in tris_draw for p in pts]
    if xs:
        print('%s: tris=%d  screen bbox x %.0f..%.0f  y %.0f..%.0f  ymin body %.3f wheel %s' % (
            path, len(tris_draw), min(xs), max(xs), min(ys), max(ys), ymin_body,
            '%.3f' % ymin_wheel if ymin_wheel is not None else 'n/a'))
    return path


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default='game')
    ap.add_argument('--cam', default='A', choices=sorted(CAMS))
    ap.add_argument('--angle', type=float, nargs='+', default=[0.0], help='turntable angles (rad), e.g. 0 1.5708 -1.5708')
    ap.add_argument('--mirror', action='store_true', help='flip the camera right vector (handedness test)')
    ap.add_argument('--ydown', action='store_true', help='screen y grows with world +Y (default: world +Y is screen up)')
    ap.add_argument('--fov-fy', choices=['fixed', 'square'], default='fixed', help='fixed: fx 1080.3 / fy 985.775 (garage.md 6); square: fy = fx (square pixels)')
    ap.add_argument('--parts', default='all', choices=['all', 'body', 'wheel'])
    ap.add_argument('--maxedge', type=float, default=1.0, help='drop triangles with an edge longer than this (model units, 0 = keep all)')
    ap.add_argument('--wire', action='store_true', help='wireframe instead of flat-shaded fill')
    ap.add_argument('--tag', default='', help='suffix for the file name')
    ap.add_argument('--out', default='build/garage_scratch')
    a = ap.parse_args(argv)
    if os.path.isabs(a.out):
        out = os.path.normpath(a.out)
    else:
        out = os.path.normpath(os.path.join(os.getcwd(), a.out))
    if not os.path.abspath(out).startswith(os.path.abspath(os.path.join(os.getcwd(), 'build')) + os.sep):
        print('refusing to write outside build/'); return 1
    fx, fy = FX, FY
    if a.fov_fy == 'square':
        fy = fx
    groups = gather(a.game)
    for ang in a.angle:
        render(groups, a.cam, ang, a.mirror, a.ydown, fx, fy, a.wire, a.tag, out, a.parts, a.maxedge)
    return 0


if __name__ == '__main__':
    sys.exit(main())
