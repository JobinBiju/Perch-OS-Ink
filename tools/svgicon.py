# Rasterise a Lucide-style line icon (24 x 24 viewBox, strokes only, round caps and joins) at any size and stroke
# width, without an SVG library: shapes are flattened to polylines and drawn with Pillow at 8x, then scaled down.
# render(svg_inner, px, stroke) -> PIL "L" image of px x px, 255 = ink.
import math, re
from PIL import Image, ImageDraw

SS = 8

def _numbers(s):
    return [float(x) for x in re.findall(r"[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", s)]

def _arc(x0, y0, rx, ry, phi, large, sweep, x1, y1):
    """SVG endpoint arc -> list of points (excluding the start)."""
    if rx == 0 or ry == 0 or (x0 == x1 and y0 == y1): return [(x1, y1)]
    rx, ry, phi = abs(rx), abs(ry), math.radians(phi); c, s = math.cos(phi), math.sin(phi)
    dx, dy = (x0 - x1) / 2, (y0 - y1) / 2; xp, yp = c * dx + s * dy, -s * dx + c * dy
    lam = xp * xp / (rx * rx) + yp * yp / (ry * ry)
    if lam > 1: rx *= math.sqrt(lam); ry *= math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp; den = rx * rx * yp * yp + ry * ry * xp * xp
    k = math.sqrt(max(0, num / den)) * (-1 if large == sweep else 1)
    cxp, cyp = k * rx * yp / ry, -k * ry * xp / rx
    cx, cy = c * cxp - s * cyp + (x0 + x1) / 2, s * cxp + c * cyp + (y0 + y1) / 2
    a0 = math.atan2((yp - cyp) / ry, (xp - cxp) / rx); a1 = math.atan2((-yp - cyp) / ry, (-xp - cxp) / rx); d = a1 - a0
    if sweep and d < 0: d += 2 * math.pi
    if not sweep and d > 0: d -= 2 * math.pi
    n = max(4, int(abs(d) / (math.pi / 24)) + 1); out = []
    for i in range(1, n + 1):
        t = a0 + d * i / n; ex, ey = rx * math.cos(t), ry * math.sin(t)
        out.append((c * ex - s * ey + cx, s * ex + c * ey + cy))
    out[-1] = (x1, y1); return out

def _path(d):
    """Path data -> list of polylines."""
    polys, cur, pos, start, last_ctrl, last_cmd = [], [], (0.0, 0.0), (0.0, 0.0), None, ""
    i, n, cmd = 0, len(d), None
    num_re = re.compile(r"\s*,?\s*([-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?)"); flag_re = re.compile(r"\s*,?\s*([01])")
    def num():
        nonlocal i
        m = num_re.match(d, i)
        if not m: raise ValueError("bad path near " + d[i:i + 20])
        i = m.end(); return float(m.group(1))
    def flag():
        nonlocal i
        m = flag_re.match(d, i); i = m.end(); return int(m.group(1))
    def more():
        return bool(num_re.match(d, i))
    def bez(p0, p1, p2, p3):
        return [tuple((1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * e for a, b, c, e in zip(p0, p1, p2, p3)) for t in (k / 16 for k in range(1, 17))]
    while i < n:
        ch = d[i]
        if ch.isspace() or ch == ",": i += 1; continue
        if ch.isalpha(): cmd = ch; i += 1
        elif cmd is None: raise ValueError("path must start with a command")
        rel = cmd.islower(); C = cmd.upper(); ox, oy = pos if rel else (0.0, 0.0)
        if C == "Z":
            if cur: cur.append(start); polys.append(cur)
            cur = []; pos = start; last_cmd = C; cmd = None; continue
        if C == "M":
            if cur: polys.append(cur)
            pos = (ox + num(), oy + num()); start = pos; cur = [pos]; cmd = "l" if rel else "L"
        elif C == "L": pos = (ox + num(), oy + num()); cur.append(pos)
        elif C == "H": pos = (ox + num(), pos[1]); cur.append(pos)
        elif C == "V": pos = (pos[0], oy + num()); cur.append(pos)
        elif C in "CS":
            if C == "C": c1 = (ox + num(), oy + num())
            else: c1 = (2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]) if last_cmd in "CS" and last_ctrl else pos
            c2 = (ox + num(), oy + num()); end = (ox + num(), oy + num())
            cur += bez(pos, c1, c2, end); last_ctrl = c2; pos = end
        elif C in "QT":
            if C == "Q": q = (ox + num(), oy + num())
            else: q = (2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]) if last_cmd in "QT" and last_ctrl else pos
            end = (ox + num(), oy + num())
            c1 = tuple(p + 2 / 3 * (a - p) for p, a in zip(pos, q)); c2 = tuple(e + 2 / 3 * (a - e) for e, a in zip(end, q))
            cur += bez(pos, c1, c2, end); last_ctrl = q; pos = end
        elif C == "A":
            rx, ry, phi = num(), num(), num(); large, sweep = flag(), flag(); end = (ox + num(), oy + num())
            cur += _arc(pos[0], pos[1], rx, ry, phi, large, sweep, end[0], end[1]); pos = end
        else: raise ValueError("unsupported path command " + cmd)
        last_cmd = C
        if not more() and C != "M": pass
    if cur: polys.append(cur)
    return polys

