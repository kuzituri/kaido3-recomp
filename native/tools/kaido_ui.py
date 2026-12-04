#!/usr/bin/env python3
"""KAIDO3 UI package reader ("UI object engine" resources) and font reader.

Documented in native/docs/ui_engine.md.  Pure Python 3, no game data is stored here: every function
reads the decompressed TOC entry bytes that kaido_extract.read_entry() returns (BUILD.TOC / BUILD.DAT of
the user's own copy).

Package layout (all little endian, verified on TOC 19669, 19654, 19503, 19298, 19308):

  0x00  u32 0x0C                       offset of the count block
  0x04  u32 meta_size                  bytes of tables after the 12-byte prefix (meta ends at 0x0C+meta_size)
  0x08  u32 image_size                 bytes of the TIM2 stream
  0x0C  u32 n_frames, n_t0, n_t1, n_t2, n_t3
  0x20  frames   n_frames x 20 B   {image u32, u0 f, v0 f, u1 f, v1 f}     UV frame = (image, rectangle)
        cmds     ncmd x 12 B       {cmd u32 (=index), type u32 (0..3), idx u32}   ncmd = n_t0+n_t1+n_t2+n_t3
        t0       n_t0 x 0x68 B     sprite ("part")      see Sprite
        t1       n_t1 x 0x48 B     group ("composite")  see Group
        t2       n_t2 x 0x10c B    polygon / shape      (vertex list, see Shape)
        t3       n_t3 x 0x4c B     helper object (3 x u32 pieces; only used as list members, see Other)
        comps    (n_t1+1) x 20 B   {group id i32, first_part u32, n_parts u32, w u32, h u32}   (last row id -1 = root)
  0x0C+meta_size  TIM2 stream (header 16 B, pictures start at +0x80 when the format byte is 1)

A group k lists parts first_part .. first_part+n_parts-1; each part p is cmds[p] = (p, type, idx) and names
an object of that type.  Parts are positioned relative to the group origin (x,y of the group, anchor = centre).
"""
import struct

SPRITE_SIZE, GROUP_SIZE, SHAPE_SIZE, OTHER_SIZE = 0x68, 0x48, 0x10C, 0x4C


def _f(d, o):
    return struct.unpack_from('<f', d, o)[0]


class Frame:
    __slots__ = ('image', 'u0', 'v0', 'u1', 'v1')

    def __init__(self, d, o):
        self.image = struct.unpack_from('<I', d, o)[0]
        self.u0, self.v0, self.u1, self.v1 = struct.unpack_from('<4f', d, o + 4)

    def __repr__(self):
        return 'Frame(img=%d uv=(%g,%g)-(%g,%g))' % (self.image, self.u0, self.v0, self.u1, self.v1)


class Node:
    """Common 0x48-byte header shared by t0 (sprite) and t1 (group) records.  Offsets are the property
    ids of the setter FUN_001EDF90 (table 0x3C3910, 8 bytes per property: {byte offset, is_float})."""
    BASE = 0x48

    def __init__(self, d, o):
        self.off = o
        self.id = struct.unpack_from('<I', d, o)[0]          # +0x00 sprite: UV frame index; group: group id
        self.kind = struct.unpack_from('<I', d, o + 4)[0]    # +0x04
        self.x = _f(d, o + 8)                                # +0x08 prop 2
        self.y = _f(d, o + 12)                               # +0x0C prop 3
        self.i10, self.i14, self.i18, self.i1c = struct.unpack_from('<4I', d, o + 0x10)   # props 4-7
        self.w, self.h = struct.unpack_from('<2I', d, o + 0x20)                 # props 8, 9 (pixels)
        self.anchor_x, self.anchor_y = _f(d, o + 0x28), _f(d, o + 0x2C)         # props 10, 11 (-0.0 = centred)
        self.sx, self.sy = _f(d, o + 0x30), _f(d, o + 0x34)                     # props 12, 13 scale
        self.rot = _f(d, o + 0x38)                                              # prop 14
        self.alpha = _f(d, o + 0x3C)                                            # prop 15 (1.0 = opaque)
        self.i40, self.i44 = struct.unpack_from('<2I', d, o + 0x40)             # props 16, 17 (runtime flags)


