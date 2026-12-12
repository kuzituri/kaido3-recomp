#!/usr/bin/env python3
"""KAIDO course (TEST COURSE oval) section decoder - read-only prototype.

Reads TOC entries 14188..14233 from game/BUILD.TOC + BUILD.DAT at run time (no game bytes stored here).
Spec: native/docs/scenes/race_start.md section 9 (course format).
Usage (repo root):  python -I native/tools/kaido_course.py --summary
                    python -I native/tools/kaido_course.py --top build/native_ref/re/race/top.png
"""
import argparse, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_extract as kx   # noqa: E402
import kaido_model as km     # noqa: E402

COURSE_BASE = 14188          # TEST COURSE (oval) group: 14188 hdr, 14189 .., 14193..14233 = 41 sections


def load_entry(i, game='game'):
    toc = kx.Toc(os.path.join(game, 'BUILD.TOC'))
    with open(os.path.join(game, 'BUILD.DAT'), 'rb') as f:
        return kx.read_entry(f, toc, i)


def find_chains(d):
    """Return list of (start, end) of DMA chains whose first payload is STCYCL(2,2) + UNPACK V4-32 x2 @0x8000."""
    out, j, n = [], 0, len(d)
    while j + 32 <= n:
        tag = struct.unpack_from('<Q', d, j)[0]
        w = struct.unpack_from('<2I', d, j + 16)
        if (tag >> 28) & 7 == 1 and (tag & 0xFFFF) and w == (0x01000202, 0x6C028000):
            s, o = j, j
            while o + 32 <= n:
                t = struct.unpack_from('<Q', d, o)[0]
                q, tid = t & 0xFFFF, (t >> 28) & 7
                if tid == 1 and q and struct.unpack_from('<2I', d, o + 16) == (0x01000202, 0x6C028000):
                    o += 16 + 16 * q
                else:
                    break
            end = o + 16          # the end tag (id 6, qwc 0)
            out.append((s, end))
            j = end
        else:
            j += 16
    return out


