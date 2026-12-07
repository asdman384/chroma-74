"""Generate the weather icons (src/weather_icons.h).

Style: line icons with one stroke width, round caps and soft shapes
(similar to the Ubuntu/Yaru symbolic icons, but original drawings).
Each icon is 128x128, 1 bit. The script draws at 4x scale with Pillow,
reduces the image to 128x128 and applies a 50% threshold.
A front shape first clears a gap around itself. Thus a cloud in front of
the sun cuts the sun.

Usage:  python tools/icons/gen_icons.py      (needs pillow)
Output: src/weather_icons.h and tools/icons/out/sheet.png
"""
import math
import os

from PIL import Image, ImageChops, ImageDraw

S = 128          # icon size
K = 4            # supersampling factor
SW = 9           # stroke width (px at 128)
GAP = 6          # gap around a front shape (px at 128)
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))


# ------------------------------------------------------------------ masks (4x)

def blank():
    return Image.new("L", (S * K, S * K), 0)


def disk(cx, cy, r):
    m = blank()
    if r > 0:
        ImageDraw.Draw(m).ellipse([(cx - r) * K, (cy - r) * K, (cx + r) * K, (cy + r) * K], fill=255)
    return m


def rrect(x0, y0, x1, y1, r):
    m = blank()
    if x1 > x0 and y1 > y0:
        r = max(0, min(r, (x1 - x0) / 2, (y1 - y0) / 2))
        ImageDraw.Draw(m).rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], radius=r * K, fill=255)
    return m


def line(x0, y0, x1, y1, w=SW):
    """Line with round caps."""
    m = blank()
    d = ImageDraw.Draw(m)
    d.line([x0 * K, y0 * K, x1 * K, y1 * K], fill=255, width=int(w * K))
    for x, y in ((x0, y0), (x1, y1)):
        d.ellipse([(x - w / 2) * K, (y - w / 2) * K, (x + w / 2) * K, (y + w / 2) * K], fill=255)
    return m


def arc(cx, cy, r, a0, a1, w=SW):
    """Arc on the circle of radius r (stroke centre line). Degrees, clockwise from 3 o'clock.
    Round caps."""
    m = blank()
    d = ImageDraw.Draw(m)
    ro = r + w / 2
    d.arc([(cx - ro) * K, (cy - ro) * K, (cx + ro) * K, (cy + ro) * K], a0, a1, fill=255, width=int(w * K))
    for a in (a0, a1):
        x, y = cx + r * math.cos(math.radians(a)), cy + r * math.sin(math.radians(a))
        d.ellipse([(x - w / 2) * K, (y - w / 2) * K, (x + w / 2) * K, (y + w / 2) * K], fill=255)
    return m


def poly(points):
    m = blank()
    ImageDraw.Draw(m).polygon([(x * K, y * K) for x, y in points], fill=255)
    return m


def union(*ms):
    r = ms[0]
    for m in ms[1:]:
        r = ImageChops.lighter(r, m)
    return r


def minus(a, b):
    return ImageChops.subtract(a, b)


# ------------------------------------------------------------------ canvas

class Icon:
    def __init__(self):
        self.ink = blank()

    def clear(self, m):
        self.ink = minus(self.ink, m)

    def draw(self, m):
        self.ink = union(self.ink, m)

    def image(self):
        small = self.ink.resize((S, S), Image.BOX)
        return small.point(lambda v: 255 if v >= 128 else 0)


# ------------------------------------------------------------------ parts

def cloud_shape(x0, y0, w, h, off=0.0):
    """Cloud: a pill at the bottom, a large bump and a small bump.
    off > 0 makes the shape larger (gap), off < 0 makes it smaller (inside of the stroke)."""
    rb = h * 0.32
    base = rrect(x0 - off, y0 + h - 2 * rb - off, x0 + w + off, y0 + h + off, rb + off)
    big = disk(x0 + w * 0.58, y0 + h * 0.46, h * 0.46 + off)
    small = disk(x0 + w * 0.29, y0 + h * 0.62, h * 0.30 + off)
    return union(base, big, small)


def cloud(ic, x0, y0, w, h, filled=False):
    ic.clear(cloud_shape(x0, y0, w, h, GAP))
    outer = cloud_shape(x0, y0, w, h)
    ic.draw(outer if filled else minus(outer, cloud_shape(x0, y0, w, h, -SW)))


def sun(ic, cx, cy, r, r0, r1, rays=8):
    """Circle with rays. r0..r1: ray start and end radius."""
    ic.draw(minus(disk(cx, cy, r), disk(cx, cy, r - SW)))
    for k in range(rays):
        a = k * 2 * math.pi / rays
        ic.draw(line(cx + r0 * math.cos(a), cy + r0 * math.sin(a),
                     cx + r1 * math.cos(a), cy + r1 * math.sin(a)))


