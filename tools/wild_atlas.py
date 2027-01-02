#!/usr/bin/env python3
"""Makes assets/wild/wild.png, the one picture of the birds, dogs, rats, leaves and litter of the streets
(ffi/omsi_vehicle_ffi/src/wild/shape.rs, TILES: the same order and the same colours).

    python3 tools/wild_atlas.py <folder>      needs numpy and Pillow

The folder holds photographs, all CC0 (see NOTICE.md):
    LeafSet028 and LeafSet030, _1K-JPG_Color.jpg and _1K-JPG_Opacity.jpg      ambientcg.com
    Cardboard004_1K-JPG_Color.jpg, Paper005_1K-JPG_Color.jpg                  ambientcg.com
    fur.jpg     "Fur of Tiger, Giraffe and Zebra", the second zebra           opengameart.org
Feathers, labels and print are drawn here.
"""
import pathlib
import re
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = pathlib.Path(sys.argv[1])
T = 256
rng = np.random.default_rng(7)


def rgb(h):
    return np.array([h >> 16, h >> 8 & 255, h & 255], float)


def blur(a, r):
    """Gaussian, round the edges (what is made of it can be laid side by side)."""
    f = [np.fft.fftfreq(n) for n in a.shape]
    return np.fft.ifft2(np.fft.fft2(a) * np.exp(-2 * (np.pi * r) ** 2 * (f[0][:, None] ** 2 + f[1][None] ** 2))).real


def noise(r, seed):
    n = blur(np.random.default_rng(seed).normal(size=(T, T)), r)
    return (n - n.mean()) / n.std()


def hair():
    """The lie of the hair alone, out of the photograph: what is left of it without its stripes."""
    g = np.asarray(Image.open(SRC / "fur.jpg").convert("L"), float)
    # (the widest white stripe: full of light, so that each hair shows)
    best = None
    for y in range(0, g.shape[0] - 300, 20):
        for x in range(0, g.shape[1] - 80, 8):
            c = g[y:y + 300, x:x + 80]
            s = c.min(axis=0).mean() - c.mean(axis=0).std() * 3 + c.mean() * 0.3
            if best is None or s > best[0]:
                best = (s, y, x)
    c = g[best[1]:best[1] + 300, best[2]:best[2] + 80]
    d = c - np.asarray(Image.fromarray(c.astype("uint8")).filter(ImageFilter.GaussianBlur(7)), float)
    d /= d.std()
    # pieces of it laid over each other, until a tile is full
    out, w = np.zeros((T + 80, T + 80)), np.zeros((T + 80, T + 80))
    m = np.minimum(np.hanning(64)[:, None], np.hanning(64)[None]) + 1e-4
    for _ in range(900):
        y, x, a, b = rng.integers(0, T + 16), rng.integers(0, T + 16), rng.integers(0, 236), rng.integers(0, 16)
        p = m ** 3
        out[y:y + 64, x:x + 64] += d[a:a + 64, b:b + 64] * p
        w[y:y + 64, x:x + 64] += p
    out = (out / np.maximum(w, 1e-9))[40:40 + T, 40:40 + T]
    # drawn out along the body, as hair lies
    f = np.fft.fftfreq(T)
    out = np.fft.ifft2(np.fft.fft2(out) * np.exp(-2 * (np.pi * 2.6 * f[:, None]) ** 2)).real
    return out / out.std()


HAIR = hair()


def fur(h, rough=1.0):
    c = rgb(h)
    locks = noise(9, h) * 0.022 + noise(30, h + 1) * 0.035
    k = 1 + np.clip(HAIR, -3, 3) * 0.095 * rough + locks
    warm = np.array([1.05, 1.0, 0.9])
    a = c[None, None] * k[..., None] * (1 + (warm - 1) * noise(22, h + 2)[..., None] * 0.18)
    return a * (0.94 if c.mean() > 200 else 1) + np.clip(HAIR, 0, 3)[..., None] * (4 if c.mean() < 70 else 0)