def decode_chain(d, s, e):
    sp = km.SubPart(s - 0x30, 0, s - 0x30, (e - s) // 16)
    km._decode_batches(d, sp)
    return [b for b in sp.batches if b.pos]


def section_objects(d):
    objs = []
    for s, e in find_chains(d):
        hdr = struct.unpack_from('<4I', d, s - 0x30)
        bb = struct.unpack_from('<8f', d, s - 0x20)
        objs.append(dict(start=s, end=e, hdr=hdr, bbox=bb, batches=decode_chain(d, s, e)))
    return objs


def main(a=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--summary', action='store_true')
    ap.add_argument('--top', help='top view PNG')
    ap.add_argument('--game', default='game')
    ns = ap.parse_args(a)
    allv = []
    for i in range(COURSE_BASE + 5, COURSE_BASE + 46):
        d = load_entry(i, ns.game)
        objs = section_objects(d)
        nb = sum(len(o['batches']) for o in objs)
        nv = sum(len(b.pos) for o in objs for b in o['batches'])
        if ns.summary:
            print(i, len(d), 'objs', len(objs), 'batches', nb, 'verts', nv)
        for o in objs:
            for b in o['batches']:
                allv += b.pos
    if ns.top:
        from PIL import Image
        xs = [v[0] for v in allv]; zs = [v[2] for v in allv]
        x0, x1, z0, z1 = min(xs), max(xs), min(zs), max(zs)
        print('bbox x', x0, x1, 'z', z0, z1, 'n', len(allv))
        W = 1200; sc = W / (x1 - x0); H = int((z1 - z0) * sc) + 1
        im = Image.new('L', (W, H))
        px = im.load()
        for v in allv:
            px[min(W - 1, int((v[0] - x0) * sc)), min(H - 1, int((v[2] - z0) * sc))] = 255
        im.save(ns.top)


if __name__ == '__main__':
    main()


def tim2_pics(d, a, b):
    """TIM2 file at d[a:b]; format 1 = 128-byte aligned (pictures start at +0x80), format 0 = +0x10."""
    t = d[a:b]
    assert t[:4] == b'TIM2'
    cnt = struct.unpack_from('<H', t, 6)[0]
    pos = 0x80 if t[5] == 1 else 0x10
    pics = []
    for _ in range(cnt):
        total, cl, im = struct.unpack_from('<3I', t, pos)
        hs, ncol = struct.unpack_from('<2H', t, pos + 12)
        w, h = struct.unpack_from('<2H', t, pos + 0x14)
        tex0 = struct.unpack_from('<Q', t, pos + 0x18)[0]
        pics.append(dict(offset=pos, total=total, clut_size=cl, img_size=im, hdr_size=hs, clut_colors=ncol,
                         width=w, height=h, tex0=tex0, mips=t[pos + 0x11], img_type=t[pos + 0x13],
                         psm={3: 0x00, 4: 0x14, 5: 0x13}[t[pos + 0x13]]))  # TIM2 image type; the TEX0 PSM field is not reliable here
        pos += total
        if t[5] == 1:
            pos = (pos + 0x7F) & ~0x7F
    return t, pics


def decode_pic(t, p):
    """TIM2 picture -> (w, h, rgba). CLUT entry size comes from clut_type (1: 16 bit, 2: 24 bit, 3: 32 bit); the
    clut_size field includes padding (0x80 for 16 colours)."""
    base = p['offset']
    clut_type = t[base + 0x12]
    esz = {1: 2, 2: 3, 3: 4}[clut_type]
    clut_off = base + p['total'] - p['clut_size']
    clut = []
    for i in range(p['clut_colors']):
        b = t[clut_off + esz * i: clut_off + esz * i + esz]
        if esz == 4:
            clut.append((b[0], b[1], b[2], min(255, b[3] * 2)))
        elif esz == 3:
            clut.append((b[0], b[1], b[2], 255))
        else:
            v = b[0] | b[1] << 8
            clut.append(((v & 31) << 3, (v >> 2) & 0xF8, (v >> 7) & 0xF8, 255 if v & 0x8000 else 0))
    if p['clut_colors'] == 256:
        clut = kx.unswizzle_clut256(clut)
    w, h, img = p['width'], p['height'], base + p['hdr_size']
    out = bytearray(w * h * 4)
    for i in range(w * h):
        if p['psm'] == 0x13:
            ix = t[img + i]
        else:
            ix = (t[img + i // 2] >> 4) if i & 1 else (t[img + i // 2] & 15)
        out[4 * i:4 * i + 4] = bytes(clut[ix])
    return w, h, bytes(out)


def decode_pics(d, a, b):
    t, pics = tim2_pics(d, a, b)
    return [decode_pic(t, p) for p in pics]


def decode_chain2(d, s, e):
    """Own chain decoder (keeps the V4-8 slot). -> list of dict(bmin,bmax,n,pos,uv,col). One DMA CNT packet = one batch.
    Slot layout (CL=4,WL=1): +2 position V3-32, +3 UV V2-16 (s16/4096), +5 V4-8 (4 bytes, byte 0 bit 0 = strip flag GUESS)."""
    out = []
    o = s
    while o < e:
        tag = struct.unpack_from('<Q', d, o)[0]
        qwc, tid = tag & 0xFFFF, (tag >> 28) & 7
        po, pe = o + 16, o + 16 + qwc * 16
        b = dict(pos=[], uv=[], col=[], bmin=None, bmax=None, n=0)
        cur = po
        while cur < pe:
            v = struct.unpack_from('<I', d, cur)[0]
            cur += 4
            cmd, num, imm = (v >> 24) & 0x7F, (v >> 16) & 0xFF, v & 0xFFFF
            if cmd & 0x60 == 0x60:
                comps, bits = (cmd >> 2 & 3) + 1, (32, 16, 8, 5)[cmd & 3]
                nb = (num * comps * bits + 31) // 32 * 4
                addr = imm & 0x3FF
                if cmd & 15 == 12 and addr == 0 and num == 2:
                    q0 = struct.unpack_from('<3f', d, cur)
                    q1 = struct.unpack_from('<3fI', d, cur + 16)
                    b['bmin'], b['bmax'], b['n'] = q0, q1[:3], q1[3] & 0x7FFF
                elif cmd & 15 == 8 and addr % 4 == 2:
                    b['pos'] = [struct.unpack_from('<3f', d, cur + 12 * i) for i in range(num)]
                elif cmd & 15 == 5 and addr % 4 == 3:
                    b['uv'] = [struct.unpack_from('<2h', d, cur + 4 * i) for i in range(num)]
                elif cmd & 15 == 14 and addr % 4 == 1:
                    b['col'] = [d[cur + 4 * i:cur + 4 * i + 4] for i in range(num)]
                cur = (cur + nb + 3) & ~3
        if b['pos']:
            out.append(b)
        o = pe
    return out


def load_section(i, game='game'):
    """-> (descriptors, objects). descriptor = (type, kind, ee_addr); object = dict(hdr, bbox, batches)."""
    d = load_entry(i, game)
    n = struct.unpack_from('<I', d, 0)[0]
    descs = [struct.unpack_from('<3I', d, 16 * (k + 1)) for k in range(n)]
    objs = []
    for s, e in find_chains(d):
        objs.append(dict(hdr=struct.unpack_from('<3I', d, s - 0x30), batches=decode_chain2(d, s, e)))
    return descs, objs
