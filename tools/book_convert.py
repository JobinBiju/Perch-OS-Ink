# Convert an EPUB into the text format the Perch reader uses.
# Usage: python tools/book_convert.py "book.epub" [out.txt]     (default: sim-data/flash/books/<name>.txt)
# Output: "\x02Title\nAuthor\n", then chapters starting with a line "\x01<title>", one paragraph per line.
# UTF-8 limited to the board's fonts (ASCII, Latin-1, Latin Extended-A, common punctuation) and Malayalam, which the
# reader sets in a downloaded font (src/sys/fontpack.h); English text gets
# soft hyphens (U+00AD) at the break points of the hyph-utf8 en-US patterns in tools/hyph-en-us.txt.
# The book's pictures go into one pack beside it, <name>.img, as the portal's convert.js makes it: each scaled to fit the
# portrait page (416 x 672) in the panel's four greys, with the place in the text it belongs. The text itself carries
# no trace of them, so every Perch reads the same bytes and places, bookmarks and highlights mean the same everywhere.
#   "PI", version 1, bits per pixel 2, count (uint16), 0 (uint16); then count entries of 16 bytes, in reading order:
#   anchor (uint32: the byte offset in the .txt of the paragraph the picture comes before, or of its chapter's end),
#   width, height (uint16), offset and length of its pixels in this file (uint32). All little-endian.
#   Pixels: rows top to bottom, 4 pixels a byte, leftmost in the top two bits, 0 black to 3 white; each row
#   PackBits-compressed on its own (n < 128: n + 1 bytes follow as they are; n > 128: the next byte 257 - n times).
import sys, re, html, zipfile, posixpath, unicodedata, os

src = sys.argv[1]
dst = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "sim-data", "flash", "books", os.path.splitext(os.path.basename(src))[0] + ".txt")
z = zipfile.ZipFile(src)

container = z.read("META-INF/container.xml").decode()
opf_path = re.search(r'full-path="([^"]+)"', container).group(1)
base = posixpath.dirname(opf_path)
opf = z.read(opf_path).decode("utf-8", "replace")
title = html.unescape(re.search(r"<dc:title[^>]*>(.*?)</dc:title>", opf, re.S).group(1)).strip()
author = html.unescape((re.search(r"<dc:creator[^>]*>(.*?)</dc:creator>", opf, re.S) or [None, ""])[1]).strip()

items = {m.group(1): m.group(2) for m in re.finditer(r'<item[^>]*?id="([^"]+)"[^>]*?href="([^"]+)"', opf)}
items.update({m.group(2): m.group(1) for m in re.finditer(r'<item[^>]*?href="([^"]+)"[^>]*?id="([^"]+)"', opf)})
spine = [items[i] for i in re.findall(r'<itemref[^>]*idref="([^"]+)"', opf) if i in items]
spine = [posixpath.normpath(posixpath.join(base, h)) for h in spine]

# chapter titles from the NCX, keyed by file
toc = {}
ncx = next((n for n in z.namelist() if n.endswith(".ncx")), None)
if ncx:
    for m in re.finditer(r"<navPoint.*?<text>(.*?)</text>.*?<content src=\"([^\"#]+)", z.read(ncx).decode("utf-8", "replace"), re.S):
        f = posixpath.normpath(posixpath.join(posixpath.dirname(ncx), m.group(2)))
        toc.setdefault(f, re.sub(r"\s+", " ", html.unescape(m.group(1))).strip())

MAP = {"\u00A0": " ", "\u2011": "-", "\u2010": "-", "\u2212": "-", "\u00AD": "", "\u200B": "", "\uFEFF": "", "\t": " "}
KEEP = set("‘’“”‚„‹›–—…•′″€£")
def clean(s):
    o = []
    for c in unicodedata.normalize("NFC", s):
        if c in MAP: o.append(MAP[c]); continue
        k = ord(c)
        if 32 <= k < 127 or 0xA1 <= k < 0x180 or 0xD00 <= k < 0xD80 or k in (0x200C, 0x200D) or c in KEEP or c in "\n\x03\x04": o.append(c); continue   # Malayalam too, with its joiners
        if k < 0xA1: continue
        o.extend(b for b in unicodedata.normalize("NFKD", c) if 32 <= ord(b) < 127)
    return "".join(o)

