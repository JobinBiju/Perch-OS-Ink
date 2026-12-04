#!/usr/bin/env python3
# The sample manga pages in sim-data/manga, which the tests' stand-in Worker hands out: drawn panels, bubbles and
# screentone, so nothing in the repository is anyone's art. Each is what the Worker sends a board, grey pixels: "PG",
# 4 bits a pixel, flags 0, width and height (little-endian), rows top to bottom, the left pixel in the high bits.
# Half the Worker's width, to keep the repository small (the board scales them up as it would scale a real page down).
# page.pg is an upright page, spread.pg a page wider than it is tall, cover.pg a cover; imported.jpg is a page as the
# Portal sends one from an imported file: a grey baseline JPEG.
import os, random
from PIL import Image, ImageDraw, ImageFont
HERE = os.path.dirname(__file__); OUT = os.path.join(HERE, "..", "sim-data", "manga")
FONT = os.path.join(HERE, "..", "fonts", "AtkinsonHyperlegible-Bold.ttf")
random.seed(7)

def tone(d, box, step):   # screentone: a grid of dots
    x0, y0, x1, y1 = box
    for y in range(int(y0), int(y1), step):
        for x in range(int(x0) + (y // step % 2) * step // 2, int(x1), step): d.ellipse([x, y, x + step * 0.35, y + step * 0.35], fill=60)

def bubble(d, cx, cy, w, h, words, font):
    d.ellipse([cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2], fill=255, outline=0, width=4)
    d.multiline_text((cx, cy), words, font=font, fill=0, anchor="mm", align="center", spacing=4)

def page(w, h, label):
    im = Image.new("L", (w, h), 238); d = ImageDraw.Draw(im); font = ImageFont.truetype(FONT, max(18, w // 30)); m = w // 20
    rows = [(m, h * 0.36), (h * 0.36 + m / 2, h * 0.66), (h * 0.66 + m / 2, h - m)]; n = 0
    for r, (y0, y1) in enumerate(rows):
        cuts = [m, w - m] if r == 1 else [m, w * 0.55, w - m]
        for i in range(len(cuts) - 1):
            x0, x1 = cuts[i] + (m / 4 if i else 0), cuts[i + 1] - (m / 4 if i < len(cuts) - 2 else 0)
            d.rectangle([x0, y0, x1, y1], fill=255, outline=0, width=5); n += 1
            if (r + i) % 2: tone(d, (x0 + 6, y0 + (y1 - y0) * 0.55, x1 - 6, y1 - 6), 10)
            d.polygon([(x0 + (x1 - x0) * 0.2, y1 - 6), (x0 + (x1 - x0) * 0.35, y0 + (y1 - y0) * 0.5), (x0 + (x1 - x0) * 0.5, y1 - 6)], fill=30)
            bubble(d, x0 + (x1 - x0) * 0.62, y0 + (y1 - y0) * 0.3, (x1 - x0) * 0.5, (y1 - y0) * 0.36, "%s\npanel %d" % (label, n), font)
    return im

def pg(im, path):   # 4 bits a pixel, 0 black
    im = im.convert("L"); w, h = im.size; px = im.tobytes(); out = bytearray(b"PG" + bytes((4, 0)) + w.to_bytes(2, "little") + h.to_bytes(2, "little"))
    for y in range(h):
        row = [px[y * w + x] * 15 // 255 for x in range(w)] + [15]
        out += bytes(row[x] << 4 | row[x + 1] for x in range(0, w, 2))
    open(path, "wb").write(out)

os.makedirs(OUT, exist_ok=True)
pg(page(800, 1136, "SAMPLE").resize((400, 568), Image.LANCZOS), os.path.join(OUT, "page.pg"))
pg(page(800, 568, "SPREAD").resize((400, 284), Image.LANCZOS), os.path.join(OUT, "spread.pg"))
cov = Image.new("L", (256, 364), 200); d = ImageDraw.Draw(cov); tone(d, (0, 0, 256, 364), 14)
d.rectangle([16, 230, 240, 340], fill=255, outline=0, width=4)
d.text((128, 285), "Sample\nSeries", font=ImageFont.truetype(FONT, 34), fill=0, anchor="mm", align="center")
pg(cov.resize((128, 182), Image.LANCZOS), os.path.join(OUT, "cover.pg"))
page(800, 1136, "IMPORT").resize((400, 568), Image.LANCZOS).convert("L").save(os.path.join(OUT, "imported.jpg"), quality=80, progressive=False)
