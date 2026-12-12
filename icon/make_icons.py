"""crate's icon, drafts: a play button and a waveform -- the player's
overview -- in the suite's look (precession's icon: a cream tile, brand
orange and black, drawn on a pixel grid and blown up with no smoothing, so
it reads as pixels).

    ../../../.venv/bin/python make_icons.py          # drafts/r2/*.png, sheet_r2.png (--r1: round 1 too)
    ../../../.venv/bin/python make_icons.py --final  # crate.ico, crate.icns: CHOSEN, e centred

Round 1 (2026-12-12, the user: "a little play button with a model
waveform/ timeline ... in the style of the programme colours"): eight
looks. The waveform is a made one, house-shaped: a kick every fourth bar.

sheet_r1.png shows each at 512, 128, 32 and 16 -- the sizes a Dock, a
taskbar and a title bar show. Once one is chosen, --final will write
crate.ico (and crate.icns), tracked, as precession's.
"""
import math
import pathlib
import random

import numpy as np
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent

ORANGE = (245, 128, 32)   # brand orange, #f58020
BLACK = (14, 14, 14)
CREAM = (238, 232, 220)
DARK = (13, 13, 13)       # the Elektron theme's panel
LIGHT = (232, 232, 232)   # its text
BLUE = (34, 129, 245)     # the brand blue, #2281f5 (the Trekk theme's accent2)


def wave(n, seed=3):
    """n bar heights in 0..1: a kick on every fourth, the rest moving."""
    rnd = random.Random(seed)
    out = []
    for i in range(n):
        a = 0.42 + 0.16 * math.sin(i * 1.7) + 0.12 * math.sin(i * 0.37 + 1.0) + rnd.uniform(-0.08, 0.08)
        if i % 4 == 0:
            a += 0.38
        out.append(min(1.0, max(0.14, a)))
    return out


def in_tri(x, y, cx, cy, h):
    """a play triangle, pointing right, its centroid at cx, cy, h tall"""
    w = h * math.sqrt(3) / 2
    x0, x1 = cx - w / 3, cx + 2 * w / 3
    if x < x0 or x > x1:
        return False
    half = (h / 2) * (x1 - x) / w   # the half-height there
    return abs(y - cy) <= half


def render(d):
    n = d['grid']
    img = np.zeros((n, n, 4), dtype=np.uint8)
    ground = d['ground']
    corner = d.get('corner', 0.2)
    # pixel centres in tile units, 0..1
    def u(i):
        return (i + 0.5) / n

    def put(x, y, c):
        img[y, x, :3] = c
        img[y, x, 3] = 255

    for y in range(n):
        for x in range(n):
            px, py = u(x), u(y)
            # the tile: a rounded square
            r = corner
            dx = max(r - px, 0, px - (1 - r))
            dy = max(r - py, 0, py - (1 - r))
            if dx * dx + dy * dy <= r * r:
                put(x, y, ground)

    def each(fn):
        for y in range(n):
            for x in range(n):
                if img[y, x, 3] and fn(u(x), u(y)):
                    yield x, y

    for op in d['ops']:
        kind = op[0]
        if kind == 'tri':
            _, cx, cy, h, c = op
            for x, y in list(each(lambda px, py: in_tri(px, py, cx, cy, h))):
                put(x, y, c)
        elif kind == 'disc':
            _, cx, cy, r, c = op
            for x, y in list(each(lambda px, py: (px - cx) ** 2 + (py - cy) ** 2 <= r * r)):
                put(x, y, c)
        elif kind == 'rect':
            _, x0, y0, x1, y1, c = op
            for x, y in list(each(lambda px, py: x0 <= px <= x1 and y0 <= py <= y1)):
                put(x, y, c)
        elif kind == 'bars':
            # n bars from x0 to x1 about ymid, each at most `tall`; `env(f)`
            # shapes the heights along the row (f 0..1); `inside(px, py)`
            # keeps a bar only where it is true; bars left of `played` in
            # `pc` (a playhead), the rest in `c`
            o = op[1]
            heights = wave(o['n'], o.get('seed', 3))
            step = (o['x1'] - o['x0']) / o['n']
            bw = step * (1 - o.get('gap', 0.35))
            env = o.get('env', lambda f: 1.0)
            for k, a in enumerate(heights):
                bx0 = o['x0'] + k * step
                bx1 = bx0 + bw
                f = (k + 0.5) / o['n']
                half = o['tall'] / 2 * a * env(f)
                c = o.get('pc', o['c']) if f < o.get('played', -1) else o['c']
                inside = o.get('inside', lambda px, py: True)
                for x, y in list(each(lambda px, py: bx0 <= px <= bx1 and abs(py - o['ymid']) <= half
                                      and inside(px, py))):
                    put(x, y, c)
        elif kind == 'dotbars':
            # each bar a column of round dots, as precession's notes
            o = op[1]
            heights = wave(o['n'], o.get('seed', 3))
            step = (o['x1'] - o['x0']) / o['n']
            rad = step * 0.42
            for k, a in enumerate(heights):
                cx = o['x0'] + (k + 0.5) * step
                f = (k + 0.5) / o['n']
                c = o.get('pc', o['c']) if f < o.get('played', -1) else o['c']
                rows = max(1, round(a * o['rows']))
                for j in range(rows):
                    for sgn in ((1,) if j == 0 else (1, -1)):
                        cy = o['ymid'] + sgn * j * step
                        for x, y in list(each(lambda px, py: (px - cx) ** 2 + (py - cy) ** 2 <= rad * rad)):
                            put(x, y, c)
    return Image.fromarray(img, 'RGBA')