def _circle(cx, cy, rx, ry=None):
    ry = rx if ry is None else ry
    return [[(cx + rx * math.cos(2 * math.pi * k / 64), cy + ry * math.sin(2 * math.pi * k / 64)) for k in range(65)]]

def _rect(x, y, w, h, r):
    r = min(r, w / 2, h / 2)
    if r <= 0: return [[(x, y), (x + w, y), (x + w, y + h), (x, y + h), (x, y)]]
    pts = []
    for cx, cy, a0 in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0), (x + r, y + h - r, 90), (x + r, y + r, 180)):
        pts += [(cx + r * math.cos(math.radians(a0 + 90 * k / 8)), cy + r * math.sin(math.radians(a0 + 90 * k / 8))) for k in range(9)]
    return [pts + [pts[0]]]

def shapes(svg):
    """Inner SVG markup -> list of polylines in the 24 x 24 space."""
    out = []
    for tag, attrs in re.findall(r"<(path|circle|ellipse|rect|line|polyline|polygon)\b([^>]*)/?>", svg):
        a = dict(re.findall(r'([\w-]+)="([^"]*)"', attrs)); f = lambda k, d=0.0: float(a.get(k, d))
        if tag == "path": out += _path(a["d"])
        elif tag == "circle": out += _circle(f("cx"), f("cy"), f("r"))
        elif tag == "ellipse": out += _circle(f("cx"), f("cy"), f("rx"), f("ry"))
        elif tag == "rect": out += _rect(f("x"), f("y"), f("width"), f("height"), f("rx", a.get("ry", 0)))
        elif tag == "line": out.append([(f("x1"), f("y1")), (f("x2"), f("y2"))])
        else:
            v = _numbers(a["points"]); pts = list(zip(v[0::2], v[1::2])); out.append(pts + [pts[0]] if tag == "polygon" else pts)
    return out

def render(svg, px, stroke=2.0, shift=0.0):   # shift: the whole drawing moved right and down by so much of a pixel
    k = px / 24 * SS; w = stroke * k; r = w / 2; o = shift * SS
    im = Image.new("L", (px * SS, px * SS), 0); d = ImageDraw.Draw(im)
    for poly in shapes(svg):
        pts = [(x * k + o, y * k + o) for x, y in poly]
        if len(pts) > 1: d.line(pts, fill=255, width=max(1, round(w)))
        for x, y in pts: d.ellipse([x - r, y - r, x + r, y + r], fill=255)   # round caps and joins
    return im.resize((px, px), Image.LANCZOS)
