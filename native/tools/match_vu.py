#!/usr/bin/env python3
"""Match the oracle's VU1 trace against the disc: object space, VU1 microcode replay, transform prototype.

Read-only. Inputs (never written): game/ (BUILD.TOC/DAT, through kaido_model.py), a PS2X_TRACE_VU trace directory
(vu_trace.txt, unpack.bin, xgkick.bin, memsnap.bin, micro_*.bin) and a VU1 image assembled by
`vu1_disasm.py --assemble` (game code: keep under build/, never commit).

  python -I native/tools/match_vu.py objects --trace build/native_ref/vu_garage
  python -I native/tools/match_vu.py replay  --trace build/native_ref/vu_garage --image build/garage_scratch/vu1.bin
  python -I native/tools/match_vu.py proto   --trace build/native_ref/vu_garage --image build/garage_scratch/vu1.bin

objects : decode car / wheel packages with kaido_model.py and find which disc batch each distinct UNPACK batch of
          the trace is (header + count + positions), report match classes and the constant Y offset the EE adds.
replay  : run the microcode image in a small Python VU1 interpreter (in-order, flag pipeline of 4 cycles, Q 7 cycles,
          toward-zero FMAC rounding, branch-read quirk of integer ALU ops) from the first MSCAL 0 of the window, feeding it the
          traced UNPACKs, and compare every XGKICK packet with the oracle's. This is the proof that the microcode
          semantics documented in garage.md are right; it also yields the matrices (vf01..vf04 / vf16..vf19).
proto   : the native renderer's view: transform disc vertices (+ Y offset) with the matrices the replay produced, with
          plain float math (no microcode), and compare screen XY / Z / ST / ADC with the oracle GS vertices per mesh.
"""
import argparse
import collections
import math
import os
import re
import struct
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_model as km   # noqa: E402
import vu1_disasm as D     # noqa: E402

P = struct.Struct('<f'); U = struct.Struct('<I')
def f2b(x): return U.unpack(P.pack(x))[0]
def b2f(b): return P.unpack(U.pack(b & 0xFFFFFFFF))[0]
MAXB = 0x7F7FFFFF

LAT = {'up': 4, 'lq': 4, 'mv': 4, 'flag': 4, 'cflag': 4}   # result latencies in cycles
MODE = {'mac': 'z', 'div': 'n'}   # FMAC results truncate toward zero, DIV rounds to nearest (matches the oracle)
def rtz(x):
    if MODE['mac']=='n': return rtn2(x)
    return rtz0(x)

def rtn2(x):
    try: r=P.unpack(P.pack(x))[0]
    except OverflowError: return (b2f(MAXB) if x>0 else -b2f(MAXB)),8
    if r!=r or r in (math.inf,-math.inf): return (b2f(MAXB) if x>0 else -b2f(MAXB)),8
    bits=f2b(r)
    if (bits>>23)&0xFF==0: return (-0.0 if bits>>31 else 0.0),(5 if x!=0 else 1)
    return r,0

def rtz0(x):
    """double -> float32 value, toward zero, flush denormals, clamp overflow. returns (float, flags)"""
    if x != x: return 0.0, 0
    try:
        r = P.unpack(P.pack(x))[0]
    except OverflowError:
        return (b2f(MAXB) if x > 0 else -b2f(MAXB)), 8
    if r != r or r in (math.inf, -math.inf):
        return (b2f(MAXB) if x > 0 else -b2f(MAXB)), 8
    if abs(r) > abs(x):
        b = f2b(r); r = b2f(b - 1)
    bits = f2b(r)
    if (bits >> 23) & 0xFF == 0:
        return (-0.0 if bits >> 31 else 0.0), (5 if x != 0 else 1)
    return r, 0

def norm_in(v):
    b = f2b(v); e = (b >> 23) & 0xFF
    if e == 0: return -0.0 if b >> 31 else 0.0
    if e == 0xFF: return b2f((b & 0x80000000) | MAXB)
    return v

def rtn(x):
    r, fl = rtz(0.0)[0], 0
    try: r = P.unpack(P.pack(x))[0]
    except OverflowError: return b2f(MAXB) if x > 0 else -b2f(MAXB)
    b = f2b(r)
    if (b >> 23) & 0xFF == 0: return -0.0 if b >> 31 else 0.0
    return r

