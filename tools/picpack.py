# The picture pack beside a book, name.img: shared by book_convert.py and sample_book.py. The layout is described at
# the top of book_convert.py.
import struct

def packbits(row):
    out = bytearray(); i = 0; n = len(row)
    while i < n:
        j = i + 1
        while j < n and row[j] == row[i] and j - i < 128: j += 1
        if j - i >= 3: out += bytes((257 - (j - i), row[i])); i = j; continue
        k = i   # a literal run, up to the next three equal bytes
        while k < n and k - i < 128 and not (k + 2 < n and row[k] == row[k + 1] == row[k + 2]): k += 1
        out += bytes((k - i - 1,)) + row[i:k]; i = k
    return bytes(out)

# a PIL image as (width, height, packed rows): scaled down to fit max_w x max_h, never up, then four greys
def pack(im, max_w, max_h):
    from PIL import Image
    if im.mode in ("RGBA", "LA", "P"): im = im.convert("RGBA"); bg = Image.new("RGBA", im.size, "white"); bg.alpha_composite(im); im = bg
    im = im.convert("L"); w, h = im.size
    k = min(1, max_w / w, max_h / h)
    if k < 1: w, h = max(1, int(w * k + 0.5)), max(1, int(h * k + 0.5)); im = im.resize((w, h), Image.LANCZOS)
    im = im.point(lambda v: max(0, min(255, (v - 16) * 255 // 216)))   # scans: near-white to paper, near-black to ink
    pal = Image.new("P", (1, 1)); pal.putpalette([v for g in (0, 85, 170, 255) for v in (g, g, g)] + [0] * (252 * 3))
    px = im.convert("RGB").quantize(palette=pal, dither=Image.Dither.FLOYDSTEINBERG).tobytes()
    data = bytearray(); stride = (w + 3) // 4
    for y in range(h):
        r = px[y * w:(y + 1) * w] + b"\x03" * (stride * 4 - w)
        data += packbits(bytes(r[i] << 6 | r[i + 1] << 4 | r[i + 2] << 2 | r[i + 3] for i in range(0, stride * 4, 4)))
    return w, h, bytes(data)

# entries: (anchor, width, height, offset in blob, length), in reading order
def write(path, entries, blob):
    base = 8 + 16 * len(entries)
    with open(path, "wb") as o:
        o.write(b"PI" + struct.pack("<BBHH", 1, 2, len(entries), 0))
        for at, w, h, off, n in entries: o.write(struct.pack("<IHHII", at, w, h, base + off, n))
        o.write(blob)
