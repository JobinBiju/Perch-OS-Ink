# Generate the bitmap fonts and icons in src/gfx/fonts_data.h from the TTFs in fonts/ and the SVGs in icons/.
# Usage: python tools/fontgen.py
# Everything is 1-bit, rasterised without antialiasing: the interface is ink or paper only, so screens can use the
# fast partial refresh. Sizes are in pixels, as in the design boards. Fonts are named F<px><weight>:
# no letter = 400, M = 500, S = 600, B = 700, X = 800. Reader faces are RD<px> with I, B, Z (bold italic).
# Icons are drawn from the SVGs at each size and stroke width the design uses: IC<px>.
import glob, os, re, struct, sys
from PIL import Image, ImageDraw, ImageFont
import svgicon

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "fonts")
ASCII = [chr(c) for c in range(32, 127)]
# ASCII, Latin-1 Supplement and Latin Extended-A, plus the punctuation book converters keep. U+00AD is a break hint, never drawn.
CHARS = ASCII + [chr(c) for c in range(0xA1, 0x180) if c != 0xAD] + list("‘’“”‚„‹›–—…•′″€£°")
DIGITS = list("0123456789:")

DIGITS = list("0123456789:.-%°") + [" "]
JAKARTA, LIT, LITI = "PlusJakartaSans.ttf", "Literata.ttf", "Literata-Italic.ttf"
W = {"": 400, "M": 500, "S": 600, "B": 700, "X": 800}

# name, file, px, weight, optical size[, chars]
SPECS = []
for px, weights in ((20, ["", "M", "S", "B"]), (22, ["", "M", "S", "B"]), (24, ["", "M", "S", "B"]), (26, ["", "M", "S", "B"]), (28, ["", "M", "S", "B"]), (30, ["", "M", "S", "B"]), (32, "MSB")):
    for w in weights: SPECS.append((f"F{px}{w}", JAKARTA, px, W[w], 14))
SPECS += [("F14M", JAKARTA, 14, 500, 14), ("F16S", JAKARTA, 16, 600, 14)]   # the continue-reading card's caption and its chapter and percent
SPECS += [("F44B", JAKARTA, 44, 700, 24, ASCII + ["°"]), ("F52B", JAKARTA, 52, 700, 24, DIGITS)]
SPECS += [(f"F{px}X", JAKARTA, px, 800, 32, DIGITS + (list("ABCDEFGHIJKLMNOPQRSTUVWXYZ") if px == 84 else [])) for px in (72, 84, 104, 112)]   # 84 has capitals too: the initials on the sleep screen
SPECS += [(f"F{px}B", JAKARTA, px, 700, 32, DIGITS) for px in (116, 128)]   # the Home clock, landscape and portrait
# Reader typefaces: prefix, then the files for regular, italic, bold and bold italic. A variable font is one file for
# both weights; "@slant" after a file leans the upright for a family that has no italic. The order is the order of
# book::FACES in src/apps/book.h, and of the Font list in the Reading menu. Last, the regular weight and a scale: with
# no antialiasing the lighter, smaller-bodied designs come out thin beside the others, so they are drawn a little
# heavier and larger than their nominal size. "@smooth" after a file draws it antialiased at four times the size and cuts
# it at half ink, as the display sizes are: for a design whose hairlines and wedge serifs the hinted rasteriser leaves stepped.
# The last field is a font pack's id for a face that is not built in: it is written to build/fonts/<id>.v<LATIN_V>.pfp
# (write_pack) and downloaded when chosen, as the Malayalam faces are (src/sys/fontpack.h).
READER = [
    ("RD", LIT + "@smooth@grey", LITI + "@smooth@grey", LIT + "@smooth@grey", LITI + "@smooth@grey", 400, 1, None),
    ("RS", "SourceSerif4.ttf", "SourceSerif4-Italic.ttf", "SourceSerif4.ttf", "SourceSerif4-Italic.ttf", 460, 1.04, "sourceserif"),
    ("RN", "Newsreader.ttf", "Newsreader-Italic.ttf", "Newsreader.ttf", "Newsreader-Italic.ttf", 500, 1.1, "newsreader"),
    ("RP", "IBMPlexSerif-Regular.ttf@smooth@grey", "IBMPlexSerif-Italic.ttf@smooth@grey", "IBMPlexSerif-Bold.ttf@smooth@grey", "IBMPlexSerif-BoldItalic.ttf@smooth@grey", 400, 1, None),
    ("RH", "AtkinsonHyperlegible-Regular.ttf@smooth@grey", "AtkinsonHyperlegible-Italic.ttf@smooth@grey", "AtkinsonHyperlegible-Bold.ttf@smooth@grey", "AtkinsonHyperlegible-BoldItalic.ttf@smooth@grey", 400, 1, "atkinson"),
    ("RX", "Lexend.ttf", "Lexend.ttf@slant", "Lexend.ttf", "Lexend.ttf@slant", 400, 0.94, None),
]
LATIN_V = 2   # 2: four text sizes (22, 24, 28, 32); the Latin packs' version, in their names; raise it with a change to them (and in fontpack.h's LATIN)
PACKS = {}    # id: [(style, spec)]; style 0 regular, 1 italic, 2 bold, 3 bold italic
for pre, reg, ital, bold, boldital, wreg, scale, pid in READER:
    specs = []
    for px in (22, 24, 28, 32):   # reader text: the four sizes of the Reading menu
        specs += [(0, (f"{pre}{px}", reg, px, wreg, 12, CHARS, scale)), (1, (f"{pre}{px}I", ital, px, wreg, 12, CHARS, scale)), (2, (f"{pre}{px}B", bold, px, 700, 12, CHARS, scale)), (3, (f"{pre}{px}Z", boldital, px, 700, 12, CHARS, scale))]
    specs.append((2, (f"{pre}40B", bold, 40, 700, 12, CHARS, scale)))   # chapter titles
    if pid: PACKS[pid] = specs
    else: SPECS += [sp for _, sp in specs]