class Sprite(Node):
    def __init__(self, d, o):
        Node.__init__(self, d, o)
        (self.one, self.tw, self.th, self.tw2, self.th2, self.clut_sel, self.mode,
         self.color) = struct.unpack_from('<8I', d, o + 0x48)
        # +0x48 constant 1, +0x4C/+0x50 texture rectangle size, +0x54/+0x58 duplicate, +0x5C CLUT bank,
        # +0x60 mode (2), +0x64 modulation colour 0x00BBGGRR (0x808080 = neutral)


class Group(Node):
    pass


class Shape:
    """t2 record (0x10C bytes): +0 u32 count of vertices?, then {x f, y f, colour/id u32} triples."""

    def __init__(self, d, o):
        self.off = o
        self.raw = d[o:o + SHAPE_SIZE]


class Other:
    def __init__(self, d, o):
        self.off = o
        self.raw = d[o:o + OTHER_SIZE]


class Picture:
    """One TIM2 picture: image + CLUT banks of 16 colours (PSMT4) or 256 (PSMT8)."""

    def __init__(self, d, pos):
        (self.total, self.clut_size, self.img_size, self.hdr_size, self.clut_colors) = struct.unpack_from('<IIIHH', d, pos)
        self.img_type = d[pos + 19]
        self.width, self.height = struct.unpack_from('<HH', d, pos + 20)
        self.tex0 = struct.unpack_from('<Q', d, pos + 24)[0]
        self.psm = (self.tex0 >> 20) & 0x3F
        self.pos = pos
        self.img_off = pos + self.hdr_size                   # offset of the first pixel row in the entry
        self.clut_off = self.img_off + self.img_size         # CLUT banks follow the image
        self.row_bytes = self.width // 2 if self.psm == 0x14 else self.width
        self.banks = self.clut_colors // (16 if self.psm == 0x14 else 256)

    def __repr__(self):
        return 'Picture(%dx%d psm=%#x banks=%d img@%#x clut@%#x)' % (
            self.width, self.height, self.psm, self.banks, self.img_off, self.clut_off)


class Package:
    def __init__(self, data):
        self.data = d = data
        self.meta_end = 0x0C + struct.unpack_from('<I', d, 4)[0]
        self.n_frames, self.n_t0, self.n_t1, self.n_t2, self.n_t3 = struct.unpack_from('<5I', d, 0x0C)
        self.ncmd = self.n_t0 + self.n_t1 + self.n_t2 + self.n_t3
        o = 0x20
        self.frames = [Frame(d, o + 20 * i) for i in range(self.n_frames)]
        o += 20 * self.n_frames
        self.cmds = [struct.unpack_from('<3I', d, o + 12 * i) for i in range(self.ncmd)]
        o += 12 * self.ncmd
        self.sprites = [Sprite(d, o + SPRITE_SIZE * i) for i in range(self.n_t0)]
        o += SPRITE_SIZE * self.n_t0
        self.groups = [Group(d, o + GROUP_SIZE * i) for i in range(self.n_t1)]
        o += GROUP_SIZE * self.n_t1
        self.shapes = [Shape(d, o + SHAPE_SIZE * i) for i in range(self.n_t2)]
        o += SHAPE_SIZE * self.n_t2
        self.others = [Other(d, o + OTHER_SIZE * i) for i in range(self.n_t3)]
        o += OTHER_SIZE * self.n_t3
        self.comps = [struct.unpack_from('<iIIII', d, o + 20 * i) for i in range(self.n_t1 + 1)]
        self.tim2_off = self.meta_end if d[self.meta_end:self.meta_end + 4] == b'TIM2' else \
            d.find(b'TIM2', o)
        self.pictures = self._pictures()

    def _pictures(self):
        d, t = self.data, self.tim2_off
        n = struct.unpack_from('<H', d, t + 6)[0]
        pos = t + (0x80 if d[t + 5] == 1 else 0x10)
        out = []
        for _ in range(n):
            p = Picture(d, pos)
            out.append(p)
            pos += p.total
        return out

    # ---- object access
    def part(self, p):
        """cmds[p] -> (type, object)."""
        _, t, i = self.cmds[p]
        return t, (self.sprites, self.groups, self.shapes, self.others)[t][i]

    def group_parts(self, gid):
        """List of (part index, type, object) for group gid (type-1 object index == group id)."""
        for gi, first, n, w, h in self.comps:
            if gi == gid:
                return [(p,) + self.part(p) for p in range(first, first + n)]
        return []

    def frame_picture(self, sprite):
        fr = self.frames[sprite.id]
        return fr, self.pictures[fr.image]

    def picture_clut_bank(self, pic, bank):
        """Raw bytes (16 x RGBA, GS alpha 0x80 = opaque) of one 16-colour CLUT bank of a PSMT4 picture."""
        o = pic.clut_off + 64 * bank
        return self.data[o:o + 64]

    def picture_rows(self, pic, y0=0, rows=None):
        rows = pic.height - y0 if rows is None else rows
        o = pic.img_off + y0 * pic.row_bytes
        return self.data[o:o + rows * pic.row_bytes]

    def flatten(self, gid, ox=0.0, oy=0.0, sx=1.0, sy=1.0, alpha=1.0, out=None, depth=0):
        """Resolve group gid into a draw list of sprites: (sprite, cx, cy, sx, sy, alpha).
        (cx, cy) is the sprite centre relative to the root origin; nested groups are expanded recursively."""
        out = [] if out is None else out
        for p, t, o in self.group_parts(gid):
            if t == 0:
                out.append((p, o, ox + o.x * sx, oy + o.y * sy, sx * o.sx, sy * o.sy, alpha * o.alpha))
            elif t == 1:
                self.flatten(o.id, ox + o.x * sx, oy + o.y * sy, sx * o.sx, sy * o.sy, alpha * o.alpha, out, depth + 1)
        return out


