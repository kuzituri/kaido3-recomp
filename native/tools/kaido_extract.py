#!/usr/bin/env python3
"""KAIDO (SLPM-66022) BUILD.TOC / BUILD.DAT reader, NRV2E decoder and TIM2 decoder.

Usage:
  python -I native/tools/kaido_extract.py --game game --out <dir> [--toc-index N ...]
  python -I native/tools/kaido_extract.py --game game --out <dir> --list

Pure Python 3. Pillow is optional (needed only to write PNG files).
The formats are documented in native/docs/FORMATS.md. This is the reference
spec for the C++ loader; keep the two in sync.
"""

import argparse
import csv
import os
import struct
import sys

SECTOR = 2048
TOC_HEADER_SIZE = 16
TOC_RECORD_SIZE = 16
# Chunk header offsets inside a compressed entry (big-endian u32 fields).
CHUNK_TOTAL_OFF = 0x0E   # unpacked size of the whole entry (repeated below)
CHUNK_OUT_OFF = 0x12     # unpacked size of this chunk
CHUNK_IN_OFF = 0x16      # packed size of this chunk
CHUNK_DATA_OFF = 0x1A    # first packed byte of the chunk
UCL_MAGIC = bytes([0x00, 0xE9, 0x55, 0x43, 0x4C, 0xFF, 0x01, 0x1A])


class Toc:
    """Parsed BUILD.TOC. Each record is (lbn, packed_bytes, unpacked_bytes, flag)."""

    def __init__(self, path):
        with open(path, 'rb') as f:
            self.raw = f.read()
        self.count = struct.unpack_from('<I', self.raw, 0)[0]
        self.dat_size = struct.unpack_from('<I', self.raw, 12)[0]
        n = (len(self.raw) - TOC_HEADER_SIZE) // TOC_RECORD_SIZE
        self.records = [struct.unpack_from('<4I', self.raw, TOC_HEADER_SIZE + TOC_RECORD_SIZE * i)
                        for i in range(n)]

    def __len__(self):
        return len(self.records)


def nrv2e_decode(data, start, out_len):
    """NRV2E (UCL) decoder with a little-endian 32-bit MSB-first bit buffer.

    Matches the 0x1447D0 routine of SLPM_660.22. Returns (bytes, packed bytes consumed).
    """
    class Bits:
        def __init__(self):
            self.ip = start
            self.word = 0
            self.left = 0

        def bit(self):
            if self.left == 0:
                chunk = data[self.ip:self.ip + 4]
                chunk = chunk + b'\0' * (4 - len(chunk))
                self.word = struct.unpack('<I', chunk)[0]
                self.ip += 4
                self.left = 32
            self.left -= 1
            return (self.word >> self.left) & 1

        def byte(self):
            b = data[self.ip]
            self.ip += 1
            return b

    br = Bits()
    out = bytearray()
    last = 1
    while len(out) < out_len:
        if br.bit():                      # literal
            out.append(br.byte())
            continue
        m = 1
        while True:                       # gamma-coded prefix
            m = m * 2 + br.bit()
            if br.bit():
                break
        if m == 2:                        # repeat last match offset
            t3 = last
        else:
            off = ((m - 3) << 8) + br.byte()
            if off == 0xFFFFFFFF:        # end marker (not seen in KAIDO data)
                break
            t3 = off + 1
            last = t3
        ln = 2 * br.bit()
        ln += br.bit()
        if ln == 0:
            ln = 1
            while True:
                ln = ln * 2 + br.bit()
                if br.bit():
                    break
            ln += 2
        if t3 >= 0xD01:
            ln += 1
        ln += 1                           # first byte is copied before the counted loop
        src = len(out) - t3
        if src < 0:
            raise ValueError('NRV2E back-reference before start of output')
        for _ in range(ln):
            out.append(out[src])
            src += 1
    return bytes(out), br.ip - start


