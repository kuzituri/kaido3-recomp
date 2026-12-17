"""VU1 pair decoding for the translator.

The usage tables (latencies, declared reads/writes, shadow/suppress rules) are a transcription of
decodeUpperUsage / decodeLowerUsage / decodeInstructionPair in PS2Recomp/ps2xRuntime/src/lib/vu/ps2_vu1_core.cpp.
vu_usage_dump (native/tools/vu_replay) prints the interpreter's own decode for an image and `vu1_translate.py
--verify-usage` compares every pair against this transcription, so drift is caught mechanically.
"""
import struct

# Pipeline enum (VU1Interpreter::Pipeline)
P_NONE, P_FMAC, P_LSU, P_FDIV, P_EFU, P_IALU, P_BRANCH, P_XGKICK = range(8)

FMAC_LATENCY = 4


def lane(c):
    return 1 << (3 - c)


class Usage:
    __slots__ = ("vf_read", "vf_write", "vi_read", "vi_write", "acc_read", "acc_write", "latency", "vf_latency",
                 "vi_latency", "pipeline", "wait_q", "wait_p", "reads_clip", "writes_clip", "delays", "reserved")

    def __init__(self):
        self.vf_read = []  # [(reg, lanes)]
        self.vf_write = (0, 0)
        self.vi_read = 0
        self.vi_write = 0
        self.acc_read = 0
        self.acc_write = 0
        self.latency = 0
        self.vf_latency = 0
        self.vi_latency = 0
        self.pipeline = P_NONE
        self.wait_q = False
        self.wait_p = False
        self.reads_clip = False
        self.writes_clip = False
        self.delays = False
        self.reserved = False

    def add_vf_read(self, reg, lanes):
        if lanes == 0:
            return
        for i, (r, l) in enumerate(self.vf_read):
            if r == reg:
                self.vf_read[i] = (r, l | lanes)
                return
        if len(self.vf_read) < 2:
            self.vf_read.append((reg, lanes))

    def add_vf_write(self, reg, lanes):
        if reg == 0 or lanes == 0:
            return
        if self.vf_write[0] == 0:
            self.vf_write = (reg, lanes)
        elif self.vf_write[0] == reg:
            self.vf_write = (reg, self.vf_write[1] | lanes)

    def read_lanes(self, reg):
        for r, l in self.vf_read:
            if r == reg:
                return l
        return 0


def DEST(i): return (i >> 21) & 0xF
def FT(i): return (i >> 16) & 0x1F
def FS(i): return (i >> 11) & 0x1F
def FD(i): return (i >> 6) & 0x1F
def VIT(i): return (i >> 16) & 0xF
def VIS(i): return (i >> 11) & 0xF
def VID(i): return (i >> 6) & 0xF


def imm11(i):
    v = i & 0x7FF
    return v - 0x800 if v & 0x400 else v


def upper_usage(up):
    u = Usage()
    u.pipeline = P_FMAC
    u.latency = FMAC_LATENCY
    op = up & 0x3F
    dest, fs, ft, fd = DEST(up), FS(up), FT(up), FD(up)
    if op <= 0x2F:
        u.add_vf_read(fs, dest)
        u.add_vf_write(fd, dest)
        if op <= 0x1B:
            u.add_vf_read(ft, lane(op & 3))
        elif op >= 0x28:
            u.add_vf_read(ft, 0xE if op == 0x2E else dest)
        if op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x21, 0x23, 0x25, 0x27, 0x29, 0x2D, 0x2E):
            u.acc_read = dest
        return u
    if op >= 0x3C:
        sp = (up & 3) | ((up >> 4) & 0x7C)
        writes_acc = (sp <= 0x0F or (0x18 <= sp <= 0x1C) or sp == 0x1E or (0x20 <= sp <= 0x2A) or (0x2C <= sp <= 0x2E))
        if writes_acc:
            u.add_vf_read(fs, dest)
            if sp <= 0x1B:
                u.add_vf_read(ft, lane(sp & 3))
            elif 0x28 <= sp <= 0x2E:
                u.add_vf_read(ft, 0xE if sp == 0x2E else dest)
            u.acc_write = dest
            if (0x08 <= sp <= 0x0F) or sp in (0x21, 0x23, 0x25, 0x27, 0x29, 0x2D):
                u.acc_read = dest
        elif 0x10 <= sp <= 0x17:
            u.add_vf_read(fs, dest)
            u.add_vf_write(ft, dest)
        elif sp == 0x1D:
            u.add_vf_read(fs, dest)
            u.add_vf_write(ft, dest)
        elif sp == 0x1F:
            u.add_vf_read(fs, 0xE)
            u.add_vf_read(ft, 0x1)
            u.writes_clip = True
        elif sp not in (0x2F, 0x30):
            u.reserved = True
        return u
    u.reserved = True
    return u


