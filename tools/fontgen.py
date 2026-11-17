# Generate the bitmap fonts in src/gfx/fonts_data.h from the TTFs in fonts/.
# Usage: python tools/fontgen.py
# Every glyph is stored twice: a 1-bit bitmap rasterised without antialiasing (for mono screens, which refresh fast) and
# a 2-bit coverage bitmap (for 4-grey screens). Both share one bounding box, so metrics do not depend on the mode.
# Sizes are named in points; the panel is drawn at 2 px per point.
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "fonts")
SCALE = 2
ASCII = [chr(c) for c in range(32, 127)]
# ASCII, Latin-1 Supplement and Latin Extended-A, plus the punctuation book converters keep. U+00AD is a break hint, never drawn.
CHARS = ASCII + [chr(c) for c in range(0xA1, 0x180) if c != 0xAD] + list("‘’“”‚„‹›–—…•′″€£°")
DIGITS = list("0123456789:")

# Lucide icon glyphs (codepoints read from the font's own cmap)
ICONS = {"wifi": 0xE1AE, "wifi-off": 0xE1AF, "battery-charging": 0xE054, "battery-full": 0xE055, "battery-medium": 0xE057, "battery-low": 0xE056,
         "chevron-left": 0xE06E, "chevron-right": 0xE06F, "lock": 0xE10B, "lock-open": 0xE10C, "map-pin": 0xE111, "sun": 0xE178,
         "thermometer": 0xE186, "moon": 0xE11E, "rotate-cw": 0xE149, "hard-drive": 0xE0ED, "info": 0xE0F9, "check": 0xE06C, "timer": 0xE1E0,
         "power": 0xE140, "book-open": 0xE05F, "library": 0xE100, "settings": 0xE154, "cloud": 0xE088, "cloud-sun": 0xE216, "cloud-moon": 0xE215,
         "cloud-rain": 0xE08E, "cloud-drizzle": 0xE08A, "cloud-snow": 0xE090, "cloud-lightning": 0xE08C, "cloud-fog": 0xE214, "droplets": 0xE0B5,
         "refresh-cw": 0xE145, "bell": 0xE059, "volume": 0xE1AB, "pointer": 0xE1E8, "calendar": 0xE063, "play": 0xE13C, "pause": 0xE12E,
         "skip-back": 0xE15F, "skip-forward": 0xE160, "zap": 0xE1B4, "globe": 0xE0E8, "bed": 0xE2C1}
ICON_CHARS = [chr(c) for c in ICONS.values()]

# name, file, point size, weight, optical size[, chars]
SPECS = [
    ("F12",  "PlusJakartaSans.ttf", 12, 500, 14),          # captions, status bar, list values (Medium: Regular is thin in 1-bit)
    ("F12B", "PlusJakartaSans.ttf", 12, 700, 14),          # tile labels, section headers
    ("F16",  "PlusJakartaSans.ttf", 16, 500, 14),          # body text, list rows
    ("F16B", "PlusJakartaSans.ttf", 16, 700, 14),          # screen titles
    ("F24B", "PlusJakartaSans.ttf", 24, 700, 24, ASCII + ["°"]),   # temperature
    ("F72B", "PlusJakartaSans.ttf", 72, 700, 32, DIGITS),  # home clock
    ("RD10",  "Literata.ttf", 10, 400, 12),                 # reader text: regular, italic, bold, bold italic
    ("RD10I", "Literata-Italic.ttf", 10, 400, 12),
    ("RD10B", "Literata.ttf", 10, 700, 12),
    ("RD10Z", "Literata-Italic.ttf", 10, 700, 12),
    ("RD12",  "Literata.ttf", 12, 400, 12),                 # reader text: regular, italic, bold, bold italic
    ("RD12I", "Literata-Italic.ttf", 12, 400, 12),
    ("RD12B", "Literata.ttf", 12, 700, 12),
    ("RD12Z", "Literata-Italic.ttf", 12, 700, 12),
    ("RD14",  "Literata.ttf", 14, 400, 12),                 # reader text: regular, italic, bold, bold italic
    ("RD14I", "Literata-Italic.ttf", 14, 400, 12),
    ("RD14B", "Literata.ttf", 14, 700, 12),
    ("RD14Z", "Literata-Italic.ttf", 14, 700, 12),
    ("RD20B", "Literata.ttf", 20, 700, 12),                # chapter titles
    ("IC16", "Lucide.ttf", 16, 400, 0, ICON_CHARS),        # status bar, list rows
    ("IC20", "Lucide.ttf", 20, 400, 0, ICON_CHARS),        # navigation
    ("IC32", "Lucide.ttf", 32, 400, 0, ICON_CHARS),        # app tiles, weather
]