def read_entry(dat, toc, index):
    """Return the fully unpacked bytes of TOC entry `index`."""
    lbn, packed, unpacked, flag = toc.records[index]
    dat.seek(lbn * SECTOR)
    if unpacked == 0:                     # stored uncompressed
        return dat.read(packed)
    blob = dat.read(packed + 0x40)
    if blob[:8] != UCL_MAGIC:
        raise ValueError('entry %d: unexpected header %s' % (index, blob[:8].hex(' ')))
    total = struct.unpack_from('>I', blob, CHUNK_TOTAL_OFF)[0]
    out = bytearray()
    pos = 0
    # Chunk loop: each chunk has its own header at `pos`.
    while len(out) < total:
        chunk_out = struct.unpack_from('>I', blob, pos + CHUNK_OUT_OFF)[0]
        chunk_in = struct.unpack_from('>I', blob, pos + CHUNK_IN_OFF)[0]
        if chunk_out == 0:
            break
        if chunk_in < chunk_out:
            part, _ = nrv2e_decode(blob[pos + CHUNK_DATA_OFF:], 0, chunk_out)
        else:
            part = blob[pos + CHUNK_DATA_OFF:pos + CHUNK_DATA_OFF + chunk_out]
        out += part
        pos += CHUNK_DATA_OFF + chunk_in
    return bytes(out[:unpacked])


def unswizzle_clut256(clut_colors):
    """CSM1 order: within each group of 32 entries, entries 8..15 and 16..23 swap."""
    out = [None] * len(clut_colors)
    for i in range(len(clut_colors)):
        j = (i & ~0x18) | ((i & 0x08) << 1) | ((i & 0x10) >> 1)
        out[i] = clut_colors[j]
    return out


def tim2_pictures(data):
    """Parse a TIM2 container. Yields dicts with the picture header fields."""
    if data[:4] != b'TIM2':
        raise ValueError('not a TIM2 file')
    version, fmt = data[4], data[5]
    count = struct.unpack_from('<H', data, 6)[0]
    pos = 16
    for _ in range(count):
        total, clut_size, img_size, hdr_size, clut_colors = struct.unpack_from('<IIIHH', data, pos)
        mips, clut_type, img_type = data[pos + 17], data[pos + 18], data[pos + 19]
        width, height = struct.unpack_from('<HH', data, pos + 20)
        tex0 = struct.unpack_from('<Q', data, pos + 24)[0]
        psm = (tex0 >> 20) & 0x3F          # GS TEX0.PSM = image storage format
        pic = dict(offset=pos, total=total, clut_size=clut_size, img_size=img_size,
                   hdr_size=hdr_size, clut_colors=clut_colors, psm=psm, mips=mips,
                   clut_type=clut_type, img_type=img_type, width=width, height=height,
                   tex0=tex0, version=version, fmt=fmt)
        yield pic
        pos += total