def moon(ic, cx, cy, r, cut_dx, cut_dy, cut_r):
    """Crescent outline: circle minus a second circle."""
    outer = minus(disk(cx, cy, r), disk(cx + cut_dx, cy + cut_dy, cut_r))
    inner = minus(disk(cx, cy, r - SW), disk(cx + cut_dx, cy + cut_dy, cut_r + SW))
    ic.draw(minus(outer, inner))


def star(ic, cx, cy, r):
    """Four-point star, filled, with concave sides."""
    pts = []
    for k in range(16):
        a = k * math.pi / 8 - math.pi / 2
        rr = r if k % 4 == 0 else (r * 0.28 if k % 2 else r * 0.18)
        pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    ic.draw(poly(pts))


def drop_line(ic, x, y, n=16):
    """Rain line, slanted down to the left."""
    ic.draw(line(x, y, x - n * 0.40, y + n))


def flake(ic, cx, cy, r=10.0, w=7.0):
    for k in range(3):
        a = k * math.pi / 3 + math.pi / 2
        ic.draw(line(cx - r * math.cos(a), cy - r * math.sin(a), cx + r * math.cos(a), cy + r * math.sin(a), w))


def dot(ic, cx, cy, r=6.0):
    ic.draw(disk(cx, cy, r))


def bolt(ic, x, y, s=1.0):
    pts = [(14, 0), (34, 0), (24, 18), (36, 18), (8, 52), (16, 27), (4, 27)]
    pts = [(x + px * s, y + py * s) for px, py in pts]
    # Gap: the same polygon, made thicker with a round pen.
    g = blank()
    d = ImageDraw.Draw(g)
    d.polygon([(px * K, py * K) for px, py in pts], fill=255)
    d.line([(px * K, py * K) for px, py in pts + pts[:1]], fill=255, width=int(2 * GAP * K), joint="curve")
    ic.clear(g)
    ic.draw(poly(pts))


# ------------------------------------------------------------------ icons
# Cloud box for the icons with precipitation.
PC = (14, 14, 100, 66)


def i_clear():
    ic = Icon()
    sun(ic, 64, 64, 26, 38, 54)
    return ic


def i_clear_n():
    ic = Icon()
    moon(ic, 58, 68, 40, 24, -22, 34)
    star(ic, 98, 30, 14)
    star(ic, 104, 72, 8)
    return ic


def i_partly_cloudy():
    ic = Icon()
    sun(ic, 48, 46, 20, 29, 40)
    cloud(ic, 40, 58, 80, 52)
    return ic


def i_partly_cloudy_n():
    ic = Icon()
    moon(ic, 44, 46, 32, 19, -17, 27)
    star(ic, 100, 22, 11)
    cloud(ic, 40, 58, 80, 52)
    return ic


def i_mostly_cloudy():
    ic = Icon()
    sun(ic, 88, 38, 16, 24, 33)
    cloud(ic, 8, 42, 98, 66)
    return ic


def i_mostly_cloudy_n():
    ic = Icon()
    moon(ic, 88, 38, 26, -15, 14, 22)
    cloud(ic, 8, 42, 98, 66)
    return ic


def i_cloudy():
    ic = Icon()
    cloud(ic, 44, 12, 78, 52)
    cloud(ic, 8, 42, 98, 66)
    return ic


def i_windy():
    ic = Icon()
    # Top line with a curl up and back.
    ic.draw(line(14, 50, 84, 50))
    ic.draw(arc(84, 36, 14, 180, 450))
    # Middle line.
    ic.draw(line(14, 70, 108, 70))
    # Bottom line with a curl down.
    ic.draw(line(14, 90, 70, 90))
    ic.draw(arc(70, 104, 14, -90, 180))
    return ic


def i_showers():
    ic = Icon()
    sun(ic, 86, 34, 14, 21, 29)
    cloud(ic, 8, 34, 92, 60)
    drop_line(ic, 42, 104)
    drop_line(ic, 66, 104)
    return ic


def i_showers_n():
    ic = Icon()
    moon(ic, 88, 36, 24, -14, 13, 20)
    cloud(ic, 8, 34, 92, 60)
    drop_line(ic, 42, 104)
    drop_line(ic, 66, 104)
    return ic


def i_light_rain():
    ic = Icon()
    cloud(ic, *PC)
    drop_line(ic, 52, 96, 18)
    drop_line(ic, 80, 96, 18)
    return ic


