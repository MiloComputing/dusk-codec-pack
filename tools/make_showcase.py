#!/usr/bin/env python3
"""Render Dusk's own sample clip, "Evening at the lake", for screenshots and
demos: a sun setting behind hills over a lake, with drifting clouds, birds,
a shimmering reflection and swaying reeds. Everything is drawn here, so the
clip is ours to show anywhere.

  make_showcase.py <outdir> [seconds]

Writes DUSK_H264.MP4 (H.264 + AAC), DUSK_HEVC.MP4 (HEVC + AAC) and
DUSK_AV1.MKV (AV1 + Opus), 640x360 at 25 fps. Needs numpy and ffmpeg with
libx264, libx265 and libaom.
"""
import math, os, subprocess, sys
import numpy as np

W, H, FPS = 640, 360, 25
HORIZON = 212


def lerp(a, b, t):
    return a + (b - a) * t


def ramp(stops, t):
    """stops: list of (pos, (r,g,b)); t: array in 0..1 -> array (...,3)"""
    t = np.clip(t, 0, 1)
    out = np.zeros(t.shape + (3,), np.float32)
    for (p0, c0), (p1, c1) in zip(stops, stops[1:]):
        m = (t >= p0) & (t <= p1)
        k = ((t - p0) / max(p1 - p0, 1e-6))[..., None]
        out[m] = (np.array(c0) + (np.array(c1) - np.array(c0)) * k)[m]
    return out


rng = np.random.default_rng(7)
YY, XX = np.mgrid[0:H, 0:W].astype(np.float32)

# stars: fixed positions, they fade in as the sun goes down
STARS = np.stack([rng.uniform(0, W, 140), rng.uniform(0, HORIZON * 0.55, 140), rng.uniform(0.3, 1, 140)], 1)


def hills(x, seed, base, amp):
    r = np.random.default_rng(seed)
    y = np.full_like(x, base)
    for k in range(1, 6):
        y += amp / k * np.sin(x / W * math.pi * (k * 1.3 + r.uniform(0, 1)) + r.uniform(0, 6))
    return y


X1 = np.arange(W, dtype=np.float32)
FAR = hills(X1, 3, HORIZON - 18, 9)
NEAR = hills(X1, 11, HORIZON - 6, 7)

CLOUDS = [(90, 52, 120, 10, 0.9), (330, 78, 170, 9, 0.75), (520, 40, 110, 8, 0.85), (230, 112, 140, 7, 0.6)]
BIRDS = [(-40, 70, 1.0, 0.0), (-90, 84, 0.9, 1.3), (-65, 60, 1.1, 2.1), (-150, 96, 0.8, 0.7)]
REEDS = [(x, rng.uniform(40, 95), rng.uniform(0, 6)) for x in np.concatenate([rng.uniform(0, 130, 34), rng.uniform(560, 640, 18)])]


