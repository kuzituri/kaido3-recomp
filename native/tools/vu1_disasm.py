#!/usr/bin/env python3
"""PS2 VU1 microcode disassembler (read-only).

Input is a raw microcode image (little-endian, 8 bytes per instruction: lower word first, upper word
second), for example the micro_<hash>.bin chunks written by PS2X_TRACE_VU, concatenated in MPG dest order
(see --assemble). The image is game code: keep it under build/, never commit it.

  python -I native/tools/vu1_disasm.py --assemble build/native_ref/vu_garage --out build/garage_scratch/vu1.bin
  python -I native/tools/vu1_disasm.py build/garage_scratch/vu1.bin [--from 0x1c0] [--to 0x240]
  python -I native/tools/vu1_disasm.py build/garage_scratch/vu1.bin --entry 0x1c0   # follow code from one entry

Byte addresses are used throughout (PC = instruction index * 8, as in MSCAL start PCs of the trace).
Opcode tables follow the VU user's manual; the lower-special decode matches the oracle's decoder
(ps2_vu1_lower.cpp, funct2 = (w & 3) | ((w >> 4) & 0x7C)).
"""
import argparse
import os
import re
import struct
import sys

BC = 'xyzw'


def dest(w):
    d = (w >> 21) & 0xF
    return ''.join(c for c, b in zip('xyzw', (8, 4, 2, 1)) if d & b) or '-'


def vf(n):
    return 'vf%02d' % n


def vi(n):
    return 'vi%02d' % n