def lower_usage(lo):
    u = Usage()
    if lo == 0 or lo == 0x8000033C:
        return u
    op_hi = (lo >> 25) & 0x7F
    vft, vfs = FT(lo), FS(lo)
    vit, vis, vid = VIT(lo), VIS(lo), VID(lo)
    dest = DEST(lo)

    def read_vi(r):
        if r != 0:
            u.vi_read |= 1 << r

    def write_vi(r):
        if r != 0:
            u.vi_write |= 1 << r

    if op_hi == 0x00:
        u.pipeline, u.latency = P_LSU, 4
        read_vi(vis); u.add_vf_write(vft, dest)
        return u
    if op_hi == 0x01:
        u.pipeline, u.latency = P_LSU, 1
        read_vi(vit); u.add_vf_read(vfs, dest)
        return u
    if op_hi == 0x04:
        u.pipeline, u.latency = P_LSU, 4
        read_vi(vis); write_vi(vit)
        return u
    if op_hi == 0x05:
        u.pipeline, u.latency = P_LSU, 1
        read_vi(vis); read_vi(vit)
        return u
    if op_hi in (0x08, 0x09):
        u.pipeline, u.latency, u.delays = P_IALU, 1, True
        read_vi(vis); write_vi(vit)
        return u
    if op_hi in (0x10, 0x12, 0x13):
        u.pipeline, u.latency, u.reads_clip = P_IALU, 1, True
        write_vi(1)
        return u
    if op_hi == 0x11:
        u.pipeline, u.latency, u.writes_clip = P_FMAC, FMAC_LATENCY, True
        return u
    if op_hi in (0x14, 0x16, 0x17):
        u.pipeline, u.latency = P_IALU, 1
        write_vi(vit)
        return u
    if op_hi == 0x15:
        u.pipeline, u.latency = P_FMAC, FMAC_LATENCY
        return u
    if op_hi in (0x18, 0x1A, 0x1B):
        u.pipeline, u.latency = P_IALU, 1
        read_vi(vis); write_vi(vit)
        return u
    if op_hi == 0x1C:
        u.pipeline, u.latency, u.reads_clip = P_IALU, 1, True
        write_vi(vit)
        return u
    if op_hi == 0x20:
        u.pipeline = P_BRANCH
        return u
    if op_hi == 0x21:
        u.pipeline, u.latency = P_BRANCH, 1
        write_vi(vit)
        return u
    if op_hi == 0x24:
        u.pipeline = P_BRANCH
        read_vi(vis)
        return u
    if op_hi == 0x25:
        u.pipeline, u.latency = P_BRANCH, 1
        read_vi(vis); write_vi(vit)
        return u
    if op_hi in (0x28, 0x29):
        u.pipeline = P_BRANCH
        read_vi(vis); read_vi(vit)
        return u
    if op_hi in (0x2C, 0x2D, 0x2E, 0x2F):
        u.pipeline = P_BRANCH
        read_vi(vis)
        return u
    if op_hi != 0x40:
        u.reserved = True
        return u

    direct = lo & 0x3F
    if direct in (0x30, 0x31, 0x34, 0x35):
        u.pipeline, u.latency, u.delays = P_IALU, 1, True
        read_vi(vis); read_vi(vit); write_vi(vid)
        return u
    if direct == 0x32:
        u.pipeline, u.latency, u.delays = P_IALU, 1, True
        read_vi(vis); write_vi(vit)
        return u
    if direct < 0x3C:
        u.reserved = True
        return u

    sp = (lo & 3) | ((lo >> 4) & 0x7C)
    fsf = (lo >> 21) & 3
    ftf = (lo >> 23) & 3
    if sp in (0x30, 0x31):
        u.pipeline, u.latency = P_FMAC, 4
        u.add_vf_read(vfs, 0xF if sp == 0x31 else dest)
        u.add_vf_write(vft, dest)
    elif sp in (0x34, 0x36):
        u.pipeline, u.latency, u.vi_latency, u.delays = P_LSU, 4, 1, True
        read_vi(vis); write_vi(vis); u.add_vf_write(vft, dest)
    elif sp in (0x35, 0x37):
        u.pipeline, u.latency, u.delays = P_LSU, 1, True
        read_vi(vit); write_vi(vit); u.add_vf_read(vfs, dest)
    elif sp == 0x38:
        u.pipeline, u.latency = P_FDIV, 7
        u.add_vf_read(vfs, lane(fsf)); u.add_vf_read(vft, lane(ftf))
    elif sp == 0x39:
        u.pipeline, u.latency = P_FDIV, 7
        u.add_vf_read(vft, lane(ftf))
    elif sp == 0x3A:
        u.pipeline, u.latency = P_FDIV, 13
        u.add_vf_read(vfs, lane(fsf)); u.add_vf_read(vft, lane(ftf))
    elif sp == 0x3B:
        u.pipeline, u.wait_q = P_FDIV, True
    elif sp == 0x3C:
        u.pipeline, u.latency, u.delays = P_IALU, 1, True
        u.add_vf_read(vfs, lane(fsf)); write_vi(vit)
    elif sp == 0x3D:
        u.pipeline, u.latency = P_FMAC, 4
        read_vi(vis); u.add_vf_write(vft, dest)
    elif sp == 0x3E:
        u.pipeline, u.latency = P_LSU, 4
        read_vi(vis); write_vi(vit)
    elif sp == 0x3F:
        u.pipeline, u.latency = P_LSU, 1
        read_vi(vis); read_vi(vit)
    elif sp in (0x40, 0x41):
        u.pipeline, u.latency = P_FMAC, 4
        u.add_vf_write(vft, dest)
    elif sp in (0x42, 0x43):
        u.pipeline, u.latency = P_IALU, 1
        u.add_vf_read(vfs, lane(fsf))
    elif sp == 0x64:
        u.pipeline, u.latency = P_FMAC, 4
        u.add_vf_write(vft, dest)
    elif sp in (0x68, 0x69):
        u.pipeline, u.latency = P_IALU, 1
        write_vi(vit)
    elif sp == 0x6C:
        u.pipeline, u.latency = P_XGKICK, 2
        read_vi(vis)
    elif sp in (0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x7C, 0x7D):
        u.pipeline = P_EFU
        u.latency = {0x70: 11, 0x71: 18, 0x72: 18, 0x77: 18, 0x73: 24, 0x74: 54, 0x75: 54, 0x7C: 54,
                     0x76: 12, 0x78: 12, 0x7A: 12, 0x79: 29, 0x7D: 44}.get(sp, 0)
        if 0x70 <= sp <= 0x73:
            u.add_vf_read(vfs, 0xE)
        elif sp == 0x74:
            u.add_vf_read(vfs, 0xC)
        elif sp == 0x75:
            u.add_vf_read(vfs, 0xA)
        elif sp == 0x76:
            u.add_vf_read(vfs, 0xF)
        else:
            u.add_vf_read(vfs, lane(fsf))
    elif sp == 0x7B:
        u.pipeline, u.wait_p = P_EFU, True
    else:
        u.reserved = True
    return u


