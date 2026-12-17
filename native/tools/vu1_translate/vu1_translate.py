#!/usr/bin/env python3
"""VU1 microcode -> C++ translator for the oracle (stage 2/3).

usage:
  python -I vu1_translate.py --code code_<hash>.bin --entries 0x0,0x1c0,... --out <dir>/vu1_<hash>.cpp
                             [--report report.txt] [--verify-usage dump.txt] [--force-accept]

The output is derived from game code: write it only into an ignored directory
(PS2Recomp/ps2xRuntime/output/vu1/) and never commit it.

Model (see native/tools/vu1_translate/README in the generated header comment for the full list):
  * Straight-line C++ per pair, gotos for branches. A branch pair is followed by a copy of its delay-slot pair
    (labels D_xxxx_tttt); an E-bit pair is followed by a terminal copy of its delay pair (labels E_xxxx / X_xxxx_tttt).
  * VF/VI/ACC/flag/Q/P writes are applied immediately. This is exact when no read can happen before the write has
    completed in the interpreter's pipeline model; the analysis proves that per entry (forward dataflow over the
    pair graph) and rejects the entry otherwise.
  * The interpreter's cycle counter is reproduced exactly (one cycle per pair + the stalls that remain: XGKICK
    back-pressure, DIV/WAITQ, EFU resource/WAITP) so XGKICK streaming sees the same VU memory as the interpreter.
"""
import argparse
import hashlib
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vu1_isa import *  # noqa

CODE_SIZE = 16384
MASK = 0x3FFF

# ---------------------------------------------------------------------------------------------------------------
# resource indices for the hazard analysis
# ---------------------------------------------------------------------------------------------------------------
R_VF = 0            # reg*4 + component (component 0 = x), 128 entries
R_VI = 128          # +reg
R_MAC, R_STATUS, R_CLIP, R_Q, R_P = 144, 145, 146, 147, 148
NRES = 149

LOWER_NAMES = {
    0x00: "LQ", 0x01: "SQ", 0x04: "ILW", 0x05: "ISW", 0x08: "IADDIU", 0x09: "ISUBIU", 0x10: "FCEQ", 0x11: "FCSET",
    0x12: "FCAND", 0x13: "FCOR", 0x14: "FSEQ", 0x15: "FSSET", 0x16: "FSAND", 0x17: "FSOR", 0x18: "FMEQ",
    0x1A: "FMAND", 0x1B: "FMOR", 0x1C: "FCGET", 0x20: "B", 0x21: "BAL", 0x24: "JR", 0x25: "JALR", 0x28: "IBEQ",
    0x29: "IBNE", 0x2C: "IBLTZ", 0x2D: "IBGTZ", 0x2E: "IBLEZ", 0x2F: "IBGEZ"}
L1_NAMES = {0x30: "IADD", 0x31: "ISUB", 0x32: "IADDI", 0x34: "IAND", 0x35: "IOR"}
L2_NAMES = {0x30: "MOVE", 0x31: "MR32", 0x34: "LQI", 0x35: "SQI", 0x36: "LQD", 0x37: "SQD", 0x38: "DIV",
            0x39: "SQRT", 0x3A: "RSQRT", 0x3B: "WAITQ", 0x3C: "MTIR", 0x3D: "MFIR", 0x3E: "ILWR", 0x3F: "ISWR",
            0x40: "RNEXT", 0x41: "RGET", 0x42: "RINIT", 0x43: "RXOR", 0x64: "MFP", 0x68: "XTOP", 0x69: "XITOP",
            0x6C: "XGKICK", 0x70: "ESADD", 0x71: "ERSADD", 0x72: "ELENG", 0x73: "ERLENG", 0x74: "EATANxy",
            0x75: "EATANxz", 0x76: "ESUM", 0x77: "ERSQRT", 0x78: "ESQRT", 0x79: "ESIN", 0x7A: "ERCPR",
            0x7B: "WAITP", 0x7C: "EATAN", 0x7D: "EEXP"}
BRANCHES = ("B", "BAL", "JR", "JALR", "IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ")
COND_BRANCHES = ("IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ")


def lower_name(P):
    if P.lower_is_nop:
        return "NOP"
    lo = P.lo
    oh = (lo >> 25) & 0x7F
    if oh == 0x40:
        f = lo & 0x3F
        if f < 0x3C:
            return L1_NAMES.get(f, "?")
        return L2_NAMES.get((lo & 3) | ((lo >> 4) & 0x7C), "?")
    return LOWER_NAMES.get(oh, "?")


# upper op table -------------------------------------------------------------------------------------------------
def upper_spec(up):
    """Returns dict(kind, K, S, to, reg, dest, name, q_read) or kind == 'reserved'."""
    op = up & 0x3F
    dest, ft, fs, fd = DEST(up), FT(up), FS(up), FD(up)
    base = {"dest": dest, "fs": fs, "ft": ft, "fd": fd}

    def spec(kind, K=None, S=None, to="vf", reg=None, flags=False, **kw):
        d = dict(base)
        d.update(kind=kind, K=K, S=S, to=to, reg=fd if reg is None else reg, flags=flags)
        d.update(kw)
        return d

    kinds = [(0x00, "ADD"), (0x04, "SUB"), (0x08, "MADD"), (0x0C, "MSUB"), (0x18, "MUL")]
    if op <= 0x2F:
        if op <= 0x0F or 0x18 <= op <= 0x1B:
            for b, n in kinds:
                if b <= op <= b + 3:
                    return spec("fmac", K=n, S=op & 3, flags=True)
        if 0x10 <= op <= 0x13:
            return spec("maxmin", K="MAX", S=op & 3)
        if 0x14 <= op <= 0x17:
            return spec("maxmin", K="MINI", S=op & 3)
        qi = {0x1C: ("MUL", "Q"), 0x1E: ("MUL", "I"), 0x20: ("ADD", "Q"), 0x21: ("MADD", "Q"), 0x22: ("ADD", "I"),
              0x23: ("MADD", "I"), 0x24: ("SUB", "Q"), 0x25: ("MSUB", "Q"), 0x26: ("SUB", "I"), 0x27: ("MSUB", "I")}
        if op in qi:
            return spec("fmac", K=qi[op][0], S=qi[op][1], flags=True)
        if op == 0x1D:
            return spec("maxmin", K="MAX", S="I")
        if op == 0x1F:
            return spec("maxmin", K="MINI", S="I")
        full = {0x28: "ADD", 0x29: "MADD", 0x2A: "MUL", 0x2C: "SUB", 0x2D: "MSUB"}
        if op in full:
            return spec("fmac", K=full[op], S="FULL", flags=True)
        if op == 0x2B:
            return spec("maxmin", K="MAX", S="FULL")
        if op == 0x2F:
            return spec("maxmin", K="MINI", S="FULL")
        if op == 0x2E:
            return spec("fmac", K="OPMSUB", S="FULL", flags=True)
    if op >= 0x3C:
        sp = (up & 3) | ((up >> 4) & 0x7C)
        for b, n in kinds:
            if b <= sp <= b + 3 and sp != 0x10:
                if sp <= 0x0F or 0x18 <= sp <= 0x1B:
                    return spec("fmac", K=n, S=sp & 3, to="acc", flags=True)
        if 0x10 <= sp <= 0x13:
            return spec("itof", S=[0, 4, 12, 15][sp - 0x10], reg=ft)
        if 0x14 <= sp <= 0x17:
            return spec("ftoi", S=[0, 4, 12, 15][sp - 0x14], reg=ft)
        qi = {0x1C: ("MUL", "Q"), 0x1E: ("MUL", "I"), 0x20: ("ADD", "Q"), 0x21: ("MADD", "Q"), 0x22: ("ADD", "I"),
              0x23: ("MADD", "I"), 0x24: ("SUB", "Q"), 0x25: ("MSUB", "Q"), 0x26: ("SUB", "I"), 0x27: ("MSUB", "I")}
        if sp in qi:
            return spec("fmac", K=qi[sp][0], S=qi[sp][1], to="acc", flags=True)
        if sp == 0x1D:
            return spec("abs", reg=ft)
        if sp == 0x1F:
            return spec("clip")
        full = {0x28: "ADD", 0x29: "MADD", 0x2A: "MUL", 0x2C: "SUB", 0x2D: "MSUB"}
        if sp in full:
            return spec("fmac", K=full[sp], S="FULL", to="acc", flags=True)
        if sp == 0x2E:
            return spec("fmac", K="OPMULA", S="FULL", to="acc", flags=True)
        if sp in (0x2F, 0x30):
            return spec("nop")
    return spec("reserved")