# icon sizes and the stroke width (in the 24-unit drawing) the design gives each; None = every icon
WEATHER = ["sun", "cloud-sun", "cloud", "cloud-fog", "cloud-drizzle", "cloud-rain", "cloud-snow", "cloud-lightning", "moon"]
ICON_SETS = [(22, 2, None), (24, 2, None), (26, 2, None), (28, 2, None), (32, 2, None), (36, 1.75, None), (40, 1.75, None), (42, 2, None),
             (44, 1.75, None), (48, 1.75, None), (56, 1.6, None), (160, 1.75, ["bird"]), (100, 1.4, WEATHER), (112, 1.4, WEATHER)]   # 160: the mark on the startup screen
BOXES = {"image", "manga-panels", "dice-5"}   # squares on the grid: see build_icons
ICONS = sorted(os.path.splitext(os.path.basename(f))[0] for f in glob.glob(os.path.join(ROOT, "icons", "*.svg")))
CODE = {n: 0xE000 + i for i, n in enumerate(ICONS)}

def load(file, px, weight, opsz, engine=ImageFont.Layout.BASIC):
    font = ImageFont.truetype(os.path.join(FONTS, file), px, layout_engine=engine)
    try: axes = font.get_variation_axes()
    except OSError: axes = []
    if axes:
        font.set_variation_by_axes([weight if a["name"] == b"Weight" else max(a["minimum"], min(a["maximum"], opsz)) if a["name"] == b"Optical size" else a["default"] for a in axes])
    return font

def pack(img, lo=128, hi=256):   # a bit for each pixel whose value is in [lo, hi)
    w, h = img.size; px = img.load(); out = bytearray()
    for y in range(h):
        for x0 in range(0, w, 8):
            b = 0
            for i in range(8): b = (b << 1) | (1 if x0 + i < w and lo <= px[x0 + i, y] < hi else 0)
            out.append(b)
    return bytes(out)

# Kerning: each pair's advance with the font's kerning (Raqm reads GPOS) minus the two advances alone, for the
# characters text uses most; pairs that round to 0 px are dropped.
NOLIG = ["-liga", "-clig", "-dlig", "-calt"]
KERN_CHARS = [chr(c) for c in range(33, 127)] + list("‘’“”–—…")
def kerns(file, px, weight, opsz, chars):
    try: font = load(file, px, weight, opsz, ImageFont.Layout.RAQM)
    except Exception: return []
    cs = [c for c in KERN_CHARS if c in chars]; adv = {c: font.getlength(c, features=NOLIG) for c in cs}; out = []
    for a in cs:
        for b in cs:
            k = round(font.getlength(a + b, features=NOLIG) - adv[a] - adv[b])
            if k: out.append((ord(a), ord(b), max(-127, min(127, k))))
    return sorted(out)