class Pair:
    """Decoded instruction pair (DecodedInstructionPair)."""

    def __init__(self, code, pc):
        self.pc = pc
        self.lo, self.up = struct.unpack_from("<II", code, pc)
        up = self.up
        self.ibit = bool(up & 0x80000000)
        self.ebit = bool(up & 0x40000000)
        self.mbit = bool(up & 0x20000000)
        self.dbit = bool(up & 0x10000000)
        self.tbit = bool(up & 0x08000000)
        self.uu = upper_usage(up)
        self.lu = Usage() if self.ibit else lower_usage(self.lo)
        self.shadow_reg = 0
        self.suppressed_lower_vf = 0
        w = self.uu.vf_write[0]
        if w != 0 and (self.lu.read_lanes(w) != 0 or self.lu.vf_write[0] == w):
            self.shadow_reg = w
            if self.lu.vf_write[0] == w:
                self.suppressed_lower_vf = w

    # derived
    @property
    def lower_is_nop(self):
        return self.ibit or self.lo == 0 or self.lo == 0x8000033C

    def written_vi(self):
        m = self.lu.vi_write
        for r in range(1, 16):
            if m & (1 << r):
                return r
        return 0

    def has_upper_write(self):
        return self.uu.vf_write[0] != 0

    def has_lower_write(self):
        r = self.lu.vf_write[0]
        return r != 0 and self.suppressed_lower_vf != r

    def has_distinct_lower_write(self):
        return self.has_lower_write() and (not self.has_upper_write() or self.lu.vf_write[0] != self.uu.vf_write[0])
