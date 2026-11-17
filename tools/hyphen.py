# Liang hyphenation with the hyph-utf8 en-US patterns in hyph-en-us.txt: marks where words may break with soft
# hyphens (U+00AD). Left minimum 2 letters, right minimum 3; words shorter than 5 letters are left alone.
import os, re

PATS, PMAX = {}, 0
for line in open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "hyph-en-us.txt")):
    p = line.strip()
    if not re.fullmatch(r"[.a-z0-9]+", p): continue
    letters = re.sub(r"\d", "", p); v = [0] * (len(letters) + 1); li = 0
    for ch in p:
        if ch.isdigit(): v[li] = max(v[li], int(ch))
        else: li += 1
    PATS[letters] = v; PMAX = max(PMAX, len(letters))
def hyphen_points(w):
    s = "." + w + "."; n = len(s); pts = [0] * (n + 1)
    for i in range(n):
        for j in range(i + 1, min(n, i + PMAX) + 1):
            v = PATS.get(s[i:j])
            if v:
                for k, d in enumerate(v):
                    if d > pts[i + k]: pts[i + k] = d
    return [m for m in range(2, len(w) - 2) if pts[m + 1] % 2]
def hyphenate(p):
    def word(m):
        w = m.group(0); o = ""; last = 0
        for k in hyphen_points(w.lower()): o += w[last:k] + "\u00AD"; last = k
        return o + w[last:]
    return re.sub(r"[A-Za-z]{5,}", word, p)
