# Make the Malayalam font packs the reader downloads: one file per typeface, build/fonts/<id>.v<version>.pfp.
# The version is in the name so a changed pack reaches devices that have the old one; each face has its own (FACES), so
# a change to one face is fetched only by those who read in it. Raise it here and in
# src/sys/fontpack.h together, and a device fetches the new file and drops the old.
# Usage: python3 tools/mlfont.py [id ...]      (default: every face in FACES)
#
# Malayalam is shaped (vowel signs drawn before their consonant, conjuncts, chillus), so the reader draws glyphs, not
# characters: HarfBuzz on the device turns a run of text into glyph ids and positions with the font's own tables, and
# the glyphs are drawn from bitmaps kept by glyph id. A pack holds both, for a regular and a bold weight:
#   "PFP1", count (uint16), 0 (uint16)
#   shaping tables of the regular and of the bold: offset, length (uint32 each, regular first): a TrueType file with
#     its outlines and hinting taken out, for hb_face_create
#   count entries of 24 bytes: bold (uint8), flags (uint8), px (uint16), ascent, descent, cap (int16), glyphs (uint16),
#     offset of the glyph table, offset and length of the bitmaps (uint32). Flags 1: the bitmaps are followed by as many
#     bytes again, the edge mask (fontgen.py "@grey"): the pixels a quarter to half covered, laid out as the bitmaps.
#   each glyph table: one 16-byte record per glyph id in order, as struct Glyph in src/gfx/font.h (code = glyph id,
#     advance, dx, dy, w, h, bitmap offset), 4-byte aligned; the bitmaps 1-bit, rows padded to whole bytes.
# All little-endian. Glyphs are drawn smooth, as fontgen.py's "@smooth": antialiased at four times the size and cut at
# half ink. There is no italic: italic text is set upright, and bold italic in the bold.
import os, sys, struct, io, tempfile
from PIL import Image, ImageDraw, ImageFont
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "fonts")
OUT = os.path.join(ROOT, "build", "fonts")
# versions: 2, the regular drawn heavier, so thin strokes and joins hold at the small sizes; 3, wide conjuncts whole;
# 4, grey edges (Noto Serif Malayalam); then each one up, four text sizes (22, 24, 28, 32)
GREY_LO = 64
# id: name, regular file, bold file (the same variable file for both), the regular's weight, how much ink a pixel
# needs (of 255), the pack's version and whether it has edges. At weight 400 cut at half, Malayalam's thin joins come out a pixel wide in some places and two in
# others, which reads as holes at 22 and 26 px: the regular is drawn at 500 instead, or for Manjari (a fixed regular)
# cut at a third. The bold is 700 cut at half.
FACES = {
    "manjari": ("Manjari", "Manjari-Regular.ttf", "Manjari-Bold.ttf", 400, 85, 4, False),
    "anek": ("Anek Malayalam", "AnekMalayalam[wdth,wght].ttf", "AnekMalayalam[wdth,wght].ttf", 500, 128, 4, False),
    "arima": ("Arima", "Arima[wght].ttf", "Arima[wght].ttf", 500, 128, 4, False),
    "notoserif": ("Noto Serif Malayalam", "NotoSerifMalayalam[wght].ttf", "NotoSerifMalayalam[wght].ttf", 500, 128, 5, True),
}
SIZES = {False: (22, 24, 28, 32), True: (22, 24, 28, 32, 40)}   # the reader's four text sizes; bold also the 40 px chapter titles
PUA = 0xE000   # glyph id g is drawn through a copy of the font that maps U+E000 + g to it

def instance(path, weight):
    f = TTFont(path)
    if "fvar" in f:
        axes = {a.axisTag: (weight if a.axisTag == "wght" else a.defaultValue) for a in f["fvar"].axes}
        f = instancer.instantiateVariableFont(f, axes)
    return f

def shaping(f):   # the tables HarfBuzz shapes with, and the names, which carry the copyright and licence; no outlines or hints
    g = TTFont(io.BytesIO(save(f)))
    for t in ("glyf", "loca", "gvar", "CFF ", "CFF2", "fpgm", "prep", "cvt ", "gasp", "hdmx", "LTSH", "VDMX", "DSIG", "STAT", "meta", "kern", "vhea", "vmtx", "MVAR", "HVAR"):
        if t in g: del g[t]
    g["post"].formatType = 3.0
    return save(g)

def save(f):
    b = io.BytesIO(); f.save(b); return b.getvalue()

