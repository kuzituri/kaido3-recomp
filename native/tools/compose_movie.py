#!/usr/bin/env python3
"""Rebuild the KAIDO opening movie (game\\MOV\\MV0\\00_OP.PSS) and compare it with the oracle.

Recipe (native/docs/FORMATS.md section 8, native/docs/scenes/opening_movie.md):
  1. PSS demux (this file): MPEG-2 program stream parser. Video = PES stream id 0xE0,
     audio = private stream 1 (0xBD). Audio payloads lose their 4-byte sub-header (FF A0 00 00).
  2. Video: pinned LGPL FFmpeg (native/tools/fetch_ffmpeg.ps1) decodes the video ES with the mpeg2video
     decoder to raw yuv420p, then swscale-equivalent conversion to RGB24 (BT.601, limited range; see
     the doc). Pictures are 640x448 progressive.
  3. Output frame f (vsync index; frame 960 + 2k is the first vsync of picture k, see the doc):
       p = (f - 960) / 2, k = floor(p)
       even f: output = picture k
       odd  f: output rows with even y come from picture k, odd y from picture k+1
     then a fixed 4x4 linear kernel (weights in KERNEL, measured against the oracle) and a bias.
  4. Audio: the BD payloads concatenated form an SShd/SSbd container (codec 1 = 16-bit PCM LE, 48 kHz,
     2 channels, 512-byte interleave). See the doc.

Usage:
  python -I native/tools/compose_movie.py --ffmpeg build/tools/ffmpeg/<dir>/bin/ffmpeg.exe \
      --pss game/MOV/MV0/00_OP.PSS --oracle build/native_ref/frames_movie --table
  python -I native/tools/compose_movie.py ... --wav build/native_ref/movie/audio_10s.wav --seconds 10
  python -I native/tools/compose_movie.py ... --frames 992 1000 --out build/native_ref/movie/out
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile

import numpy as np

W, H = 640, 448
KERNEL_TAPS = range(-1, 3)  # dy and dx in -1..2

# Fitted (not derived) 4x4 kernel, rows dy = -1..2, cols dx = -1..2, plus bias. Fitted on oracle
# frames 1000-7001 with the parity model above. See FORMATS.md section 8.9.
KERNEL = np.array([
    [-0.002, -0.020, -0.008, -0.009],
    [0.042, 0.030, 0.392, 0.049],
    [-0.075, -0.018, 0.428, -0.081],
    [0.031, 0.010, 0.191, 0.038],
])
KERNEL_BIAS = -0.302

PSS_PACK = b'\x00\x00\x01\xba'
PES_VIDEO = 0xE0
PES_PRIVATE1 = 0xBD


# ---------------------------------------------------------------- PSS demux

def iter_pes(data):
    """Yield (stream_id, pts_90k or None, payload bytes) for every PES packet in a PS.

    Walks the pack headers (00 00 01 BA) and program stream packets (00 00 01 xx). Stops at the
    program end code (00 00 01 B9). Padding and system packets are skipped.
    """
    i = 0
    n = len(data)
    while True:
        j = data.find(b'\x00\x00\x01', i)
        if j < 0 or j + 4 > n:
            return
        sid = data[j + 3]
        if sid == 0xB9:
            return
        if sid == 0xBA:  # pack header: 14 bytes, plus stuffing (pack_stuffing_length in byte 13)
            stuff = data[j + 13] & 0x07
            i = j + 14 + stuff
            continue
        if sid == 0xBB or sid == 0xBE or sid == 0xBC:  # system header / padding / map
            plen = struct.unpack('>H', data[j + 4:j + 6])[0]
            i = j + 6 + plen
            continue
        plen = struct.unpack('>H', data[j + 4:j + 6])[0]
        body = data[j + 6:j + 6 + plen]
        i = j + 6 + plen
        if sid in (PES_VIDEO, PES_PRIVATE1) or (0xC0 <= sid <= 0xEF) or sid == 0xBD:
            pts = None
            flags = body[1]
            hdr_len = body[2]
            if flags & 0x80:  # PTS present (PTS_DTS_flags field: bits 7-6 of byte 1 = 10 or 11)
                b = body[3:8]
                pts = (((b[0] >> 1) & 7) << 30) | (b[1] << 22) | (((b[2] >> 1) & 0x7F) << 15) \
                    | (b[3] << 7) | ((b[4] >> 1) & 0x7F)
            yield sid, pts, body[3 + hdr_len:]


def audio_payloads(data):
    """Audio PES payloads (private stream 1) with the 4-byte sub-header removed; list of (pts, bytes)."""
    out = []
    for sid, pts, payload in iter_pes(data):
        if sid != PES_PRIVATE1:
            continue
        if len(payload) >= 4 and payload[0] == 0xFF:
            payload = payload[4:]
        out.append((pts, payload))
    return out


def parse_ads(blob):
    """Parse the SShd / SSbd container from concatenated audio payloads (FORMATS.md 8.3)."""
    if blob[0:4] != b'SShd':
        raise ValueError('no SShd magic')
    codec = struct.unpack('<I', blob[8:12])[0]
    rate = struct.unpack('<I', blob[12:16])[0]
    channels = struct.unpack('<I', blob[16:20])[0]
    interleave = struct.unpack('<I', blob[20:24])[0]
    if blob[0x20:0x24] != b'SSbd':
        raise ValueError('no SSbd magic at 0x20')
    body_size = struct.unpack('<I', blob[0x24:0x28])[0]
    return dict(codec=codec, rate=rate, channels=channels, interleave=interleave,
                body=blob[0x28:0x28 + body_size], body_size=body_size)


def deinterleave_pcm16(body, channels, interleave):
    """512-byte blocks per channel: [L 512][R 512] repeated. Returns int16 array shape (n, channels)."""
    block = interleave * channels
    nblk = len(body) // block
    arr = np.frombuffer(body[:nblk * block], dtype='<i2').reshape(nblk, channels, interleave // 2)
    return arr.transpose(0, 2, 1).reshape(-1, channels)


def write_wav(path, pcm, rate):
    channels = pcm.shape[1]
    data = pcm.astype('<i2').tobytes()
    with open(path, 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', 36 + len(data)) + b'WAVE')
        f.write(b'fmt ' + struct.pack('<IHHIIHH', 16, 1, channels, rate, rate * channels * 2,
                                      channels * 2, 16))
        f.write(b'data' + struct.pack('<I', len(data)) + data)


def audio_report(pss_path):
    with open(pss_path, 'rb') as f:
        data = f.read()
    payloads = audio_payloads(data)
    blob = b''.join(p for _, p in payloads)
    first_pts = next((p for p, _ in payloads if p is not None), None)
    last_pts = max((p for p, _ in payloads if p is not None), default=None)
    ads = parse_ads(blob)
    pcm = deinterleave_pcm16(ads['body'], ads['channels'], ads['interleave'])
    return dict(ads=ads, pcm=pcm, first_pts=first_pts, last_pts=last_pts, pes=len(payloads))


# ---------------------------------------------------------------- video (FFmpeg)

def decode_pictures_rgb24(ffmpeg, pss_path, max_frames=None):
    """Yield decoded pictures as (H, W, 3) uint8 arrays in order. Uses the pinned ffmpeg as a subprocess."""
    cmd = [ffmpeg, '-hide_banner', '-loglevel', 'error', '-i', pss_path]
    if max_frames:
        cmd += ['-frames:v', str(max_frames)]
    cmd += ['-f', 'rawvideo', '-pix_fmt', 'rgb24', '-vsync', '0', '-']
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE)
    size = W * H * 3
    try:
        while True:
            buf = proc.stdout.read(size)
            if len(buf) < size:
                break
            yield np.frombuffer(buf, np.uint8).reshape(H, W, 3)
    finally:
        proc.stdout.close()
        proc.wait()


def load_pictures(ffmpeg, pss_path, cache_path=None):
    """All pictures as one (N, H, W, 3) uint8 array (memmap if a cache file is given)."""
    if cache_path and os.path.exists(cache_path):
        n = os.path.getsize(cache_path) // (W * H * 3)
        return np.memmap(cache_path, np.uint8, 'r', shape=(n, H, W, 3))
    if not cache_path:
        return np.stack(list(decode_pictures_rgb24(ffmpeg, pss_path)))
    # Stream to the cache file (about 2.8 GB for 00_OP) instead of holding every picture in RAM.
    os.makedirs(os.path.dirname(cache_path) or '.', exist_ok=True)
    n = 0
    with open(cache_path, 'wb') as out:
        for pic in decode_pictures_rgb24(ffmpeg, pss_path):
            out.write(pic.tobytes())
            n += 1
    return np.memmap(cache_path, np.uint8, 'r', shape=(n, H, W, 3))


# ---------------------------------------------------------------- composition

def compose_frame(pics, f, first_frame=960, k=None):
    """Oracle output frame f as (H, W, 3) float64 before rounding (kernel applied on the interior).

    k: picture shown on even rows of this vsync (default: the cadence rule, (f - first_frame) // 2).
    """
    if k is None:
        k = (f - first_frame) // 2
    n = pics.shape[0]
    if f % 2 == 0 or k + 1 >= n:
        src_a = pics[min(k, n - 1)]
        src_b = src_a
    else:
        src_a = pics[k]
        src_b = pics[k + 1]
    out = np.zeros((H, W, 3), np.float64)
    ys = np.arange(H)
    rowmask = (ys % 2 == 0)[:, None]
    # Interior only (kernel reads dy -1..2, dx -1..2); border rows and columns are left at zero here.
    # Callers compare interior crops (10 px margin) as the oracle check does.
    for c in range(3):
        a = src_a[:, :, c].astype(np.float64)
        b = src_b[:, :, c].astype(np.float64)
        acc = np.zeros((H - 20, W - 20))
        for ai, dy in enumerate(KERNEL_TAPS):
            for bi, dx in enumerate(KERNEL_TAPS):
                w = KERNEL[ai, bi]
                if w == 0.0:
                    continue
                ya = slice(10 + dy, H - 10 + dy)
                xa = slice(10 + dx, W - 10 + dx)
                va = a[ya, xa]
                vb = b[ya, xa]
                even_rows = (np.arange(10, H - 10) % 2 == 0)[:, None]
                acc += w * np.where(even_rows, va, vb)
        out[10:H - 10, 10:W - 10, c] = acc + KERNEL_BIAS
    return out


def psnr(a, b):
    m = ((a.astype(np.float64) - b.astype(np.float64)) ** 2).mean()
    return 99.0 if m == 0 else 10.0 * np.log10(255.0 * 255.0 / m)


def load_oracle(oracle_dir, f):
    path = os.path.join(oracle_dir, 'frame_%05d.ppm' % f)
    with open(path, 'rb') as fh:
        header = fh.read(15)
        if not header.startswith(b'P6\n640 448\n255\n'):
            raise ValueError('unexpected PPM header in ' + path)
        return np.frombuffer(fh.read(W * H * 3), np.uint8).reshape(H, W, 3)


# Oracle timing (measured, FORMATS.md section 8.5-8.6). Frame f shows picture (f - 960) // 2 for
# every movie frame from 992 to 7356 (checked on all frames, no drift). Frames 960-971 are black
# (pictures 0-5 are black). From 7357 the oracle shows black until the next movie (01_TITLE) fades
# in at about 7574. The oracle does not show pictures 3185-3237 (see FORMATS 8.5).
FIRST_VSYNC = 960
BLACK_FROM = 7357
END_VSYNC = 7440          # table covers 960..7439
PACING_OVERRIDE = {}      # frame -> picture index where the cadence rule fails (none measured)


def picture_for_frame(f, first=FIRST_VSYNC):
    return PACING_OVERRIDE.get(f, (f - first) // 2)


def table(pics, oracle_dir, first):
    rows = []
    for f in range(first, END_VSYNC):
        ref = load_oracle(oracle_dir, f)
        if f >= BLACK_FROM:
            out = np.zeros((H, W, 3))
        else:
            out = compose_frame(pics, f, first, k=picture_for_frame(f, first))
        val = psnr(np.clip(np.rint(out[10:H - 10, 10:W - 10]), 0, 255), ref[10:H - 10, 10:W - 10])
        rows.append((f, val))
    vals = np.array([v for _, v in rows])
    movie = [(f, v) for f, v in rows if f < BLACK_FROM]
    mv = np.array([v for _, v in movie])
    print('movie frames %d..%d  n=%d  min=%.2f  mean=%.2f  <35: %d' % (
        movie[0][0], movie[-1][0], len(movie), mv.min(), mv.mean(), int((mv < 35).sum())))
    print('all frames %d..%d  n=%d  min=%.2f  mean=%.2f  <35: %d' % (
        rows[0][0], rows[-1][0], len(rows), vals.min(), vals.mean(), int((vals < 35).sum())))
    worst = sorted(rows, key=lambda t: t[1])[:8]
    print('worst:', ', '.join('%d=%.2f' % t for t in worst))
    for lo in range(first, END_VSYNC, 600):
        seg = [v for f, v in rows if lo <= f < min(lo + 600, END_VSYNC)]
        print('  block %5d-%5d: min=%.2f mean=%.2f n=%d' % (lo, min(lo + 599, END_VSYNC - 1), min(seg), sum(seg) / len(seg), len(seg)))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--ffmpeg', required=True)
    ap.add_argument('--pss', default='game/MOV/MV0/00_OP.PSS')
    ap.add_argument('--oracle', default='build/native_ref/frames_movie')
    ap.add_argument('--cache', default='build/native_ref/movie/pics_rgb24.raw')
    ap.add_argument('--wav')
    ap.add_argument('--seconds', type=float, default=10.0)
    ap.add_argument('--frames', nargs=2, type=int, metavar=('FROM', 'TO'))
    ap.add_argument('--out')
    ap.add_argument('--table', action='store_true')
    ap.add_argument('--first', type=int, default=960)
    args = ap.parse_args(argv)

    if args.wav:
        rep = audio_report(args.pss)
        ads = rep['ads']
        print('audio: codec=%d rate=%d channels=%d interleave=%d body=%d PES=%d' % (
            ads['codec'], ads['rate'], ads['channels'], ads['interleave'], ads['body_size'], rep['pes']))
        pcm = rep['pcm']
        print('  samples/channel=%d (%.3f s) first PTS=%s last PTS=%s' % (
            pcm.shape[0], pcm.shape[0] / ads['rate'],
            rep['first_pts'], rep['last_pts']))
        n = int(args.seconds * ads['rate'])
        os.makedirs(os.path.dirname(args.wav) or '.', exist_ok=True)
        write_wav(args.wav, pcm[:n], ads['rate'])
        print('wrote', args.wav, 'seconds=%.2f' % (min(n, pcm.shape[0]) / ads['rate']))
        return 0

    pics = load_pictures(args.ffmpeg, args.pss, args.cache)
    print('pictures:', pics.shape[0])
    if args.table:
        return table(pics, args.oracle, args.first)
    if args.frames:
        lo, hi = args.frames
        for f in range(lo, hi):
            out = compose_frame(pics, f, args.first)
            ref = load_oracle(args.oracle, f)
            print(f, 'psnr=%.2f' % psnr(np.clip(np.rint(out[10:H - 10, 10:W - 10]), 0, 255),
                                        ref[10:H - 10, 10:W - 10]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