from hyphen import hyphenate
lang = (re.search(r"<dc:language[^>]*>(.*?)</dc:language>", opf, re.S) or [None, "en"])[1].strip().lower()
hyph = hyphenate if lang.startswith("en") else (lambda p: p)

IMG_TAG = re.compile(r'<(?:img|image)\b[^>]*?\b(?:src|xlink:href|href)\s*=\s*"([^"]+)"[^>]*>', re.I)
def paragraphs(doc, page=""):   # the page's paragraphs in order; a picture is ("img", its path in the zip)
    doc = re.sub(r"<(style|script|head)\b.*?</\1>", "", doc, flags=re.S | re.I)
    doc = IMG_TAG.sub(lambda m: "\n\x05" + m.group(1) + "\n", doc)
    doc = re.sub(r"<br\s*/?>", "\n", doc, flags=re.I)
    doc = re.sub(r"</?(em|i|cite)\b[^>]*>", "\x03", doc, flags=re.I)                  # italic on/off
    doc = re.sub(r"</?(strong|b)\b[^>]*>", "\x04", doc, flags=re.I)                   # bold on/off
    doc = re.sub(r"<h[1-6]\b[^>]*>", "\n\x04", doc, flags=re.I); doc = re.sub(r"</h[1-6]>", "\x04\n", doc, flags=re.I)   # headings inside a chapter
    doc = re.sub(r"</(p|div|li|tr|blockquote|dd|dt)>", "\n", doc, flags=re.I)
    doc = re.sub(r"<[^>]+>", "", doc)
    out = []
    for p in html.unescape(doc).split("\n"):
        if p.startswith("\x05"): out.append(("img", posixpath.normpath(posixpath.join(posixpath.dirname(page), p[1:].strip())))); continue
        p = re.sub(r"\s+", " ", clean(p)).strip()
        if not re.sub(r"[\x03\x04]", "", p).strip(): continue
        p = p.replace("\x03\x03", "").replace("\x04\x04", "")
        for t in "\x03\x04":
            if p.count(t) % 2: p = p[:-1] if p.endswith(t) else p + t   # styles end with the paragraph
        out.append(p)
    return out

def is_text(p): return isinstance(p, str)
chapters = []   # [title, [paragraphs and pictures]]
for f in spine:
    if f not in z.namelist(): continue
    paras = paragraphs(z.read(f).decode("utf-8", "replace"), f)
    first = next((p for p in paras if is_text(p)), "")
    if f not in toc and re.sub(r"[\x03\x04]", "", first).lower() in ("contents", "table of contents"): continue  # skip the TOC page
    if f in toc: chapters.append([re.sub(r"[\x03\x04]", "", clean(toc[f])), []])
    if not chapters:
        if not paras: continue
        chapters.append([clean(title), []])
    chapters[-1][1].extend(hyph(p) if is_text(p) else p for p in paras)
# a chapter with no text is dropped; its pictures open the next one (or close the last)
kept, pending = [], []
for t, ps in chapters:
    if not any(is_text(p) for p in ps): pending += ps; continue
    kept.append([t, pending + ps]); pending = []
if kept: kept[-1][1] += pending
chapters = kept

pictures = []   # (anchor, zip path)
with open(dst, "w", encoding="utf-8", newline="") as o:
    head = "\x02" + clean(title) + "\n" + clean(author) + "\n"; o.write(head); at = len(head.encode())
    for t, ps in chapters:
        o.write("\x01" + t + "\n"); at += len(("\x01" + t + "\n").encode())
        for p in ps:
            if is_text(p): o.write(p + "\n"); at += len((p + "\n").encode())
            else: pictures.append((at, p[1]))
    for c in chapters: c[1] = [p for p in c[1] if is_text(p)]
# cover sidecar: "PC", width, height, then 160x240 RGB565 little-endian pixels, as the portal's convert.js makes it;
# the board scales it to each tile and rounds the corners itself. Same lookup as convert.js.
def first_image(page):
    try: x = z.read(page).decode("utf-8", "replace")
    except KeyError: return None
    m = re.search(r'<(?:img|image)\b[^>]*?\b(?:src|xlink:href|href)="([^"]+)"', x, re.I)
    return posixpath.normpath(posixpath.join(posixpath.dirname(page), html.unescape(m.group(1)))) if m else None
