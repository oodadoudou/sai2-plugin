"""Paints every entry of the colour table in a colour of its own and reads back where it shows."""
from dev import *
import numpy as np
# Each entry gets the unused colour nearest to its official one: exact to read back, and the
# picture looks as usual to whoever is working at the screen.
NEAR = sorted(((r, g_, b) for r in range(-7, 8) for g_ in range(-7, 8) for b in range(-7, 8)), key=lambda c: c[0] ** 2 + c[1] ** 2 + c[2] ** 2)
BACK = {}
def id_table(t):
    BACK.clear(); out = t[:2]; used = {c & 0xffffff for c in t[2:]}
    for i in range(2, 306):
        if i in (53, 54, 63, 64, 121, 122): out.append(t[i]); continue   # markers for tinting icons
        c = (t[i] >> 16 & 255, t[i] >> 8 & 255, t[i] & 255)
        for d in NEAR[1:]:
            n = [x + y for x, y in zip(c, d)]
            v = n[0] << 16 | n[1] << 8 | n[2]
            if min(n) >= 1 and max(n) <= 254 and v not in used: break
        used.add(v); BACK[v] = i; out.append(t[i] & 0xff000000 | v)
    return out
def decode(im):
    a = np.asarray(im).astype(np.int64); c = a[..., 0] << 16 | a[..., 1] << 8 | a[..., 2]; out = {}
    v, n = np.unique(c, return_counts=True)
    for x, k_ in zip(v, n):
        if int(x) in BACK:
            y, z = np.nonzero(c == x); out[BACK[int(x)]] = (int(k_), (int(z.min()), int(y.min()), int(z.max()), int(y.max())))
    return out