def gs_color_to_rgba(value, psm):
    """Convert one CLUT/pixel value to RGBA. Only the formats seen in KAIDO are handled."""
    if psm == 0x00:  # PSMCT32 (RGBA 8:8:8:8), alpha 0x80 = 1.0
        r, g, b, a = value & 0xFF, (value >> 8) & 0xFF, (value >> 16) & 0xFF, (value >> 24) & 0xFF
        return r, g, b, min(255, a * 255 // 128)
    if psm == 0x02:  # PSMCT16 (1:5:5:5), A bit is the MSB
        r, g, b = (value & 0x1F) << 3, ((value >> 5) & 0x1F) << 3, ((value >> 10) & 0x1F) << 3
        a = 255 if value & 0x8000 else 0
        return r, g, b, a
    raise ValueError('unsupported CLUT PSM 0x%02x' % psm)


def decode_tim2_picture(data, pic):
    """Return (width, height, rgba bytes) for the first mip of a TIM2 picture."""
    base = pic['offset']
    hdr = pic['hdr_size']
    # Data order (verified on TOC 1 against the GS VRAM upload): image right after the
    # picture header, CLUT as the last clut_size bytes of the picture (16x16 linear block).
    img_off = base + hdr
    clut_off = base + pic['total'] - pic['clut_size']
    w, h = pic['width'], pic['height']
    psm = pic['psm']
    clut = []
    if pic['clut_size']:
        bpp = pic['clut_size'] // pic['clut_colors']   # 4 = RGBA32, 2 = 1:5:5:5
        for i in range(pic['clut_colors']):
            value = struct.unpack_from('<I', data, clut_off + 4 * i)[0] if bpp == 4 else \
                struct.unpack_from('<H', data, clut_off + 2 * i)[0]
            clut.append(gs_color_to_rgba(value, 0x00 if bpp == 4 else 0x02))
        if pic['clut_colors'] == 256:
            clut = unswizzle_clut256(clut)
    rgba = bytearray(w * h * 4)
    if psm == 0x13:      # PSMT8: 1 byte per texel
        for i in range(w * h):
            idx = data[img_off + i]
            c = clut[idx] if idx < len(clut) else (0, 0, 0, 0)
            rgba[4 * i:4 * i + 4] = bytes(c)
    elif psm == 0x14:    # PSMT4: low nibble first
        for i in range(w * h):
            byte = data[img_off + i // 2]
            idx = (byte >> 4) & 0xF if i & 1 else byte & 0xF
            c = clut[idx] if idx < len(clut) else (0, 0, 0, 0)
            rgba[4 * i:4 * i + 4] = bytes(c)
    elif psm == 0x00:    # PSMCT32
        for i in range(w * h):
            v = struct.unpack_from('<I', data, img_off + 4 * i)[0]
            rgba[4 * i:4 * i + 4] = bytes(gs_color_to_rgba(v, 0x00))
    else:
        raise ValueError('unsupported image PSM 0x%02x' % psm)
    return w, h, bytes(rgba)


def write_png(path, w, h, rgba):
    try:
        from PIL import Image
    except ImportError:
        with open(path + '.rgba', 'wb') as f:
            f.write(rgba)
        return False
    img = Image.frombytes('RGBA', (w, h), rgba)
    img.save(path)
    return True


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default='game', help='directory with BUILD.TOC and BUILD.DAT')
    ap.add_argument('--out', required=True, help='output directory')
    ap.add_argument('--toc-index', type=int, nargs='*', default=[], help='TOC record indices to extract')
    ap.add_argument('--list', action='store_true', help='print TOC records and exit')
    ap.add_argument('--raw-dir', help='also write the unpacked bytes of each index here')
    args = ap.parse_args(argv)

    toc = Toc(os.path.join(args.game, 'BUILD.TOC'))
    if args.list:
        for i, (lbn, packed, unpacked, flag) in enumerate(toc.records):
            print(i, lbn, packed, unpacked, flag)
        return 0

    os.makedirs(args.out, exist_ok=True)
    dat = open(os.path.join(args.game, 'BUILD.DAT'), 'rb')
    for idx in args.toc_index:
        data = read_entry(dat, toc, idx)
        if args.raw_dir:
            os.makedirs(args.raw_dir, exist_ok=True)
            with open(os.path.join(args.raw_dir, '%05d.bin' % idx), 'wb') as f:
                f.write(data)
        if data[:4] != b'TIM2':
            print('index %d: not TIM2 (head %s)' % (idx, data[:8].hex(' ')))
            continue
        for n, pic in enumerate(tim2_pictures(data)):
            w, h, rgba = decode_tim2_picture(data, pic)
            name = os.path.join(args.out, 'toc%05d_pic%02d.png' % (idx, n))
            png = write_png(name, w, h, rgba)
            print('index %d pic %d: %dx%d psm=0x%02x clut=%d colors (%s) %s' %
                  (idx, n, w, h, pic['psm'], pic['clut_colors'], 'png' if png else 'raw rgba', name))
    return 0


if __name__ == '__main__':
    sys.exit(main())