def cover_path():
    IMG = re.compile(r"\.(jpe?g|png|gif|webp|bmp)$", re.I)
    m = re.search(r'<item\b[^>]*\bproperties="[^"]*\bcover-image\b[^"]*"[^>]*\bhref="([^"]+)"', opf) or re.search(r'<item\b[^>]*\bhref="([^"]+)"[^>]*\bproperties="[^"]*\bcover-image\b', opf)
    if m: return posixpath.normpath(posixpath.join(base, html.unescape(m.group(1))))
    m = re.search(r'<meta\b[^>]*\bname="cover"[^>]*\bcontent="([^"]+)"', opf) or re.search(r'<meta\b[^>]*\bcontent="([^"]+)"[^>]*\bname="cover"', opf)
    if m and m.group(1) in items:
        p = posixpath.normpath(posixpath.join(base, html.unescape(items[m.group(1)])))
        if IMG.search(p): return p
        if (i := first_image(p)): return i
    m = re.search(r'<reference\b[^>]*\btype="cover"[^>]*\bhref="([^"#]+)', opf) or re.search(r'<reference\b[^>]*\bhref="([^"#]+)[^>]*\btype="cover"', opf)
    if m:
        p = posixpath.normpath(posixpath.join(base, html.unescape(m.group(1))))
        if (i := p if IMG.search(p) else first_image(p)): return i
    return first_image(spine[0]) if spine else None
def write_cover(path, out):
    from PIL import Image, ImageOps
    import io
    W, H = 160, 240
    im = ImageOps.fit(Image.open(io.BytesIO(z.read(path))).convert("RGB"), (W, H), Image.LANCZOS)
    px = im.load(); data = bytearray([0x50, 0x43, W, H])
    for y in range(H):
        for x in range(W):
            r, g, b = px[x, y]; v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            if v == 0xF81F: v = 0xF81E   # the old transparent key
            data += bytes((v & 0xFF, v >> 8))
    open(out, "wb").write(data)
    # the large cover for the sleep screen: "PL", width and height (16-bit little-endian), 8-bit grey, 480x720
    import struct
    LW, LH = 480, 720
    big = ImageOps.fit(Image.open(io.BytesIO(z.read(path))).convert("L"), (LW, LH), Image.LANCZOS)
    open(out[:-4] + ".cvl", "wb").write(b"PL" + struct.pack("<HH", LW, LH) + big.tobytes())
cov = None
try:
    cov = cover_path()
    if cov and cov in z.namelist():
        write_cover(cov, re.sub(r"\.txt$", "", dst) + ".cov")
    else: cov = None
except Exception as e:
    print(f"cover skipped: {e}"); cov = None

# the pictures: name.img (the layout is at the top of this file)
import picpack
PIC_W, PIC_H, PIC_MIN = 416, 672, 32
def picture(path):   # (width, height, packed rows) or None for one that is missing, unreadable or too small to matter
    from PIL import Image
    import io
    import urllib.parse
    try: im = Image.open(io.BytesIO(z.read(path if path in z.namelist() else urllib.parse.unquote(path)))); im.load()
    except Exception: return None
    if im.width < PIC_MIN or im.height < PIC_MIN: return None
    return picpack.pack(im, PIC_W, PIC_H)
def write_pictures(out):
    done, entries, blob = {}, [], bytearray()
    for at, path in pictures:
        if path == cov: continue   # the cover has its own files
        if path not in done:
            pic = picture(path); done[path] = None if pic is None else (pic[0], pic[1], len(blob), len(pic[2]))
            if pic: blob += pic[2]
        if done[path]: entries.append((at,) + done[path])
    if not entries:
        if os.path.exists(out): os.remove(out)
        return 0
    picpack.write(out, entries, blob)
    return len(entries)
npic = write_pictures(re.sub(r"\.txt$", "", dst) + ".img")
if npic: print(f"{npic} pictures -> {re.sub(r'.txt$', '', dst)}.img ({os.path.getsize(re.sub(r'.txt$', '', dst) + '.img') // 1024} KB)")

size = sum(len(p) + 1 for _, ps in chapters for p in ps)
print(f"{title} by {author}: {len(chapters)} chapters, {size} bytes -> {dst}" + (f", cover -> {re.sub(r'.txt$', '', dst)}.cov" if cov else ", no cover"))
for t, ps in chapters: print(f"  {t[:50]:50s} {sum(len(p) for p in ps):>7d}")
