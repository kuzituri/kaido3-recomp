#!/usr/bin/env python3
"""Drive PCSX2_ref (v2.8.2, software renderer) without anyone at the controls and capture exactly known game frames.
  python native/tools/pcsx2_capture.py OUTDIR --inputs "from-to:button+button,..." --stops 2210,2300-2309   (at most 249 stops)
All numbers count the game's pad polls since boot (one per frame). The input table and the stop list are written into EE memory by a
temporary pnach: a hook feeds the pad, a second one (after the main loop's vsync wait) holds the game at each stop for an even number
of vsyncs while the state is saved. OUTDIR gets p_<count>.ppm: both field buffers of GS memory, woven. No controller, sound or visible
window is used; ini, cheats, card copy and state are put back at the end. See native/docs/pcsx2_compare.md for the limits.
The hook lives at 0x018C0000; the environment variable HOOKBASE moves it (snow courses need 0x000E0000)."""
import argparse, ctypes as c, ctypes.wintypes as w, glob, hashlib, json, os, re, shutil, struct, subprocess, sys, tempfile, time
import numpy as np
import socket
class Pine:
    def __init__(s): s.k=socket.create_connection(('127.0.0.1',28011),5); s.k.settimeout(20)
    def x(s,body):
        s.k.sendall(struct.pack('<I',len(body)+4)+body); b=b''
        while len(b)<4: b+=s.k.recv(65536)
        n=struct.unpack('<I',b[:4])[0]
        while len(b)<n:
            r=s.k.recv(1<<20)
            if not r: raise EOFError
            b+=r
        if b[4]!=0: raise RuntimeError('pine fail %d'%b[4])
        return b[5:]
    def read(s,a,n):
        o=b''
        while n>0:
            c=min(n,8*20000); o+=s.x(b''.join(b'\x03'+struct.pack('<I',a+i) for i in range(0,c,8))); a+=c; n-=c
        return o
    def r32(s,a): return struct.unpack('<I',s.x(b'\x02'+struct.pack('<I',a)))[0]
    def w8(s,a,d): s.x(b''.join(b'\x04'+struct.pack('<IB',a+i,v) for i,v in enumerate(d)))
    def w32(s,a,v): s.x(b'\x06'+struct.pack('<II',a,v))
    def status(s): return struct.unpack('<I',s.x(b'\x0f'))[0]
    def save(s,n): s.x(b'\x09'+bytes([n]))
BT=dict(select=0,start=3,up=4,right=5,down=6,left=7,l2=8,r2=9,l1=10,r1=11,triangle=12,circle=13,cross=14,square=15)
PR=['right','left','up','down','triangle','circle','cross','square','l1','r1','l2','r2']
def pad(*b):
    m=0xffff
    for x in b: m&=~(1<<BT[x])
    return bytes([m&255,m>>8,128,128,128,128])+bytes(255 if p in b else 0 for p in PR)


P = 'C:/myfiles/PCSX2_ref/'; 
PNACH = P + 'cheats/SLPM-66022_EC33CA0D.pnach'; CARD = P + 'memcards/KAIDO_probe.ps2'; INI = P + 'inis/PCSX2.ini'
GSOFF = 425   # start of the 4 MB of GS memory in GS.bin (PCSX2 v2.8.2)
SLOT = 7; STATE = P + 'sstates/SLPM-66022 (EC33CA0D).%02d.p2s' % SLOT
WATCH = ['inis/PCSX2.ini', 'memcards/KAIDO_ref.ps2', 'memcards/Mcd001.ps2', 'memcards/Mcd002.ps2']
R = {n: i for i, n in enumerate('zero at v0 v1 a0 a1 a2 a3 t0 t1 t2 t3 t4 t5 t6 t7 s0 s1 s2 s3 s4 s5 s6 s7 t8 t9 k0 k1 gp sp fp ra'.split())}
OPS = dict(lw=0x23, sw=0x2b, ld=0x37, sd=0x3f, lbu=0x24, sb=0x28)
H = int(os.environ.get('HOOKBASE', '0x018C0000'), 0); CNT, IDX, FROZEN, STOPS, TABLE = H + 0x828, H + 0x844, H + 0x848, H + 0xC00, H + 0x1000
HOOK = '''
addiu sp,sp,-0x20
sd ra,0(sp)
sd a1,8(sp)
sd a0,0x10(sp)
jal 0x1AF7F0
nop
ld a0,0x10(sp)
bne a0,zero,out
ld a1,8(sp)
lui t0,HOOKHI
lw t2,0x828(t0)
addiu t2,t2,1
sw t2,0x828(t0)
addiu t3,t0,0x1000
T:
lw t4,0(t3)
sltu t5,t2,t4
bne t5,zero,next
lw t4,4(t3)
sltu t5,t2,t4
beq t5,zero,next
addiu t4,zero,18
addiu t3,t3,8
L:
lbu t5,0(t3)
sb t5,0(a1)
addiu t3,t3,1
addiu t4,t4,-1
bgtz t4,L
addiu a1,a1,1
beq zero,zero,out
addiu v0,zero,18
next:
beq zero,zero,T
addiu t3,t3,28
out:
ld ra,0(sp)
jr ra
addiu sp,sp,0x20
'''