def frame(i, n):
    t = i / FPS
    p = i / max(n - 1, 1)  # 0..1 over the clip
    img = np.zeros((H, W, 3), np.float32)

    # sky: warmer and lower at the start, deeper as the sun sets
    sky_t = YY[:HORIZON] / HORIZON
    early = ramp([(0, (60, 70, 140)), (0.5, (170, 110, 160)), (0.8, (245, 160, 110)), (1, (255, 196, 120))], sky_t)
    late = ramp([(0, (18, 18, 56)), (0.45, (70, 44, 110)), (0.78, (200, 92, 96)), (1, (250, 150, 80))], sky_t)
    img[:HORIZON] = early * (1 - p) + late * p

    # sun, sinking behind the far hills, with a soft glow
    sx, sy, sr = 410 - 30 * p, 150 + 62 * p, 22
    d = np.sqrt((XX[:HORIZON] - sx) ** 2 + (YY[:HORIZON] - sy) ** 2)
    glow = np.clip(1 - d / 160, 0, 1) ** 2.2
    img[:HORIZON] += glow[..., None] * np.array([110, 70, 30]) * (1 - 0.4 * p)
    disc = np.clip(sr + 0.8 - d, 0, 1)[..., None]
    img[:HORIZON] = img[:HORIZON] * (1 - disc) + np.array([255, 222, 140]) * disc

    # stars
    sv = np.clip((p - 0.35) / 0.65, 0, 1)
    for x, y, b in STARS:
        tw = 0.75 + 0.25 * math.sin(t * 3 + x)
        xi, yi = int(x), int(y)
        img[yi, xi] = np.maximum(img[yi, xi], np.array([235, 235, 255]) * b * sv * tw)

    # clouds: soft ellipses lit from below by the sun
    for cx, cy, cw, ch, a in CLOUDS:
        cx = (cx + t * 6) % (W + 200) - 100
        e = ((XX[:HORIZON] - cx) / cw) ** 2 + ((YY[:HORIZON] - cy) / ch) ** 2
        m = np.clip(1.15 - e, 0, 1) ** 1.5 * a
        under = np.clip((YY[:HORIZON] - cy) / ch, 0, 1)
        col = np.stack([lerp(150, 255, under), lerp(90, 150, under), lerp(130, 120, under)], -1)
        col = col * (1 - 0.45 * p)
        img[:HORIZON] = img[:HORIZON] * (1 - m[..., None]) + col * m[..., None]

    # hills: far ones misty violet, near ones darker
    far_mask = YY[:HORIZON] >= FAR[None, :]
    img[:HORIZON][far_mask] = np.array([88, 56, 104]) * (1 - 0.35 * p)
    near_mask = YY[:HORIZON] >= NEAR[None, :]
    img[:HORIZON][near_mask] = np.array([44, 28, 60]) * (1 - 0.3 * p)

    # lake: the sky mirrored and darkened, with ripples
    for y in range(HORIZON, H):
        k = y - HORIZON
        src = max(0, HORIZON - 1 - int(k * 1.6))
        wob = (3 + k * 0.06) * np.sin(X1 / (9 + k * 0.05) + t * 2.2 + k * 0.7)
        xs = np.clip((X1 + wob).astype(int), 0, W - 1)
        img[y] = img[src, xs] * (0.55 - 0.15 * k / (H - HORIZON))
    # the sun's shimmering path on the water
    for y in range(HORIZON, H):
        k = (y - HORIZON) / (H - HORIZON)
        width = 8 + 60 * k
        streak = 0.5 + 0.5 * np.sin(y * 2.3 + t * 4 + 1.5 * np.sin(X1 * 0.15 + t * 1.7 + y))
        band = np.clip(1 - np.abs(X1 - sx) / width, 0, 1) * (streak > 0.55)
        strength = (1 - p * 0.7) * (0.9 - 0.5 * k)
        img[y] += band[:, None] * np.array([210, 140, 60]) * strength
    img[HORIZON:HORIZON + 1] = img[HORIZON - 1] * 0.7

    # birds: small flapping Vs crossing the sky
    for bx, by, sp, ph in BIRDS:
        x = bx + t * 38 * sp
        y = by + 4 * math.sin(t * 1.3 + ph)
        flap = math.sin(t * 9 * sp + ph) * 3
        for s in (-1, 1):
            for u in np.linspace(0, 6, 14):
                xx, yy = int(x + s * u), int(y - flap * (u / 6) + abs(u) * 0.25)
                if 0 <= xx < W and 0 <= yy < HORIZON:
                    img[yy, xx] = img[yy, xx] * 0.2 + np.array([20, 14, 28]) * 0.8

    # a jetty and reeds in the foreground, swaying a little
    img[300:306, 440:640] = np.array([26, 18, 30])
    for px in range(452, 640, 46):
        img[300:H, px:px + 5] = np.array([22, 15, 26])
    for x, h, ph in REEDS:
        sway = 4 * math.sin(t * 1.4 + ph)
        for v in range(int(h)):
            f = v / h
            xx = int(x + sway * f * f)
            yy = H - 1 - v
            if 0 <= xx < W:
                img[yy, xx] = np.array([18, 12, 22])
                if xx + 1 < W and f < 0.6:
                    img[yy, xx + 1] = np.array([18, 12, 22])

    # a light vignette
    vig = 1 - 0.25 * (((XX - W / 2) / (W / 2)) ** 2 + ((YY - H / 2) / (H / 1.2)) ** 2)
    img *= vig[..., None]
    return np.clip(img, 0, 255).astype(np.uint8)


def encode(outdir, seconds):
    n = int(seconds * FPS)
    raw = os.path.join(outdir, 'lake.rgb')
    with open(raw, 'wb') as f:
        for i in range(n):
            f.write(frame(i, n).tobytes())
            if i % 50 == 0:
                print('frame', i, '/', n, flush=True)
    vin = ['-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (W, H), '-r', str(FPS), '-i', raw]
    # quiet evening sound: soft brown noise (wind and water) and a low chord
    ain = ['-f', 'lavfi', '-i',
           'anoisesrc=color=brown:amplitude=0.18:sample_rate=48000:duration=%d,lowpass=f=900,volume=0.5[n];'
           'sine=frequency=174.6:sample_rate=48000:duration=%d,volume=0.05[a];'
           'sine=frequency=261.6:sample_rate=48000:duration=%d,volume=0.035[b];'
           '[n][a][b]amix=inputs=3:normalize=0,afade=t=in:d=1,afade=t=out:st=%d:d=1.5' % (seconds, seconds, seconds, seconds - 2)]
    common = ['-y', '-hide_banner', '-loglevel', 'error'] + vin + ain + ['-map', '0:v', '-map', '1:a', '-shortest',
                                                                         '-pix_fmt', 'yuv420p']
    jobs = [
        ('DUSK_H264.MP4', ['-c:v', 'libx264', '-profile:v', 'main', '-preset', 'slow', '-crf', '21', '-c:a', 'aac',
                           '-b:a', '96k', '-ac', '2', '-movflags', '+faststart']),
        ('DUSK_HEVC.MP4', ['-c:v', 'libx265', '-preset', 'medium', '-crf', '24', '-tag:v', 'hvc1',
                           '-x265-params', 'log-level=error', '-c:a', 'aac', '-b:a', '96k', '-ac', '2']),
        ('DUSK_AV1.MKV', ['-c:v', 'libaom-av1', '-cpu-used', '6', '-crf', '32', '-b:v', '0', '-row-mt', '1',
                          '-c:a', 'libopus', '-b:a', '64k', '-ac', '2']),
    ]
    for name, args in jobs:
        subprocess.run(['ffmpeg'] + common + args + [os.path.join(outdir, name)], check=True)
        print('wrote', name, os.path.getsize(os.path.join(outdir, name)), 'bytes')
    os.remove(raw)


if __name__ == '__main__':
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    encode(out, int(sys.argv[2]) if len(sys.argv) > 2 else 15)