def spec_reads_q(s):
    return s["kind"] == "fmac" and s["S"] == "Q"


def lower_flag_reads(name):
    """Which flag resources the lower op reads."""
    if name in ("FCEQ", "FCAND", "FCOR", "FCGET"):
        return [R_CLIP]
    if name in ("FSEQ", "FSAND", "FSOR"):
        return [R_STATUS]
    if name in ("FMEQ", "FMAND", "FMOR"):
        return [R_MAC]
    if name == "MFP":
        return [R_P]
    return []


def upper_flag_writes(s):
    """(writes mac+status, writes clip)."""
    if s["kind"] == "fmac" and s["dest"] != 0:
        return True, False
    if s["kind"] == "clip":
        return False, True
    return False, False


# ---------------------------------------------------------------------------------------------------------------
# graph: nodes are (pc, ctx); ctx in ('N',), ('E',), ('D', t), ('X', t) with t an int or 'dyn'
# ---------------------------------------------------------------------------------------------------------------
class Translator:
    def __init__(self, code):
        self.code = code
        self.pairs = {}

    def pair(self, pc):
        p = self.pairs.get(pc)
        if p is None:
            p = Pair(self.code, pc)
            p.spec = upper_spec(p.up)
            p.lname = lower_name(p)
            p.ispec = None
            self.pairs[pc] = p
        return p

    def branch_target(self, P):
        """Static target of a branch pair, 'dyn' for JR/JALR, None for non-branches."""
        n = P.lname
        if n not in BRANCHES:
            return None
        if n in ("JR", "JALR"):
            return "dyn"
        return (P.pc + 8 + imm11(P.lo) * 8) & MASK

    def nxt(self, pc):
        n = pc + 8
        return 0 if n >= CODE_SIZE else n

    def succs(self, node, jr):
        """Successor nodes of a node; returns list of (node, is_taken_edge)."""
        pc, ctx = node
        P = self.pair(pc)
        kind = ctx[0]
        if kind in ("E", "X"):
            return []
        if kind == "N":
            nxt = self.nxt(pc)
            t = self.branch_target(P)
            res = []
            if t is None:
                res.append(((nxt, ("E",) if P.ebit else ("N",)), False))
            else:
                res.append(((nxt, ("X", t) if P.ebit else ("D", t)), True))
                if P.lname in COND_BRANCHES:
                    res.append(((nxt, ("E",) if P.ebit else ("N",)), False))
            return res
        # D
        t = ctx[1]
        tgt = ("E",) if P.ebit else ("N",)
        if t == "dyn":
            return [((r, tgt), True) for r in sorted(jr.get((pc - 8) & MASK, ()))]
        return [((t, tgt), True)]

    # -------------------------------------------------------------------------------------------------------
    # structural checks of a pair (independent of the path)
    # -------------------------------------------------------------------------------------------------------
    def structural(self, P, ctx):
        errs = []
        s = P.spec
        if P.uu.reserved or P.lu.reserved or s["kind"] == "reserved":
            errs.append("reserved instruction")
        if (P.dbit or P.tbit) and ctx[0] in ("N", "D") and P.lname in BRANCHES:
            errs.append("D/T bit on a branch pair")
        if P.lname == "?":
            errs.append("unknown lower")
        if ctx[0] in ("D", "X") and P.lname in BRANCHES:
            errs.append("branch in delay slot")
        # upper writes vf0 and the lower reads vf0 in the same pair (interpreter sees the freshly written vf0)
        if P.uu.vf_write == (0, 0) and s["kind"] in ("fmac", "maxmin", "itof", "ftoi", "abs") and s["to"] == "vf":
            if s["reg"] == 0 and s["dest"] != 0 and P.lu.read_lanes(0) != 0:
                errs.append("upper writes vf0, lower reads vf0")
        # same-pair flag read of a flag written by the upper op
        wm, wc = upper_flag_writes(s)
        fr = lower_flag_reads(P.lname)
        if wm and (R_MAC in fr or R_STATUS in fr):
            errs.append("lower reads mac/status written by the upper op in the same pair")
        if wc and R_CLIP in fr:
            errs.append("lower reads clip written by the upper op in the same pair")
        # lower writes status (FSSET) and DIV-like in the same entry are checked at entry level
        return errs

    # -------------------------------------------------------------------------------------------------------
    # hazard transfer
    # -------------------------------------------------------------------------------------------------------
    def reads_of(self, P):
        """(stall_reads: resource indices read through the interpreter's ready check,
            stale_reads: reads that bypass it (undeclared lanes, flags, Q, P))"""
        stall, stale = set(), set()
        for u in (P.uu, P.lu):
            for reg, lanes in u.vf_read:
                if reg == 0:
                    continue
                for c in range(4):
                    if lanes & lane(c):
                        stall.add(R_VF + reg * 4 + c)
            for r in range(1, 16):
                if u.vi_read & (1 << r):
                    stall.add(R_VI + r)
        s = P.spec
        # actual reads not covered by the declaration
        if s["kind"] == "fmac" and s["K"] in ("OPMSUB", "OPMULA"):
            for c in range(3):
                if s["fs"] != 0:
                    stale.add(R_VF + s["fs"] * 4 + c)
                if s["ft"] != 0:
                    stale.add(R_VF + s["ft"] * 4 + c)
        if spec_reads_q(s):
            stale.add(R_Q)
        for r in lower_flag_reads(P.lname):
            stale.add(r)
        return stall, stale

    def transfer(self, P, rem):
        """Returns (hazards, new_rem). hazards = list of (resource, remaining)."""
        stall, stale = self.reads_of(P)
        haz = []
        for r in stall:
            if rem[r] > 0:
                haz.append((r, rem[r], "stall"))
        for r in stale:
            if rem[r] > 0:
                haz.append((r, rem[r], "stale"))
        # fresh state: decay by one cycle, then apply this pair's writes (remaining at the next pair)
        new = [x - 1 if x > 0 else 0 for x in rem]
        s = P.spec
        # WAITQ / WAITP stall until the Q / P pipeline is empty (dynamic stall in the generated code)
        if P.lname == "WAITQ":
            new[R_Q] = 0
        if P.lname == "WAITP":
            new[R_P] = 0
        # upper vf write
        if P.has_upper_write():
            reg, lanes = P.uu.vf_write
            lat = P.uu.vf_latency or P.uu.latency
            for c in range(4):
                if lanes & lane(c):
                    new[R_VF + reg * 4 + c] = max(lat - 1, 0)
        if P.has_lower_write():
            reg, lanes = P.lu.vf_write
            lat = P.lu.vf_latency or P.lu.latency
            for c in range(4):
                if lanes & lane(c):
                    new[R_VF + reg * 4 + c] = max(lat - 1, 0)
        wi = P.written_vi()
        if wi:
            lat = P.lu.vi_latency or P.lu.latency
            new[R_VI + wi] = max(lat - 1, 0)
        wm, wc = upper_flag_writes(s)
        if wm:
            new[R_MAC] = max(new[R_MAC], 3)
            new[R_STATUS] = max(new[R_STATUS], 3)
        if wc or P.lname == "FCSET":
            new[R_CLIP] = max(new[R_CLIP], 3)
        if P.lname == "FSSET":
            new[R_STATUS] = max(new[R_STATUS], 3)
        if P.lname in ("DIV", "SQRT", "RSQRT"):
            lat = P.lu.latency
            new[R_Q] = lat - 1
            new[R_STATUS] = max(new[R_STATUS], lat - 1)
        if P.lu.pipeline == P_EFU and not P.lu.wait_p:
            new[R_P] = max(P.lu.latency - 1, 0)
        return haz, new

    # -------------------------------------------------------------------------------------------------------
    # per-entry analysis
    # -------------------------------------------------------------------------------------------------------
    def analyse_entry(self, entry):
        """Returns dict(ok, errors, nodes, jr, states, dyn (node->set of resources), mac (set of nodes))."""
        nodes, states, errors, hazards, jr = self._explore(entry)
        errs = list(errors)
        dyn = {}
        macsites = set()
        for (node, hz) in hazards:
            for (res, rem, kind) in hz:
                if kind == "stall":
                    dyn.setdefault(node, set()).add(res)
                elif res == R_MAC:
                    macsites.add(node)
                else:
                    errs.append("unsupported hazard at %04x ctx=%s: %s rem=%d res=%d" % (node[0], node[1], kind, rem, res))
        has_div = any(self.pair(pc).lname in ("DIV", "SQRT", "RSQRT") for (pc, _) in nodes)
        has_fsset = any(self.pair(pc).lname == "FSSET" for (pc, _) in nodes)
        if has_div and has_fsset:
            errs.append("FSSET together with DIV/SQRT/RSQRT (status commit order)")
        return dict(ok=not errs, errors=errs, nodes=nodes, jr=jr, states=states, dyn=dyn, mac=macsites)

    # -------------------------------------------------------------------------------------------------------
    # abstract vi values (sets of int16) used to resolve JR/JALR targets
    # -------------------------------------------------------------------------------------------------------
    @staticmethod
    def _w16(v):
        v &= 0xFFFF
        return v - 0x10000 if v & 0x8000 else v

    def _aop2(self, a, b, f):
        if a is None or b is None or len(a) * len(b) > 4096:
            return None
        r = frozenset(self._w16(f(x, y)) for x in a for y in b)
        return r if len(r) <= 256 else None

    def _submasks(self, m):
        m &= 0xFFFF
        bits = [1 << i for i in range(16) if m & (1 << i)]
        if len(bits) > 8:
            return None
        out = {0}
        for b in bits:
            out |= {x | b for x in out}
        return frozenset(self._w16(x) for x in out)

    def abs_transfer(self, P, av):
        """Abstract vi state after the pair (av: list of frozenset|None, index 0 fixed to {0})."""
        new = list(av)
        n = P.lname
        lo = P.lo
        vit, vis, vid = VIT(lo), VIS(lo), VID(lo)
        w = P.written_vi()
        if not w or P.ibit:
            return new
        z = frozenset([0])

        def g(r):
            return z if r == 0 else av[r]

        res = None
        if n in ("IADDIU", "ISUBIU"):
            im = (lo & 0x7FF) | ((lo >> 10) & 0x7800)
            sgn = 1 if n == "IADDIU" else -1
            a = g(vis)
            res = None if a is None else frozenset(self._w16(x + sgn * im) for x in a)
            new[vit] = res
        elif n == "IADDI":
            imm5 = (lo >> 6) & 0x1F
            imm5 = imm5 - 32 if imm5 & 0x10 else imm5
            a = g(vis)
            new[vit] = None if a is None else frozenset(self._w16(x + imm5) for x in a)
        elif n in ("IADD", "ISUB"):
            new[vid] = self._aop2(g(vis), g(vit), (lambda x, y: x + y) if n == "IADD" else (lambda x, y: x - y))
        elif n in ("IAND", "IOR"):
            a, b = g(vis), g(vit)
            if n == "IAND":
                if a is not None and b is not None:
                    r = self._aop2(a, b, lambda x, y: x & y)
                elif a is not None or b is not None:
                    fin = a if a is not None else b
                    r = frozenset()
                    for m in fin:
                        sm = self._submasks(m)
                        if sm is None:
                            r = None
                            break
                        r = r | sm
                    if r is not None and len(r) > 256:
                        r = None
                else:
                    r = None
            else:
                r = self._aop2(a, b, lambda x, y: x | y)
            if vid:
                new[vid] = r
        elif n in ("BAL", "JALR"):
            new[vit] = frozenset([(P.pc + 16) // 8])
        elif n in ("LQI", "SQI", "LQD", "SQD"):
            r_ = vis if n in ("LQI", "LQD") else vit
            d = 1 if n in ("LQI", "SQI") else -1
            a = g(r_)
            new[r_] = None if a is None else frozenset(self._w16(x + d) for x in a)
        elif n in ("FCEQ", "FCAND", "FCOR"):
            new[1] = frozenset([0, 1])
        elif n in ("FSEQ", "FMEQ"):
            new[vit] = frozenset([0, 1])
        else:
            new[w] = None
        new[0] = z
        return new

    def _explore(self, entry):
        start = (entry, ("N",))
        abs0 = [None] * 16
        abs0[0] = frozenset([0])
        states = {start: (tuple([0] * NRES), tuple(abs0))}
        work = [start]
        errors = []
        hazards = []
        jr = {}
        seen_struct = set()

        def push(snode, new_rem, new_abs):
            old = states.get(snode)
            if old is None:
                states[snode] = (tuple(new_rem), tuple(new_abs))
                work.append(snode)
                return
            orem, oabs = old
            mrem = tuple(max(a, b) for a, b in zip(orem, new_rem))
            mabs = tuple(None if (a is None or b is None) else (a | b) for a, b in zip(oabs, new_abs))
            mabs = tuple(None if (a is not None and len(a) > 256) else a for a in mabs)
            if mrem != orem or mabs != oabs:
                states[snode] = (mrem, mabs)
                work.append(snode)

        while work:
            node = work.pop()
            pc, ctx = node
            P = self.pair(pc)
            rem, av = states[node]
            if node not in seen_struct:
                seen_struct.add(node)
                for e in self.structural(P, ctx):
                    errors.append("%04x ctx=%s: %s" % (pc, ctx, e))
            haz, new = self.transfer(P, rem)
            nabs = self.abs_transfer(P, av)
            # JR / JALR: resolve the target set from the abstract value of the base register
            if P.lname in ("JR", "JALR") and ctx[0] == "N":
                a = av[0] if VIS(P.lo) == 0 else av[VIS(P.lo)]
                slot = (self.nxt(pc), ("X", "dyn") if P.ebit else ("D", "dyn"))
                if a is None:
                    errors.append("%04x: JR/JALR target not resolvable (vi%d unknown)" % (pc, VIS(P.lo)))
                    tset = set()
                else:
                    tset = set(((x & 0xFFFF) * 8) & MASK for x in a)
                if tset != jr.get(pc, set()):
                    jr[pc] = jr.get(pc, set()) | tset
                    if slot in states:
                        work.append(slot)
            for succ, _ in self.succs(node, jr):
                push(succ, new, nabs)
        # final hazard check with the fixed-point in-states
        for node, (st, av) in states.items():
            P = self.pair(node[0])
            haz, _ = self.transfer(P, list(st))
            if haz:
                hazards.append((node, [(x, r, k) for (x, r, k) in haz]))
        return set(states.keys()), states, sorted(set(errors)), hazards, jr


# ---------------------------------------------------------------------------------------------------------------
# emission
# ---------------------------------------------------------------------------------------------------------------
def lane_stores(dst, src, dest, indent=""):
    out = []
    for c in range(4):
        if dest & lane(c):
            out.append("%s%s[%d] = %s[%d];" % (indent, dst, c, src, c))
    return " ".join(out)


KMAP = {"ADD": "vu1x::K_ADD", "SUB": "vu1x::K_SUB", "MUL": "vu1x::K_MUL", "MADD": "vu1x::K_MADD",
        "MSUB": "vu1x::K_MSUB", "OPMSUB": "vu1x::K_OPMSUB", "OPMULA": "vu1x::K_OPMULA"}


def smap(S):
    if isinstance(S, int):
        return "vu1x::S_BC%s" % "XYZW"[S]
    return {"Q": "vu1x::S_Q", "I": "vu1x::S_I", "FULL": "vu1x::S_FULL"}[S]


class Emitter:
    def __init__(self, tr, accepted_nodes, jr, entries, dyn_sites=None, mac_sites=None, ring_nodes=None):
        self.tr = tr
        self.dyn_sites = dyn_sites or {}
        self.mac_sites = mac_sites or set()
        self.ring_nodes = ring_nodes or set()
        self.tracked = sorted(set(r for rs in self.dyn_sites.values() for r in rs))
        self.macvar = "mac"
        self.nodes = sorted(accepted_nodes, key=lambda n: (n[0], str(n[1])))
        self.node_set = set(accepted_nodes)
        self.jr = jr
        self.entries = entries
        self.out = []

    # labels ---------------------------------------------------------------------------------------------------
    @staticmethod
    def label(node):
        pc, ctx = node
        if ctx[0] == "N":
            return "N_%04x" % pc
        if ctx[0] == "E":
            return "E_%04x" % pc
        t = ctx[1]
        ts = "dyn" if t == "dyn" else "%04x" % t
        return ("D_%04x_%s" if ctx[0] == "D" else "X_%04x_%s") % (pc, ts)

    # ----------------------------------------------------------------------------------------------------------
    def emit_upper(self, P):
        """Returns (compute_lines, vf_store_lines). uo[]/mm/cu/sk are declared at pair scope by emit_node."""
        s = P.spec
        dest = s["dest"]
        k = s["kind"]
        comp, store = [], []
        fs, ft = s["fs"], s["ft"]
        if k in ("nop", "reserved"):
            return comp, store
        if k == "clip":
            comp.append("{ cf_ = vu1x::clipFlags(vf[%d], vf[%d]); wclip = ((wclip << 6) | (cf_ & 0x3Fu)) & 0xFFFFFFu; clip = wclip; }"
                        % (fs, ft))
            return comp, store
        if dest == 0:
            return comp, store
        reg = s["reg"]

        def put():
            if s["to"] == "acc":
                comp.append(lane_stores("acc", "uo", dest))
            elif reg != 0:
                store.append(lane_stores("vf[%d]" % reg, "uo", dest))

        if k == "fmac":
            comp.append("vu1x::fmac<%s, %d, %s>(uo, vf[%d], vf[%d], acc, q, ireg, mm, cu, sk);" %
                        (KMAP[s["K"]], dest, smap(s["S"]), fs, ft))
            put()
            if getattr(P, "ring_mac", False):
                comp.append("mwc2 = mwc1; mwp2 = mwp1; mwc1 = mwc0; mwp1 = mwp0; mwc0 = cyc; mwp0 = mac;")
            comp.append("mac = mm;")
            if not getattr(P, "fsset_cancels_status", False):
                comp.append("status = (status & 0xFF0u) | cu | ((cu | sk) << 6);")
            return comp, store
        if k == "maxmin":
            comp.append("vu1x::maxmin<%s, %d, %s>(uo, vf[%d], vf[%d], ireg);" %
                        ("true" if s["K"] == "MAX" else "false", dest, smap(s["S"]), fs, ft))
            put()
            return comp, store
        if k in ("itof", "ftoi"):
            comp.append("vu1x::%s<%d, %d>(uo, vf[%d]);" % ("itof" if k == "itof" else "ftoi", s["S"], dest, fs))
            put()
            return comp, store
        if k == "abs":
            comp.append("vu1x::absv<%d>(uo, vf[%d]);" % (dest, fs))
            put()
            return comp, store
        raise AssertionError(k)

    # ----------------------------------------------------------------------------------------------------------
    def emit_lower(self, P, ctx):
        """Returns (lines, info) where info may contain 'taken' (cond expr var) and 'jt'."""
        lo = P.lo
        n = P.lname
        L = []
        info = {}
        dest = DEST(lo)
        vft, vfs = FT(lo), FS(lo)
        vit, vis, vid = VIT(lo), VIS(lo), VID(lo)
        imm = imm11(lo)
        nosup = P.has_lower_write()  # lower vf write allowed (not suppressed / reg != 0)

        def wr_vf(reg, expr_arr, lanes=dest):
            # write lanes of a temp array into vf[reg] unless suppressed / vf0
            if reg == 0 or not nosup:
                return ""
            return lane_stores("vf[%d]" % reg, expr_arr, lanes)

        def vi_sset(reg, expr):
            if reg == 0:
                return ""
            return "vi[%d] = (int16_t)(%s);" % (reg, expr)

        def addr_expr(base_expr):
            return "((uint32_t)(%s) * 16u) & 0x3FFFu" % base_expr

        def br(reg):
            if reg == 0:
                return "0"
            return "((bkv && bkReg == %d) ? bkVal : vi[%d])" % (reg, reg)

        def vi_(r):
            return "vi[%d]" % r if r else "0"

        if n == "NOP":
            return L, info
        if n == "LQ":
            L.append("{ a_ = %s; std::memcpy(t, data + a_, 16); %s }" %
                     (addr_expr("(int32_t)(%s + %d)" % (vi_(vis), imm)), wr_vf(vft, "t")))
        elif n == "SQ":
            L.append("{ vu1x::xgCatchUp(cx, cyc); a_ = %s; %s }" %
                     (addr_expr("(int32_t)(%s + %d)" % (vi_(vit), imm)), self.store_vf_lanes(vfs, dest)))
        elif n in ("ILW", "ILWR"):
            comp = 0 if dest & 8 else 1 if dest & 4 else 2 if dest & 2 else 3
            if n == "ILW":
                a = addr_expr("(int32_t)(%s + %d)" % (vi_(vis), imm))
            else:
                a = "(uint32_t)(uint16_t)%s * 16u & 0x3FFFu" % vi_(vis)
            L.append("{ a_ = %s; std::memcpy(&v_, data + a_ + %d, 4); %s }" %
                     (a, comp * 4, vi_sset(vit, "(int32_t)(int16_t)(v_ & 0xFFFFu)")))
        elif n in ("ISW", "ISWR"):
            if n == "ISW":
                a = addr_expr("(int32_t)(%s + %d)" % (vi_(vis), imm))
            else:
                a = "(uint32_t)(uint16_t)%s * 16u & 0x3FFFu" % vi_(vis)
            L.append("{ vu1x::xgCatchUp(cx, cyc); a_ = %s; val_ = (uint32_t)(uint16_t)(%s & 0xFFFF); %s }" %
                     (a, vi_(vit), self.store_const_lanes("val_", dest)))
        elif n in ("IADDIU", "ISUBIU"):
            im = (lo & 0x7FF) | ((lo >> 10) & 0x7800)
            op = "+" if n == "IADDIU" else "-"
            L.append(vi_sset(vit, "%s %s %d" % (vi_(vis), op, im)))
        elif n == "FCEQ":
            L.append("vi[1] = (int16_t)(((clip & 0xFFFFFFu) == %du) ? 1 : 0);" % (lo & 0xFFFFFF))
        elif n == "FCAND":
            L.append("vi[1] = (int16_t)(((clip & %du) != 0) ? 1 : 0);" % (lo & 0xFFFFFF))
        elif n == "FCOR":
            L.append("vi[1] = (int16_t)(((clip | %du) == 0xFFFFFFu) ? 1 : 0);" % (lo & 0xFFFFFF))
        elif n == "FCSET":
            L.append("wclip = %du; clip = wclip;" % (lo & 0xFFFFFF))
        elif n in ("FSEQ", "FSAND", "FSOR", "FSSET"):
            imm12 = (((lo >> 21) & 1) << 11) | (lo & 0x7FF)
            if n == "FSEQ":
                L.append(vi_sset(vit, "((status & 0xFFFu) == %du) ? 1 : 0" % imm12))
            elif n == "FSAND":
                L.append(vi_sset(vit, "(int32_t)((status & 0xFFFu) & %du)" % imm12))
            elif n == "FSOR":
                L.append(vi_sset(vit, "(int32_t)((status & 0xFFFu) | %du)" % imm12))
            else:
                L.append("status = (status & 0x03Fu) | %du;" % (imm12 & 0xFC0))
        elif n == "FMEQ":
            L.append(vi_sset(vit, "((%s & 0xFFFFu) == (uint32_t)(uint16_t)%s) ? 1 : 0" % (self.macvar, vi_(vis))))
        elif n == "FMAND":
            L.append(vi_sset(vit, "(int32_t)(%s & (uint32_t)(uint16_t)%s)" % (self.macvar, vi_(vis))))
        elif n == "FMOR":
            L.append(vi_sset(vit, "(int32_t)(%s | (uint32_t)(uint16_t)%s)" % (self.macvar, vi_(vis))))
        elif n == "FCGET":
            L.append(vi_sset(vit, "(int32_t)(clip & 0x0FFFu)"))
        elif n in ("B", "BAL"):
            t = self.tr.branch_target(P)
            if n == "BAL":
                L.append(vi_sset(vit, "%d" % ((P.pc + 16) // 8)))
            info["target"] = t
            info["cond"] = "true"
        elif n in ("JR", "JALR"):
            L.append("jt = ((uint32_t)(uint16_t)%s * 8u) & 0x3FFFu;" % vi_(vis))
            if n == "JALR":
                L.append(vi_sset(vit, "%d" % ((P.pc + 16) // 8)))
            info["target"] = "dyn"
            info["cond"] = "true"
        elif n in COND_BRANCHES:
            a = "(int16_t)%s" % br(vis)
            b = "(int16_t)%s" % br(vit)
            cond = {"IBEQ": "%s == %s" % (a, b), "IBNE": "%s != %s" % (a, b), "IBLTZ": "%s < 0" % a,
                    "IBGTZ": "%s > 0" % a, "IBLEZ": "%s <= 0" % a, "IBGEZ": "%s >= 0" % a}[n]
            L.append("tk = (%s);" % cond)
            L.append("bkv = false;")
            info["target"] = self.tr.branch_target(P)
            info["cond"] = "tk"
        elif n == "IADD":
            L.append(vi_sset(vid, "%s + %s" % (vi_(vis), vi_(vit))))
        elif n == "ISUB":
            L.append(vi_sset(vid, "%s - %s" % (vi_(vis), vi_(vit))))
        elif n == "IADDI":
            imm5 = ((lo >> 6) & 0x1F)
            imm5 = imm5 - 32 if imm5 & 0x10 else imm5
            L.append(vi_sset(vit, "%s + %d" % (vi_(vis), imm5)))
        elif n == "IAND":
            L.append(vi_sset(vid, "%s & %s" % (vi_(vis), vi_(vit))))
        elif n == "IOR":
            L.append(vi_sset(vid, "%s | %s" % (vi_(vis), vi_(vit))))
        elif n == "MOVE":
            L.append("{ std::memcpy(t, vf[%d], 16); %s }" % (vfs, wr_vf(vft, "t")))
        elif n == "MR32":
            L.append("{ t[0] = vf[%d][1]; t[1] = vf[%d][2]; t[2] = vf[%d][3]; t[3] = vf[%d][0]; %s }" %
                     (vfs, vfs, vfs, vfs, wr_vf(vft, "t")))
        elif n == "LQI":
            L.append("{ a_ = (uint32_t)(uint16_t)%s * 16u & 0x3FFFu; std::memcpy(t, data + a_, 16); %s %s }" %
                     (vi_(vis), wr_vf(vft, "t"), vi_sset(vis, "%s + 1" % vi_(vis))))
        elif n == "LQD":
            L.append("%s { a_ = (uint32_t)(uint16_t)%s * 16u & 0x3FFFu; std::memcpy(t, data + a_, 16); %s }" %
                     (vi_sset(vis, "%s - 1" % vi_(vis)), vi_(vis), wr_vf(vft, "t")))
        elif n == "SQI":
            L.append("{ vu1x::xgCatchUp(cx, cyc); a_ = (uint32_t)(uint16_t)%s * 16u & 0x3FFFu; %s %s }" %
                     (vi_(vit), self.store_vf_lanes(vfs, dest), vi_sset(vit, "%s + 1" % vi_(vit))))
        elif n == "SQD":
            L.append("%s { vu1x::xgCatchUp(cx, cyc); a_ = (uint32_t)(uint16_t)%s * 16u & 0x3FFFu; %s }" %
                     (vi_sset(vit, "%s - 1" % vi_(vit)), vi_(vit), self.store_vf_lanes(vfs, dest)))
        elif n in ("DIV", "SQRT", "RSQRT"):
            fsf = (lo >> 21) & 3
            ftf = (lo >> 23) & 3
            if n == "DIV":
                call = "vu1x::opDiv(vf[%d][%d], vf[%d][%d], sd)" % (vfs, fsf, vft, ftf)
            elif n == "SQRT":
                call = "vu1x::opSqrt(vf[%d][%d], sd)" % (vft, ftf)
            else:
                call = "vu1x::opRsqrt(vf[%d][%d], vf[%d][%d], sd)" % (vfs, fsf, vft, ftf)
            lat = P.lu.latency
            L.append("{ q = %s; sd &= 0x30u; status = (status & 0xFCFu) | sd | (sd << 6); qRdy = cyc + %du; }" %
                     (call, lat))
        elif n == "WAITQ":
            pass
        elif n == "MTIR":
            comp = (lo >> 21) & 3
            L.append("{ std::memcpy(&fv_, &vf[%d][%d], 4); %s }" % (vfs, comp, vi_sset(vit, "(int32_t)(int16_t)(fv_ & 0xFFFFu)")))
        elif n == "MFIR":
            L.append("{ ival_ = (int32_t)(int16_t)(%s & 0xFFFF); std::memcpy(&f_, &ival_, 4); t[0] = t[1] = t[2] = t[3] = f_; %s }" %
                     (vi_(vis), wr_vf(vft, "t")))
        elif n == "RNEXT":
            L.append("{ x_ = (rr >> 4) & 1u; y_ = (rr >> 22) & 1u; rr = ((rr << 1) ^ x_ ^ y_) & 0x007FFFFFu; rr |= 0x3F800000u; "
                     "std::memcpy(&f_, &rr, 4); t[0] = t[1] = t[2] = t[3] = f_; %s }" % wr_vf(vft, "t"))
        elif n == "RGET":
            L.append("{ std::memcpy(&f_, &rr, 4); t[0] = t[1] = t[2] = t[3] = f_; %s }" % wr_vf(vft, "t"))
        elif n == "RINIT":
            comp = (lo >> 21) & 3
            L.append("{ std::memcpy(&bits_, &vf[%d][%d], 4); rr = 0x3F800000u | (bits_ & 0x007FFFFFu); }" % (vfs, comp))
        elif n == "RXOR":
            comp = (lo >> 21) & 3
            L.append("{ std::memcpy(&bits_, &vf[%d][%d], 4); rr = 0x3F800000u | ((rr ^ bits_) & 0x007FFFFFu); }" % (vfs, comp))
        elif n == "MFP":
            L.append("{ t[0] = t[1] = t[2] = t[3] = p; %s }" % wr_vf(vft, "t"))
        elif n == "XTOP":
            L.append(vi_sset(vit, "(int32_t)(top & 0x3FFu)"))
        elif n == "XITOP":
            L.append(vi_sset(vit, "(int32_t)(itop & 0x3FFu)"))
        elif n == "XGKICK":
            L.append("vu1x::xgStart(cx, (uint32_t)(uint16_t)%s, cyc);" % vi_(vis))
        elif n in ("ESADD", "ERSADD", "ELENG", "ERLENG", "EATANxy", "EATANxz", "ESUM"):
            fn = {"ESADD": "efuEsadd", "ERSADD": "efuErsadd", "ELENG": "efuEleng", "ERLENG": "efuErleng",
                  "EATANxy": "efuEatanxy", "EATANxz": "efuEatanxz", "ESUM": "efuEsum"}[n]
            L.append("p = vu1x::%s(vf[%d]);" % (fn, vfs))
        elif n in ("ERSQRT", "ESQRT", "ESIN", "ERCPR", "EATAN", "EEXP"):
            fn = {"ERSQRT": "efuErsqrt", "ESQRT": "efuEsqrt", "ESIN": "efuEsin", "ERCPR": "efuErcpr",
                  "EATAN": "efuEatan", "EEXP": "efuEexp"}[n]
            comp = (lo >> 21) & 3
            L.append("p = vu1x::%s(vf[%d][%d]);" % (fn, vfs, comp))
        elif n == "WAITP":
            pass
        else:
            raise AssertionError("lower op %s" % n)
        if n in ("ESADD", "ERSADD", "ELENG", "ERLENG", "EATANxy", "EATANxz", "ESUM", "ERSQRT", "ESQRT", "ESIN",
                 "ERCPR", "EATAN", "EEXP"):
            lat = P.lu.latency
            L.append("pRdy = (pRdy > cyc + %du) ? pRdy : cyc + %du; efuRes = cyc + %du;" % (lat, lat, lat - 1))
        return [x for x in L if x], info

    def store_vf_lanes(self, vfs, dest):
        parts = []
        for c in range(4):
            if dest & lane(c):
                parts.append("std::memcpy(data + a_ + %d, &vf[%d][%d], 4);" % (4 * c, vfs, c))
        return " ".join(parts)

    def store_const_lanes(self, val, dest):
        parts = []
        for c in range(4):
            if dest & lane(c):
                parts.append("std::memcpy(data + a_ + %d, &%s, 4);" % (4 * c, val))
        return " ".join(parts)

    # ----------------------------------------------------------------------------------------------------------
    @staticmethod
    def rdy_name(res):
        if res < 128:
            return "rdyF%d_%d" % (res // 4, res % 4)
        return "rdyI%d" % (res - 128)

    def rdy_writes(self, P):
        L = []
        if not self.tracked:
            return L
        tr = set(self.tracked)
        if P.has_upper_write():
            reg, lanes = P.uu.vf_write
            lat = P.uu.vf_latency or P.uu.latency
            for c in range(4):
                if lanes & lane(c) and (reg * 4 + c) in tr:
                    L.append("%s = cyc + %du;" % (self.rdy_name(reg * 4 + c), lat))
        if P.has_lower_write():
            reg, lanes = P.lu.vf_write
            lat = P.lu.vf_latency or P.lu.latency
            for c in range(4):
                if lanes & lane(c) and (reg * 4 + c) in tr:
                    L.append("%s = cyc + %du;" % (self.rdy_name(reg * 4 + c), lat))
        wi = P.written_vi()
        if wi and (R_VI + wi) in tr:
            lat = P.lu.vi_latency or P.lu.latency
            L.append("%s = cyc + %du;" % (self.rdy_name(R_VI + wi), lat))
        return L

    def stall_lines(self, P):
        L = []
        n = P.lname
        pl = P.lu.pipeline
        if pl == P_FDIV:
            L.append("if (cyc < qRdy) cyc = qRdy;")
        if pl == P_EFU:
            L.append("if (cyc < efuRes) cyc = efuRes;")
        if n == "WAITP":
            L.append("if (cyc < pRdy) cyc = pRdy;")
        if pl == P_XGKICK:
            L.append("cyc = vu1x::xgWait(cx, cyc);")
        return L

    def bookkeeping(self, P):
        """seq / drain increments for this pair."""
        L = []
        k = 0
        maxlat = 0
        if P.has_upper_write():
            k += 1
            maxlat = max(maxlat, P.uu.vf_latency or P.uu.latency)
        if P.has_distinct_lower_write():
            k += 1
            maxlat = max(maxlat, P.lu.vf_latency or P.lu.latency)
        if P.uu.acc_write:
            k += 1
        wi = P.written_vi()
        if wi:
            k += 1
            maxlat = max(maxlat, P.lu.vi_latency or P.lu.latency)
        s = P.spec
        wm, wc = upper_flag_writes(s)
        if wm or wc or P.lname in ("FCSET", "FSSET"):
            maxlat = max(maxlat, 4)
        if P.lname in ("DIV", "SQRT", "RSQRT"):
            maxlat = max(maxlat, P.lu.latency)
        if P.lu.pipeline == P_EFU and not P.lu.wait_p:
            maxlat = max(maxlat, P.lu.latency)
        if k:
            L.append("seq += %d;" % k)
        if maxlat >= 2:
            L.append("if (cyc + %du > drain) drain = cyc + %du;" % (maxlat, maxlat))
        return L

    # ----------------------------------------------------------------------------------------------------------
    def goto(self, node):
        assert node in self.node_set, node
        pre = ""
        if getattr(self, "cur_recorded", False) and node[1][0] in ("N", "E") and \
                self.tr.pair(node[0]).lname in COND_BRANCHES:
            pre = "bkv = true; "   # the next pair is a vi-reading branch: it must see the pre-write value
        return pre + "goto %s;" % self.label(node)

    def emit_node(self, node):
        pc, ctx = node
        P = self.tr.pair(pc)
        out = self.out
        out.append("%s: { /* %04x %s | %s%s%s */" % (self.label(node), pc,
                                                       ("LOI" if P.ibit else P.lname), P.spec["kind"] if P.spec["kind"] != "fmac" else ("%s%s" % (P.spec["K"], P.spec["S"])),
                                                       " E" if P.ebit else "", " ctx=%s" % (ctx,)))
        # FSSET in the same pair cancels the status write of an upper FMAC
        P.fsset_cancels_status = (P.lname == "FSSET")
        P.ring_mac = node in self.ring_nodes and P.spec["kind"] == "fmac" and P.spec["dest"] != 0
        for res in sorted(self.dyn_sites.get(node, ())):
            out.append("  if (cyc < %s) cyc = %s;" % (self.rdy_name(res), self.rdy_name(res)))
        self.macvar = "mac"
        if node in self.mac_sites:
            out.append("  macv = mac;")
            out.append("  if (mwc2 + 4 > cyc) macv = mwp2; else if (mwc1 + 4 > cyc) macv = mwp1; else if (mwc0 + 4 > cyc) macv = mwp0;")
            self.macvar = "macv"
        for l in self.stall_lines(P):
            out.append("  " + l)
        wi = P.written_vi()
        recorded = bool(wi and P.lu.delays)
        if recorded:
            out.append("  oldvi = vi[%d];" % wi)
        # upper / lower
        ucomp, ustore = self.emit_upper(P)
        for l in ucomp:
            out.append("  " + l)
        if not P.shadow_reg:
            for l in ustore:
                out.append("  " + l)
        if P.ibit:
            out.append("  imm_ = 0x%08xu; ireg = vu1x::nrm(vu1x::bitsToFloat(imm_));" % P.lo)
            info = {}
        else:
            lines, info = self.emit_lower(P, ctx)
            for l in lines:
                out.append("  " + l)
        if P.shadow_reg:
            for l in ustore:
                out.append("  " + l)
        for l in self.bookkeeping(P):
            out.append("  " + l)
        if recorded:
            out.append("  bkReg = %d; bkVal = oldvi;" % wi)
        kind = ctx[0]
        # tracked ready times
        for l in self.rdy_writes(P):
            out.append("  " + l)
        # ---- cycle advance + control transfer ---------------------------------------------------------
        out.append("  cyc += 1;")
        nxt = self.tr.nxt(pc)
        self.cur_recorded = recorded
        if (P.dbit or P.tbit) and kind in ("N", "D"):
            dh = ("st->dBitEnabled" if P.dbit else "false")
            th = ("st->tBitEnabled" if P.tbit else "false")
            if kind == "N":
                end_pc = "%du" % nxt
            else:
                end_pc = "jt" if ctx[1] == "dyn" else "%du" % ctx[1]
            out.append("  if (%s || %s) { st->stoppedByD = %s; st->stoppedByT = %s; endPc = %s; bkvEnd = %s; goto done; }" %
                       (dh, th, dh, th, end_pc, "true" if recorded else "false"))
        if kind == "N":
            t = info.get("target") if info else None
            if t is None:
                if P.ebit:
                    out.append("  " + self.goto((nxt, ("E",))))
                else:
                    out.append("  " + self.goto((nxt, ("N",))))
            else:
                cond = info["cond"]
                dnode = (nxt, ("X", t) if P.ebit else ("D", t))
                nnode = (nxt, ("E",) if P.ebit else ("N",))
                if t == "dyn":
                    out.append("  btgt = jt; bdel = 0; " + self.goto(dnode))
                elif P.lname in COND_BRANCHES:
                    out.append("  if (%s) { btgt = %du; bdel = 0; %s }" % (cond, t, self.goto(dnode)))
                    out.append("  " + self.goto(nnode))
                else:
                    out.append("  btgt = %du; bdel = 0; %s" % (t, self.goto(dnode)))
        elif kind == "D":
            t = ctx[1]
            tgt_ctx = ("E",) if P.ebit else ("N",)
            if t == "dyn":
                out.append("  switch (jt) {")
                for r in sorted(self.jr.get((pc - 8) & MASK, ())):
                    out.append("  case 0x%04x: %s" % (r, self.jump_to((r, tgt_ctx), pc)))
                out.append("  default: cx.badJumpTarget = jt; goto bail_jump; }")
            else:
                out.append("  " + self.jump_to((t, tgt_ctx), pc))
        elif kind == "E":
            fn = nxt
            t = info.get("target") if info else None
            if t is not None:
                cond = info["cond"]
                tv = "jt" if t == "dyn" else "%du" % t
                out.append("  if (%s) { btgt = %s; bdel = 0; endPending = true; }" % (cond, tv))
            out.append("  endPc = %du; bkvEnd = %s; goto done;" % (fn, "true" if recorded else "false"))
        elif kind == "X":
            t = ctx[1]
            tv = "jt" if t == "dyn" else "%du" % t
            out.append("  endPc = %s; bkvEnd = %s; goto done;" % (tv, "true" if recorded else "false"))
        out.append("}")

    def jump_to(self, node, from_pc):
        """goto with the budget check on backward / dynamic edges."""
        tpc = node[0]
        s = "%s" % self.goto(node)
        if tpc <= from_pc:
            return "if (cyc >= budgetEnd) goto bail_budget; " + s
        return s

    # ----------------------------------------------------------------------------------------------------------
    def generate(self, name, code_hash, report_lines):
        o = self.out
        o.append("// GENERATED by native/tools/vu1_translate/vu1_translate.py from VU1 code image %s." % code_hash)
        o.append("// Derived from game code: do NOT commit (lives in the ignored PS2Recomp/ps2xRuntime/output/vu1/).")
        for l in report_lines:
            o.append("// " + l)
        o.append("#include <cstdint>")
        o.append("#include <cstring>")
        o.append('#include "runtime/ps2_vu1_exact.h"')
        o.append("#if defined(_MSC_VER)")
        o.append("#pragma fenv_access(on)")
        o.append("#pragma fp_contract(off)")
        o.append("#endif")
        o.append("")
        o.append("int %s(Vu1TransCtx &cx, uint32_t entryPc)" % name)
        o.append("{")
        o.append("    switch (entryPc) {")
        for e in self.entries:
            o.append("    case 0x%04x:" % e)
        o.append("        break;")
        o.append("    default: return VU1T_NOT_TRANSLATED;")
        o.append("    }")
        o.append("    VU1State *const st = cx.st;")
        o.append("    uint8_t *const data = cx.data;")
        o.append("    if (st->branchPending || st->ebit || st->haltAfterDelaySlot || cx.xg.active) return VU1T_PRECONDITION;")
        o.append("    // the register file lives in the caller's VU1State (a local copy makes MSVC allocate an ~800 KB stack frame)")
        o.append("    float (&vf)[32][4] = st->vf; int32_t (&vi)[16] = st->vi; float (&acc)[4] = st->acc;")
        o.append("    if (vi[0] != 0) return VU1T_PRECONDITION;")
        o.append("    float q = st->q, p = st->p, ireg = st->i; uint32_t rr = st->r;")
        o.append("    uint32_t mac = st->mac, status = st->status, clip = st->clip, wclip = cx.workingClip;")
        o.append("    uint32_t top = st->top, itop = st->itop;")
        o.append("    uint64_t cyc = cx.cycle, drain = cx.cycle, seq = cx.nextWriteSequence, efuRes = cx.efuResourceReady;")
        o.append("    uint64_t qRdy = 0, pRdy = 0; const uint64_t budgetEnd = cx.budgetEnd;")
        for res in self.tracked:
            o.append("    uint64_t %s = 0;" % self.rdy_name(res))
        if self.mac_sites:
            o.append("    uint64_t mwc0 = 0, mwc1 = 0, mwc2 = 0; uint32_t mwp0 = mac, mwp1 = mac, mwp2 = mac;")
        o.append("    int32_t bkVal = cx.viBranchBackupValue; uint8_t bkReg = cx.viBranchBackupReg; bool bkv = false, bkvEnd = false;")
        o.append("    uint32_t btgt = st->branchTarget, bdel = st->branchDelay, jt = 0, endPc = 0; bool endPending = false;")
        o.append("    float uo[4], t[4], f_; uint32_t mm, cu, sk, a_, v_, sd, cf_, bits_, val_, fv_, x_, y_, macv; bool tk; int32_t oldvi, ival_;")
        o.append("    volatile uint32_t imm_;")
        o.append("    switch (entryPc) {")
        for e in self.entries:
            if self.tr.pair(e).lname in COND_BRANCHES:
                o.append("    case 0x%04x: bkv = cx.viBranchBackupValid; goto N_%04x;" % (e, e))
            else:
                o.append("    case 0x%04x: goto N_%04x;" % (e, e))
        o.append("    }")
        o.append("    return VU1T_NOT_TRANSLATED;")
        for node in self.nodes:
            self.emit_node(node)
        o.append("bail_budget: return VU1T_BUDGET;")
        o.append("bail_jump: return VU1T_BAD_JUMP;")
        o.append("done:")
        o.append("    cyc = vu1x::xgWait(cx, cyc);")
        o.append("    if (drain > cyc) cyc = drain;")
        o.append("    st->q = q; st->p = p; st->i = ireg; st->r = rr; st->mac = mac; st->status = status; st->clip = clip;")
        o.append("    st->pc = endPc; st->cycles = cyc; st->ebit = false; st->haltAfterDelaySlot = false;")
        o.append("    st->branchPending = endPending; st->branchTarget = btgt; st->branchDelay = bdel;")
        o.append("    cx.cycle = cyc; cx.nextWriteSequence = seq; cx.efuResourceReady = efuRes; cx.workingClip = wclip;")
        o.append("    cx.viBranchBackupValue = bkVal; cx.viBranchBackupReg = bkReg; cx.viBranchBackupValid = bkvEnd;")
        o.append("    return cx.xg.error ? VU1T_XGKICK_ERROR : VU1T_OK;")
        o.append("}")
        o.append("")
        o.append("extern const uint64_t kVu1TransCodeHash_%s = 0x%sull;" % (name, code_hash))
        return "\n".join(o) + "\n"


# ---------------------------------------------------------------------------------------------------------------
def usage_str(u):
    r = list(u.vf_read) + [(-1, 0)] * 2
    r0, r1 = r[0], r[1]
    return ("R=%d:%d,%d:%d W=%d:%d vi=%x/%x acc=%d/%d lat=%d/%d/%d pipe=%d fl=%d%d%d%d%d%d" %
            (r0[0], r0[1], r1[0], r1[1], u.vf_write[0], u.vf_write[1], u.vi_read, u.vi_write, u.acc_read, u.acc_write,
             u.latency, u.vf_latency, u.vi_latency, u.pipeline, int(u.wait_q), int(u.wait_p), int(u.reads_clip),
             int(u.writes_clip), int(u.delays), int(u.reserved)))


def verify_usage(code, dump_path):
    bad = 0
    n = 0
    for line in open(dump_path):
        line = line.strip()
        if not line:
            continue
        pc = int(line[:4], 16)
        P = Pair(code, pc)
        mine = "%04x U[%s] L[%s] sh=%d sup=%d" % (pc, usage_str(P.uu), usage_str(P.lu), P.shadow_reg,
                                                   P.suppressed_lower_vf)
        n += 1
        if mine != line:
            bad += 1
            if bad <= 10:
                print("USAGE MISMATCH\n  interp: %s\n  python: %s" % (line, mine))
    print("verify-usage: %d pairs, %d mismatches" % (n, bad))
    return bad == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--code", required=True)
    ap.add_argument("--entries", required=True, help="comma separated start pcs")
    ap.add_argument("--out", required=True)
    ap.add_argument("--report")
    ap.add_argument("--verify-usage")
    ap.add_argument("--force-accept", action="store_true",
                    help="emit even entries with hazards (diagnostics only; output is NOT exact)")
    ap.add_argument("--name")
    args = ap.parse_args()
    code = open(args.code, "rb").read()
    assert len(code) == CODE_SIZE
    if args.verify_usage:
        if not verify_usage(code, args.verify_usage):
            return 1
    code_hash = os.path.basename(args.code).replace("code_", "").replace(".bin", "")
    if len(code_hash) != 16:
        code_hash = hashlib.sha1(code).hexdigest()[:16]
    entries = sorted(set(int(x, 0) for x in args.entries.split(",")))
    tr = Translator(code)
    rep = []
    accepted = []
    nodes = set()
    jrall = {}
    dyn = {}
    macs = set()
    for e in entries:
        r = tr.analyse_entry(e)
        rep.append("entry 0x%04x: %s nodes=%d jr-sites=%d dyn-stall-sites=%d mac-ring-sites=%d" %
                   (e, "ACCEPT" if r["ok"] else "REJECT", len(r["nodes"]), len(r["jr"]), len(r["dyn"]),
                    len(r["mac"])))
        for x in r["errors"][:40]:
            rep.append("    " + x)
        if len(r["errors"]) > 40:
            rep.append("    ... %d more" % (len(r["errors"]) - 40))
        if r["ok"] or args.force_accept:
            accepted.append(e)
            nodes |= r["nodes"]
            for k_, v_ in r["jr"].items():
                jrall.setdefault(k_, set()).update(v_)
            for n_, rs in r["dyn"].items():
                dyn.setdefault(n_, set()).update(rs)
            macs |= r["mac"]
    # nodes whose upper FMAC write must feed the MAC history ring: they reach a flagged MAC read within 3 pairs
    preds = {}
    for n_ in nodes:
        for succ, _ in tr.succs(n_, jrall):
            preds.setdefault(succ, []).append(n_)
    ring = set()
    frontier = set(macs)
    for _ in range(3):
        nxt_f = set()
        for n_ in frontier:
            for p_ in preds.get(n_, ()):
                ring.add(p_)
                nxt_f.add(p_)
        frontier = nxt_f
    for l in rep:
        print(l)
    name = args.name or "vu1_trans_run_%s" % code_hash
    em = Emitter(tr, nodes, jrall, accepted, dyn, macs, ring)
    text = em.generate(name, code_hash, [l for l in rep if not l.startswith("    ")])
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", newline="\n") as f:
        f.write(text)
    if args.report:
        with open(args.report, "w") as f:
            f.write("\n".join(rep) + "\n")
    print("wrote %s: %d nodes, %d accepted entries, %d bytes" % (args.out, len(nodes), len(accepted), len(text)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