# ------------------------------------------------------------------ font (TOC 19068) and messages (TOC 19075)
class Font:
    """Glyph font.  Cells of 352 bytes (32x22 PSMT4, row-major, low nibble first; the glyph occupies 22x22) start at
    file offset 0x1B0: cell index = text code.  Codes 0..36 are space / digits / punctuation, 37.. are glyphs
    (A-Z = 37..62).  Header (u32): 4, 3, glyph w 22, h 22, cell w 32, h 22, 0, 0, 0x1B0 (first cell), 0x30 (first
    CLUT), 0x160 (cell size), 0x40 (CLUT size).  Six 16-colour CLUT banks of 64 bytes start at 0x30 (RGBA,
    alpha 0x80 = opaque): bank 0 is the black outline-less text colour ramp (index = coverage)."""
    CELL0 = 0x1B0
    CELL = 352
    ADV_HALF, ADV_FULL, HALF_LIMIT = 11, 22, 130     # codes below HALF_LIMIT advance 11 px, others 22 px

    def __init__(self, data):
        self.data = data
        (self.version, _, self.gw, self.gh, self.cw, self.ch) = struct.unpack_from('<6I', data, 0)
        self.n_cells = (len(data) - self.CELL0) // self.CELL
        self.n_banks = (self.CELL0 - 0x30) // 64

    def cell_offset(self, code):
        return self.CELL0 + self.CELL * code

    def advance(self, code):
        return self.ADV_HALF if code < self.HALF_LIMIT else self.ADV_FULL

    def clut_bank(self, bank=0):
        o = 0x30 + 64 * bank
        return self.data[o:o + 64]


