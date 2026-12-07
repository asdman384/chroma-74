"""Generate Adafruit GFX font headers from TTF with freetype.
Glyph 0x7F is replaced by the degree sign when degree_at_7f=True.
The glyphs use the hinted monochrome render (FT_LOAD_TARGET_MONO).
The font hinting aligns the stems to the pixel grid. Thus all stems have
the same width. A threshold on the anti-aliased render gives stems of
different widths (1 px and 2 px in the same text)."""
import sys, freetype

def gen(ttf, px, name, first, last, out, degree_at_7f=False, plain_zero=False):
    face = freetype.Face(ttf)
    face.set_pixel_sizes(0, px)
    bits = []
    glyphs = []
    for code in range(first, last + 1):
        ch = chr(code)
        if code == 0x7F and degree_at_7f:
            ch = "°"
        face.load_char(ch, freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_MONO)
        g = face.glyph
        bm = g.bitmap
        w, h, pitch = bm.width, bm.rows, bm.pitch
        buf = bm.buffer
        off = len(bits)
        px_ = [[(buf[y * pitch + x // 8] >> (7 - x % 8)) & 1 for x in range(w)] for y in range(h)]
        if plain_zero and ch == "0":
            # Remove the dot inside the zero: erase the ink component at the glyph center.
            stack = [(h // 2, w // 2)]
            while stack:
                y, x = stack.pop()
                if 0 <= y < h and 0 <= x < w and px_[y][x]:
                    px_[y][x] = 0
                    stack += [(y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)]
        for y in range(h):
            bits.extend(px_[y])
        glyphs.append((off, w, h, g.advance.x >> 6, g.bitmap_left, -g.bitmap_top))
    # pack bits; glyph offsets are bit offsets -> convert to byte offsets by padding each glyph
    data = bytearray()
    table = []
    for i, (off, w, h, adv, xo, yo) in enumerate(glyphs):
        n = w * h
        gb = bits[off:off + n]
        start = len(data)
        for j in range(0, n, 8):
            byte = 0
            for k in range(8):
                byte <<= 1
                if j + k < n and gb[j + k]:
                    byte |= 1
            data.append(byte)
        table.append((start, w, h, adv, xo, yo))
    y_adv = (face.size.height >> 6)
    with open(out, "w") as f:
        f.write("#pragma once\n#include <Adafruit_GFX.h>\n#include <pgmspace.h>\n\n")
        f.write(f"// Generated from {ttf.split('/')[-1]} at {px} px (Ubuntu Mono, Ubuntu Font Licence 1.0).\n")
        if degree_at_7f:
            f.write("// Glyph 0x7F is the degree sign.\n")
        f.write(f"const uint8_t {name}Bitmaps[] PROGMEM = {{\n")
        for i in range(0, len(data), 16):
            f.write("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 16]) + ",\n")
        f.write("};\n\n")
        f.write(f"const GFXglyph {name}Glyphs[] PROGMEM = {{\n")
        for code, (s, w, h, adv, xo, yo) in zip(range(first, last + 1), table):
            f.write(f"    {{{s}, {w}, {h}, {adv}, {xo}, {yo}}}, // 0x{code:02X}\n")
        f.write("};\n\n")
        f.write(f"const GFXfont {name} PROGMEM = {{(uint8_t *){name}Bitmaps, (GFXglyph *){name}Glyphs, 0x{first:02X}, 0x{last:02X}, {y_adv}}};\n")
    print(f"{name}: {len(data)} bytes bitmap, {len(table)} glyphs, yAdvance {y_adv}")

if __name__ == "__main__":
    ttfdir, outdir = sys.argv[1], sys.argv[2]
    # Ubuntu Mono TTF files: https://github.com/google/fonts/tree/main/ufl/ubuntumono
    # The sizes give the same cap height and advance as the old JetBrains Mono fonts.
    specs = [
        # file, px, name, first, last, degree, plain zero
        ("UbuntuMono-Bold.ttf", 166, "UM_Temp", 0x2B, 0x39, False, True),
        ("UbuntuMono-Bold.ttf", 83, "UM_Feels", 0x2B, 0x39, False, True),
        ("UbuntuMono-Bold.ttf", 42, "UM_Bold42", 0x20, 0x7F, True),
        ("UbuntuMono-Bold.ttf", 26, "UM_Bold26", 0x20, 0x7F, True),
        ("UbuntuMono-Regular.ttf", 21, "UM_Reg21", 0x20, 0x7F, True),
        ("UbuntuMono-Regular.ttf", 16, "UM_Reg16", 0x20, 0x7F, True),
    ]
    for spec in specs:
        fn, px, name, a, b, deg = spec[:6]
        pz = spec[6] if len(spec) > 6 else False
        gen(f"{ttfdir}/{fn}", px, name, a, b, f"{outdir}/{name}.h", deg, plain_zero=pz)