def s(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


UP_MAIN = {}
for _i, _n in enumerate(('ADD', 'SUB', 'MADD', 'MSUB', 'MAX', 'MINI')):
    for _b in range(4):
        UP_MAIN[_i * 4 + _b] = (_n, _b)
for _b in range(4):
    UP_MAIN[0x18 + _b] = ('MUL', _b)
UP_FIX = {0x1C: 'MULq', 0x1D: 'MAXi', 0x1E: 'MULi', 0x1F: 'MINIi', 0x20: 'ADDq', 0x21: 'MADDq', 0x22: 'ADDi',
          0x23: 'MADDi', 0x24: 'SUBq', 0x25: 'MSUBq', 0x26: 'SUBi', 0x27: 'MSUBi', 0x28: 'ADD', 0x29: 'MADD',
          0x2A: 'MUL', 0x2B: 'MAX', 0x2C: 'SUB', 0x2D: 'MSUB', 0x2E: 'OPMSUB', 0x2F: 'MINI'}
# special group: key = ((w >> 6) & 0x1F) * 4 + (w & 3)
UP_SPEC = {}
_g = [
    ['ADDAx', 'SUBAx', 'MADDAx', 'MSUBAx', 'ITOF0', 'FTOI0', 'MULAx', 'MULAq', 'ADDAq', 'SUBAq', 'ADDA', 'SUBA'],
    ['ADDAy', 'SUBAy', 'MADDAy', 'MSUBAy', 'ITOF4', 'FTOI4', 'MULAy', 'ABS', 'MADDAq', 'MSUBAq', 'MADDA', 'MSUBA'],
    ['ADDAz', 'SUBAz', 'MADDAz', 'MSUBAz', 'ITOF12', 'FTOI12', 'MULAz', 'MULAi', 'ADDAi', 'SUBAi', 'MULA', 'OPMULA'],
    ['ADDAw', 'SUBAw', 'MADDAw', 'MSUBAw', 'ITOF15', 'FTOI15', 'MULAw', 'CLIP', 'MADDAi', 'MSUBAi', None, 'NOP']]
for _gi, _row in enumerate(_g):
    for _idx, _n in enumerate(_row):
        if _n:
            UP_SPEC[_idx * 4 + _gi] = _n


def upper(w):
    op = w & 0x3F
    d, ft, fs, fd = dest(w), (w >> 16) & 31, (w >> 11) & 31, (w >> 6) & 31
    if op >= 0x3C:
        key = ((w >> 6) & 0x1F) * 4 + (w & 3)
        n = UP_SPEC.get(key)
        if n is None:
            return 'UP?%02x' % key
        if n == 'NOP':
            return 'nop'
        if n.startswith(('ITOF', 'FTOI')) or n == 'ABS':
            return '%s.%s %s, %s' % (n, d, vf(ft), vf(fs))
        if n == 'CLIP':
            return 'CLIP.xyz %s, %s.w' % (vf(fs), vf(ft))
        # ACC ops
        if n[-1] in 'xyzw' and n[-1] != 'A':
            return '%s.%s ACC, %s, %s.%s' % (n[:-1] + 'bc', d, vf(fs), vf(ft), n[-1])
        if n[-1] == 'q':
            return '%s.%s ACC, %s, Q' % (n, d, vf(fs))
        if n[-1] == 'i':
            return '%s.%s ACC, %s, I' % (n, d, vf(fs))
        return '%s.%s ACC, %s, %s' % (n, d, vf(fs), vf(ft))
    if op in UP_MAIN:
        n, b = UP_MAIN[op]
        return '%sbc.%s %s, %s, %s.%s' % (n, d, vf(fd), vf(fs), vf(ft), BC[b])
    n = UP_FIX[op]
    if n.endswith('q'):
        return '%s.%s %s, %s, Q' % (n, d, vf(fd), vf(fs))
    if n.endswith('i'):
        return '%s.%s %s, %s, I' % (n, d, vf(fd), vf(fs))
    return '%s.%s %s, %s, %s' % (n, d, vf(fd), vf(fs), vf(ft))


LOW_SPEC = {0x30: 'MOVE', 0x31: 'MR32', 0x34: 'LQI', 0x35: 'SQI', 0x36: 'LQD', 0x37: 'SQD', 0x38: 'DIV',
            0x39: 'SQRT', 0x3A: 'RSQRT', 0x3B: 'WAITQ', 0x3C: 'MTIR', 0x3D: 'MFIR', 0x3E: 'ILWR', 0x3F: 'ISWR',
            0x40: 'RNEXT', 0x41: 'RGET', 0x42: 'RINIT', 0x43: 'RXOR', 0x64: 'MFP', 0x68: 'XTOP', 0x69: 'XITOP',
            0x6C: 'XGKICK', 0x70: 'ESADD', 0x71: 'ERSADD', 0x72: 'ELENG', 0x73: 'ERLENG', 0x74: 'EATANxy',
            0x75: 'EATANxz', 0x76: 'ESUM', 0x77: 'ERSQRT', 0x78: 'ESQRT', 0x79: 'ESIN', 0x7A: 'ERCPR',
            0x7B: 'WAITP', 0x7C: 'EATAN', 0x7D: 'EEXP'}


def lower(w, pc):
    hi = w >> 25
    d, ft, fs = dest(w), (w >> 16) & 31, (w >> 11) & 31
    it, is_ = ft, fs
    imm11 = s(w & 0x7FF, 11)
    tgt = (pc + 8 + imm11 * 8) & 0x3FFF
    if hi == 0x00:
        return 'LQ.%s %s, %d(%s)' % (d, vf(ft), imm11, vi(is_))
    if hi == 0x01:
        return 'SQ.%s %s, %d(%s)' % (d, vf(fs), imm11, vi(it))
    if hi == 0x04:
        return 'ILW.%s %s, %d(%s)' % (d, vi(it), imm11, vi(is_))
    if hi == 0x05:
        return 'ISW.%s %s, %d(%s)' % (d, vi(it), imm11, vi(is_))
    if hi in (0x08, 0x09):
        imm = ((w >> 10) & 0x7800) | (w & 0x7FF)   # unsigned 15 bit (0x7fff + 1 = 0x8000, the GIF ADC bit)
        return '%s %s, %s, %d' % ('IADDIU' if hi == 8 else 'ISUBIU', vi(it), vi(is_), imm)
    if hi in (0x10, 0x11, 0x12, 0x13):
        return '%s 0x%06x' % (('FCEQ', 'FCSET', 'FCAND', 'FCOR')[hi - 0x10], w & 0xFFFFFF)
    if hi in (0x14, 0x15, 0x16, 0x17):
        imm = ((w >> 10) & 0x800) | (w & 0x7FF)
        return '%s %s, 0x%03x' % (('FSEQ', 'FSSET', 'FSAND', 'FSOR')[hi - 0x14], vi(it), imm)
    if hi in (0x18, 0x1A, 0x1B):
        return '%s %s, %s' % ({0x18: 'FMEQ', 0x1A: 'FMAND', 0x1B: 'FMOR'}[hi], vi(it), vi(is_))
    if hi == 0x1C:
        return 'FCGET %s' % vi(it)
    if hi == 0x20:
        return 'B 0x%04x' % tgt
    if hi == 0x21:
        return 'BAL %s, 0x%04x' % (vi(it), tgt)
    if hi == 0x24:
        return 'JR %s' % vi(is_)
    if hi == 0x25:
        return 'JALR %s, %s' % (vi(it), vi(is_))
    if hi in (0x28, 0x29):
        return '%s %s, %s, 0x%04x' % ('IBEQ' if hi == 0x28 else 'IBNE', vi(it), vi(is_), tgt)
    if hi in (0x2C, 0x2D, 0x2E, 0x2F):
        return '%s %s, 0x%04x' % ({0x2C: 'IBLTZ', 0x2D: 'IBGTZ', 0x2E: 'IBLEZ', 0x2F: 'IBGEZ'}[hi], vi(is_), tgt)
    if hi == 0x40:
        f = w & 0x3F
        if f in (0x30, 0x31, 0x34, 0x35):
            return '%s %s, %s, %s' % ({0x30: 'IADD', 0x31: 'ISUB', 0x34: 'IAND', 0x35: 'IOR'}[f],
                                      vi((w >> 6) & 31), vi(is_), vi(it))
        if f == 0x32:
            return 'IADDI %s, %s, %d' % (vi(it), vi(is_), s((w >> 6) & 31, 5))
        if f == 0x38:
            return 'CALLMS 0x%04x' % ((w >> 6) & 0x7FFF)
        if f == 0x39:
            return 'CALLMSR'
        if f >= 0x3C:
            f2 = (w & 3) | ((w >> 4) & 0x7C)
            n = LOW_SPEC.get(f2)
            fsf, ftf = BC[(w >> 21) & 3], BC[(w >> 23) & 3]
            if n is None:
                return 'LO?%02x' % f2
            if n in ('MOVE', 'MR32'):
                return '%s.%s %s, %s' % (n, d, vf(ft), vf(fs))
            if n in ('LQI', 'LQD'):
                return '%s.%s %s, (%s%s)' % (n, d, vf(ft), '--' if n == 'LQD' else '', vi(is_) + ('++' if n == 'LQI' else ''))
            if n in ('SQI', 'SQD'):
                return '%s.%s %s, (%s%s)' % (n, d, vf(fs), '--' if n == 'SQD' else '', vi(it) + ('++' if n == 'SQI' else ''))
            if n == 'DIV':
                return 'DIV Q, %s.%s, %s.%s' % (vf(fs), fsf, vf(ft), ftf)
            if n == 'RSQRT':
                return 'RSQRT Q, %s.%s, %s.%s' % (vf(fs), fsf, vf(ft), ftf)
            if n == 'SQRT':
                return 'SQRT Q, %s.%s' % (vf(ft), ftf)
            if n == 'MTIR':
                return 'MTIR %s, %s.%s' % (vi(it), vf(fs), fsf)
            if n == 'MFIR':
                return 'MFIR.%s %s, %s' % (d, vf(ft), vi(is_))
            if n in ('ILWR', 'ISWR'):
                return '%s.%s %s, (%s)' % (n, d, vi(it), vi(is_))
            if n in ('RNEXT', 'RGET'):
                return '%s.%s %s, R' % (n, d, vf(ft))
            if n in ('RINIT', 'RXOR'):
                return '%s R, %s.%s' % (n, vf(fs), fsf)
            if n == 'MFP':
                return 'MFP.%s %s, P' % (d, vf(ft))
            if n in ('XTOP', 'XITOP'):
                return '%s %s' % (n, vi(it))
            if n == 'XGKICK':
                return 'XGKICK %s' % vi(is_)
            if n in ('ESADD', 'ERSADD', 'ELENG', 'ERLENG', 'ESUM'):
                return '%s P, %s' % (n, vf(fs))
            if n in ('EATANxy', 'EATANxz'):
                return '%s P, %s   ; ORACLE EATAN IS WRONG' % (n, vf(fs))
            if n in ('ERSQRT', 'ESQRT', 'ESIN', 'ERCPR', 'EATAN', 'EEXP'):
                return '%s P, %s.%s%s' % (n, vf(fs), fsf, '   ; ORACLE EATAN IS WRONG' if n == 'EATAN' else '')
            return n
        return 'LO1?%02x' % f
    return 'LO?%02x' % hi


def disasm(img, pc):
    lo, up = struct.unpack_from('<II', img, pc)
    top = up >> 27
    flags = ''.join(c for c, b in zip('IEMDT', (16, 8, 4, 2, 1)) if top & b)
    u = upper(up)
    if up & 0x80000000:
        l = 'LOI %.9g' % struct.unpack('<f', struct.pack('<I', lo))[0]
    else:
        l = lower(lo, pc)
    return '%04x: %-44s | %-40s %s' % (pc, u, l, ('[' + flags + ']') if flags else '')


def branch_targets(img):
    t = set()
    for pc in range(0, len(img), 8):
        lo, up = struct.unpack_from('<II', img, pc)
        if up & 0x80000000:
            continue
        m = re.search(r'0x([0-9a-f]{4})$', lower(lo, pc))
        if m and (lo >> 25) in (0x20, 0x21, 0x28, 0x29, 0x2C, 0x2D, 0x2E, 0x2F):
            t.add(int(m.group(1), 16))
    return t


def assemble(d, out):
    """Concatenate micro_<hash>.bin chunks by MPG dest from vu_trace.txt (first occurrence of each dest)."""
    parts = {}
    with open(os.path.join(d, 'vu_trace.txt')) as f:
        for line in f:
            if line.startswith('VUTRACE MICRO'):
                m = re.search(r'dest=0x([0-9a-f]+) bytes=(\d+) file=(\S+)', line)
                parts.setdefault(int(m.group(1), 16), (int(m.group(2)), m.group(3)))
    img = bytearray()
    for dst in sorted(parts):
        n, fn = parts[dst]
        assert dst == len(img), 'gap at 0x%x' % dst
        img += open(os.path.join(d, fn), 'rb').read()[:n]
    open(out, 'wb').write(img)
    return len(img)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('image', nargs='?')
    ap.add_argument('--assemble', help='trace dir containing vu_trace.txt and micro_*.bin')
    ap.add_argument('--out')
    ap.add_argument('--from', dest='lo', type=lambda x: int(x, 0), default=0)
    ap.add_argument('--to', dest='hi', type=lambda x: int(x, 0), default=None)
    a = ap.parse_args()
    if a.assemble:
        print('wrote %d bytes' % assemble(a.assemble, a.out))
        return
    img = open(a.image, 'rb').read()
    hi = a.hi if a.hi is not None else len(img)
    tg = branch_targets(img)
    for pc in range(a.lo & ~7, min(hi, len(img)), 8):
        if pc in tg:
            print('L_%04x:' % pc)
        print(disasm(img, pc))


if __name__ == '__main__':
    main()
