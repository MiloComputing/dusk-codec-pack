#!/usr/bin/env python3
"""Draw Dusk Codec Pack's own icons and write them as Windows 9x .ico files.

  make_icons.py <outdir>

Every icon is the Dusk motif (a sun setting into a dark horizon under a
violet-to-amber sky) with a small badge for the program:
  dusk.ico           the pack (installer, uninstaller)
  dplayer.ico        Dusk Player   (play triangle)
  duskinfo.ico       Dusk Info     ("i" disc)
  dusktwk.ico        Dusk Tweak    (slider knobs)
  dusk-splitter.ico  Dusk Splitter (white corner, LAV's colour code)
  dusk-video.ico     Dusk Video    (red corner)
  dusk-audio.ico     Dusk Audio    (blue corner)

Windows 95/98/Me can't read PNG-compressed or alpha icons, so each file
holds classic BMP images with an AND mask: 32x32 and 16x16, each in 256
colours and in the 16 VGA colours. Needs Pillow.
"""
import os, struct, sys
from PIL import Image, ImageDraw

SS = 8  # supersampling for smooth edges


def lerp(a, b, t):
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))


def base(size):
    """The Dusk motif, RGBA, at size*SS."""
    n = size * SS
    im = Image.new('RGBA', (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    pad = n * 0.06
    box = (pad, pad, n - pad, n - pad)
    # sky: a disc filled with a vertical gradient
    sky = Image.new('RGBA', (n, n))
    top, mid, low = (44, 30, 102), (150, 60, 140), (250, 150, 60)
    for y in range(n):
        t = y / (n - 1)
        c = lerp(top, mid, t / 0.55) if t < 0.55 else lerp(mid, low, (t - 0.55) / 0.45)
        ImageDraw.Draw(sky).line([(0, y), (n, y)], fill=c + (255,))
    mask = Image.new('L', (n, n), 0)
    ImageDraw.Draw(mask).ellipse(box, fill=255)
    im.paste(sky, (0, 0), mask)
    # sun, half set
    horizon = n * 0.64
    r = n * 0.22
    cx = n * 0.5
    sun = Image.new('L', (n, n), 0)
    ImageDraw.Draw(sun).ellipse((cx - r, horizon - r, cx + r, horizon + r), fill=255)
    sunmask = Image.composite(sun, Image.new('L', (n, n), 0), mask)
    im.paste((255, 214, 90, 255), (0, 0), sunmask)
    # dark ground below the horizon, inside the disc
    ground = Image.new('L', (n, n), 0)
    ImageDraw.Draw(ground).rectangle((0, horizon, n, n), fill=255)
    gmask = Image.composite(ground, Image.new('L', (n, n), 0), mask)
    im.paste((28, 20, 60, 255), (0, 0), gmask)
    # sun's reflection: two short bars on the ground
    for i, w in enumerate((0.30, 0.18)):
        y = horizon + n * (0.07 + 0.08 * i)
        d.rectangle((cx - n * w / 2, y, cx + n * w / 2, y + n * 0.035), fill=(240, 150, 70, 255))
    # rim
    d.ellipse(box, outline=(20, 14, 40, 255), width=max(SS, int(n * 0.035)))
    return im


def badge(im, kind):
    n = im.size[0]
    d = ImageDraw.Draw(im)
    lw = max(SS, int(n * 0.04))
    if kind == 'player':
        x0, y0, s = n * 0.50, n * 0.50, n * 0.48
        pts = [(x0, y0), (x0, y0 + s), (x0 + s * 0.9, y0 + s / 2)]
        d.polygon(pts, fill=(250, 250, 250, 255), outline=(20, 14, 40, 255))
        d.line(pts + [pts[0]], fill=(20, 14, 40, 255), width=lw)
    elif kind == 'info':
        r = n * 0.25
        cx, cy = n * 0.73, n * 0.73
        d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(40, 90, 210, 255), outline=(10, 20, 60, 255), width=lw)
        d.rectangle((cx - r * 0.18, cy - r * 0.15, cx + r * 0.18, cy + r * 0.62), fill=(255, 255, 255, 255))
        d.ellipse((cx - r * 0.2, cy - r * 0.62, cx + r * 0.2, cy - r * 0.26), fill=(255, 255, 255, 255))
    elif kind == 'tweak':
        x0, y0, w, h = n * 0.46, n * 0.50, n * 0.52, n * 0.46
        d.rectangle((x0, y0, x0 + w, y0 + h), fill=(212, 208, 200, 255), outline=(20, 14, 40, 255), width=lw)
        for i, k in enumerate((0.3, 0.7)):
            y = y0 + h * (0.3 + 0.42 * i)
            d.line((x0 + w * 0.12, y, x0 + w * 0.88, y), fill=(60, 60, 60, 255), width=lw)
            kx = x0 + w * k
            d.rectangle((kx - w * 0.09, y - h * 0.16, kx + w * 0.09, y + h * 0.16), fill=(40, 90, 210, 255),
                        outline=(10, 20, 60, 255), width=max(1, lw // 2))
    elif kind in ('splitter', 'video', 'audio'):
        col = {'splitter': (250, 250, 250), 'video': (220, 40, 40), 'audio': (40, 90, 220)}[kind]
        s = n * 0.40
        d.rectangle((n - s, n - s, n - n * 0.02, n - n * 0.02), fill=col + (255,), outline=(20, 14, 40, 255),
                    width=lw)
    return im


VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128),
       (192, 192, 192), (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255),
       (0, 255, 255), (255, 255, 255)]


def ico_entry(rgba, bpp):
    size = rgba.size[0]
    alpha = rgba.split()[3]
    rgb = Image.new('RGB', rgba.size, (0, 0, 0))
    rgb.paste(rgba, (0, 0), alpha)
    if bpp == 8:
        # Index 0 must be black: transparent pixels are drawn as
        # (screen AND mask) XOR colour, so their colour has to be 0 or they
        # invert the background (the black/blue boxes seen in run 16).
        q = rgb.quantize(colors=255, method=Image.MEDIANCUT, dither=Image.NONE)
        pal = q.getpalette()[:255 * 3]
        pal += [0] * (255 * 3 - len(pal))
        colors = [(0, 0, 0)] + [tuple(pal[i * 3:i * 3 + 3]) for i in range(255)]
        qi = q.load()
        pal_img = Image.new('P', rgb.size)
        pi = pal_img.load()
        for y in range(rgb.size[1]):
            for x in range(rgb.size[0]):
                pi[x, y] = qi[x, y] + 1
    else:
        p = Image.new('P', (1, 1))
        p.putpalette(sum(VGA, ()) + (0,) * (256 * 3 - 48))
        pal_img = rgb.quantize(palette=p, dither=Image.NONE)
        colors = VGA
    idx = pal_img.load()
    a = alpha.load()
    assert colors[0] == (0, 0, 0)
    # XOR (colour) rows, bottom-up, padded to 4 bytes
    xor = b''
    for y in range(size - 1, -1, -1):
        if bpp == 8:
            row = bytes(idx[x, y] if a[x, y] >= 128 else 0 for x in range(size))
        else:
            row = b''
            for x in range(0, size, 2):
                hi = idx[x, y] if a[x, y] >= 128 else 0
                lo = idx[x + 1, y] if a[x + 1, y] >= 128 else 0
                row += bytes([(hi << 4) | lo])
        row += b'\0' * ((4 - len(row) % 4) % 4)
        xor += row
    # AND mask: 1 = transparent
    andm = b''
    for y in range(size - 1, -1, -1):
        bits = 0
        row = b''
        for x in range(size):
            bits = (bits << 1) | (1 if a[x, y] < 128 else 0)
            if x % 8 == 7:
                row += bytes([bits])
                bits = 0
        row += b'\0' * ((4 - len(row) % 4) % 4)
        andm += row
    ncol = 256 if bpp == 8 else 16
    pal_bytes = b''.join(struct.pack('<BBBB', c[2], c[1], c[0], 0) for c in colors[:ncol])
    hdr = struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, bpp, 0, len(xor) + len(andm), 0, 0, ncol, 0)
    return hdr + pal_bytes + xor + andm, ncol


