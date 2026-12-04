#!/usr/bin/env python3
"""Read-only reader of the KAIDO3 system save (memory card file BISLPM-66022-SYS.00) for the HOME screen.

Layout: native/docs/FORMATS.md section 8b: 16-byte header, then the payload = the `sys` struct (plain copy, offsets below
are payload offsets).  The file is only ever opened with mode 'rb'; nothing is written, nothing is cached on disk.

  python -I native/tools/kaido_save.py --dump [--mc DIR]
"""
import argparse
import os
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NAME = 'BISLPM-66022-SYS.00'
CANDIDATES = (os.path.join(REPO, 'game', 'mc0'), os.path.join(REPO, 'build', 'native_ref', 'save_snapshot', 'mc0'))


def find_save(mc=None):
    for root in ([mc] if mc else CANDIDATES):
        p = os.path.join(root, NAME, NAME)
        if os.path.isfile(p):
            return p
    raise FileNotFoundError('save %s not found under %s' % (NAME, mc or CANDIDATES))


class Save:
    def __init__(self, path=None, mc=None):
        self.path = path or find_save(mc)
        with open(self.path, 'rb') as f:                    # read-only
            raw = f.read()
        self.header = struct.unpack_from('<4I', raw, 0)
        size = self.header[2]
        if len(raw) != 16 + size:
            raise ValueError('unexpected save size %d (header payload %d)' % (len(raw), size))
        self.sys = raw[16:16 + size]

    def u8(self, o):
        return self.sys[o]

    def s16(self, o):
        return struct.unpack_from('<h', self.sys, o)[0]

    def u32(self, o):
        return struct.unpack_from('<I', self.sys, o)[0]

    def s32(self, o):
        return struct.unpack_from('<i', self.sys, o)[0]

    # ---- fields HOME needs (FORMATS 8b)
    @property
    def valid(self):
        return self.u32(0x00) == 1

    @property
    def eight_icons(self):
        """scr+0xD0: 8-icon HOME (KAIDO THEATER) iff sys+4 != 0 or sys+0xCD4 bit 2."""
        return self.u32(0x04) != 0 or bool(self.u32(0xCD4) & 4)

    @property
    def nick(self):
        return self.u8(0x17), self.u8(0x18)

    @property
    def days(self):
        return self.s32(0xD10)

    @property
    def night(self):
        return self.u8(0xD14) == 1

    @property
    def rank(self):
        return self.u8(0xCD8)

    @property
    def cp_k(self):
        return self.s32(0xD70)

    @property
    def fan(self):
        return self.u32(0xD6C)

    @property
    def car_record_offset(self):
        idx = self.s32(0x387C)
        if idx == -1:
            return 0x3880
        node = self.s16(0xE40)                              # owned-car list: follow `idx` nodes (not exercised by the reference save)
        for _ in range(idx):
            node = self.s16(0xD74 + 4 * node)
        return 0xE48 + 0xD8 * self.s16(0xD76 + 4 * node)

    @property
    def car_model(self):
        return self.s16(self.car_record_offset + 8)

    @property
    def popup_pending(self):
        """Event popup check: not decoded (FUN_00353110 walks the container at +0xD0B8); the reference save has none."""
        return None

    def header_strip(self):
        d = self.days
        n = max(d, 1) - 1
        return dict(days=min(d, 999), month=(n // 28) % 12 + 1, week=(n // 7) % 4 + 1, weekday=n % 7)


def dump(s):
    print('file       :', s.path)
    print('header     : 0x%x 0x%x payload=0x%x 0x%x' % s.header)
    print('usable     :', s.valid, ' sys+4 = %d  sys+0xCD4 = 0x%x -> %d icons' % (s.u32(4), s.u32(0xCD4), 8 if s.eight_icons else 7))
    print('nickname   : words %d, %d (messages 0x%X, 0x%X)' % (s.nick + (0x650 + s.nick[0], 0x688 + s.nick[1])))
    print('days       :', s.days, s.header_strip(), ' night =', s.night, ' rank tag =', s.rank)
    print('CP         : %s,000 CP (sys+0xD70 = %d)' % (format(s.cp_k, ','), s.cp_k))
    print('FAN        :', s.fan)
    print('car        : record +0x%X, model id %d (short msg 0x%X, full msg 0x%X)' % (
        s.car_record_offset, s.car_model, 0x142 + s.car_model, 0x16 + s.car_model))
    print('popup      :', s.popup_pending, '(not decoded)')


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('--dump', action='store_true')
    ap.add_argument('--mc')
    a = ap.parse_args()
    dump(Save(mc=a.mc))
