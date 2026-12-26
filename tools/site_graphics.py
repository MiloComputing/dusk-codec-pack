#!/usr/bin/env python3
"""Draw the website graphics for Dusk Codec Pack and for the Milo Software
home page, in the style of the Darkside site (760 px page, masthead, nav
and box bars, 88x31 buttons).

  site_graphics.py <dusk-site-dir> <milo-site-dir>

Needs Pillow and the DejaVu fonts. Reuses the Dusk motif from make_icons.py.
"""
import math, os, random, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_icons  # noqa: E402

BOLD = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
BOOK = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
LIGHT = '/usr/share/fonts/truetype/dejavu/DejaVuSans-ExtraLight.ttf'
HERE = os.path.dirname(os.path.abspath(__file__))
# Silkscreen by Jason Kottke (SIL Open Font License), as on Darkside's buttons
SILK = os.path.join(HERE, 'silkscreen-latin-400-normal.woff')
SILK_BOLD = os.path.join(HERE, 'silkscreen-latin-700-normal.woff')


def font(path, size):
    return ImageFont.truetype(path, size)


def lerp(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(int(round(x + (y - x) * t)) for x, y in zip(a, b))


def ramp(stops, t):
    for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
        if t <= t1:
            return lerp(c0, c1, (t - t0) / (t1 - t0) if t1 > t0 else 0)
    return stops[-1][1]


# Dusk palette: night violet sky over an amber horizon
SKY = [(0.0, (22, 16, 48)), (0.45, (52, 30, 92)), (0.72, (128, 52, 112)), (0.88, (226, 120, 70)),
       (1.0, (250, 170, 80))]
GROUND = (22, 15, 40)
SUN = (255, 208, 102)


def stars(im, n, seed, area=None, bright=(200, 200, 230)):
    rnd = random.Random(seed)
    d = ImageDraw.Draw(im)
    w, h = im.size
    x0, y0, x1, y1 = area or (0, 0, w, h)
    for _ in range(n):
        x, y = rnd.randrange(x0, x1), rnd.randrange(y0, y1)
        a = rnd.random()
        c = tuple(int(v * (0.35 + 0.65 * a)) for v in bright)
        d.point((x, y), fill=c)


def sunset_panel(w, h, horizon, sun_x, sun_r, seed=1, glow=True):
    """Sky gradient, stars high up, a sun half set at the horizon, dark ground."""
    im = Image.new('RGB', (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        d.line([(0, y), (w, y)], fill=ramp(SKY, y / max(1, horizon)))
    stars(im, w * h // 260, seed, (0, 0, w, int(horizon * 0.55)))
    if glow:
        g = Image.new('L', (w, h), 0)
        ImageDraw.Draw(g).ellipse((sun_x - sun_r * 2.4, horizon - sun_r * 1.6, sun_x + sun_r * 2.4,
                                   horizon + sun_r * 1.6), fill=110)
        g = g.filter(ImageFilter.GaussianBlur(sun_r * 0.6))
        im.paste((255, 150, 80), (0, 0), g)
    d = ImageDraw.Draw(im)
    d.ellipse((sun_x - sun_r, horizon - sun_r, sun_x + sun_r, horizon + sun_r), fill=SUN)
    d.rectangle((0, horizon, w, h), fill=GROUND)
    for i, k in enumerate((0.9, 0.55, 0.3)):
        y = horizon + 3 + i * max(2, (h - horizon) // 5)
        if y < h - 1:
            half = sun_r * k
            d.rectangle((sun_x - half, y, sun_x + half, y + 1), fill=(238, 140, 66))
    return im


def logo(size):
    im = make_icons.base(size)
    return im.resize((size, size), Image.LANCZOS)


def text_shadow(d, xy, s, f, fill, shadow=(10, 6, 24)):
    x, y = xy
    d.text((x + 1, y + 1), s, font=f, fill=shadow)
    d.text((x, y), s, font=f, fill=fill)


def masthead(title, tagline, out, seed=3, left_logo=None):
    im = sunset_panel(760, 100, 84, 650, 48, seed)
    d = ImageDraw.Draw(im)
    x = 18
    if left_logo is not None:
        im.paste(left_logo, (14, 18), left_logo)
        x = 14 + left_logo.size[0] + 12
    text_shadow(d, (x, 12), title, font(BOLD, 36), (255, 255, 255))
    text_shadow(d, (x + 2, 60), tagline, font(BOOK, 13), (226, 214, 240))
    im.save(out)


def bar(out, h, top, bottom, line=None):
    im = Image.new('RGB', (1, h))
    for y in range(h):
        im.putpixel((0, y), lerp(top, bottom, y / max(1, h - 1)))
    if line:
        im.putpixel((0, 0), line)
    im.save(out)


def bg_tile(out, base, seed):
    im = Image.new('RGB', (160, 160), base)
    stars(im, 40, seed, bright=(170, 160, 210))
    im.save(out)


def big_button(w, h, line1, line2, out, seed=5):
    """168x50 sidebar button: sunset strip with two lines of text."""
    im = sunset_panel(w, h, h - 10, 24, 14, seed, glow=False)
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, w - 1, h - 1), outline=(10, 6, 24))
    d.rectangle((1, 1, w - 2, h - 2), outline=(120, 90, 160))
    size = 15
    while d.textlength(line1, font=font(BOLD, size)) > w - 52 and size > 9:
        size -= 1
    text_shadow(d, (46, 8), line1, font(BOLD, size), (255, 255, 255))
    text_shadow(d, (47, 29), line2, font(BOOK, 9), (232, 220, 245))
    im.save(out)


# ---- 88x31 buttons -------------------------------------------------------

def px_text(d, xy, s, size, fill, spacing=1, bold=True, right=None, pixel=True, shadow=None):
    """Small unsmoothed capitals, letter-spaced, like 1990s web buttons, in
    Silkscreen at its 8 px grid (size 10 and up: the bold cut). With right,
    shrink spacing until the text ends before it."""
    x, y = xy
    while True:
        if pixel:
            f = font(SILK_BOLD if size >= 10 else SILK, 8)
        else:
            f = font(BOLD if bold else BOOK, size)
        width = sum(d.textlength(ch, font=f) + spacing for ch in s) - spacing
        if right is None or x + width <= right or (spacing <= 0 and size <= 6):
            break
        if spacing > 0:
            spacing -= 1
        else:
            size -= 1
    for ch in s:
        if shadow:
            d.text((x + 1, y + 1), ch, font=f, fill=shadow)
        d.text((x, y), ch, font=f, fill=fill)
        x += d.textlength(ch, font=f) + spacing
    return x


def button(kind, out):
    w, h = 88, 31
    if kind == 'light':
        im = Image.new('RGB', (w, h), (232, 224, 240))
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        sun = logo(25)
        im.paste(sun, (3, 3), sun)
        px_text(d, (32, 4), 'Dusk', 13, (44, 24, 84), 0, pixel=False)
        px_text(d, (29, 19), 'CODEC PACK', 7, (110, 60, 40), 1, right=86)
    else:
        im = sunset_panel(w, h, 25, 15, 9, 7, glow=False)
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        if kind == 'main':
            px_text(d, (30, 4), 'DUSK', 10, (255, 255, 255), 2)
            px_text(d, (27, 17), 'CODEC PACK', 7, (255, 244, 225), 1, right=85, shadow=(40, 16, 30))
        elif kind == 'win9x':
            px_text(d, (30, 3), 'DUSK', 10, (255, 255, 255), 2)
            d.rectangle((0, 18, w, h), fill=(232, 224, 240))
            px_text(d, (6, 20), 'FOR WIN 98/ME', 7, (44, 24, 84), 1, right=84)
        elif kind == 'plays':
            px_text(d, (30, 3), 'plays with', 8, (230, 220, 250), 0, bold=False, pixel=False)
            px_text(d, (30, 14), 'Dusk', 12, (255, 255, 255), 0, pixel=False)
    d.rectangle((0, 0, w - 1, h - 1), outline=(10, 6, 24))
    d.rectangle((1, 1, w - 2, h - 2), outline=(150, 120, 190) if kind != 'light' else (150, 140, 175))
    im.save(out)


def button_anim(out):
    """The sun sets and the stars come out, then the name appears."""
    frames = []
    for i in range(10):
        horizon = 25
        sun_y = 12 + i * 2.2
        im = Image.new('RGB', (88, 31))
        d = ImageDraw.Draw(im)
        t = i / 9
        for y in range(31):
            d.line([(0, y), (88, y)], fill=lerp(ramp(SKY, 0.55 + y / 31 * 0.45), ramp(SKY, y / 31 * 0.7), t))
        d.ellipse((15 - 9, sun_y - 9, 15 + 9, sun_y + 9), fill=SUN)
        d.rectangle((0, horizon, 88, 31), fill=GROUND)
        if i > 4:
            stars(im, (i - 4) * 6, 11, (30, 0, 88, 20))
        d = ImageDraw.Draw(im)
        d.fontmode = '1'
        if i >= 6:
            px_text(d, (32, 5), 'DUSK', 10, (255, 255, 255), 2)
            px_text(d, (27, 18), 'CODEC PACK', 7, (255, 244, 225), 1, right=85, shadow=(40, 16, 30))
        d.rectangle((0, 0, 87, 30), outline=(10, 6, 24))
        d.rectangle((1, 1, 86, 29), outline=(150, 120, 190))
        frames.append(im.convert('P', palette=Image.ADAPTIVE, colors=64))
    durations = [180] * 9 + [2400]
    frames[0].save(out, save_all=True, append_images=frames[1:], duration=durations, loop=0)


def mini_button(out, left, right, lc=(44, 24, 84), rc=(250, 190, 110)):
    im = Image.new('RGB', (80, 15), lc)
    d = ImageDraw.Draw(im)
    d.fontmode = '1'
    d.rectangle((40, 0, 80, 15), fill=rc)
    px_text(d, (5, 3), left, 7, (255, 255, 255), 1, right=38)
    px_text(d, (42, 3), right, 7, (40, 20, 30), 1, right=78)
    d.rectangle((0, 0, 79, 14), outline=(10, 6, 24))
    im.save(out)


# ---- Milo Software ---------------------------------------------------------

MILO_SKY = [(0.0, (12, 16, 40)), (0.6, (34, 40, 86)), (1.0, (92, 70, 120))]


def milo_masthead(out):
    """Night on the left (Darkside's moon), dusk on the right (Dusk's sun)."""
    w, h = 760, 100
    im = Image.new('RGB', (w, h))
    d = ImageDraw.Draw(im)
    for x in range(w):
        t = x / (w - 1)
        top = lerp((10, 14, 38), (40, 24, 80), t)
        bot = lerp((26, 34, 76), (226, 126, 72), t ** 1.6)
        for y in range(h):
            im.putpixel((x, y), lerp(top, bot, (y / (h - 1)) ** 1.5))
    stars(im, 260, 21, (0, 0, 420, 90), (210, 214, 240))
    d = ImageDraw.Draw(im)
    # moon (left) and setting sun (right), both small: the projects, not the company
    d.ellipse((560, 18, 600, 58), fill=(214, 218, 236))
    d.ellipse((570, 14, 610, 54), fill=lerp((10, 14, 38), (40, 24, 80), 0.77))
    d.ellipse((652, 62, 708, 118), fill=SUN)
    d.rectangle((0, 88, w, h), fill=(16, 14, 34))
    text_shadow(d, (20, 14), 'Milo Software', font(BOLD, 38), (255, 255, 255))
    text_shadow(d, (22, 62), 'free software for Windows 98 and Me', font(BOOK, 13), (214, 218, 240))
    im.save(out)


def milo_mark(size):
    """A small mark: a moon and a sun sharing one disc."""
    n = size * 8
    im = Image.new('RGBA', (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse((n * 0.06, n * 0.06, n * 0.94, n * 0.94), fill=(30, 34, 74, 255))
    d.pieslice((n * 0.06, n * 0.06, n * 0.94, n * 0.94), 90, 270, fill=(18, 20, 48, 255))
    d.ellipse((n * 0.18, n * 0.28, n * 0.48, n * 0.58), fill=(214, 218, 236, 255))
    d.ellipse((n * 0.24, n * 0.25, n * 0.54, n * 0.55), fill=(18, 20, 48, 255))
    d.pieslice((n * 0.52, n * 0.36, n * 0.86, n * 0.70), 180, 360, fill=SUN + (255,))
    d.rectangle((n * 0.5, n * 0.53, n * 0.9, n * 0.9), fill=(30, 34, 74, 255))
    mask = Image.new('L', (n, n), 0)
    ImageDraw.Draw(mask).ellipse((n * 0.06, n * 0.06, n * 0.94, n * 0.94), fill=255)
    im.putalpha(Image.composite(im.split()[3], Image.new('L', (n, n), 0), mask))
    ImageDraw.Draw(im).ellipse((n * 0.06, n * 0.06, n * 0.94, n * 0.94), outline=(8, 8, 20, 255),
                               width=max(8, n // 28))
    return im.resize((size, size), Image.LANCZOS)


def milo_button(out):
    im = Image.new('RGB', (88, 31), (24, 28, 62))
    d = ImageDraw.Draw(im)
    for x in range(88):
        d.line([(x, 0), (x, 31)], fill=lerp((14, 18, 44), (70, 40, 96), x / 87))
    m = milo_mark(25)
    im.paste(m, (3, 3), m)
    d.fontmode = '1'
    px_text(d, (31, 5), 'MILO', 10, (255, 255, 255), 2)
    px_text(d, (31, 18), 'SOFTWARE', 7, (200, 206, 240), 1)
    d.rectangle((0, 0, 87, 30), outline=(6, 6, 16))
    d.rectangle((1, 1, 86, 29), outline=(120, 120, 180))
    im.save(out)


def main():
    dusk, milo = sys.argv[1], sys.argv[2]
    for sub in ('images', 'buttons'):
        os.makedirs(os.path.join(dusk, sub), exist_ok=True)
        os.makedirs(os.path.join(milo, sub), exist_ok=True)
    img = lambda *p: os.path.join(dusk, 'images', *p)
    masthead('Dusk Codec Pack', 'modern video and audio for Windows 98 and Me', img('masthead.png'),
             left_logo=logo(64))
    bar(img('navbar.png'), 22, (104, 68, 150), (56, 34, 98), (150, 120, 196))
    bar(img('boxbar.png'), 18, (122, 70, 126), (70, 38, 92))
    bg_tile(img('bg.png'), (26, 18, 46), 13)
    big_button(168, 50, 'Dusk Codec Pack', 'in testing: see progress', img('download.png'))
    sunset_panel(220, 90, 70, 170, 34, 9).save(img('dlpanel.png'))
    for s in (16, 24, 32, 48, 64, 128):
        logo(s).save(img('sun%d.png' % s))
    btn = lambda n: os.path.join(dusk, 'buttons', n)
    button('main', btn('dusk-88x31.gif'))
    button('win9x', btn('dusk-win9x-88x31.gif'))
    button('plays', btn('dusk-plays-88x31.gif'))
    button('light', btn('dusk-light-88x31.gif'))
    button_anim(btn('dusk-anim-88x31.gif'))
    mini_button(btn('dusk-80x15.gif'), 'DUSK', 'CODECS')

    mimg = lambda *p: os.path.join(milo, 'images', *p)
    milo_masthead(mimg('masthead.png'))
    bar(mimg('navbar.png'), 22, (66, 76, 124), (32, 38, 78), (110, 120, 170))
    bar(mimg('boxbar.png'), 18, (70, 80, 130), (36, 42, 84))
    bg_tile(mimg('bg.png'), (16, 18, 40), 17)
    for s in (16, 32, 48, 64):
        milo_mark(s).save(mimg('milo%d.png' % s))
    logo(48).save(mimg('dusk48.png'))
    milo_button(os.path.join(milo, 'buttons', 'milo-88x31.gif'))
    print('done')


# ---- Dusk's own identity (v2): plum, amber and cream; lowercase wordmark ----

PLUM = (36, 22, 50)
PLUM2 = (58, 36, 80)
CREAM = (251, 244, 234)
AMBER = (240, 160, 64)


def dusk_wordmark(out, bg=PLUM):
    im = Image.new('RGB', (330, 56), bg)
    d = ImageDraw.Draw(im)
    sun = logo(44)
    im.paste(sun, (4, 6), sun)
    d.text((58, 2), 'dusk', font=font(BOLD, 38), fill=CREAM)
    w = d.textlength('dusk', font=font(BOLD, 38))
    d.text((58 + w + 8, 24), 'codec pack', font=font(BOOK, 16), fill=AMBER)
    im.save(out)


def dusk_hero(out, shot):
    """Home page band: the sunset, the formats, and Dusk Player at work."""
    w, h = 760, 190
    im = sunset_panel(w, h, 150, 400, 52, 31)
    d = ImageDraw.Draw(im)
    text_shadow(d, (24, 22), 'Modern video and audio', font(BOLD, 24), CREAM)
    text_shadow(d, (24, 52), 'for Windows 98 and Me', font(BOLD, 24), CREAM)
    text_shadow(d, (26, 92), 'AV1  HEVC  VP9  H.264  Opus  AAC  FLAC', font(BOLD, 12), (255, 214, 150))
    text_shadow(d, (26, 112), 'in Matroska, WebM and MP4, for any DirectShow player', font(BOOK, 11), (236, 222, 240))
    if shot and os.path.exists(shot):
        s = Image.open(shot).convert('RGB')
        s.thumbnail((300, 160))
        x, y = w - s.size[0] - 22, (h - s.size[1]) // 2 - 4
        d.rectangle((x - 3, y - 3, x + s.size[0] + 2, y + s.size[1] + 2), fill=(12, 6, 20))
        im.paste(s, (x, y))
    im.save(out)


def dusk_action(out, line1, line2):
    """The amber button in the right-hand rail."""
    w, h = 180, 46
    im = Image.new('RGB', (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        d.line([(0, y), (w, y)], fill=lerp((252, 190, 96), (226, 120, 52), y / (h - 1)))
    d.rectangle((0, 0, w - 1, h - 1), outline=(140, 64, 24))
    d.line([(1, 1), (w - 2, 1)], fill=(255, 226, 170))
    sun = logo(30)
    im.paste(sun, (8, 8), sun)
    d.text((46, 6), line1, font=font(BOLD, 14), fill=PLUM)
    d.text((46, 26), line2, font=font(BOOK, 10), fill=(70, 30, 40))
    im.save(out)


# ---- Milo Software's own identity: slate and teal, a plain "m" mark ----

TEAL = (36, 122, 132)
SLATE = (47, 62, 70)


def milo_m(size, bg=TEAL, fg=(255, 255, 255)):
    """A rounded teal square with a lowercase m drawn from two arches."""
    n = size * 8
    im = Image.new('RGBA', (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    r = n * 0.2
    d.rounded_rectangle((n * 0.04, n * 0.04, n * 0.96, n * 0.96), radius=r, fill=bg + (255,))
    t = n * 0.11  # stroke
    x0, x1, top, bot = n * 0.22, n * 0.78, n * 0.30, n * 0.74
    mid = (x0 + x1) / 2
    for a, b in ((x0, mid), (mid, x1)):
        d.arc((a, top, b + (0 if b == x1 else 0), top + (b - a)), 180, 360, fill=fg + (255,), width=int(t))
    d.rectangle((x0, top + (mid - x0) / 2, x0 + t, bot), fill=fg + (255,))
    d.rectangle((mid - t / 2, top + (mid - x0) / 2, mid + t / 2, bot), fill=fg + (255,))
    d.rectangle((x1 - t, top + (mid - x0) / 2, x1, bot), fill=fg + (255,))
    return im.resize((size, size), Image.LANCZOS)


def milo_logo(out):
    im = Image.new('RGB', (300, 56), (255, 255, 255))
    d = ImageDraw.Draw(im)
    m = milo_m(44)
    im.paste(m, (4, 6), m)
    d.text((58, 4), 'milo', font=font(BOLD, 34), fill=SLATE)
    w = d.textlength('milo', font=font(BOLD, 34))
    d.text((58 + w + 8, 20), 'software', font=font(BOOK, 18), fill=TEAL)
    im.save(out)


def milo_button2(out):
    im = Image.new('RGB', (88, 31), (255, 255, 255))
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, 87, 30), fill=(238, 242, 243))
    m = milo_m(23)
    im.paste(m, (4, 4), m)
    d.fontmode = '1'
    px_text(d, (32, 5), 'MILO', 10, SLATE, 2)
    px_text(d, (32, 18), 'SOFTWARE', 7, TEAL, 1, right=85)
    d.rectangle((0, 0, 87, 30), outline=(120, 134, 140))
    im.save(out)


def main_v2(dusk, milo, shot):
    for sub in ('images', 'buttons'):
        os.makedirs(os.path.join(dusk, sub), exist_ok=True)
        os.makedirs(os.path.join(milo, sub), exist_ok=True)
    img = lambda *p: os.path.join(dusk, 'images', *p)
    dusk_wordmark(img('wordmark.png'))
    dusk_hero(img('hero.png'), shot)
    dusk_action(img('status.png'), 'In testing', 'release: late January 2027')
    for s in (16, 24, 32, 48, 64, 128):
        logo(s).save(img('sun%d.png' % s))
    btn = lambda n: os.path.join(dusk, 'buttons', n)
    button('main', btn('dusk-88x31.gif'))
    button('win9x', btn('dusk-win9x-88x31.gif'))
    button('plays', btn('dusk-plays-88x31.gif'))
    button('light', btn('dusk-light-88x31.gif'))
    button_anim(btn('dusk-anim-88x31.gif'))
    mini_button(btn('dusk-80x15.gif'), 'DUSK', 'CODECS')
    mimg = lambda *p: os.path.join(milo, 'images', *p)
    milo_logo(mimg('logo.png'))
    for s in (16, 32, 48, 64):
        milo_m(s).save(mimg('milo%d.png' % s))
    milo_button2(os.path.join(milo, 'buttons', 'milo-88x31.gif'))
    print('done (v2)')


if __name__ == '__main__':
    if len(sys.argv) > 3:
        main_v2(sys.argv[1], sys.argv[2], sys.argv[3])
    else:
        main()
