"""Original FFMQ Recomp icons: a gold medallion holding a faceted crystal, with
the four elemental gems (earth, water, fire, wind) at the compass points.
The launcher variant adds a red recording badge (it is the playtest recorder).

usage: make_icons.py OUTDIR
Writes ffmq-game.png/.ico and ffmq-launcher.png/.ico (16..256 px variants).
"""
import math, os, sys
from PIL import Image, ImageDraw, ImageFilter

S = 2048                      # drawing canvas; downsampled for anti-aliasing
C = S / 2

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))

def radial(size, inner, outer, center=None, radius=None):
    """RGBA radial gradient image."""
    q = 4                         # smooth gradients: compute small, scale up
    n = size // q
    im = Image.new("RGBA", (n, n))
    cx, cy = center or (size / 2, size / 2)
    cx, cy, r = cx / q, cy / q, (radius or size / 2) / q
    px = im.load()
    for y in range(n):
        for x in range(n):
            t = min(1.0, math.hypot(x - cx, y - cy) / r)
            px[x, y] = lerp(inner, outer, t)
    return im.resize((size, size), Image.BICUBIC)

def ring(draw, r_out, r_in, col):
    draw.ellipse([C - r_out, C - r_out, C + r_out, C + r_out], fill=col)
    draw.ellipse([C - r_in, C - r_in, C + r_in, C + r_in], fill=(0, 0, 0, 0))

def poly_at(cx, cy, pts, scale): return [(cx + x * scale, cy + y * scale) for x, y in pts]

def gem(base, cx, cy, r, light, mid, dark):
    """A small cut gem: diamond outline with four shaded facets and a glint."""
    d = ImageDraw.Draw(base)
    top, right, bot, left = (cx, cy - r), (cx + r, cy), (cx, cy + r), (cx - r, cy)
    d.polygon([top, right, bot, left], fill=(40, 26, 8, 255))           # setting shadow
    k = r * 0.86
    t2, r2, b2, l2 = (cx, cy - k), (cx + k, cy), (cx, cy + k), (cx - k, cy)
    c0 = (cx, cy)
    d.polygon([t2, r2, c0], fill=mid)
    d.polygon([t2, l2, c0], fill=light)
    d.polygon([b2, r2, c0], fill=dark)
    d.polygon([b2, l2, c0], fill=mid)
    g = r * 0.22
    d.ellipse([cx - k * 0.45 - g, cy - k * 0.45 - g, cx - k * 0.45 + g, cy - k * 0.45 + g],
              fill=(255, 255, 255, 220))