def write_ico(path, images):
    """images: list of (rgba, bpp)"""
    entries = [ico_entry(im, bpp) + (im.size[0], bpp) for im, bpp in images]
    out = struct.pack('<HHH', 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    body = b''
    for data, ncol, size, bpp in entries:
        out += struct.pack('<BBBBHHII', size, size, 0 if ncol == 256 else ncol, 0, 1, bpp, len(data), offset)
        offset += len(data)
        body += data
    with open(path, 'wb') as f:
        f.write(out + body)


def render(kind, size):
    im = base(size)
    if kind:
        im = badge(im, kind)
    return im.resize((size, size), Image.LANCZOS)


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, kind in (('dusk', None), ('dplayer', 'player'), ('duskinfo', 'info'), ('dusktwk', 'tweak'),
                       ('dusk-splitter', 'splitter'), ('dusk-video', 'video'), ('dusk-audio', 'audio')):
        imgs = []
        for size in (32, 16):
            im = render(kind, size)
            imgs += [(im, 8), (im, 4)]
        write_ico(os.path.join(out, name + '.ico'), imgs)
        render(kind, 32).save(os.path.join(out, name + '.preview.png'))
        print('wrote', name + '.ico')
    # Dusk Player's idle picture (shown on black when no video is open, as
    # MPC-HC shows its logo): the motif at 96 px, as a 24-bit BMP on black
    logo = base(96).resize((96, 96), Image.LANCZOS)
    bg = Image.new('RGB', (96, 96), (0, 0, 0))
    bg.paste(logo, (0, 0), logo)
    bg.save(os.path.join(out, 'logo96.bmp'))
    print('wrote logo96.bmp')


if __name__ == '__main__':
    main()