def feathers(h, rows, across, fringe=0.16, second=None, along=1.0):
    """Rows of them like shingles, the free ends towards the tail (v = 0)."""
    c, c2 = rgb(h), rgb(second if second is not None else h)
    out = np.tile(c * 0.72, (T, T, 1))
    yy, xx = np.mgrid[0:T, 0:T].astype(float)
    pitch, wide = T / rows, T / across
    for r in range(-2, rows + 2):  # (the nearer the head, the higher it lies)
        for k in range(-1, across + 1):
            cx = (k + (0.5 if r % 2 else 0.0) + 0.5) * wide + rng.normal() * wide * 0.04
            y0 = r * pitch + rng.normal() * pitch * 0.05  # its free end
            u, v = (xx - cx) / (wide * 0.62), (yy - y0) / (pitch * 2.1 * along)
            end = 0.28 * (1 - np.sqrt(np.clip(1 - u * u, 0, 1)))
            on = (np.abs(u) < 1) & (v > end) & (v < 1)
            barb = np.sin((v * 26 + np.abs(u) * 7) * 2 * np.pi) * 0.05 + HAIR * 0.035
            edge = np.clip(1 - (v - end) / fringe, 0, 1)
            quill = np.exp(-(u / 0.05) ** 2) * 0.16
            k_ = (1.04 + barb + edge * 0.16 - quill - 0.3 * np.clip(v - 0.35, 0, 1) - 0.1 * u * u + rng.normal() * 0.05)
            t = rng.random() * 0.35
            a = (c * (1 - t) + c2 * t)[None, None] * k_[..., None]
            out[on] = a[on]
    return out


def flat(h, soft=0.05, seed=0):
    return rgb(h)[None, None] * (1 + noise(5, h + seed) * soft + noise(1, h + 9) * soft * 0.5)[..., None]


def photo(name, h, much=1.0, size=420):
    a = np.asarray(Image.open(SRC / name).convert("RGB").crop((60, 60, 60 + size, 60 + size)).resize((T, T), Image.LANCZOS), float)
    return rgb(h)[None, None] * (1 + (a / a.mean(axis=(0, 1)) - 1) * much)


def creases(seed, n=46):
    """Crumpled: the light on a lot of folds."""
    g = np.random.default_rng(seed)
    yy, xx = np.mgrid[0:T, 0:T].astype(float)
    p = g.random((n, 2)) * T
    d = (xx[..., None] - p[:, 0]) ** 2 + (yy[..., None] - p[:, 1]) ** 2
    s = np.sort(d, axis=-1)
    tone = g.normal(size=n)[d.argmin(axis=-1)]
    soft = blur(tone, 5) * 0.06 + tone * 0.022
    return soft - np.exp(-(np.sqrt(s[..., 1]) - np.sqrt(s[..., 0])) / 1.6) * 0.07 + noise(14, seed) * 0.03


def draw(f, h):
    im = Image.new("RGB", (T * 2, T * 2), tuple(int(x) for x in rgb(h)))
    f(ImageDraw.Draw(im), T * 2)
    return np.asarray(im.resize((T, T), Image.LANCZOS), float)