def drawable(f):   # a copy whose cmap reaches every glyph id through the private use area
    g = TTFont(io.BytesIO(save(f))); order = g.getGlyphOrder()
    for t in g["cmap"].tables:
        if t.isUnicode(): t.cmap.update({PUA + i: n for i, n in enumerate(order)})
    path = tempfile.mktemp(suffix=".ttf"); g.save(path); return path, len(order)

def pack(img, lo=128, hi=256):   # a bit for each pixel whose value is in [lo, hi)
    w, h = img.size; px = img.load(); out = bytearray()
    for y in range(h):
        for x0 in range(0, w, 8):
            b = 0
            for i in range(8): b = (b << 1) | (1 if x0 + i < w and lo <= px[x0 + i, y] < hi else 0)
            out.append(b)
    return bytes(out)

def table(path, n, px, cut=128, edges=False):
    font, big = ImageFont.truetype(path, px), ImageFont.truetype(path, px * 4)
    # each glyph is drawn on a canvas 3 em to the left of its pen and 5 em to the right (ജ്ഞ is some 2.4 em wide), and
    # one that touches the edge stops the build rather than go out cut short
    pad = px * 3; base = px * 3; W = px * 8; glyphs, bits, grey = [], bytearray(), bytearray()
    lo = min(GREY_LO, cut) if edges else cut   # what an edge pixel needs
    for gid in range(n):
        ch = chr(PUA + gid); adv = max(0, round(font.getlength(ch)))
        img = Image.new("L", (W * 4, W * 4), 0); ImageDraw.Draw(img).text((pad * 4, base * 4), ch, font=big, fill=255, anchor="ls")
        img = img.reduce(4); box = img.point(lambda v: 255 if v >= lo else 0).getbbox()
        if box and (box[0] == 0 or box[1] == 0 or box[2] == W or box[3] == W): raise SystemExit(f"glyph {gid} at {px} px reaches the edge of its canvas")
        if not box: glyphs.append((gid, adv, 0, 0, 0, 0, 0)); continue
        glyphs.append((gid, adv, box[0] - pad, base - box[1], box[2] - box[0], box[3] - box[1], len(bits))); bits += pack(img.crop(box), cut)
        if edges: grey += pack(img.crop(box), lo, cut)
    ascent, descent = font.getmetrics()
    return ascent, descent, glyphs, bytes(bits), bytes(grey) if edges else None

def build(fid):
    name, reg, bold, wreg, creg, version, edges = FACES[fid]; shapes, tables = [], []
    for heavy, file in ((False, reg), (True, bold)):
        f = instance(os.path.join(FONTS, file), 700 if heavy else wreg); shapes.append(shaping(f))
        path, n = drawable(f); cmap = f.getBestCmap(); h = cmap.get(ord("H")); order = f.getGlyphOrder(); hid = order.index(h) if h else 0
        for px in SIZES[heavy]:
            ascent, descent, glyphs, bits, grey = table(path, n, px, 128 if heavy else creg, edges); cap = glyphs[hid][5] if hid else px * 7 // 10
            tables.append((heavy, px, ascent, descent, cap, glyphs, bits, grey)); print(f"{fid:10s} {'bold' if heavy else 'regular':7s} {px:2d} px  {n:4d} glyphs  {len(bits):7d} bitmap bytes")
        os.remove(path)
    head = 8 + 16 + 24 * len(tables); body = bytearray(); offs = []
    def put(b, align=4):
        while (head + len(body)) % align: body.append(0)
        o = head + len(body); body.extend(b); return o
    so = [(put(s), len(s)) for s in shapes]; entries = []
    for heavy, px, ascent, descent, cap, glyphs, bits, grey in tables:
        go = put(b"".join(struct.pack("<HHhhHHI", *g) for g in glyphs)); bo = put(bits + (grey or b""), 1)
        entries.append(struct.pack("<BBHhhhHIII", heavy, 1 if grey else 0, px, ascent, descent, cap, len(glyphs), go, bo, len(bits)))
    data = b"PFP1" + struct.pack("<HH", len(tables), 0) + struct.pack("<IIII", so[0][0], so[0][1], so[1][0], so[1][1]) + b"".join(entries) + bytes(body)
    os.makedirs(OUT, exist_ok=True); dst = os.path.join(OUT, name_of(fid))
    with open(dst, "wb") as o: o.write(data)
    print(f"{dst}: {len(data)} bytes")

def name_of(fid): return f"{fid}.v{FACES[fid][5]}.pfp"

if __name__ == "__main__":
    if sys.argv[1:] == ["--names"]: print(" ".join(name_of(f) for f in FACES))   # for the Makefile
    else:
        for fid in sys.argv[1:] or FACES: build(fid)