class VU:
    def __init__(self, img):
        self.img = img
        self.dm = [0] * 4096           # 1024 qw * 4 u32
        self.vf = [[0.0] * 4 for _ in range(32)]; self.vf[0][3] = 1.0
        self.vi = [0] * 16
        self.acc = [0.0] * 4
        self.q = 1.0; self.p = 0.0; self.I = 0.0
        self.mac = 0; self.clip = 0
        self.top = 0; self.itop = 0
        self.pc = 0
        self.cycle = 0; self.rdy_vf = [0]*32; self.rdy_vi = [0]*16; self.rdy_acc = 0
        self.pend = []; self.wclip = 0; self.qpend = None; self.ppend = None
        self.kicks = []                 # packets (bytes)
        self.dec = {}
    # ---- memory
    def rq(self, a): a &= 1023; return self.dm[a*4:a*4+4]
    def wq(self, a, vals, mask):
        a &= 1023
        for i in range(4):
            if mask & (8 >> i): self.dm[a*4+i] = vals[i]
    def vfb(self, r): return [f2b(x) for x in self.vf[r]]
    # ---- decode cache
    def decode(self, pc):
        d = self.dec.get(pc)
        if d is None:
            lo, up = struct.unpack_from('<II', self.img, pc)
            d = (lo, up); self.dec[pc] = d
        return d
    def run(self, startpc, maxpairs=200000):
        self.pc = startpc; self.stop = False; n = 0
        branch = None; stop_after = False; prevw = None
        self.kick_pending = []
        self.kick_vf = []               # vf01..04 at every XGKICK (screen matrix of that packet)
        while n < maxpairs:
            n += 1
            lo, up = self.decode(self.pc)
            pc = self.pc
            rv_, ri_ = self.reads(lo, up)
            rdy = self.cycle
            for r in rv_:
                if r != 'acc' and self.rdy_vf[r] > rdy: rdy = self.rdy_vf[r]
            for r in ri_:
                if self.rdy_vi[r] > rdy: rdy = self.rdy_vi[r]
            if 'acc' in rv_ and self.rdy_acc > rdy: rdy = self.rdy_acc
            rv_ = [r for r in rv_ if r != 'acc']
            self.cycle = rdy
            self.commit_pending()
            vfw = []; viw = []; mem = []; misc = []
            ibit = up >> 31
            self.cur_misc = misc
            self.upper(up, vfw)
            # lower
            newbranch = None
            if ibit:
                misc.append(('I', b2f(lo)))
            else:
                newbranch = self.lower(lo, pc, vfw, viw, mem, misc, prevw)
            # commit
            for ent in vfw:
                kind, r, vals, mask = ent[:4]; tag = ent[4] if len(ent) > 4 else 'up'
                if kind == 'vf':
                    if r == 0: continue
                    self.rdy_vf[r] = self.cycle + LAT[tag]
                    for i in range(4):
                        if mask & (8 >> i): self.vf[r][i] = vals[i]
                else:
                    self.rdy_acc = self.cycle + 4
                    for i in range(4):
                        if mask & (8 >> i): self.acc[i] = vals[i]
            # lower-unit register writes after upper reads
            prevw = None
            isload = ((lo >> 25) == 0x04) and not ibit
            h_ = lo >> 25; f_ = lo & 0x3F; f2_ = (lo & 3) | ((lo >> 4) & 0x7C)
            bdel = (not ibit) and (h_ in (0x08, 0x09) or (h_ == 0x40 and (f_ in (0x30, 0x31, 0x32, 0x34, 0x35) or (f_ >= 0x3C and f2_ in (0x34, 0x35, 0x36, 0x37, 0x3C, 0x3D)))))
            for r, v in viw:
                if r:
                    if bdel: prevw = (r, self.vi[r])
                    self.vi[r] = v & 0xFFFF
                    self.rdy_vi[r] = self.cycle + (4 if isload else 1)
            for a, vals, mask in mem: self.wq(a, vals, mask)
            for m in misc:
                if m[0] == 'I': self.I = m[1]
                elif m[0] == 'Q': self.qpend = (m[1], self.cycle + 7)
                elif m[0] == 'P': self.ppend = (m[1], self.cycle + 12)
                elif m[0] == 'MAC': self.pend.append((self.cycle + LAT['flag'], 'mac', m[1]))
                elif m[0] == 'CLIP': self.pend.append((self.cycle + LAT['cflag'], 'clip', m[1]))
                elif m[0] == 'KICK':
                    self.kick_pending.append(m[1]); self.kick_vf.append([list(self.vf[r]) for r in (1, 2, 3, 4)])
            # flow
            nxt = pc + 8
            if branch is not None:
                nxt = branch; branch = None
            if newbranch is not None:
                branch = newbranch
            if stop_after:
                self.pc = nxt if branch is None else nxt
                break
            if (up >> 30) & 1: stop_after = True
            self.pc = nxt
            self.cycle += 1
        self.cycle += 0
        self.flush_kicks()
        return n
    def flush_kicks(self):
        for a in self.kick_pending:
            out = bytearray(); qa = a
            while True:
                q = self.rq(qa); tag = q[0] | (q[1] << 32)
                nloop = tag & 0x7FFF; eop = (tag >> 15) & 1; flg = (tag >> 58) & 3
                nreg = (tag >> 60) & 15 or 16
                out += struct.pack('<4I', *q); qa += 1
                for _ in range(nloop * nreg if flg == 0 else nloop):
                    out += struct.pack('<4I', *self.rq(qa)); qa += 1
                if eop: break
            self.kicks.append(bytes(out))
        self.kick_pending = []
    # ---- upper
    def sc(self, op):
        return None
    def upper(self, w, out):
        op = w & 0x3F
        d = (w >> 21) & 0xF; ft = (w >> 16) & 31; fs = (w >> 11) & 31; fd = (w >> 6) & 31
        vf = self.vf
        S = [norm_in(x) for x in vf[fs]]
        T = [norm_in(x) for x in vf[ft]]
        acc = self.acc
        def bcv(b): return T[b]
        if op >= 0x3C:
            key = ((w >> 6) & 0x1F) * 4 + (w & 3)
            n = D.UP_SPEC.get(key)
            if n is None or n == 'NOP': return
            if n.startswith('ITOF'):
                sh = int(n[4:]); res = [rtz(struct.unpack('<i', U.pack(f2b(vf[fs][i])))[0] / float(1 << sh))[0] for i in range(4)]
                out.append(('vf', ft, res, d)); return
            if n.startswith('FTOI'):
                sh = int(n[4:]); res = []
                for i in range(4):
                    v = int(S[i] * (1 << sh)) if abs(S[i] * (1 << sh)) < 2147483648.0 else (2147483647 if S[i] > 0 else -2147483648)
                    res.append(b2f(v & 0xFFFFFFFF))
                out.append(('vf', ft, res, d)); return
            if n == 'ABS':
                out.append(('vf', ft, [abs(x) for x in S], d)); return
            if n == 'CLIP':
                w_ = abs(T[3]); bits = 0
                if S[0] > w_: bits |= 1
                if S[0] < -w_: bits |= 2
                if S[1] > w_: bits |= 4
                if S[1] < -w_: bits |= 8
                if S[2] > w_: bits |= 16
                if S[2] < -w_: bits |= 32
                self.wclip = ((self.wclip << 6) | bits) & 0xFFFFFF; self.cur_misc.append(('CLIP', self.wclip))
                return
            if n == 'OPMULA':
                res = [S[1]*T[2], S[2]*T[0], S[0]*T[1]]
                r = [rtz(x)[0] for x in res] + [acc[3]]
                out.append(('acc', 0, r, d & 14)); self.setmac(res_flags=[rtz(x)[1] for x in res], vals=r, dest=d & 14); return
            # ACC ops: base name
            base = n.rstrip('xyzwqi')
            bcn = None
            if n[-1] in 'xyzw' and n[-1] != 'A' and base.endswith('A') and False: pass
            kind = None
            nm = n
            # operand
            if nm.endswith(('x', 'y', 'z', 'w')) and nm[:-1] in ('ADDA', 'SUBA', 'MADDA', 'MSUBA', 'MULA'):
                rhs = [T['xyzw'.index(nm[-1])]] * 4; core = nm[:-1]
            elif nm.endswith('q') and nm[:-1] in ('ADDA', 'SUBA', 'MADDA', 'MSUBA', 'MULA'):
                rhs = [self.q] * 4; core = nm[:-1]
            elif nm.endswith('i') and nm[:-1] in ('ADDA', 'SUBA', 'MADDA', 'MSUBA', 'MULA'):
                rhs = [self.I] * 4; core = nm[:-1]
            else:
                rhs = T; core = nm
            res = self.arith(core, S, rhs, acc, True)
            r = [x[0] for x in res]; f = [x[1] for x in res]
            out.append(('acc', 0, r, d)); self.setmac(f, r, d); return
        # main ops
        if op in D.UP_MAIN:
            nm, b = D.UP_MAIN[op]; rhs = [T[b]] * 4
        else:
            nm = D.UP_FIX[op]
            if nm.endswith('q'): rhs = [self.q] * 4; nm = nm[:-1]
            elif nm.endswith('i'): rhs = [self.I] * 4; nm = nm[:-1]
            else: rhs = T
        if nm == 'OPMSUB':
            tw = (lambda v: rtz(v)[0]) if MODE.get('two') else (lambda v: v)
            res = [rtz(acc[0] - tw(S[1]*T[2])), rtz(acc[1] - tw(S[2]*T[0])), rtz(acc[2] - tw(S[0]*T[1]))]
            r = [x[0] for x in res] + [vf[fd][3]]
            out.append(('vf', fd, r, d & 14)); self.setmac([x[1] for x in res], r, d & 14); return
        res = self.arith(nm, S, rhs, acc, False)
        r = [x[0] for x in res]; f = [x[1] for x in res]
        out.append(('vf', fd, r, d)); self.setmac(f, r, d)
    def setmac(self, res_flags, vals, dest):
        if dest == 0: return
        mac = 0
        for i in range(4):
            lane = 8 >> i
            if not (dest & lane): continue
            b = f2b(vals[i]); fl = res_flags[i] if i < len(res_flags) else 0
            if (b & 0x7FFFFFFF) == 0: mac |= lane
            if b >> 31: mac |= lane << 4
            if fl & 4: mac |= lane << 8
            if fl & 8: mac |= lane << 12
        self.cur_misc.append(('MAC', mac))
    def arith(self, nm, S, R, acc, toacc):
        out = []
        for i in range(4):
            s, r = S[i], R[i]
            if nm in ('ADD', 'ADDA'): x = s + r
            elif nm in ('SUB', 'SUBA'): x = s - r
            elif nm in ('MUL', 'MULA'): x = s * r
            elif nm in ('MADD', 'MADDA'): x = acc[i] + (rtz(s * r)[0] if MODE.get('two') else s * r)
            elif nm in ('MSUB', 'MSUBA'): x = acc[i] - (rtz(s * r)[0] if MODE.get('two') else s * r)
            elif nm == 'MAX': out.append((max(s, r), 0)); continue
            elif nm == 'MINI': out.append((min(s, r), 0)); continue
            else: raise NotImplementedError(nm)
            out.append(rtz(x))
        return out
    # ---- lower
    def lower(self, w, pc, vfw, viw, mem, misc, prevw):
        vi = self.vi
        hi = w >> 25
        d = (w >> 21) & 0xF; ft = (w >> 16) & 31; fs = (w >> 11) & 31
        it, is_ = ft, fs
        imm11 = D.s(w & 0x7FF, 11)
        tgt = (pc + 8 + imm11 * 8) & 0x3FFF
        def rv(r):   # branch read: previous-pair write hides new value
            if prevw and prevw[0] == r: return prevw[1]
            return vi[r] if r else 0
        if hi == 0x00:
            vfw.append(('vf', ft, [b2f(x) for x in self.rq(vi[is_] + imm11)], d, 'lq')); return None
        if hi == 0x01:
            mem.append(((vi[it] + imm11) & 1023, self.vfb(fs), d)); return None
        if hi == 0x04:
            q = self.rq(vi[is_] + imm11); lane = {8: 0, 4: 1, 2: 2, 1: 3}[d]; viw.append((it, q[lane])); return None
        if hi == 0x05:
            a = (vi[is_] + imm11) & 1023
            mem.append((a, [vi[it]] * 4, d)); return None
        if hi in (0x08, 0x09):
            imm = ((w >> 10) & 0x7800) | (w & 0x7FF)
            viw.append((it, vi[is_] + imm if hi == 8 else vi[is_] - imm)); return None
        if hi == 0x12:
            viw.append((1, 1 if (self.clip & (w & 0xFFFFFF)) else 0)); return None
        if hi == 0x13:
            viw.append((1, 1 if ((self.clip | (w & 0xFFFFFF)) & 0xFFFFFF) == 0xFFFFFF else 0)); return None
        if hi == 0x11:
            self.wclip = w & 0xFFFFFF; misc.append(('CLIP', self.wclip)); return None
        if hi == 0x1C:
            viw.append((it, self.clip & 0xFFFF)); return None
        if hi == 0x1A:
            viw.append((it, self.mac & vi[is_])); return None
        if hi == 0x20: return tgt
        if hi == 0x21:
            viw.append((it, (pc + 16) // 8)); return tgt
        if hi == 0x24: return (rv(is_) * 8) & 0x3FFF
        if hi == 0x28: return tgt if rv(it) == rv(is_) else None
        if hi == 0x29: return tgt if rv(it) != rv(is_) else None
        if hi == 0x2C: return tgt if D.s(rv(is_), 16) < 0 else None
        if hi == 0x2D: return tgt if D.s(rv(is_), 16) > 0 else None
        if hi == 0x2E: return tgt if D.s(rv(is_), 16) <= 0 else None
        if hi == 0x2F: return tgt if D.s(rv(is_), 16) >= 0 else None
        if hi == 0x40:
            f = w & 0x3F
            if f == 0x30: viw.append(((w >> 6) & 31, vi[is_] + vi[it])); return None
            if f == 0x31: viw.append(((w >> 6) & 31, vi[is_] - vi[it])); return None
            if f == 0x34: viw.append(((w >> 6) & 31, vi[is_] & vi[it])); return None
            if f == 0x35: viw.append(((w >> 6) & 31, vi[is_] | vi[it])); return None
            if f == 0x32: viw.append((it, vi[is_] + D.s((w >> 6) & 31, 5))); return None
            f2 = (w & 3) | ((w >> 4) & 0x7C)
            fsf, ftf = (w >> 21) & 3, (w >> 23) & 3
            if f2 == 0x30:
                vfw.append(('vf', ft, list(self.vf[fs]), d, 'mv')); return None
            if f2 == 0x31:
                s = self.vf[fs]; vfw.append(('vf', ft, [s[1], s[2], s[3], s[0]], d, 'mv')); return None
            if f2 == 0x34:
                vfw.append(('vf', ft, [b2f(x) for x in self.rq(vi[is_])], d, 'lq')); viw.append((is_, vi[is_] + 1)); return None
            if f2 == 0x35:
                mem.append((vi[it] & 1023, self.vfb(fs), d)); viw.append((it, vi[it] + 1)); return None
            if f2 == 0x38:
                a = norm_in(self.vf[fs][fsf]); b = norm_in(self.vf[ft][ftf])
                if b == 0: q = b2f(MAXB) if (f2b(a) ^ f2b(b)) >> 31 == 0 else -b2f(MAXB)
                else: q = (rtn(a / b) if MODE['div']=='n' else rtz0(a/b)[0])
                misc.append(('Q', q)); return None
            if f2 == 0x3C:
                viw.append((it, f2b(self.vf[fs][fsf]))); return None
            if f2 == 0x3E:
                q = self.rq(vi[is_]); lane = {8: 0, 4: 1, 2: 2, 1: 3}[d]; viw.append((it, q[lane])); return None
            if f2 == 0x3F:
                mem.append((vi[is_] & 1023, [vi[it]] * 4, d)); return None
            if f2 == 0x64:
                vfw.append(('vf', ft, [self.p] * 4, d)); return None
            if f2 == 0x68: viw.append((it, self.top)); return None
            if f2 == 0x69: viw.append((it, self.itop)); return None
            if f2 == 0x6C: misc.append(('KICK', vi[is_] & 1023)); return None
            if f2 == 0x73:
                v = [norm_in(x) for x in self.vf[fs]]; l2 = v[0]*v[0] + v[1]*v[1] + v[2]*v[2]
                misc.append(('P', rtz(1.0 / math.sqrt(l2))[0] if l2 > 0 else b2f(MAXB))); return None
            if f2 == 0x7B: return None
            raise NotImplementedError('lower special %02x at %04x' % (f2, pc))
        if w == 0x8000033c: return None
        raise NotImplementedError('lower %02x at %04x' % (hi, pc))

# ---------------- trace replay
def unpack_apply(vu, e):
    vn, vl, usn = int(e['vn']), int(e['vl']), int(e['usn'])
    num, cl, wl = int(e['num']), int(e['cl']), int(e['wl'])
    dest = int(e['dest_qw']); data = e['data']; comps = vn + 1
    bits = (32, 16, 8, 5)[vl]
    off = 0
    for i in range(num):
        if cl >= wl: a = dest + (i // wl) * cl + (i % wl)
        else: a = dest + i
        a &= 1023
        old = vu.dm[a*4:a*4+4]
        if vn == 0:     # S: broadcast
            if bits == 32: v = [U.unpack_from(data, off)[0]] * 4; off += 4
            elif bits == 16:
                x = struct.unpack_from('<H' if usn else '<h', data, off)[0]; v = [x & 0xFFFFFFFF] * 4; off += 2
            else:
                x = data[off] if usn else struct.unpack_from('<b', data, off)[0]; v = [x & 0xFFFFFFFF] * 4; off += 1
        else:
            v = list(old)
            for c in range(comps):
                if bits == 32: x = U.unpack_from(data, off)[0]; off += 4
                elif bits == 16:
                    x = struct.unpack_from('<H' if usn else '<h', data, off)[0] & 0xFFFFFFFF; off += 2
                else:
                    x = data[off] if usn else struct.unpack_from('<b', data, off)[0] & 0xFFFFFFFF; off += 1
                v[c] = x
        # per-vector alignment: word-align after each vector? (packed stream, aligned at end)
        vu.dm[a*4:a*4+4] = v


def _commit_pending(self):
    c = self.cycle
    if self.pend:
        keep = []
        for t, k, v in self.pend:
            if t <= c:
                if k == 'mac': self.mac = v
                else: self.clip = v
            else: keep.append((t, k, v))
        self.pend = keep
    if self.qpend and self.qpend[1] <= c: self.q = self.qpend[0]; self.qpend = None
    if self.ppend and self.ppend[1] <= c: self.p = self.ppend[0]; self.ppend = None
VU.commit_pending = _commit_pending

def _reads(self, lo, up):
    vf = set(); vi = set()
    ibit = up >> 31
    op = up & 0x3F; ft = (up >> 16) & 31; fs = (up >> 11) & 31
    if up != 0x2ff and (up & 0x7FF) != 0x2FF:
        if op >= 0x3C:
            key = ((up >> 6) & 0x1F) * 4 + (up & 3)
            n = D.UP_SPEC.get(key)
            if n and n != 'NOP':
                vf.add(fs)
                if not (n.startswith(('ITOF', 'FTOI')) or n == 'ABS'): vf.add(ft)
                if n.startswith('MADDA') or n.startswith('MSUBA'): vf.add('acc')
        else:
            vf.add(fs); vf.add(ft)
            if op in (0x08, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x21, 0x23, 0x25, 0x27, 0x29, 0x2D, 0x2E): vf.add('acc')
    if not ibit:
        hi = lo >> 25; f = lo & 0x3F
        lft = (lo >> 16) & 31; lfs = (lo >> 11) & 31
        if hi == 0x00: vi.add(lfs)
        elif hi == 0x01: vf.add(lfs); vi.add(lft)
        elif hi in (0x04,): vi.add(lfs)
        elif hi == 0x05: vi.add(lfs); vi.add(lft)
        elif hi in (0x08, 0x09): vi.add(lfs)
        elif hi in (0x28, 0x29): vi.add(lft); vi.add(lfs)
        elif hi in (0x2C, 0x2D, 0x2E, 0x2F, 0x24): vi.add(lfs)
        elif hi == 0x1A: vi.add(lfs)
        elif hi == 0x40:
            if f in (0x30, 0x31, 0x34, 0x35): vi.add(lfs); vi.add(lft)
            elif f == 0x32: vi.add(lfs)
            elif f >= 0x3C:
                f2 = (lo & 3) | ((lo >> 4) & 0x7C)
                if f2 in (0x30, 0x31, 0x3C, 0x7C, 0x73): vf.add(lfs)
                elif f2 in (0x35, 0x37): vf.add(lfs); vi.add(lft)
                elif f2 in (0x34, 0x36): vi.add(lfs)
                elif f2 in (0x38, 0x3A): vf.add(lfs); vf.add(lft)
                elif f2 == 0x39: vf.add(lft)
                elif f2 in (0x3E,): vi.add(lfs)
                elif f2 == 0x3F: vi.add(lfs); vi.add(lft)
                elif f2 == 0x6C: vi.add(lfs)
    vf.discard(0); vi.discard(0)
    return vf, vi
VU.reads = _reads


# ----------------------------------------------------------------------------------------------- trace reading
def read_trace(d):
    unp = open(os.path.join(d, 'unpack.bin'), 'rb').read()
    xg = open(os.path.join(d, 'xgkick.bin'), 'rb').read()
    ev = []
    for line in open(os.path.join(d, 'vu_trace.txt')):
        if not line.startswith('VUTRACE '):
            continue
        e = dict(re.findall(r'(\w+)=(\S+)', line))
        e['t'] = line.split(' ', 2)[1]
        p = e.get('payload')
        if p:
            if p.startswith('hex:'):
                e['data'] = bytes.fromhex(p[4:])
            else:
                m = re.match(r'blob:(\w+)\.bin:off=(\d+):len=(\d+)', p)
                o, n = int(m.group(2)), int(m.group(3))
                e['data'] = (unp if m.group(1) == 'unpack' else xg)[o:o + n]
        ev.append(e)
    return ev


def parse_gif3(pk):
    """GIF packet with 3 packed registers per loop (ST, RGBAQ, XYZF2): list of (st, rgba, (x, y, z, w))."""
    tg = struct.unpack_from('<Q', pk, 0)[0]
    nl, nreg = tg & 0x7FFF, (tg >> 60) & 15
    if nreg != 3 or (tg >> 58) & 3:
        return None
    out = []
    for i in range(nl):
        st = struct.unpack_from('<3f', pk, 16 + 48 * i)
        rgba = struct.unpack_from('<4I', pk, 16 + 48 * i + 16)
        x, y, z, w = struct.unpack_from('<4I', pk, 16 + 48 * i + 32)
        out.append((st, rgba, (x & 0xFFFF, y & 0xFFFF, z, w)))
    return out


def prim_of(pk):
    return (struct.unpack_from('<Q', pk, 0)[0] >> 47) & 0x7FF


# ----------------------------------------------------------------------------------------------- objects
def load_disc_batches(tocs, game):
    disc = {}
    for t in tocs:
        try:
            data, _ = km.load(t, game)
            pk = km.Package(data)
            mo = km.parse_model(data, pk.offs[0])
        except Exception:
            continue
        for m in mo['meshes']:
            for si, sp in enumerate(m.subs):
                for bi, b in enumerate(sp.batches):
                    if b.bmin and b.pos:
                        k = (struct.pack('<3f', *b.bmin) + struct.pack('<3f', *b.bmax), b.n)
                        disc.setdefault(k, []).append((t, m.index, si, bi, b))
    return disc


def trace_batches(ev):
    """Distinct (header, count, position payload) batches, with the index of their header UNPACK."""
    tb = {}
    for i, e in enumerate(ev):
        if e['t'] == 'UNPACK' and e['vn'] == '3' and e['cl'] == '2' and e['wl'] == '2' and len(e['data']) == 32:
            key = e['data'][:12] + e['data'][16:28]
            n = struct.unpack_from('<I', e['data'], 28)[0] & 0x7FFF
            for f in ev[i + 1:i + 4]:
                if f['t'] == 'UNPACK' and f['vn'] == '2' and f['vl'] == '0' and f['cl'] == '4':
                    tb.setdefault((key, n, f['data']), i)
                    break
    return tb


def match_one(c, n, data):
    """Best disc candidate for one trace batch: (class, toc, mesh, sub, batch, dy, spread)."""
    best = None
    for (t, mi, si, bi, b) in c:
        d = [tuple(struct.unpack_from('<3f', data, 12 * k)[j] - b.pos[k][j] for j in range(3)) for k in range(n)]
        mn = [min(v[j] for v in d) for j in range(3)]
        mx = [max(v[j] for v in d) for j in range(3)]
        spread = max(mx[j] - mn[j] for j in range(3))
        xz = max(abs(v[0]) for v in d + [(0, 0, 0)]) + max(abs(v[2]) for v in d)
        score = (spread, xz)
        if best is None or score < best[0]:
            best = (score, t, mi, si, bi, (mn[0], mn[1], mn[2]))
    (spread, xz), t, mi, si, bi, off = best
    if spread < 1e-5:
        cls = 'same+offset' if max(abs(x) for x in off) > 1e-6 else 'exact'
    else:
        cls = 'transformed'
    return cls, t, mi, si, bi, off, spread


def cmd_objects(a):
    ev = read_trace(a.trace)
    tb = trace_batches(ev)
    tocs = [int(x) for x in a.tocs.split(',')] if a.tocs else \
        list(range(2474, 2480)) + list(range(2576, 2583)) + [2780, 2829] + list(range(2180, 2186))
    disc = load_disc_batches(tocs, a.game)
    cls, bytoc, offs, miss = collections.Counter(), collections.Counter(), collections.Counter(), 0
    for (key, n, data), i in tb.items():
        c = disc.get((key, n))
        if not c:
            miss += 1
            continue
        k, t, mi, si, bi, off, spread = match_one(c, n, data)
        cls[k] += 1
        bytoc[(t, k)] += 1
        if k != 'transformed':
            offs[tuple(round(x, 4) for x in off)] += 1
    print('distinct trace batches:', len(tb), ' without a disc header match:', miss)
    print('classes (exact = identical floats, same+offset = same floats plus a constant offset, transformed = EE moved the vertices):')
    for k, v in cls.most_common():
        print('   %-12s %d' % (k, v))
    print('per TOC:', sorted(bytoc.items()))
    print('constant offsets (x,y,z) of the exact/same+offset class:', offs.most_common(6))


# ----------------------------------------------------------------------------------------------- replay
def unpack_apply(vu, e):
    vn, vl, usn = int(e['vn']), int(e['vl']), int(e['usn'])
    num, cl, wl = int(e['num']), int(e['cl']), int(e['wl'])
    dest, data = int(e['dest_qw']), e['data']
    comps, bits, off = vn + 1, (32, 16, 8, 5)[vl], 0
    for i in range(num):
        a = (dest + (i // wl) * cl + (i % wl) if cl >= wl else dest + i) & 1023
        old = vu.dm[a * 4:a * 4 + 4]
        def rd():
            nonlocal off
            if bits == 32:
                x = U.unpack_from(data, off)[0]; off += 4
            elif bits == 16:
                x = struct.unpack_from('<H' if usn else '<h', data, off)[0] & 0xFFFFFFFF; off += 2
            else:
                x = (data[off] if usn else struct.unpack_from('<b', data, off)[0]) & 0xFFFFFFFF; off += 1
            return x
        if vn == 0:
            v = [rd()] * 4
        else:
            v = list(old)
            for c in range(comps):
                v[c] = rd()
        vu.dm[a * 4:a * 4 + 4] = v


def replay(a, hook=None):
    """Replay the trace through the interpreter. Yields (event_run, oracle_packets, my_packets, vu, batch_events)."""
    ev = read_trace(a.trace)
    img = open(a.image, 'rb').read()
    mem = open(os.path.join(a.trace, 'memsnap.bin'), 'rb').read()
    vu = VU(img)
    k, started, cur, runs, pend_unpack = -1, False, None, 0, []
    for e in ev:
        t = e['t']
        if t == 'MSCAL' and e['memsnap'].startswith('off'):
            k += 1
            if k == a.start_snap:
                started = True
                o = int(e['memsnap'].split(':')[1])
                vu.dm = list(struct.unpack('<4096I', mem[o:o + 16384]))
        if not started:
            continue
        if t == 'UNPACK':
            unpack_apply(vu, e)
            pend_unpack.append(e)
        elif t == 'MSCAL':
            vu.top, vu.itop, vu.kicks, vu.kick_vf = int(e['top']), int(e['itop']), [], []
            cur = {'e': e, 'xg': [], 'unpack': pend_unpack}
            pend_unpack = []
            pc = vu.pc if e['startpc'] == 'resume' else int(e['startpc'], 16)
            cur['pc0'] = pc
            if getattr(a, 'pre_run', None):
                a.pre_run(vu)
            vu.run(pc)
        elif t == 'XGKICK' and cur:
            cur['xg'].append(e['data'])
        elif t == 'RUN' and cur:
            runs += 1
            yield e, cur, vu.kicks, vu
            cur = None
            if runs >= a.max_runs:
                return


def cmd_replay(a):
    st = collections.defaultdict(lambda: collections.Counter())
    mx = collections.defaultdict(lambda: {'dxy': 0, 'dz': 0, 'dst': 0.0})
    t0 = time.time()
    degenerate = nondegenerate_bad = 0
    for run, cur, mine, vu in replay(a):
        key = run['startpc']
        s, m = st[key], mx[key]
        for x, y in zip(cur['xg'], mine):
            s['packets'] += 1
            if len(x) != len(y):
                s['badlen'] += 1
                continue
            s['exact'] += (x == y)
            px, py = parse_gif3(x), parse_gif3(y)
            if px is None:
                continue
            for i, (u, v) in enumerate(zip(px, py)):
                s['verts'] += 1
                s['rgba_bad'] += (u[1] != v[1])
                if (u[2][3] >> 15) != (v[2][3] >> 15):
                    s['adc_diff'] += 1
                    if i >= 2:
                        p0, p1, p2 = px[i - 2][2], px[i - 1][2], u[2]
                        cr = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p1[1] - p0[1]) * (p2[0] - p0[0])
                        s['adc_diff_zero_area'] += (cr == 0)
                if not (u[2][3] & 0x8000):
                    m['dxy'] = max(m['dxy'], abs(u[2][0] - v[2][0]), abs(u[2][1] - v[2][1]))
                    m['dz'] = max(m['dz'], abs(u[2][2] - v[2][2]))
                    for p, q in zip(u[0][:2], v[0][:2]):
                        if abs(p) > 1e-30:
                            m['dst'] = max(m['dst'], abs(p - q) / abs(p))
    print('replay %.1fs' % (time.time() - t0))
    print('%-8s %8s %7s %8s %9s %9s %10s %6s %4s %9s' % ('start pc', 'packets', 'exact', 'verts', 'rgba_bad', 'adc_diff',
                                                         'zero-area', 'max dXY', 'dZ', 'max dST/ST'))
    for key in sorted(st):
        s, m = st[key], mx[key]
        print('%-8s %8d %7d %8d %9d %9d %10d %6d %4d %9.2e' % (key, s['packets'], s['exact'], s['verts'], s['rgba_bad'],
                                                              s['adc_diff'], s['adc_diff_zero_area'], m['dxy'], m['dz'], m['dst']))


def mat_mul(A, B):
    return [[sum(A[i][k] * B[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def trace_runs(a):
    """Runs from a trace with RUNSTART records (PS2X_TRACE_VU_RUNMEM): no interpreter needed.
    Yields dict(startpc, vi09, mat (vf01..vf04 at run start), xg (oracle packets), unpack (UNPACK events before the MSCAL))."""
    ev = read_trace(a.trace)
    rm = open(os.path.join(a.trace, 'runmem.bin'), 'rb').read()
    pend, cur = [], None
    for e in ev:
        t = e['t']
        if t == 'UNPACK':
            pend.append(e)
        elif t == 'MSCAL':
            cur = {'unpack': pend, 'xg': [], 'kind': e['kind']}
            pend = []
        elif t == 'RUNSTART' and cur is not None:
            cur['startpc'] = e['startpc']
            cur['vi09'] = int(e['vi09'])
            cur['mat'] = [[float(x) for x in e['vf0%d' % r].split(',')] for r in (1, 2, 3, 4)]
            m = re.search(r'off:(\d+):len=(\d+)', e.get('runmem', ''))
            if m and int(m.group(2)) >= 2048:
                mem = rm[int(m.group(1)):int(m.group(1)) + 2048]
                q = lambda a0, n: [list(struct.unpack_from('<4f', mem, 16 * (a0 + i))) for i in range(n)]
                cur['mem'] = mem
                cur['mem84'] = q(84, 4)
                cur['prod'] = mat_mul(mat_mul(q(41, 4), q(17, 4)), q(21, 4))
        elif t == 'XGKICK' and cur is not None:
            cur['xg'].append(e['data'])
        elif t == 'RUN' and cur is not None:
            cur['vi09end'] = int(e.get('vi09end', -1))
            yield cur
            cur = None


# ----------------------------------------------------------------------------------------------- prototype
def draw_source(a):
    """(run dict with 'unpack' and 'xg', matrix rows vf01..vf04). RUNSTART trace: matrices from the trace; else from the replay."""
    if a.runstart:
        for r in trace_runs(a):
            yield r, r[getattr(a, 'matrix', 'mat')]
    else:
        for run, cur, mine, vu in replay(a):
            cur['kick_vf'] = list(vu.kick_vf)
            yield cur, [vu.vf[r] for r in (1, 2, 3, 4)]


def cmd_proto(a):
    """Native-style transform of disc vertices against the oracle GS vertices of the textured passes (prim 0x2c/0x3c)."""
    ev = read_trace(a.trace)
    tb = trace_batches(ev)
    tocs = [int(x) for x in a.tocs.split(',')] if a.tocs else list(range(2474, 2480)) + list(range(2576, 2583)) + [2780, 2829]
    disc = load_disc_batches(tocs, a.game)
    lut = {}
    for (key, n, data), i in tb.items():
        c = disc.get((key, n))
        if c:
            k, t, mi, si, bi, off, spread = match_one(c, n, data)
            if k != 'transformed':
                b = [x for x in c if x[0] == t and x[1] == mi and x[2] == si and x[3] == bi][0][4]
                lut[(key, n, data)] = (t, mi, b, off)
    stats = collections.defaultdict(lambda: {'verts': 0, 'dxy': 0, 'dz': 0, 'dst': 0.0, 'adc_bad': 0, 'adc_bad_deg': 0, 'batches': 0, 'dxy_ex': 0, 'dz_ex': 0, 'axis': 0})
    for cur, M in draw_source(a):
        # vertex batch of this run = the last pos UNPACK group before the MSCAL
        grp = [e for e in cur['unpack']]
        hdr = next((e for e in grp if e['vn'] == '3' and e['cl'] == '2' and e['wl'] == '2' and len(e['data']) == 32), None)
        pos = next((e for e in grp if e['vn'] == '2' and e['vl'] == '0' and e['cl'] == '4'), None)
        if not hdr or not pos or not cur['xg']:
            continue
        n = struct.unpack_from('<I', hdr['data'], 28)[0] & 0x7FFF
        hit = lut.get((hdr['data'][:12] + hdr['data'][16:28], n, pos['data']))
        if not hit:
            continue
        t, mi, b, off = hit
        pkt = None
        for xi, x in enumerate(cur['xg']):
            if prim_of(x) in (0x2C, 0x3C, 0x6C) and parse_gif3(x) and len(parse_gif3(x)) == n:
                pkt = parse_gif3(x)
                if a.matrix == 'kick' and xi < len(cur.get('kick_vf', [])):
                    M = cur['kick_vf'][xi]
                break
        if pkt is None:
            continue
        key = (t, mi)
        s = stats[key]
        s['batches'] += 1
        for k in range(n):
            p = (b.pos[k][0] + off[0], b.pos[k][1] + off[1], b.pos[k][2] + off[2])
            X = [p[0] * M[0][j] + p[1] * M[1][j] + p[2] * M[2][j] + M[3][j] for j in range(4)]
            u = pkt[k]
            if X[3] <= 0:
                continue
            q = 1.0 / X[3]
            sx, sy, sz = int(X[0] * q * 16), int(X[1] * q * 16), int(X[2] * q * 16)
            s['verts'] += 1
            adc = (u[2][3] >> 15) & 1
            if not adc and abs(p[0]) + abs(p[1]) < 1e-6:
                s['axis'] += 1          # wheel hub axis vertex: the VU output is not the plain projection (see garage.md 7.7)
            elif not adc:
                s['dxy_ex'] = max(s['dxy_ex'], abs(sx - u[2][0]), abs(sy - u[2][1]))
                s['dz_ex'] = max(s['dz_ex'], abs((sz & 0xFFFFFFFF) - u[2][2]))
            if not adc:
                s['dxy'] = max(s['dxy'], abs(sx - u[2][0]), abs(sy - u[2][1]))
                s['dz'] = max(s['dz'], abs((sz & 0xFFFFFFFF) - u[2][2]))
                if b.uv and k < len(b.uv):
                    for val, ref in ((b.uv[k][0] / 4096.0 * q, u[0][0]), (b.uv[k][1] / 4096.0 * q, u[0][1])):
                        if abs(ref) > 1e-20:
                            s['dst'] = max(s['dst'], abs(val - ref) / abs(ref))
    print('%-12s %8s %8s %6s %6s %10s %8s %8s %6s' % ('toc/mesh', 'batches', 'verts', 'dXY', 'dZ', 'dST/ST', 'dXYnoax', 'dZnoax', 'axisv'))
    for key in sorted(stats):
        s = stats[key]
        print('%-12s %8d %8d %6d %6d %10.2e %8d %8d %6d' % ('%d/%d' % key, s['batches'], s['verts'], s['dxy'], s['dz'], s['dst'], s['dxy_ex'], s['dz_ex'], s['axis']))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=('objects', 'replay', 'proto'))
    ap.add_argument('--trace', default='build/native_ref/vu_garage')
    ap.add_argument('--image', default='build/garage_scratch/vu1.bin')
    ap.add_argument('--game', default='game')
    ap.add_argument('--tocs', help='comma list of TOC ids for objects')
    ap.add_argument('--start-snap', type=int, default=8, help='memsnap index to start the replay from (must be a MSCAL 0 setup)')
    ap.add_argument('--runstart', action='store_true', help='trace has RUNSTART records (vu_garage2): use their matrices, no replay')
    ap.add_argument('--matrix', default='mat', choices=('mat', 'mem84', 'prod', 'kick'), help='with --runstart: RUNSTART vf01..04, runmem qw84..87, or object x view x projection from runmem qw41/17/21')
    ap.add_argument('--max-runs', type=int, default=10 ** 9)
    a = ap.parse_args()
    {'objects': cmd_objects, 'replay': cmd_replay, 'proto': cmd_proto}[a.cmd](a)


if __name__ == '__main__':
    main()