class Messages:
    """TOC 19075: concatenated messages of u16 codes, each ending in 0xFFFF.  Control codes: 0xFFFE line break,
    0xFFFB insert the prefix string (caller supplied), 0xFFFA insert the memory-card slot digit (code 1 + slot),
    0xFFFD <u16> palette/colour select, 0xFFFC <u16> alpha."""
    END, BREAK, PREFIX, SLOT, COLOR, ALPHA = 0xFFFF, 0xFFFE, 0xFFFB, 0xFFFA, 0xFFFD, 0xFFFC

    def __init__(self, data):
        n = len(data) // 2
        u = struct.unpack('<%dH' % n, data[:n * 2])
        self.msgs = []
        cur = []
        for x in u:
            cur.append(x)
            if x == 0xFFFF:
                self.msgs.append(cur)
                cur = []

    def lines(self, mid, prefix=None, slot=1):
        """Message mid -> list of lines, each a list of codes (control codes resolved)."""
        out = [[]]
        m = self.msgs[mid]
        i = 0
        while i < len(m):
            c = m[i]
            i += 1
            if c == self.END:
                break
            if c == self.BREAK:
                out.append([])
            elif c == self.PREFIX:
                out[-1] += list(prefix or [])
            elif c == self.SLOT:
                out[-1].append(1 + slot)
            elif c in (self.COLOR, self.ALPHA):
                i += 1
            elif c >= 0xFFF0:
                pass
            else:
                out[-1].append(c)
        return out


# ------------------------------------------------------------------ motion bank (TOC 19297) and sequence tracks
class Sequence:
    """One motion-bank sequence: header {0, length_frames, key_count} + 32-byte keys
    {obj, prop, type, time, value f, tan_in f, tan_out f, flag}.  Keys of one (obj, prop) form a track."""

    def __init__(self, d, o):
        _, self.length, n = struct.unpack_from('<3I', d, o)
        self.tracks = {}
        for i in range(n):
            obj, prop, typ, t, val, tin, tout, flag = struct.unpack_from('<4I3fI', d, o + 12 + 32 * i)
            self.tracks.setdefault((obj, prop), []).append((t, val, typ))
        for k in self.tracks:
            self.tracks[k].sort(key=lambda x: x[0])

    @staticmethod
    def _smooth(u):
        return u * u * (3.0 - 2.0 * u)

    def value(self, obj, prop, c, current=None):
        """Track value at frame counter c (0 = the start step).  Before the first key the CURRENT value is kept
        (a first key with time > 0 starts from the current value); after the last key the value is held.
        Segment curves: type 1 = smoothstep (zero tangents), 0 = linear, 2 = hold (mode_select.md 4.2)."""
        keys = self.tracks.get((obj, prop))
        if not keys:
            return current
        if c < keys[0][0]:
            return current
        for i in range(len(keys) - 1):
            t0, v0, ty = keys[i]
            t1, v1, _ = keys[i + 1]
            if c < t1:
                if ty == 2 or t1 == t0:
                    return v0
                u = (c - t0) / float(t1 - t0)
                if ty == 0:
                    return v0 + (v1 - v0) * u
                return v0 + (v1 - v0) * self._smooth(u)
        return keys[-1][1]


class MotionBank:
    """TOC 19297: u32 count, u32 offset[count + 1], sequences at (count + 1) * 4 + offset[i]."""

    def __init__(self, data):
        self.data = data
        self.count = struct.unpack_from('<I', data, 0)[0]
        self.offs = struct.unpack_from('<%dI' % (self.count + 1), data, 4)
        self._cache = {}

    def seq(self, i):
        if i not in self._cache:
            self._cache[i] = Sequence(self.data, (self.count + 1) * 4 + self.offs[i])
        return self._cache[i]


def dump(argv=None):
    import argparse
    import os
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import kaido_extract as K
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'game'))
    ap.add_argument('toc', type=int, nargs='+')
    a = ap.parse_args(argv)
    toc = K.Toc(os.path.join(a.game, 'BUILD.TOC'))
    dat = open(os.path.join(a.game, 'BUILD.DAT'), 'rb')
    for idx in a.toc:
        pk = Package(K.read_entry(dat, toc, idx))
        print('== TOC %d: %d frames, t0=%d t1=%d t2=%d t3=%d, %d pictures' % (
            idx, pk.n_frames, pk.n_t0, pk.n_t1, pk.n_t2, pk.n_t3, len(pk.pictures)))
        for i, p in enumerate(pk.pictures):
            print('  pic %2d %r' % (i, p))
        for gi, first, n, w, h in pk.comps:
            print('  group %3d parts %d..%d size %dx%d' % (gi, first, first + n - 1, w, h))


if __name__ == '__main__':
    dump()