def medallion(launcher):
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))

    # soft drop shadow
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([C - 860, C - 830, C + 860, C + 890], fill=(0, 0, 0, 150))
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(40)))

    # gold rim: dark outer edge, bright band, inner bevel
    d = ImageDraw.Draw(im)
    d.ellipse([C - 860, C - 860, C + 860, C + 860], fill=(92, 58, 12, 255))
    rim = radial(S, (255, 226, 130, 255), (176, 118, 24, 255), (C - 300, C - 380), 1500)
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).ellipse([C - 830, C - 830, C + 830, C + 830], fill=255)
    ImageDraw.Draw(mask).ellipse([C - 700, C - 700, C + 700, C + 700], fill=0)
    im.paste(rim, (0, 0), mask)
    d = ImageDraw.Draw(im)
    d.ellipse([C - 700, C - 700, C + 700, C + 700], fill=(70, 42, 8, 255))

    # night-sky field inside the rim
    field = radial(S, (44, 70, 140, 255), (10, 14, 38, 255), (C, C - 120), 760)
    fm = Image.new("L", (S, S), 0)
    ImageDraw.Draw(fm).ellipse([C - 676, C - 676, C + 676, C + 676], fill=255)
    im.paste(field, (0, 0), fm)

    # faint light rays behind the crystal
    rays = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    rd = ImageDraw.Draw(rays)
    for i in range(16):
        a = i * math.pi / 8 + math.pi / 16
        w = 0.07
        rd.polygon([(C, C), (C + 900 * math.cos(a - w), C + 900 * math.sin(a - w)),
                    (C + 900 * math.cos(a + w), C + 900 * math.sin(a + w))], fill=(170, 200, 255, 34))
    rays_masked = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    rays_masked.paste(rays, (0, 0), fm)
    im.alpha_composite(rays_masked)

    # the crystal: a tall faceted octahedron, light from the upper left
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse([C - 360, C - 420, C + 360, C + 420], fill=(150, 220, 255, 120))
    im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(70)))
    top, bot = (C, C - 560), (C, C + 560)
    l, r = (C - 300, C - 40), (C + 300, C - 40)
    fl, fr = (C - 110, C + 70), (C + 110, C + 70)          # front edge points (nearer)
    d = ImageDraw.Draw(im)
    d.polygon([top, l, fl], fill=(214, 246, 255, 255))     # upper left, brightest
    d.polygon([top, fl, fr], fill=(150, 214, 250, 255))    # upper front
    d.polygon([top, fr, r], fill=(78, 150, 222, 255))      # upper right
    d.polygon([bot, l, fl], fill=(96, 170, 232, 255))      # lower left
    d.polygon([bot, fl, fr], fill=(52, 116, 200, 255))     # lower front
    d.polygon([bot, fr, r], fill=(24, 62, 146, 255))       # lower right, darkest
    edge = (236, 252, 255, 255)
    for a, b in ((top, fl), (top, fr), (fl, fr), (l, fl), (fr, r), (bot, fl), (bot, fr)):
        d.line([a, b], fill=edge, width=7)
    d.line([top, l, bot, r, top], fill=(200, 236, 255, 255), width=9, joint="curve")
    # glint
    d.polygon([(C - 150, C - 330), (C - 120, C - 250), (C - 200, C - 120), (C - 225, C - 170)],
              fill=(255, 255, 255, 200))

    # the four elemental gems on the rim: earth (N), wind (E), fire (S), water (W)
    gems = {
        (0, -1): ((236, 196, 120, 255), (186, 128, 44, 255), (110, 66, 18, 255)),   # earth
        (1, 0):  ((170, 246, 170, 255), (64, 184, 92, 255), (18, 100, 46, 255)),    # wind
        (0, 1):  ((255, 170, 140, 255), (222, 60, 40, 255), (126, 20, 18, 255)),    # fire
        (-1, 0): ((170, 220, 255, 255), (52, 128, 230, 255), (16, 56, 140, 255)),   # water
    }
    for (dx, dy), cols in gems.items():
        gem(im, C + dx * 765, C + dy * 765, 120, *cols)

    if launcher:
        # recording badge, lower right: white ring around a red dot
        bx, by, br = C + 560, C + 560, 250
        d = ImageDraw.Draw(im)
        d.ellipse([bx - br - 18, by - br - 18, bx + br + 18, by + br + 18], fill=(20, 10, 10, 200))
        d.ellipse([bx - br, by - br, bx + br, by + br], fill=(250, 250, 250, 255))
        d.ellipse([bx - br + 34, by - br + 34, bx + br - 34, by + br - 34], fill=(40, 12, 12, 255))
        rr = br - 80
        d.ellipse([bx - rr, by - rr, bx + rr, by + rr], fill=(226, 38, 38, 255))
        d.ellipse([bx - rr * 0.55, by - rr * 0.7, bx - rr * 0.05, by - rr * 0.25], fill=(255, 150, 150, 200))
    return im

def save(im, out, stem):
    png = im.resize((1024, 1024), Image.LANCZOS)
    png.save(os.path.join(out, stem + ".png"))
    sizes = [16, 24, 32, 48, 64, 128, 256]
    png.save(os.path.join(out, stem + ".ico"), sizes=[(s, s) for s in sizes])

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
save(medallion(False), out, "ffmq-game")
save(medallion(True), out, "ffmq-launcher")
print("ok")