def i_rain():
    ic = Icon()
    cloud(ic, *PC)
    for x in (42, 66, 90):
        drop_line(ic, x, 94, 22)
    return ic


def i_heavy_rain():
    ic = Icon()
    cloud(ic, *PC, filled=True)
    for x in (34, 56, 78, 100):
        drop_line(ic, x, 92, 28)
    return ic


def i_thunder():
    ic = Icon()
    cloud(ic, *PC)
    bolt(ic, 46, 58, 1.15)
    drop_line(ic, 36, 94, 20)
    drop_line(ic, 102, 94, 20)
    return ic


def i_light_snow():
    ic = Icon()
    cloud(ic, *PC)
    flake(ic, 48, 104)
    flake(ic, 80, 104)
    return ic


def i_snow():
    ic = Icon()
    cloud(ic, *PC)
    flake(ic, 38, 100)
    flake(ic, 64, 112)
    flake(ic, 90, 100)
    return ic


def i_heavy_snow():
    ic = Icon()
    cloud(ic, *PC, filled=True)
    for x, y in ((30, 98), (56, 98), (82, 98), (108, 98), (43, 118), (69, 118), (95, 118)):
        flake(ic, x, y, 8.5, 6.0)
    return ic


def i_rain_snow():
    ic = Icon()
    cloud(ic, *PC)
    drop_line(ic, 46, 94, 22)
    flake(ic, 64, 108)
    drop_line(ic, 96, 94, 22)
    return ic


def i_hail():
    ic = Icon()
    cloud(ic, *PC)
    for x, y in ((38, 98), (64, 98), (90, 98), (51, 116), (77, 116)):
        dot(ic, x, y)
    return ic


ICONS = [
    ("wx_clear", i_clear),
    ("wx_clear_n", i_clear_n),
    ("wx_partly_cloudy", i_partly_cloudy),
    ("wx_partly_cloudy_n", i_partly_cloudy_n),
    ("wx_mostly_cloudy", i_mostly_cloudy),
    ("wx_mostly_cloudy_n", i_mostly_cloudy_n),
    ("wx_cloudy", i_cloudy),
    ("wx_windy", i_windy),
    ("wx_showers", i_showers),
    ("wx_showers_n", i_showers_n),
    ("wx_light_rain", i_light_rain),
    ("wx_rain", i_rain),
    ("wx_heavy_rain", i_heavy_rain),
    ("wx_thunder", i_thunder),
    ("wx_light_snow", i_light_snow),
    ("wx_snow", i_snow),
    ("wx_heavy_snow", i_heavy_snow),
    ("wx_rain_snow", i_rain_snow),
    ("wx_hail", i_hail),
]


# ------------------------------------------------------------------ output

def to_bytes(img):
    """Row-major, MSB first. A 0 bit is ink (same as the other icons)."""
    px = img.load()
    out = []
    for y in range(S):
        for bx in range(S // 8):
            b = 0
            for i in range(8):
                if not px[bx * 8 + i, y]:
                    b |= 0x80 >> i
            out.append(b)
    return out


def write_header(icons, path):
    lines = [
        "// Weather icons, 128x128, 1 bit. A 0 bit is ink.",
        "// Draw with bitmap_inv(g, x, y, wx_clear, 128, 128).",
        "// Generated by tools/icons/gen_icons.py. Do not edit.",
        "#pragma once",
        "#include <pgmspace.h>",
        "",
    ]
    for name, img in icons:
        data = to_bytes(img)
        lines.append(f"const unsigned char {name}[{len(data)}] PROGMEM = {{")
        for k in range(0, len(data), 16):
            lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[k:k + 16]) + ",")
        lines.append("};")
        lines.append("")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines))
    print(f"wrote {path}")


def write_sheet(icons, path):
    pad, cols = 16, 5
    rows = (len(icons) + cols - 1) // cols
    cw, ch = S + pad * 2, S + pad * 2 + 12
    sheet = Image.new("L", (cols * cw, rows * ch), 255)
    d = ImageDraw.Draw(sheet)
    for k, (name, img) in enumerate(icons):
        ox, oy = (k % cols) * cw + pad, (k // cols) * ch + pad
        sheet.paste(ImageChops.invert(img), (ox, oy))
        d.rectangle([ox - 1, oy - 1, ox + S, oy + S], outline=210)
        d.text((ox, oy + S + 3), name, fill=0)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    sheet.save(path)
    print(f"wrote {path}")


def main():
    icons = [(name, fn().image()) for name, fn in ICONS]
    write_header(icons, os.path.join(ROOT, "src", "weather_icons.h"))
    write_sheet(icons, os.path.join(HERE, "out", "sheet.png"))


if __name__ == "__main__":
    main()
