"""Las tres texturas de los lugares, dibujadas aca (nada de fotos): f4_lugares.dds (16 losas), f4_lugares_n.dds (lo que alumbra de
noche) y f4_lugares_v.dds (el vidrio).      python texturas.py <carpeta>"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw
sys.dont_write_bytecode = True
from dxt import dds
K = 512; R = np.random.default_rng(7)
COLOR = [(240, 40, 34), (255, 190, 30), (50, 205, 70), (50, 120, 255), (240, 70, 215), (255, 244, 214), (255, 125, 25), (70, 228, 232)]


def ruido(k, fz):                                        # manchas que empalman en los bordes
    a = R.random((k, k)); a = np.tile(a, (3, 3)); im = Image.fromarray((a * 255).astype("u1")).resize((3 * K, 3 * K), Image.BICUBIC).crop((K, K, 2 * K, 2 * K)); return (np.asarray(im, float) / 255 - .5) * fz


def base(c, *fz):
    n = ruido(K, fz[0]) + sum(ruido(k, f) for k, f in zip((8, 32), fz[1:])); return np.clip(np.array(c, float) + n[..., None], 0, 255)


def hiladas(c, alto, largo, junta, var, jc, traba=True):  # sillares, ladrillos, tejas: por pixel
    a = base(c, 10, 10, 8); f = K // alto
    for i in range(f):
        o = largo // 2 * (i % 2) if traba else 0
        for j in range(-1, K // largo + 1): y0, x0 = i * alto, j * largo + o; a[y0:y0 + alto, max(0, x0):max(0, x0 + largo)] += R.normal(0, var) * np.array([1, .95, .85])
        for j in range(K // largo + 1): x = (j * largo + o) % K; a[i * alto:(i + 1) * alto, x:x + junta] = a[i * alto:(i + 1) * alto, x:x + junta] * .4 + np.array(jc) * .6
        a[i * alto:i * alto + junta] = a[i * alto:i * alto + junta] * .4 + np.array(jc) * .6
    return a


def pinta(a): im = Image.fromarray(np.clip(a, 0, 255).astype("u1")); return im, ImageDraw.Draw(im)


def losas(noche=False):
    L = [None] * 16
    L[0] = hiladas((206, 190, 158), 43, 86, 2, 5, (150, 136, 110)); L[1] = base((214, 202, 176), 7, 9, 6); L[2] = hiladas((150, 78, 58), 14, 42, 2, 10, (176, 166, 150))
    z = base((122, 130, 132), 5, 14, 8); z[:, ::32] *= .74; z[:, 1::32] *= 1.12; L[3] = z
    L[4] = base((62, 78, 76), 5, 8, 6); L[5] = base((186, 26, 30), 4, 6, 3); L[6] = base((228, 229, 226), 3, 5, 4); L[7] = base((160, 158, 152), 14, 14, 10)
    im, d = pinta(base((46, 60, 70), 4, 30, 8)); w = K // 4        # una ventana de 4 x 4 pañios
    for i in range(5): d.rectangle((i * w - 5, 0, i * w + 5, K), fill=(74, 82, 80)); d.rectangle((0, i * w - 5, K, i * w + 5), fill=(74, 82, 80))
    L[8] = np.asarray(im, float); L[9] = base((226, 190, 138), 7, 12, 8)
    m = base((96, 62, 40), 8, 6, 8) + np.sin(np.arange(K) * .9 + np.cumsum(R.normal(0, .2, K)))[None, :, None] * 5; im, d = pinta(m)
    for i in range(2):
        for j in range(2): q = (i * 256 + 30, j * 256 + 30, i * 256 + 226, j * 256 + 226); d.rectangle(q, outline=(58, 36, 24), width=7); d.line((q[0], q[3], q[2], q[3]), fill=(128, 88, 60), width=4)
    L[10] = np.asarray(im, float)
    im, d = pinta(base((238, 234, 220), 3, 4, 3)); c = K / 2; d.ellipse((6, 6, K - 6, K - 6), outline=(40, 40, 42), width=16)
    for i in range(60):
        t = i * np.pi / 30; r = 196 if i % 5 == 0 else 218; d.line((c + r * np.sin(t), c - r * np.cos(t), c + 232 * np.sin(t), c - 232 * np.cos(t)), fill=(30, 30, 32), width=14 if i % 5 == 0 else 5)
    for t, r, g in ((305, 120, 20), (60, 185, 13)): t = np.radians(t); d.line((c - 30 * np.sin(t), c + 30 * np.cos(t), c + r * np.sin(t), c - r * np.cos(t)), fill=(24, 24, 26), width=g)
    L[11] = np.asarray(im, float); L[12] = base((24, 58, 118), 3, 5, 4)
    im, d = pinta(np.zeros((K, K, 3)) + 20)
    for i, q in enumerate(COLOR): d.rectangle((i * 64, 0, i * 64 + 63, K), fill=q if noche else tuple(int(v * .8 + 40) for v in q))
    d.rectangle((0, 300, 212, K), fill=(24, 58, 118)); y = K - 10 - 184 + 14                             # el bus: propio, de costado al frente
    d.rounded_rectangle((52, y + 8, 160, y + 146), 18, fill=(244, 244, 244)); d.rectangle((64, y + 30, 148, y + 84), fill=(24, 58, 118)); d.rectangle((84, y + 15, 128, y + 24), fill=(24, 58, 118))
    for x in (62, 134): d.ellipse((x, y + 104, x + 16, y + 120), fill=(24, 58, 118)); d.rectangle((x - 2, y + 146, x + 18, y + 160), fill=(244, 244, 244))
    L[13] = np.asarray(im, float); L[14] = base((132, 52, 44), 6, 14, 10)
    t = hiladas((172, 92, 62), 32, 26, 3, 12, (112, 56, 40), False); t *= (1 + .16 * np.sin(np.arange(K) * 2 * np.pi / 26))[None, :, None]; L[15] = t
    return L


def atlas(noche=False):
    L = losas(noche); o = np.zeros((4 * K, 4 * K, 3))
    if noche:
        im, d = pinta(np.zeros((K, K, 3))); w = K // 4
        for i in range(4):
            for j in range(4): f = R.uniform(.55, 1); d.rectangle((i * w + 6, j * w + 6, i * w + w - 6, j * w + w - 6), fill=(int(232 * f), int(186 * f), int(112 * f)))
        L = [q if i in (11, 13) else np.asarray(im, float) if i == 8 else q * 0 for i, q in enumerate(L)]
    for i, q in enumerate(L): o[i // 4 * K:(i // 4 + 1) * K, i % 4 * K:(i % 4 + 1) * K] = q
    return Image.fromarray(np.clip(o, 0, 255).astype("u1"))


def vidrio(k=256):
    a = np.zeros((k, k, 4), "u1"); a[:] = (150, 176, 184, 92); w = k // 4                              # 4 x 4 paños de 1.5 m
    for i in range(4): a[:, i * w:i * w + 5] = (70, 84, 84, 255); a[i * w:i * w + 5] = (70, 84, 84, 255)
    return Image.fromarray(a)


if __name__ == "__main__":
    S = sys.argv[1]; os.makedirs(S, exist_ok=True); dds(os.path.join(S, "f4_lugares.dds"), atlas()); dds(os.path.join(S, "f4_lugares_n.dds"), atlas(True).resize((1024, 1024), Image.BOX)); dds(os.path.join(S, "f4_lugares_v.dds"), vidrio(), True)
