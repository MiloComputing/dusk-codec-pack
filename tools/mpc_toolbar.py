#!/usr/bin/env python3
"""Make Dusk Player's toolbar bitmaps from MPC-HC's buttons16.svg (GPL v3).

  mpc_toolbar.py <mpc-hc>/src/mpc-hc/res/buttons16.svg player/

The SVG holds 4 rows of 26 16x16 buttons (light enabled, light disabled,
dark enabled, dark disabled; see MPC-HC's PlayerToolBar.cpp). Windows 9x
image lists have no alpha, so rows 1 and 2 are written as 24-bit BMPs on a
magenta mask colour, with soft edges blended onto the 3D face grey.
Needs rsvg-convert and Pillow.
"""
import subprocess, sys, os, tempfile
from PIL import Image

N, S = 26, 16
MASK = (255, 0, 255)
FACE = (192, 192, 192)

def main():
    svg, out = sys.argv[1], sys.argv[2]
    with tempfile.TemporaryDirectory() as d:
        png = os.path.join(d, 'b.png')
        subprocess.run(['rsvg-convert', '-w', str(N * S), '-h', str(4 * S), svg, '-o', png], check=True)
        im = Image.open(png).convert('RGBA')
    for row, name in ((0, 'toolbar.bmp'), (1, 'toolbar_dis.bmp')):
        strip = Image.new('RGB', (N * S, S), MASK)
        src = im.crop((0, row * S, N * S, (row + 1) * S))
        px, dst = src.load(), strip.load()
        for y in range(S):
            for x in range(N * S):
                r, g, b, a = px[x, y]
                if a >= 96:
                    k = a / 255.0
                    c = tuple(int(round(v * k + f * (1 - k))) for v, f in zip((r, g, b), FACE))
                    if c == MASK:
                        c = (254, 0, 254)
                    dst[x, y] = c
        strip.save(os.path.join(out, name))
        print('wrote', name)

if __name__ == '__main__':
    main()
