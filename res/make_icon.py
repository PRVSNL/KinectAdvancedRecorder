"""Draws app.ico: a head and shoulders made of dots, bigger where they are nearer, white on black."""
import os, sys
from PIL import Image, ImageDraw
def height(x, y):                       # 0..1 inside the figure, 0 outside; x, y in -1..1, y down
    r = ((x / .43) ** 2 + ((y + .43) / .47) ** 2)
    h = (1 - r) ** .5 if r < 1 else 0
    if y > .19:                         # shoulders
        w = .86 * min(1, ((y - .12) / .5)) ** .45; q = (x / w) ** 2
        if q < 1: h = max(h, .92 * (1 - q) ** .5)
    return h
SMALL = ["..ooo..", "..OOO..", "..ooo..", ".......", ".oOOOo.", "oOOOOOo", "OOOOOOO"]      # drawn by hand up to 32 px, where every pixel counts
def base(px, S):
    n = px * S; im = Image.new("RGBA", (n, n)); d = ImageDraw.Draw(im); d.rounded_rectangle([0, 0, n - 1, n - 1], .225 * n, fill=(0, 0, 0, 255)); e = max(S // 2, n * .006)
    d.rounded_rectangle([e / 2, e / 2, n - 1 - e / 2, n - 1 - e / 2], .22 * n, outline=(70, 70, 70, 255), width=int(e)); return im, d       # the rim keeps it visible on a black taskbar
def draw(px):
    S = 16; n = px * S; im, d = base(px, S)
    if px <= 32:                        # whole pixels: dots 1, 2 or 3 wide with a 1 px gap
        c = px // 8; r = max(1, c - 1); o = (px - 7 * c + 1) // 2; im = im.resize((px, px), Image.LANCZOS); d = ImageDraw.Draw(im)
        for j, row in enumerate(SMALL):
            for i, k in enumerate(row):
                if k == ".": continue
                x, y, v = o + i * c, o + j * c, 255 if k == "O" else 205; d.rectangle([x, y, x + r - 1, y + r - 1], fill=(v, v, v, 255))
                if r == 3:              # rounded: soften the four corners
                    for a, b in ((0, 0), (2, 0), (0, 2), (2, 2)): d.point([x + a, y + b], fill=(v // 2, v // 2, v // 2, 255))
        return im
    N, c = {40: (9, 4), 48: (10, 4), 64: (13, 4), 128: (16, 6.5)}.get(px, (16, px * .05)); c *= S; o = (n - c * (N - 1)) / 2
    for j in range(N):
        for i in range(N):
            x, y = (i - (N - 1) / 2) / ((N - 1) / 2), (j - (N - 1) / 2) / ((N - 1) / 2); h = height(x * .92, y * .92)
            if h <= .22: continue
            r = c * (.10 + .38 * h); X, Y = o + i * c, o + j * c; v = int(175 + 80 * h); d.ellipse([X - r, Y - r, X + r, Y + r], fill=(v, v, v, 255))
    return im.resize((px, px), Image.LANCZOS)
here = os.path.dirname(os.path.abspath(__file__)); sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]; ims = [draw(s) for s in sizes]
ims[-1].save(os.path.join(here, "app.ico"), sizes=[(s, s) for s in sizes], append_images=ims[:-1])
if len(sys.argv) > 1:                   # a sheet with every size, the small ones also enlarged
    sh = Image.new("RGB", (900, 420), (32, 32, 32)); x = 10
    for i in (8, 7, 6, 5, 4, 3, 2, 1, 0): sh.paste(ims[i], (x, 10), ims[i]); x += ims[i].width + 12
    x = 290
    for i in (4, 3, 2, 1, 0): z = ims[i].resize((112, 112), Image.NEAREST); sh.paste(z, (x, 160), z); x += 120
    sh.save(sys.argv[1])
