# The icon of achievement 141 ("Who You Gonna Call?", every other achievement unlocked): a platinum
# trophy cup on a dark round badge. Drawn here (no outside artwork): python make_platinum_icon.py
from PIL import Image, ImageDraw, ImageFilter
import math

S = 512  # drawn large, scaled down to 64
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)

# Badge: dark disc with a light ring.
for r in range(S // 2, 0, -1):
    t = r / (S / 2)
    c = int(18 + 26 * (1 - t))
    d.ellipse((S / 2 - r, S / 2 - r, S / 2 + r, S / 2 + r), fill=(c, c + 4, c + 14, 255))
ring = Image.new("RGBA", (S, S), (0, 0, 0, 0))
rd = ImageDraw.Draw(ring)
rd.ellipse((10, 10, S - 10, S - 10), outline=(225, 230, 240, 255), width=14)
rd.ellipse((34, 34, S - 34, S - 34), outline=(120, 128, 145, 255), width=4)
img = Image.alpha_composite(img, ring)

# Cup mask: bowl, handles, stem, base.
mask = Image.new("L", (S, S), 0)
m = ImageDraw.Draw(mask)
cx = S / 2
m.pieslice((cx - 120, 20, cx + 120, 300), 0, 180, fill=255)       # bowl (lower half of an ellipse)
m.rectangle((cx - 120, 120, cx + 120, 162), fill=255)              # bowl rim
m.ellipse((cx - 175, 140, cx - 85, 240), outline=255, width=22)    # left handle
m.ellipse((cx + 85, 140, cx + 175, 240), outline=255, width=22)    # right handle
m.rectangle((cx - 22, 290, cx + 22, 360), fill=255)                # stem
m.polygon([(cx - 22, 300), (cx + 22, 300), (cx + 50, 330), (cx - 50, 330)], fill=255)
m.rounded_rectangle((cx - 95, 355, cx + 95, 385), 8, fill=255)     # base
m.rounded_rectangle((cx - 115, 382, cx + 115, 412), 8, fill=255)

# Platinum: a diagonal light-dark-light gradient.
metal = Image.new("RGBA", (S, S))
mp = metal.load()
for y in range(S):
    for x in range(S):
        u = (x * 0.6 + y * 0.8) / S
        v = 0.5 + 0.5 * math.cos(u * 2 * math.pi * 1.2 + 0.6)
        c = int(150 + 100 * v)
        mp[x, y] = (c, min(255, c + 3), min(255, c + 10), 255)
shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
shadow.paste((0, 0, 0, 170), (0, 0), mask.filter(ImageFilter.GaussianBlur(10)).point(lambda a: a))
img = Image.alpha_composite(img, shadow.transform((S, S), Image.AFFINE, (1, 0, -6, 0, 1, -8)))
cup = Image.new("RGBA", (S, S), (0, 0, 0, 0))
cup.paste(metal, (0, 0), mask)
img = Image.alpha_composite(img, cup)

# A star on the bowl and a highlight stripe.
star = []
for i in range(10):
    a = -math.pi / 2 + i * math.pi / 5
    r = 52 if i % 2 == 0 else 22
    star.append((cx + r * math.cos(a), 205 + r * math.sin(a)))
ImageDraw.Draw(img).polygon(star, fill=(70, 78, 98, 255))
hl = Image.new("RGBA", (S, S), (0, 0, 0, 0))
ImageDraw.Draw(hl).rounded_rectangle((cx - 95, 150, cx - 75, 260), 10, fill=(255, 255, 255, 120))
img = Image.alpha_composite(img, hl)

img.resize((64, 64), Image.LANCZOS).save("platinum_141.png", optimize=True)

print("ok")