FREEZE = '''
addiu sp,sp,-0x10
sd ra,0(sp)
jal %s
nop
lui t0,HOOKHI
lw t2,0x828(t0)
'''+'''lw t5,0x844(t0)
sll t5,t5,2
addu t5,t5,t0
lw t6,0xC00(t5)
bne t6,t2,go
lui t4,0x3F
lw t3,0x26A0(t4)
andi t8,t3,1
sw t2,0x848(t0)
S:
lw t5,0x844(t0)
sll t5,t5,2
addu t5,t5,t0
lw t6,0xC00(t5)
beq t6,t2,S
nop
A:
lw t9,0x26A0(t4)
andi t9,t9,1
beq t9,t8,A
nop
B:
lw t9,0x26A0(t4)
andi t9,t9,1
bne t9,t8,B
nop
sw t3,0x26A0(t4)
go:
sw zero,0x848(t0)
ld ra,0(sp)
jr ra
addiu sp,sp,0x10
'''
FSITE, FFUNC = int(os.environ.get('FSITE', '0x161C18'), 0), os.environ.get('FFUNC', '0x153070')


def asm(base, src):
    lines = [l.strip() for l in src.split('\n') if l.strip()]; lab = {}; pc = base; out = []
    for l in lines:
        if l.endswith(':'): lab[l[:-1]] = pc
        else: pc += 4
    pc = base
    im = lambda op, rs, rt, i: op << 26 | R[rs] << 21 | R[rt] << 16 | i & 0xffff
    for l in lines:
        if l.endswith(':'): continue
        o, *a = l.replace(',', ' ').split()
        if o in OPS: m = re.match(r'(-?\w+)\((\w+)\)', a[1]); x = im(OPS[o], m[2], a[0], int(m[1], 0))
        elif o == 'addiu': x = im(9, a[1], a[0], int(a[2], 0))
        elif o == 'andi': x = im(12, a[1], a[0], int(a[2], 0))
        elif o == 'lui': x = im(15, 'zero', a[0], int(a[1], 0))
        elif o in ('sltu', 'addu'): x = R[a[1]] << 21 | R[a[2]] << 16 | R[a[0]] << 11 | (0x2b if o == 'sltu' else 0x21)
        elif o == 'sll': x = R[a[1]] << 16 | R[a[0]] << 11 | int(a[2]) << 6
        elif o in ('beq', 'bne'): x = im(4 if o == 'beq' else 5, a[0], a[1], (lab[a[2]] - pc - 4) // 4)
        elif o == 'bgtz': x = im(7, a[0], 'zero', (lab[a[1]] - pc - 4) // 4)
        elif o == 'jal': x = 3 << 26 | int(a[0], 0) >> 2
        elif o == 'jr': x = R[a[0]] << 21 | 8
        elif o == 'nop': x = 0
        else: raise SystemExit('asm: ' + l)
        out.append((pc, x)); pc += 4
    return out


def words(inputs, stops):
    hi = '0x%04X' % (H >> 16); t = asm(H, HOOK.replace('HOOKHI', hi)) + asm(H + 0x200, (FREEZE % FFUNC).replace('HOOKHI', hi))
    ent = [(int(a), int(b), pad(*k.split('+'))) for a, b, k in (re.match(r'(\d+)-(\d+):(.+)', e).groups() for e in inputs.split(',') if e)]
    ent.append((0, 0xffffffff, pad()))
    b = b''.join(struct.pack('<II', a, z) + d + b'\0\0' for a, z, d in ent)
    t += [(TABLE + i, struct.unpack_from('<I', b, i)[0]) for i in range(0, len(b), 4)]
    t += [(STOPS + 4 * i, s) for i, s in enumerate(stops + [0])]
    return t + [(0x14B7A4, 3 << 26 | H >> 2), (FSITE, 3 << 26 | (H + 0x200) >> 2)]


def setk(s, sec, k, v):
    m = re.search(r'^\[' + re.escape(sec) + r'\]\n', s, re.M)
    if not m: return s + f'\n[{sec}]\n{k} = {v}\n'
    e = s.find('\n[', m.end()); e = len(s) if e < 0 else e
    b = s[m.end():e]; n, cnt = re.subn(r'^' + k + r' = .*$', lambda _: f'{k} = {v}', b, flags=re.M)
    return s[:m.end()] + (n if cnt else f'{k} = {v}\n' + b) + s[e:]


SET = [('InputSources', 'SDL', 'false'), ('InputSources', 'XInput', 'false'), ('InputSources', 'DInput', 'false'), ('Pad1', 'LargeMotor', ''), ('Pad1', 'SmallMotor', ''),
       ('EmuCore', 'EnableCheats', 'true'), ('EmuCore', 'EnablePINE', 'true'), ('EmuCore', 'PINESlot', '28011'), ('EmuCore', 'SaveStateOnShutdown', 'false'),
       ('EmuCore', 'BackupSavestate', 'false'), ('EmuCore', 'SavestateCompressionType', '0'), ('MemoryCards', 'Slot1_Filename', 'KAIDO_probe.ps2'),
       ('SPU2/Output', 'OutputMuted', 'true'), ('SPU2/Output', 'StandardVolume', '0'), ('SPU2/Output', 'FastForwardVolume', '0'),
       ('UI', 'PauseOnFocusLoss', 'false'), ('UI', 'InhibitScreensaver', 'false'), ('UI', 'ConfirmShutdown', 'false'), ('AutoUpdater', 'CheckAtStartup', 'false'), ('Framerate', 'NominalScalar', '10')]
hashes = lambda: {f: hashlib.sha256(open(P + f, 'rb').read()).hexdigest() for f in WATCH}

u = c.WinDLL('user32', use_last_error=True); k = c.WinDLL('kernel32', use_last_error=True)
u.CreateDesktopW.restype = w.HANDLE; u.CreateDesktopW.argtypes = [w.LPCWSTR, c.c_void_p, c.c_void_p, w.DWORD, w.DWORD, c.c_void_p]
WNDENUM = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM); u.EnumDesktopWindows.argtypes = [w.HANDLE, WNDENUM, w.LPARAM]


class SI(c.Structure): _fields_ = [('cb', w.DWORD), ('r', w.LPWSTR), ('d', w.LPWSTR), ('t', w.LPWSTR)] + [(n, w.DWORD) for n in 'x y xs ys xc yc fa fl'.split()] + [('sw', w.WORD), ('cb2', w.WORD), ('r2', c.c_void_p), ('i', w.HANDLE), ('o', w.HANDLE), ('e', w.HANDLE)]
class PI(c.Structure): _fields_ = [('p', w.HANDLE), ('t', w.HANDLE), ('pid', w.DWORD), ('tid', w.DWORD)]


def close(desk, pi):
    """WM_CLOSE to every window of this process on the hidden desktop; True when it has exited."""
    def cb(h, _):
        pid = w.DWORD(); u.GetWindowThreadProcessId(h, c.byref(pid))
        if pid.value == pi.pid and u.IsWindowVisible(h): u.PostMessageW(h, 0x10, 0, 0)
        return True
    for _ in range(3):
        u.EnumDesktopWindows(desk, WNDENUM(cb), 0)
        if k.WaitForSingleObject(pi.p, 7000) == 0: return True
    return False


BLK = np.array([[0, 1, 4, 5, 16, 17, 20, 21], [2, 3, 6, 7, 18, 19, 22, 23], [8, 9, 12, 13, 24, 25, 28, 29], [10, 11, 14, 15, 26, 27, 30, 31]])
COL = np.array([[0, 1, 4, 5, 8, 9, 12, 13], [2, 3, 6, 7, 10, 11, 14, 15]])
yy, xx = np.mgrid[0:448, 0:640]
CT32 = (yy // 32 * 10 + xx // 64) * 2048 + BLK[yy // 8 % 4, xx // 8 % 8] * 64 + yy % 8 // 2 * 16 + COL[yy % 2, xx % 8]


def ct32(vram, fbp, h): return vram[fbp * 2048 + CT32[:h]].view(np.uint8).reshape(h, 640, 4)[..., :3]


def member(name):
    import zipfile
    z = zipfile.ZipFile(STATE); n = [i.filename for i in z.infolist() if i.filename.lower() == name.lower()][0]
    return z.read(n)


def main():
    a = argparse.ArgumentParser(); a.add_argument('out'); a.add_argument('--inputs', default=''); a.add_argument('--stops', required=True)
    a.add_argument('--timeout', type=float, default=100); a.add_argument('--ee', action='store_true'); a.add_argument('--gs', action='store_true'); a = a.parse_args()
    stops = sorted({int(s) for r in a.stops.split(',') for s in (range(*[int(x) + (i == 1) for i, x in enumerate(re.split('[-/]', r))]) if '-' in r else [r])})
    assert len(stops) < 250
    temp = os.path.normcase(os.path.realpath(tempfile.gettempdir())) + os.sep   # frames and EE dumps are large: never in the system temp folder
    if (os.path.normcase(os.path.realpath(a.out)) + os.sep).startswith(temp): raise SystemExit('OUTDIR is in the temp folder, use build/native_ref/pcsx2/shots/NAME')
    if 'pcsx2' in subprocess.run(['tasklist'], capture_output=True, text=True, errors='replace').stdout.lower(): raise SystemExit('a PCSX2 is already running')
    for f in (PNACH, CARD, STATE): assert not os.path.exists(f), f
    os.makedirs(a.out, exist_ok=True); before = hashes(); orig = open(INI, 'rb').read(); shutil.copyfile(INI, a.out + '/PCSX2.ini.orig')
    t0 = time.time(); log = []; pi = PI(); desk = None; ok = True
    try:
        shutil.copyfile(P + 'memcards/KAIDO_ref.ps2', CARD)
        s = orig.decode('utf-8').replace('\r\n', '\n')
        for x in SET: s = setk(s, *x)
        open(INI, 'w', encoding='utf-8', newline='\n').write(s)
        open(PNACH, 'w').write('// kaido probe (temporary)\n' + ''.join('patch=1,EE,%08X,word,%08X\n' % x for x in words(a.inputs, stops)))
        desk = u.CreateDesktopW('kaido_probe', None, None, 0, 0x10000000, None); assert desk
        si = SI(); si.cb = c.sizeof(si); si.d = 'kaido_probe'
        cmd = c.create_unicode_buffer('"%s" -batch -nogui -fastboot -- "I:\\myfiles\\roms\\ps2\\KAIDO3.ISO"' % (P + 'pcsx2-qt.exe').replace('/', '\\'))
        assert k.CreateProcessW((P + 'pcsx2-qt.exe').replace('/', '\\'), cmd, None, None, False, 0, None, P, c.byref(si), c.byref(pi)), c.get_last_error()
        p = None
        while p is None and time.time() - t0 < 25:
            try: p = Pine()
            except OSError: time.sleep(.3)
        for i, st in enumerate(stops):
            while True:
                if time.time() - t0 > a.timeout: raise TimeoutError('stop %d not reached, counter %d' % (st, p.r32(CNT)))
                try:
                    if p.r32(FROZEN) == st: break
                except RuntimeError: pass
                time.sleep(.01)
            time.sleep(.06)          # GS thread and display settle, the game is spinning
            old = os.path.getmtime(STATE) if os.path.exists(STATE) else 0
            p.save(SLOT); e = time.time() + 30; again = time.time() + 2
            while time.time() < e:
                if time.time() > again: p.save(SLOT); again += 2   # refused while the game writes to the memory card
                try:
                    if os.path.getmtime(STATE) != old: gs = member('GS.bin'); break
                except Exception: pass
                time.sleep(.02)
            else: raise TimeoutError('state')
            if a.gs: open(f'{a.out}/gs_{st:05d}.bin', 'wb').write(gs)
            if a.ee: open(f'{a.out}/ee_{st:05d}.bin', 'wb').write(member('eeMemory.bin'))
            v = np.frombuffer(gs, '<u4', 1 << 20, GSOFF)
            f = np.empty((448, 640, 3), np.uint8); f[0::2] = ct32(v, 210, 224); f[1::2] = ct32(v, 140, 224)
            open(f'{a.out}/p_{st:05d}.ppm', 'wb').write(b'P6\n640 448\n255\n' + f.tobytes())
            log.append((st, round(time.time() - t0, 2), hashlib.sha256(f.tobytes()).hexdigest()[:12])); print(*log[-1], flush=True)
            p.w32(IDX, i + 1)
    except BaseException as e: print('ERROR', type(e).__name__, e, flush=True); ok = False
    finally:
        if pi.pid:
            gone = close(desk, pi); print('clean exit', gone)
            if not gone: k.TerminateProcess(pi.p, 1); k.WaitForSingleObject(pi.p, 5000)
        open(INI, 'wb').write(orig)
        shutil.copyfile(P + 'logs/emulog.txt', a.out + '/emulog.txt')
        print('probe card changed', os.path.exists(CARD) and hashlib.sha256(open(CARD, 'rb').read()).hexdigest() != before['memcards/KAIDO_ref.ps2'])
        for f in (PNACH, CARD, STATE):
            if os.path.isfile(f): os.remove(f)
        print('restored', hashes() == before, 'seconds', round(time.time() - t0, 1))
    json.dump(log, open(a.out + '/log.json', 'w')); sys.exit(0 if ok else 1)



if __name__ == '__main__': main()