# the play triangle's own shape, as an envelope: tall at the left, to a
# point at the right
def as_triangle(f):
    return max(0.0, 1.0 - f)


def tri_mask(cx, cy, h):
    return lambda px, py: in_tri(px, py, cx, cy, h)


ROUND1 = {
    # the play button over the overview: orange above, the waveform black
    # along the foot
    'a_play_over_wave': dict(grid=64, ground=CREAM, ops=[
        ('tri', 0.52, 0.38, 0.42, ORANGE),
        ('bars', dict(n=16, x0=0.12, x1=0.88, ymid=0.78, tall=0.24, c=BLACK)),
    ]),
    # the waveform IS the play button: its heights fall from left to point,
    # a kick every fourth bar ragging the edge
    'b_wave_is_play': dict(grid=64, ground=CREAM, ops=[
        ('bars', dict(n=11, x0=0.2, x1=0.86, ymid=0.5, tall=0.86, c=ORANGE, gap=0.3,
                      env=lambda f: 0.25 + 0.75 * as_triangle(f))),
    ]),
    # the overview with a playhead: played orange, to come black, a play
    # triangle above
    'c_overview_playhead': dict(grid=64, ground=CREAM, ops=[
        ('tri', 0.3, 0.3, 0.3, ORANGE),
        ('bars', dict(n=16, x0=0.1, x1=0.9, ymid=0.66, tall=0.4, c=BLACK, pc=ORANGE, played=0.45)),
        ('rect', 0.455, 0.42, 0.49, 0.9, BLACK),
    ]),
    # precession's family: the waveform in round dots, columns like a meter
    'd_dot_wave': dict(grid=96, ground=CREAM, ops=[
        ('tri', 0.5, 0.33, 0.36, ORANGE),
        ('dotbars', dict(n=9, x0=0.1, x1=0.9, ymid=0.74, rows=2, c=BLACK)),
    ]),
    # an orange disc, the triangle cut out of it; the waveform under
    'e_disc_play': dict(grid=64, ground=CREAM, ops=[
        ('disc', 0.5, 0.4, 0.28, ORANGE),
        ('tri', 0.53, 0.4, 0.26, CREAM),
        ('bars', dict(n=14, x0=0.14, x1=0.86, ymid=0.84, tall=0.16, c=BLACK)),
    ]),
    # the waveform inside the triangle: an orange outline's worth of bars
    'f_wave_in_play': dict(grid=64, ground=CREAM, ops=[
        ('tri', 0.5, 0.5, 0.78, ORANGE),
        ('bars', dict(n=13, x0=0.2, x1=0.86, ymid=0.5, tall=0.7, c=BLACK, gap=0.45,
                      inside=tri_mask(0.5, 0.5, 0.66))),
    ]),
    # crate's own window: the Elektron theme's black, orange, light grey
    'g_dark_play_over_wave': dict(grid=64, ground=DARK, ops=[
        ('tri', 0.52, 0.38, 0.42, ORANGE),
        ('bars', dict(n=16, x0=0.12, x1=0.88, ymid=0.78, tall=0.24, c=LIGHT)),
    ]),
    # b on the dark ground
    'h_dark_wave_is_play': dict(grid=64, ground=DARK, ops=[
        ('bars', dict(n=11, x0=0.2, x1=0.86, ymid=0.5, tall=0.86, c=ORANGE, gap=0.3,
                      env=lambda f: 0.25 + 0.75 * as_triangle(f))),
    ]),
}


# Round 2 (2026-12-12, the user: "fine pixels"): round 1's looks on
# precession's fine grid (192, its chosen i_fine_192), and f on the dark
# ground too.
ROUND2 = {name: dict(d, grid=192) for name, d in ROUND1.items()}
ROUND2['i_dark_wave_in_play'] = dict(ROUND1['f_wave_in_play'], grid=192, ground=DARK, ops=[
    ('tri', 0.5, 0.5, 0.78, ORANGE),
    ('bars', dict(n=13, x0=0.2, x1=0.86, ymid=0.5, tall=0.7, c=DARK, gap=0.45,
                  inside=tri_mask(0.5, 0.5, 0.66))),
])


