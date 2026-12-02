#!/usr/bin/env python3
# The sample photos in sim-data/flash/photos: drawn shapes, so nothing in the repository is anyone's picture.
# Twelve JPEGs of several shapes and sizes; number 11 is stored sideways with an EXIF tag saying so, and number 12 is
# a progressive JPEG, which the Sticky's decoder cannot read, so the "can't be shown" state has a file to show it.
import math, os, random
from PIL import Image, ImageDraw
OUT = os.path.join(os.path.dirname(__file__), "..", "sim-data", "flash", "photos")
random.seed(4)
def scene(w, h, k):
    im = Image.new("L", (w, h), 0); d = ImageDraw.Draw(im)
    for y in range(h): d.line([(0, y), (w, y)], fill=int(90 + 150 * (1 - y / h)) if y < h * 0.6 else int(60 + 60 * (y / h)))
    if k % 3 == 0:
        d.ellipse([w * 0.6, h * 0.12, w * 0.6 + h * 0.22, h * 0.34], fill=250)
        for i in range(5):
            x = w * (i * 0.25 - 0.1); d.polygon([(x, h * 0.6), (x + w * 0.2, h * (0.3 + 0.05 * (i % 2))), (x + w * 0.42, h * 0.6)], fill=40 + i * 18)
    elif k % 3 == 1:
        for i in range(14):
            x = random.random() * w; y = random.random() * h; r = random.random() * min(w, h) * 0.18 + 20; d.ellipse([x - r, y - r, x + r, y + r], fill=random.randrange(256))
    else:
        for i in range(9):
            x = w * i / 9; d.rectangle([x, h * (0.25 + 0.3 * math.sin(i)), x + w / 9 - 8, h], fill=30 + i * 24)
        d.ellipse([w * 0.1, h * 0.08, w * 0.3, h * 0.08 + w * 0.2], fill=235)
    return im.convert("RGB")
SPECS = [("hills", 1600, 1200), ("circles", 1200, 1600), ("city", 2000, 1125), ("hills-wide", 2400, 1000), ("circles-square", 1400, 1400), ("city-tall", 1080, 1920),
         ("hills", 1600, 1200), ("circles", 1600, 1200), ("city", 1600, 1200), ("hills-tall", 1200, 1600)]
os.makedirs(OUT, exist_ok=True)
for k, (n, w, h) in enumerate(SPECS): scene(w, h, k).save(os.path.join(OUT, "sample-%02d-%s.jpg" % (k + 1, n)), quality=85)
ex = Image.Exif(); ex[0x0112] = 6   # "turn a quarter clockwise to show"
scene(1600, 1200, 3).rotate(90, expand=True).save(os.path.join(OUT, "sample-11-turned.jpg"), quality=85, exif=ex)
scene(1600, 1200, 4).save(os.path.join(OUT, "sample-12-progressive.jpg"), quality=85, progressive=True)