def load(file, px, weight, opsz):
    font = ImageFont.truetype(os.path.join(FONTS, file), px, layout_engine=ImageFont.Layout.BASIC)
    try: axes = font.get_variation_axes()
    except OSError: axes = []
    if axes:
        font.set_variation_by_axes([weight if a["name"] == b"Weight" else max(a["minimum"], min(a["maximum"], opsz)) if a["name"] == b"Optical size" else a["default"] for a in axes])
    return font

def render(font, ch, px, mono):
    pad = px * 2; img = Image.new("L", (px * 4, px * 4), 0); d = ImageDraw.Draw(img)
    d.fontmode = "1" if mono else "L"
    d.text((pad, pad * 1.5), ch, font=font, fill=255, anchor="ls")
    return img

def pack(img, bits):
    w, h = img.size; px = img.load(); out = bytearray(); per = 8 // bits
    for y in range(h):
        for x0 in range(0, w, per):
            b = 0
            for i in range(per):
                v = px[x0 + i, y] if x0 + i < w else 0
                b = (b << bits) | ((1 if v >= 128 else 0) if bits == 1 else (v + 42) // 85)
            out.append(b)
    return bytes(out)

def build(name, file, pt, weight, opsz, chars=CHARS):
    px = pt * SCALE; font = load(file, px, weight, opsz); pad = px * 2; base = int(pad * 1.5)
    glyphs, b1, b2 = [], bytearray(), bytearray()
    for ch in sorted(set(chars)):
        adv = max(1, round(font.getlength(ch)))
        if ch == " ": adv = max(adv, -(-px * 27 // 100))
        m, g = render(font, ch, px, True), render(font, ch, px, False)
        boxes = [b for b in (m.getbbox(), g.getbbox()) if b]
        if not boxes: glyphs.append((ord(ch), adv, 0, 0, 0, 0, 0, 0)); continue
        box = (min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes))
        glyphs.append((ord(ch), adv, box[0] - pad, base - box[1], box[2] - box[0], box[3] - box[1], len(b1), len(b2)))
        b1 += pack(m.crop(box), 1); b2 += pack(g.crop(box), 2)
    by = {g[0]: g for g in glyphs}
    if ord("H") in by: cap = by[ord("H")][3]; ascent = by[ord("d")][3]; descent = by[ord("p")][5] - by[ord("p")][3]
    elif ord("0") in by: cap = ascent = by[ord("0")][3]; descent = 0
    else: cap = ascent = max(g[3] for g in glyphs); descent = max(g[5] - g[3] for g in glyphs)   # icons
    L = [f"// {file} {pt} pt ({px} px) weight {weight}: {len(glyphs)} glyphs, {len(b1) + len(b2)} bitmap bytes"]
    L.append(f"static const Glyph {name}_g[] = {{")
    for i in range(0, len(glyphs), 6): L.append("  " + "".join("{%d,%d,%d,%d,%d,%d,%d,%d}," % g for g in glyphs[i:i + 6]))
    L.append("};")
    for tag, data in (("b1", b1), ("b2", b2)):
        L.append(f"static const uint8_t {name}_{tag}[] = {{")
        for i in range(0, len(data), 40): L.append("  " + ",".join(str(b) for b in data[i:i + 40]) + ",")
        L.append("};")
    L.append(f"static const Font {name} = {{{px}, {ascent}, {descent}, {cap}, {len(glyphs)}, {name}_g, {name}_b1, {name}_b2}};\n")
    print(f"{name:5s} {file:20s} {pt:2d} pt  {len(glyphs):3d} glyphs  {len(b1) + len(b2):7d} bytes")
    return L, len(b1) + len(b2) + len(glyphs) * 20

def main():
    lines = ["// Generated by tools/fontgen.py from the TTFs in fonts/ (OFL; Lucide icons ISC). Do not edit.", "#pragma once", '#include "font.h"', ""]
    lines.append("// Lucide icon glyphs as UTF-8 strings")
    for n, c in ICONS.items(): lines.append(f'#define IC_{n.upper().replace("-", "_")} "' + "".join(f"\\x{b:02X}" for b in chr(c).encode()) + '"')
    lines.append(""); total = 0
    for spec in SPECS: L, n = build(*spec); lines += L; total += n
    with open(os.path.join(ROOT, "src", "gfx", "fonts_data.h"), "w") as f: f.write("\n".join(lines))
    print(f"total {total} bytes -> src/gfx/fonts_data.h")

if __name__ == "__main__": main()
