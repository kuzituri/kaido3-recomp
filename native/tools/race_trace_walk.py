#!/usr/bin/env python3
"""Walk the VIF1 DMA chain of one traced race vsync (PS2X_TRACE_DMASRC ch=1 chain records + an RDRAM dump) and match each VU1 course batch
to (a) the material block the game UNPACKs to VU1 data address 0x35 (21 qwords: matrix + GS A+D list TEX0/TEX1/CLAMP/ALPHA/TEST ...) and
(b) the file object (position payload hash against game sections 14193..14233).  Offline analysis only; nothing from the game is stored.
  python -I native/tools/race_trace_walk.py ERR RDRAM VSYNC OUT.json      (repo root, game/ present)
"""
import json, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_course as C

REGN = {0x06: 'TEX0', 0x14: 'TEX1', 0x08: 'CLAMP', 0x42: 'ALPHA', 0x47: 'TEST', 0x4c: 'FRAME', 0x3b: 'TEXA', 0x3d: 'FOGCOL', 0x4e: 'ZBUF'}

def main():
    err, ram, vs, out = sys.argv[1:5]
    t = open(err, errors='replace').read()
    R = open(ram, 'rb').read()
    tags = [(int(m[1], 16), int(m[2]), int(m[3]), int(m[4], 16)) for m in
            re.finditer(r'DMASRC chain vsync=%s ch=1 tag=(0x[0-9a-f]+) id=(\d+) qwc=(\d+) addr=(0x[0-9a-f]+)' % vs, t)]
    idx = {}
    for sec in range(14193, 14234):
        descs, objs = C.load_section(sec)
        for oi, (dsc, o) in enumerate(zip(descs, objs)):
            for bi, b in enumerate(o['batches']):
                key = b''.join(struct.pack('<3f', *p) for p in b['pos'])
                idx.setdefault(key, []).append((sec, oi, bi, dsc[0], dsc[1]))
    mat = None       # last material block (dict) and its raw qwords
    batches = []
    pos = None; tagcnt = None; n = None
    for (tag, tid, qwc, addr) in tags:
        q = struct.unpack_from('<2Q', R, tag)
        dat = tag + 16 if tid in (0, 1, 2, 5, 6, 7) else addr
        words = [q[1] & 0xFFFFFFFF, q[1] >> 32] + (list(struct.unpack_from('<%dI' % (qwc * 4), R, dat)) if qwc else [])
        i = 0
        while i < len(words):
            v = words[i]; i += 1
            cmd, num, imm = (v >> 24) & 0x7F, (v >> 16) & 0xFF, v & 0xFFFF
            if cmd & 0x60 == 0x60:
                comps, bits = ((cmd >> 2) & 3) + 1, (32, 16, 8, 5)[cmd & 3]
                nb = (num * comps * bits + 31) // 32
                a = imm & 0x3FF
                if cmd & 15 == 12 and a == 0x35 and not (imm & 0x8000) and num >= 17:
                    qs = [tuple(words[i + 4 * k:i + 4 * k + 4]) for k in range(num)]
                    st = {}
                    for k, w in enumerate(qs):
                        if w[3] == 0 and w[2] in REGN and k > 0:
                            st.setdefault(REGN[w[2]], []).append(w[1] << 32 | w[0])
                    mat = dict(raw=[list(w) for w in qs], regs=st)
                elif cmd & 15 == 8 and (a & 3) == 2 and (imm & 0x8000):
                    pos = struct.pack('<%dI' % (3 * num), *words[i:i + 3 * num])
                i += nb
            elif cmd in (0x50, 0x51):
                i += 4 * (imm or 65536)
            elif cmd in (0x14, 0x15, 0x17):
                m = idx.get(pos)
                batches.append(dict(kind=cmd, mat=mat and {k: v for k, v in mat['regs'].items()}, matid=id(mat) and (mat and hash(tuple(map(tuple, mat['raw'])))), nv=None if pos is None else len(pos) // 12, match=m[0] if m else None, nmatch=len(m) if m else 0, allmatch=m or []))
                pos = None
            elif cmd == 0x4A:
                i += 4 * (num or 256)
            elif cmd in (0x30, 0x31):
                i += 4
    json.dump(batches, open(out, 'w'))
    print('tags', len(tags), 'batches', len(batches), 'matched', sum(1 for b in batches if b['match']), 'with mat', sum(1 for b in batches if b['mat']))

main()
