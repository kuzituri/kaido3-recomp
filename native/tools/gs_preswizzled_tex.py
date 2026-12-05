"""Decode a TOC texture that the game uploads as a raw CT32 word stream (IMAGE transfer, dpsm 0)
but samples as PSMT8 (pre-swizzled PS2 trick).  Reads game data at run time; stores nothing.

usage: python -I gs_preswizzled_tex.py ENTRY IMG_OFF CLUT_OFF OUT_PREFIX UP_W UP_H UP_DBW TBW W H
  e.g. art 1 : 19500 1104 72784 out/art1 160 112 4 8 320 224
       floor : 19614  448 65984 out/floor 128 128 2 4 256 256
The CLUT (1024 bytes) is a CT32 16x16 stream, read with CSM1 entry swizzle.
"""
import sys, re, struct, os
HERE = os.path.dirname(os.path.abspath(__file__))
HDR = os.path.join(HERE, '..', '..', 'PS2Recomp', 'ps2xRuntime', 'include', 'runtime', 'gs')

def _table(path, name):
    src = open(os.path.join(HDR, path), encoding='utf-8').read()
    m = re.search(name + r'\s*\[\d+\]\[\d+\]\s*=\s*\{(.*?)\};', src, re.S)
    return [[int(v) for v in r.split(',') if v.strip()] for r in re.findall(r'\{([^{}]*)\}', m.group(1))]
BT8 = _table('ps2_gs_psmt8.h', 'blockTable8'); CT8 = _table('ps2_gs_psmt8.h', 'columnTable8')
BT32 = _table('ps2_gs_psmct32.h', 'blockTable32'); CT32 = _table('ps2_gs_psmct32.h', 'columnTable32')

def addr_ct32(dbw, x, y):                 # byte offset from the buffer base
    page = (y >> 5) * dbw + (x >> 6)
    bid = BT32[(y >> 3) & 3][(x >> 3) & 7]
    return (page << 13) + bid * 256 + CT32[y & 7][x & 7] * 4

def addr_t8(tbw, x, y):                   # byte offset from the buffer base
    page = (y >> 6) * (tbw >> 1) + (x >> 7)
    bid = BT8[(y >> 4) & 3][(x >> 4) & 7]
    return (page << 13) + bid * 256 + CT8[y & 15][x & 15]

def stream_to_psmt8(stream, up_w, up_h, up_dbw, tbw, w, h):
    """stream = row-major CT32 words (up_w x up_h). Returns the PSMT8 index image (w x h bytes)
    as the GS samples it with TBW=tbw."""
    vram = bytearray(1 << 20)
    for y in range(up_h):
        for x in range(up_w):
            a = addr_ct32(up_dbw, x, y)
            vram[a:a + 4] = stream[(y * up_w + x) * 4:(y * up_w + x) * 4 + 4]
    out = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            out[y * w + x] = vram[addr_t8(tbw, x, y)]
    return bytes(out)

def clut_rgba(c1024):                     # 256 entries, CSM1
    pal = []
    for e in range(256):
        s = (e & ~0x18) | ((e & 8) << 1) | ((e & 0x10) >> 1)
        raw = struct.unpack_from('<I', c1024, 4 * s)[0]   # 16x16 CT32 stream, row-major: index s = y*16+x
        pal.append((raw & 255, (raw >> 8) & 255, (raw >> 16) & 255, raw >> 24))
    return pal

if __name__ == '__main__':
    sys.path.insert(0, HERE)
    import kaido_extract as kx
    from PIL import Image
    ent, io, co = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3]); pre = sys.argv[4]
    uw, uh, udbw, tbw, w, h = map(int, sys.argv[5:11])
    game = os.path.join(HERE, '..', '..', 'game')
    toc = kx.Toc(os.path.join(game, 'BUILD.TOC')); dat = open(os.path.join(game, 'BUILD.DAT'), 'rb')
    b = kx.read_entry(dat, toc, ent)
    idx = stream_to_psmt8(b[io:io + uw * uh * 4], uw, uh, udbw, tbw, w, h)
    pal = clut_rgba(b[co:co + 1024])
    Image.frombytes('L', (w, h), idx).save(pre + '_index.png')
    im = Image.new('RGB', (w, h)); im.putdata([pal[i][:3] for i in idx]); im.save(pre + '_rgb.png')
    print('wrote', pre)