def prints(d, n):
    """Columns of small print and a picture: nothing that can be read."""
    g = np.random.default_rng(3)
    d.rectangle([20, 20, n - 20, 64], fill=(52, 50, 48))
    for col in range(3):
        x, y = 20 + col * (n - 30) // 3, 84
        while y < n - 16:
            if col == 1 and 150 < y < 300:
                for _ in range(260):
                    a, b, t = g.integers(0, 140), g.integers(0, 140), int(g.integers(70, 190))
                    d.ellipse([x + a, 150 + b, x + a + 12, 150 + b + 12], fill=(t, t, t))
                y = 312
            at = x
            while at < x + (n - 30) // 3 - 22:
                w = int(g.integers(6, 30))
                d.rectangle([at, y, min(at + w, x + (n - 30) // 3 - 18), y + 4], fill=(96, 92, 88))
                at += w + 5
            y += 10


def can(d, n):
    w = [(i, n * 0.5 + 60 * np.sin(i / n * 6.28)) for i in range(0, n + 1, 4)]
    d.polygon(w + [(x, y + 64) for x, y in reversed(w)], fill=(236, 232, 226))
    d.polygon([(x, y + 84) for x, y in w] + [(x, y + 98) for x, y in reversed(w)], fill=(214, 170, 74))
    d.rectangle([0, 0, n, 16], fill=(176, 178, 180))
    d.rectangle([0, n - 16, n, n], fill=(176, 178, 180))


def leaf(name, r, c):
    col = np.asarray(Image.open(SRC / f"{name}_1K-JPG_Color.jpg").convert("RGB"))
    al = np.asarray(Image.open(SRC / f"{name}_1K-JPG_Opacity.jpg").convert("L"))
    # (they do not lie in a strict grid: the one nearest to that place, whole)
    rows = al.shape[0] * 4 // al.shape[1]
    y, x = int((r + 0.5) * al.shape[0] / rows), int((c + 0.5) * al.shape[1] / 4)
    ys, xs = np.where(np.asarray(Image.fromarray(al).filter(ImageFilter.MinFilter(9))) > 200)  # (a leaf, no speck)
    n = ((ys - y) ** 2 + (xs - x) ** 2).argmin()
    mask = Image.fromarray(np.where(np.asarray(Image.fromarray(al).filter(ImageFilter.MaxFilter(5))) > 100, 255, 0).astype("uint8")).copy()
    ImageDraw.floodfill(mask, (int(xs[n]), int(ys[n])), 128)
    o = np.where(np.asarray(mask) == 128, al, 0)
    im = np.dstack([col, o])
    ys, xs = np.where(o > 100)
    y0, y1, x0, x1 = ys.min(), ys.max() + 1, xs.min(), xs.max() + 1
    side = max(y1 - y0, x1 - x0) + 4
    sq = np.zeros((side, side, 4), "uint8")
    sq[..., :3] = im[y0:y1, x0:x1][o[y0:y1, x0:x1] > 100][:, :3].mean(axis=0)
    yy, xx = (side - (y1 - y0)) // 2, (side - (x1 - x0)) // 2
    sq[yy:yy + y1 - y0, xx:xx + x1 - x0] = im[y0:y1, x0:x1]
    # (the colour goes on beyond its edge, so that none of the photograph's ground shows there)
    a = sq[..., 3].astype(float) / 255
    c_ = sq[..., :3].astype(float)
    soft = [np.asarray(Image.fromarray((x * (a > 0.8)).astype("uint8")).filter(ImageFilter.GaussianBlur(5)), float) for x in np.moveaxis(c_, 2, 0)]
    w = np.asarray(Image.fromarray(((a > 0.8) * 255).astype("uint8")).filter(ImageFilter.GaussianBlur(5)), float) / 255
    fill = np.dstack([np.where(w > 0.02, s / np.maximum(w, 0.02), c_[a > 0.8][:, i].mean()) for i, s in enumerate(soft)])
    sq[..., :3] = np.clip(np.where((a > 0.9)[..., None], c_, fill), 0, 255)
    return np.asarray(Image.fromarray(sq).resize((T, T), Image.LANCZOS))


def tile(k, h):
    if k in (0, 6, 12):
        return feathers(h, 9, 7)
    if k in (1, 7, 13):
        return feathers(h, 5, 5, second={1: 0x7E838C, 7: 0x98A0AA, 13: 0x4E3A28}[k])
    if k in (2, 8, 14):
        return feathers(h, 2, 6, fringe=0.05, along=1.4)
    if k in (3, 9, 15):
        return feathers(h, 16, 12, second=0x4E3F66 if k == 3 else None)  # (a pigeon's neck shines green and violet)
    if 18 <= k <= 28:
        return fur(h)
    if k == 31:
        return fur(h, 1.3)
    if k in (33, 43):
        return photo("Paper005_1K-JPG_Color.jpg" if k == 33 else "Cardboard004_1K-JPG_Color.jpg", h) * (1 + creases(k, 60 if k == 33 else 7) * (1 if k == 33 else 0.5))[..., None]
    if k in (34, 35):
        return draw(prints, 0xDDDAD0) * (1 + creases(k, 9) * 0.6)[..., None]
    if k == 36:
        return draw(can, h) * (1 + creases(k, 16) * 0.8)[..., None]
    if k == 39:
        return rgb(h)[None, None] * (1 + np.sin(np.mgrid[0:T, 0:T][1] * 2 * np.pi / 10) * 0.09 + noise(2, 5) * 0.03)[..., None]
    if k == 40:
        return flat(h, 0.02) * (1 + creases(k, 90) * 1.1)[..., None]
    if k == 41:
        return flat(h, 0.03) * (1 + np.sin(np.mgrid[0:T, 0:T][0] * 2 * np.pi / 32) * 0.1)[..., None]
    return flat(h)


text = (ROOT / "ffi/omsi_vehicle_ffi/src/wild/shape.rs").read_text()
tiles = [int(x, 16) if x.startswith("0x") else int(x) for x in re.findall(r"\((0x[0-9A-F]{6}|0), [0-9.]+\)", text[text.index("pub const TILES"):text.index("pub const LEAF")])]
assert len(tiles) == 47, len(tiles)
LEAVES = [("LeafSet028", r, c) for r in range(2) for c in range(4)] + [("LeafSet030", r, c) for r in range(2) for c in range(4)]
sheet = np.zeros((8 * T, 8 * T, 4), "uint8")
sheet[..., 3] = 255
for k, h in enumerate(tiles):
    if h:
        sheet[k // 8 * T:(k // 8 + 1) * T, k % 8 * T:(k % 8 + 1) * T, :3] = np.clip(tile(k, h), 0, 255)
for n, (name, r, c) in enumerate(LEAVES):
    k = 48 + n
    sheet[k // 8 * T:(k // 8 + 1) * T, k % 8 * T:(k % 8 + 1) * T] = leaf(name, r, c)
out = ROOT / "assets/wild"
out.mkdir(exist_ok=True)
Image.fromarray(sheet).save(out / "wild.png", optimize=True)
print(out / "wild.png", (out / "wild.png").stat().st_size // 1024, "KB")