def emit(name, px, ascent, descent, cap, glyphs, bits, note, kp=(), grey=None):
    L = [f"// {note}: {len(glyphs)} glyphs, {len(bits)} bitmap bytes", f"static const Glyph {name}_g[] = {{"]
    for i in range(0, len(glyphs), 6): L.append("  " + "".join("{%d,%d,%d,%d,%d,%d,%d}," % g for g in glyphs[i:i + 6]))
    L += ["};", f"static const uint8_t {name}_b[] = {{"]
    for i in range(0, len(bits), 40): L.append("  " + ",".join(str(b) for b in bits[i:i + 40]) + ",")
    L += ["};"]
    if grey is not None:   # the edge mask: same layout and offsets as the bitmap
        L.append(f"static const uint8_t {name}_a[] = {{")
        for i in range(0, len(grey), 40): L.append("  " + ",".join(str(b) for b in grey[i:i + 40]) + ",")
        L += ["};"]
    tail = f", nullptr, {name}_a" if grey is not None else ""
    if kp:
        L.append(f"static const Kern {name}_k[] = {{")
        for i in range(0, len(kp), 10): L.append("  " + "".join("{%d,%d,%d}," % k for k in kp[i:i + 10]))
        L += ["};", f"static const Font {name} = {{{px}, {ascent}, {descent}, {cap}, {len(glyphs)}, {name}_g, {name}_b, {len(kp)}, {name}_k{tail}}};\n"]
    else: L.append(f"static const Font {name} = {{{px}, {ascent}, {descent}, {cap}, {len(glyphs)}, {name}_g, {name}_b{(", 0, nullptr" + tail) if tail else ""}}};\n")
    print(f"{name:6s} {note:44s} {len(glyphs):3d} glyphs  {len(bits):7d} bytes  {len(kp):4d} kerns")
    return L, len(bits) * (2 if grey is not None else 1) + len(glyphs) * 16 + len(kp) * 6

# Display sizes (72 px and up) are drawn antialiased at four times the size, reduced and cut at half ink, which keeps
# curves and diagonals even where the hinted 1-bit rasteriser leaves notches and stairs; the colon becomes two round dots.
def display(font4, ch, px, pad, base):
    img = Image.new("L", (px * 16, px * 16), 0); d = ImageDraw.Draw(img)
    d.text((pad * 4, base * 4), ch, font=font4, fill=255, anchor="ls")
    if ch == ":":   # each dot as a circle as wide as the original dot
        box = img.getbbox(); col = img.crop(box); rows = [y for y in range(col.height) if col.crop((0, y, col.width, y + 1)).getbbox()]
        gaps = [i for i in range(1, len(rows)) if rows[i] != rows[i - 1] + 1]; spans = [(rows[0], rows[gaps[0] - 1]), (rows[gaps[0]], rows[-1])] if gaps else [(rows[0], rows[-1])]
        img = Image.new("L", img.size, 0); d = ImageDraw.Draw(img); r = (box[2] - box[0]) / 2; cx = (box[0] + box[2]) / 2
        for a, b in spans: cy = box[1] + (a + b) / 2; d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    return img.reduce(4).point(lambda v: 255 if v >= 128 else 0)

# "@grey" (with "@smooth"): a second mask of the pixels a quarter to a half covered, drawn grey on the panels that can
# (the Sticky's one-pass text waveform). Elsewhere they are paper, and the letter is exactly the "@smooth" one.
GREY_LO = 64