# CHOSEN (the user, 2026-12-12: "e is probably the one, with the play
# triangle moved slightly to the left in the circle so it's actually
# centred"): e on the fine grid, the triangle's centroid on the disc's
# centre. Drawn full-bleed: --final cuts the tile's corners smooth, as
# precession's (its pixel corner sat sharp beside other icons)
CHOSEN = dict(ROUND2['e_disc_play'], corner=0.0, ops=[
    ('disc', 0.5, 0.4, 0.28, ORANGE),
    ('tri', 0.5, 0.4, 0.26, CREAM),
    ('bars', dict(n=14, x0=0.14, x1=0.86, ymid=0.84, tall=0.16, c=BLACK)),
])


def sheet(drafts, out_dir, path):
    sizes = (512, 128, 32, 16)
    pad, label_w = 16, 260
    row_h = 512 + pad
    im_sheet = Image.new('RGB', (pad + sum(s + pad for s in sizes) + label_w, pad + row_h * len(drafts)), (128, 128, 128))
    out_dir.mkdir(parents=True, exist_ok=True)
    from PIL import ImageDraw
    draw = ImageDraw.Draw(im_sheet)
    for r, (name, d) in enumerate(drafts.items()):
        big = render(d).resize((512, 512), Image.NEAREST)
        big.save(out_dir / f'{name}.png')
        x = pad
        for s in sizes:
            im = big if s == 512 else big.resize((s, s), Image.LANCZOS)
            im_sheet.paste(im, (x, pad + r * row_h), im)
            x += s + pad
        draw.text((x, pad + r * row_h), name, fill=(255, 255, 255))
    im_sheet.save(path)
    print('wrote', path)


def squircle(n, corner=0.62, exponent=4.0, ss=4):
    """Apple's macOS tile as an n x n alpha mask (precession's make_icons.py)"""
    m = n * ss
    c = np.abs((np.arange(m) + 0.5) / m * 2 - 1)
    qx = np.maximum(c[None, :] - (1 - corner), 0) / corner
    qy = np.maximum(c[:, None] - (1 - corner), 0) / corner
    inside = qx ** exponent + qy ** exponent <= 1.0
    cover = inside.reshape(n, ss, n, ss).mean(axis=(1, 3))
    return Image.fromarray((cover * 255).round().astype(np.uint8), 'L')


def final():
    """CHOSEN at every size an OS asks for, as precession's: its pixels blown
    up whole (6x, nearest), the tile's corners cut smooth, each size shrunk
    from that. crate.ico (src/crate.rc puts it in crate.exe) and crate.icns,
    both tracked so a build needs no Pillow."""
    import subprocess
    import tempfile
    small = render(CHOSEN)
    master = small.resize((small.width * 6, small.height * 6), Image.NEAREST)
    master.putalpha(squircle(master.width))

    def at(n):
        return master.resize((n, n), Image.LANCZOS)

    def mac(n):   # Apple's grid: the tile 824 of 1024, centred
        canvas = Image.new('RGBA', (n, n), (0, 0, 0, 0))
        k = round(n * 824 / 1024)
        canvas.paste(at(k), ((n - k) // 2, (n - k) // 2))
        return canvas
    at(256).save(HERE / 'crate.ico', sizes=[(n, n) for n in (16, 24, 32, 48, 64, 128, 256)])
    at(1024).save(HERE / 'crate_1024.png')  # to look at; gitignored
    # the Mac's, for a crate.app to come (iconutil will not run in Claude's sandbox)
    with tempfile.TemporaryDirectory() as tmp:
        iconset = pathlib.Path(tmp) / 'crate.iconset'
        iconset.mkdir()
        for n in (16, 32, 128, 256, 512):
            mac(n).save(iconset / ('icon_%dx%d.png' % (n, n)))
            mac(n * 2).save(iconset / ('icon_%dx%d@2x.png' % (n, n)))
        r = subprocess.run(['iconutil', '-c', 'icns', str(iconset), '-o', str(HERE / 'crate.icns')])
        if r.returncode:
            print('crate.icns NOT written (iconutil failed); crate.ico written')
            return
    print('wrote crate.icns, crate.ico')


def main():
    import sys
    if '--final' in sys.argv:
        return final()
    if '--r1' in sys.argv:
        sheet(ROUND1, HERE / 'drafts' / 'r1', HERE / 'sheet_r1.png')
    sheet(ROUND2, HERE / 'drafts' / 'r2', HERE / 'sheet_r2.png')


if __name__ == '__main__':
    main()
