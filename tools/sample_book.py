# Writes the sample book that ships with Perch OS (sim-data/flash/books/welcome.txt), hyphenated like a converted one.
# Usage: python tools/sample_book.py     \x03 toggles italic, \x04 bold.
import os
from hyphen import hyphenate

TITLE, AUTHOR = "Welcome to Perch", "Perch OS"
CHAPTERS = [
    ('1 Turning pages', [
        'This short guide is the sample book that ships with Perch OS. It is here so that the Library is never empty, and so that there is something to read while you load your own books.',
        'To turn a page, tap the right third of the screen, swipe left, or press the \x04Next\x04 button. To go back, tap the left third, swipe right, or press \x04Prev\x04. The buttons are the quickest way to read with one hand, and they work even when the touch panel is switched off to save power.',
        'Tap the middle of the page to open the reading menu. From there you can change the text size and the line spacing, jump to another chapter, and lock the page so that it keeps its orientation when you lie down with the device.',
        'Press \x04Select\x04 to close the book. Your place is saved when you leave, when you open the menu, and whenever you cross into a new chapter, so there is no need to remember the page number.',
        'Pages are laid out one chapter at a time. Each paragraph is broken into lines as a whole rather than word by word, which keeps the spacing between words even and avoids the rivers of white that simple wrapping leaves in justified text.',
    ]),
    ('2 How paper behaves', [
        'An e-paper screen is not a small monitor. It holds an image without using any power, and it only works when something on it changes. That one fact shapes everything about how this system is built: \x03draw once, then rest\x03.',
        'Most page turns use a quick, partial update that changes only the pixels that differ. It is fast and quiet, but every partial update leaves a faint trace of the page before. After a number of them the screen is cleared with a full refresh, which blinks once and removes the traces. You can choose how often that happens in Settings.',
        'Because the image stays without power, the device can sleep between page turns. A press of a button wakes it, the page changes, and it goes back to sleep. Read for an hour and the processor has been awake for a few minutes of it.',
        'Nothing on the screen moves by itself. There are no sliding menus and no blinking cursors. Lists turn like pages instead of scrolling, and a switch simply changes from off to on. It can feel abrupt for a day, and then it starts to feel calm.',
    ]),
    ('3 Your own books', [
        'Books are kept on the internal storage, which has room for a small library of its own. If a memory card is inserted, the books on it appear in the same list, and you can carry far more than you will read.',
        'A book is a plain text file with a few markers: one for the title and author, one at the start of each chapter, and two that switch \x03italic\x03 and \x04bold\x04 on and off. The Perch OS converter turns an EPUB into this format and marks the places where long words may be broken at the end of a line.',
        'The Library lists the book you opened most recently first, with how far you have read. Books you have not opened yet are marked as new.',
        'That is all there is to know. Close this guide, find something long, and enjoy it.',
    ]),
]

FIGURE = (0, 2)   # a picture before this paragraph of this chapter: where a tap turns the page
out = "\x02" + TITLE + "\n" + AUTHOR + "\n"; figure_at = 0
for ci, (title, paras) in enumerate(CHAPTERS):
    out += "\x01" + title + "\n"
    for pi, p in enumerate(paras):
        if (ci, pi) == FIGURE: figure_at = len(out.encode())
        out += hyphenate(p) + "\n"
dst = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "sim-data", "flash", "books", "welcome.txt")
with open(dst, "w", encoding="utf-8") as f: f.write(out)
print("wrote", dst)

# A cover sidecar in the portal's format ("PC", width, height, RGB565 little-endian), so the simulator shows one:
# a dark field with a pale band and a sun, drawn without any image library.
import struct
def scene(x, y, CW, CH):
    t = y / CH; k = CW / 160
    c = (int(40 + 60 * t), int(60 + 50 * t), int(90 + 30 * t))   # dusk, lightening downwards
    if (x - 80 * k) ** 2 + (y - 92 * k) ** 2 < (34 * k) ** 2: c = (250, 220, 150)   # the sun
    if 150 * k <= y < 196 * k: c = (235, 230, 220)                             # a band for the title
    if y >= 214 * k: c = (20, 30, 45)
    return c
CW, CH = 160, 240
def rgb(r, g, b): return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
px = []
for y in range(CH):
    for x in range(CW):
        px.append(rgb(*scene(x, y, CW, CH)))
cov = dst[:-4] + ".cov"
with open(cov, "wb") as f: f.write(b"PC" + bytes([CW, CH]) + struct.pack("<%dH" % len(px), *px))
print("wrote", cov)

# and the large one for the sleep screen: "PL", width and height (16-bit little-endian), 8-bit grey
LW, LH = 480, 720
grey = bytes(min(255, (77 * r + 150 * g + 29 * b) >> 8) for y in range(LH) for x in range(LW) for r, g, b in [scene(x, y, LW, LH)])
cvl = dst[:-4] + ".cvl"
with open(cvl, "wb") as f: f.write(b"PL" + struct.pack("<HH", LW, LH) + grey)
print("wrote", cvl)

# and one picture, in the pack a converted book's pictures are kept in (name.img): the three parts of the page a tap
# falls in. Drawn here so the simulator, the tests and the screenshots show a picture without needing an EPUB.
from PIL import Image, ImageDraw, ImageFont
import picpack
FW, FH = 416, 248
fig = Image.new("L", (FW, FH), 255); d = ImageDraw.Draw(fig); font = ImageFont.load_default(size=20); small = ImageFont.load_default(size=15)
d.rectangle((120, 8, 295, 239), fill=200)                               # the middle third, shaded
d.rounded_rectangle((2, 8, FW - 3, 239), radius=10, outline=0, width=2)   # the page
for x in (120, 295): d.line((x, 8, x, 239), fill=0, width=1)
for cx, word, hint in ((61, "Back", "tap or swipe right"), (208, "Menu", "tap"), (355, "Next", "tap or swipe left")):
    d.text((cx, 112), word, fill=0, font=font, anchor="mm")
    lines = hint.split(" or ") if " or " in hint else [hint]
    for i, t in enumerate(lines): d.text((cx, 142 + 18 * i), t if i == 0 else "or " + t, fill=80, font=small, anchor="mm")
w, h, data = picpack.pack(fig, 416, 672)
img = dst[:-4] + ".img"; picpack.write(img, [(figure_at, w, h, 0, len(data))], data)
print("wrote", img)