def render(name, file, px, weight, opsz, chars=CHARS, scale=1):
    file, *flags = file.split("@"); slant, smooth, edges = "slant" in flags, "smooth" in flags, "grey" in flags; nominal = px; px = round(px * scale)   # drawn at px, known by its nominal size
    font = load(file, px, weight, opsz); pad = px * 2; base = int(pad * 1.5); glyphs, bits, grey = [], bytearray(), bytearray() if edges else None
    big = load(file, px * 4, weight, opsz) if px >= 72 else None
    smooth = load(file, px * 4, weight, opsz) if smooth and not big else None   # display figures: drawn smooth at 4x, then thresholded
    for ch in sorted(set(chars)):
        adv = max(1, round(font.getlength(ch)))
        if ch == " ": adv = max(adv, -(-px * 27 // 100))
        if big: img = display(big, ch, px, pad, base)
        elif smooth:
            img = Image.new("L", (px * 16, px * 16), 0); ImageDraw.Draw(img).text((pad * 4, base * 4), ch, font=smooth, fill=255, anchor="ls")
            img = img.reduce(4)
            if not edges: img = img.point(lambda v: 255 if v >= 128 else 0)   # "@grey" keeps the levels: ink from half, an edge from GREY_LO
        else:
            img = Image.new("L", (px * 4, px * 4), 0); d = ImageDraw.Draw(img); d.fontmode = "1"
            d.text((pad, base), ch, font=font, fill=255, anchor="ls")
            if slant: img = img.transform(img.size, Image.AFFINE, (1, 0.19, -0.19 * base, 0, 1, 0), Image.NEAREST)   # lean about the baseline
        box = (img.point(lambda v: 255 if v >= GREY_LO else 0) if edges else img).getbbox()
        if not box: glyphs.append((ord(ch), adv, 0, 0, 0, 0, 0)); continue
        glyphs.append((ord(ch), adv, box[0] - pad, base - box[1], box[2] - box[0], box[3] - box[1], len(bits))); bits += pack(img.crop(box))
        if edges: grey += pack(img.crop(box), GREY_LO, 128)
    by = {g[0]: g for g in glyphs}; ascent, descent = font.getmetrics()   # the line box CSS centres text in
    cap = by[ord("H")][3] if ord("H") in by else by[ord("0")][3]
    kp = kerns(file, px, weight, opsz, chars) if len(chars) > len(DIGITS) else []
    return name, nominal, ascent, descent, cap, glyphs, bits, f"{file} {px} px weight {weight}" + (" grey edges" if edges else ""), kp, grey

def build(*spec): return emit(*render(*spec))

# A Latin font pack: the fonts of one reading face as they would be built in, for the device to read in whole.
#   "PFP1", count (uint16), 1 (uint16: Latin; a Malayalam pack has 0 here), 16 bytes of zero
#   count entries of 32 bytes: style (uint8: 0 regular, 1 italic, 2 bold, 3 bold italic), flags (uint8: 1, an edge
#     mask follows the bitmaps), px (uint16), ascent, descent, cap (int16), glyphs, kerning pairs (uint16), offsets of
#     the glyph table, the bitmaps, their length, the kerning table (uint32), 2 bytes of zero
#   glyph tables: struct Glyph (src/gfx/font.h), 16 bytes each, sorted by codepoint, 4-byte aligned; kerning tables:
#     struct Kern, 6 bytes each (a, b, k, a zero), sorted by a then b. All little-endian.
def pack_name(pid): return f"{pid}.v{LATIN_V}.pfp"
def write_pack(pid, specs):
    tables = [(style, render(*spec)) for style, spec in specs]
    head = 24 + 32 * len(tables); body = bytearray(); entries = []
    def put(b, align=4):
        while (head + len(body)) % align: body.append(0)
        o = head + len(body); body.extend(b); return o
    for style, (name, px, ascent, descent, cap, glyphs, bits, note, kp, grey) in tables:
        go = put(b"".join(struct.pack("<HHhhHHI", *g) for g in glyphs))
        ko = put(b"".join(struct.pack("<HHbx", *k) for k in kp), 2)
        bo = put(bytes(bits) + bytes(grey or b""), 1)
        entries.append(struct.pack("<BBHhhhHHIIIIxx", style, 1 if grey is not None else 0, px, ascent, descent, cap, len(glyphs), len(kp), go, bo, len(bits), ko))
    data = b"PFP1" + struct.pack("<HH", len(tables), 1) + bytes(16) + b"".join(entries) + bytes(body)
    os.makedirs(os.path.join(ROOT, "build", "fonts"), exist_ok=True); dst = os.path.join(ROOT, "build", "fonts", pack_name(pid))
    with open(dst, "wb") as o: o.write(data)
    print(f"{dst}: {len(data)} bytes")

def build_icons(px, stroke, only):
    glyphs, bits = [], bytearray()
    for n in ICONS:
        if only and n not in only: continue
        inner = re.search(r"<svg[^>]*>(.*)</svg>", open(os.path.join(ROOT, "icons", n + ".svg")).read(), re.S).group(1)
        # A box drawn on the 24 grid has its lines centred between two pixels at most sizes, where a stroke of 2.9 px
        # comes out as 2 (each side just under half covered) while curves beside it come out as 3. Those icons are
        # drawn half a pixel over when the stroke is not a whole number of pixels, and so keep their weight.
        wpx = stroke * px / 24; shift = 0.5 if n in BOXES and abs(wpx - round(wpx)) > 0.2 else 0.0
        img = svgicon.render(inner, px, stroke, shift).point(lambda v: 255 if v >= 128 else 0)
        glyphs.append((CODE[n], px, 0, px, px, px, len(bits))); bits += pack(img)   # the full square, so icons centre as drawn
    return emit(f"IC{px}", px, px, 0, px, glyphs, bits, f"icons {px} px stroke {stroke}")

def main():
    lines = ["// Generated by tools/fontgen.py from fonts/ (OFL) and icons/ (Lucide, ISC). Do not edit.", "#pragma once", '#include "font.h"', "", "// icons as UTF-8 strings"]
    for n in ICONS: lines.append(f'#define IC_{n.upper().replace("-", "_")} "' + "".join(f"\\x{b:02X}" for b in chr(CODE[n]).encode()) + '"')
    lines.append(""); total = 0
    for spec in SPECS: L, n = build(*spec); lines += L; total += n
    for px, stroke, only in ICON_SETS: L, n = build_icons(px, stroke, only); lines += L; total += n
    with open(os.path.join(ROOT, "src", "gfx", "fonts_data.h"), "w") as f: f.write("\n".join(lines))
    print(f"total {total} bytes -> src/gfx/fonts_data.h")

if __name__ == "__main__":
    if sys.argv[1:] == ["--names"]: print(" ".join(pack_name(p) for p in PACKS))   # for the Makefile
    elif sys.argv[1:] == ["--packs"]:
        for pid, specs in PACKS.items(): write_pack(pid, specs)
    else: main()
