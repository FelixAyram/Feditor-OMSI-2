"""Las texturas, dibujadas aca: pintura por esquema, piezas, luces, vidrio."""
import math, os, struct
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from malla import CELDA

def _b(a): h, w = a.shape[:2]; return a.reshape(h // 4, 4, w // 4, 4, -1).transpose(0, 2, 1, 3, 4).reshape(-1, 16, a.shape[2])
def dxt1(a):
    b = _b(a[:, :, :3]).astype(float); m = b.mean(1, keepdims=True); d = b - m; c = np.einsum("nij,nik->njk", d, d); v = np.ones((len(b), 3)) / math.sqrt(3)
    for _ in range(6): v = np.einsum("njk,nk->nj", c, v) + 1e-9; v /= np.linalg.norm(v, axis=1, keepdims=True)
    p = np.einsum("nij,nj->ni", d, v); hi = m[:, 0] + v * p.max(1, keepdims=True); lo = m[:, 0] + v * p.min(1, keepdims=True); r = lambda x, k: np.clip(np.round(x * k / 255), 0, k).astype(int); q = lambda x: (r(x[:, 0], 31) << 11) | (r(x[:, 1], 63) << 5) | r(x[:, 2], 31)
    e0, e1 = q(hi), q(lo); e0, e1 = np.maximum(e0, e1), np.minimum(e0, e1); u = lambda e: np.stack([(e >> 11) * 255 / 31, ((e >> 5) & 63) * 255 / 63, (e & 31) * 255 / 31], -1); c0, c1 = u(e0), u(e1); pal = np.stack([c0, c1, (2 * c0 + c1) / 3, (c0 + 2 * c1) / 3], 1)
    k = ((b[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1); k[e0 == e1] = 0; bits = (k.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1).astype("<u4"); o = np.zeros(len(b), [("a", "<u2"), ("b", "<u2"), ("c", "<u4")]); o["a"], o["b"], o["c"] = e0, e1, bits; return o
def dds(ruta, im, alfa=None):
    W, H = im.size; n = int(math.log2(max(W, H))) + 1; D = []
    for i in range(n):
        w, h = max(1, W >> i), max(1, H >> i); a = np.asarray(im.resize((w, h), Image.BOX) if i else im.convert("RGB")); a = np.tile(a, (math.ceil(4 / h) if h < 4 else 1, math.ceil(4 / w) if w < 4 else 1, 1)); o = dxt1(a)
        if alfa is None: D.append(o.tobytes())
        else: r = np.zeros(len(o), [("x", "u1", 8), ("c", "u1", 8)]); r["x"][:, :2] = alfa; r["c"] = np.frombuffer(o.tobytes(), "u1").reshape(-1, 8); D.append(r.tobytes())
    open(ruta, "wb").write(struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, H, W, len(D[0]), 0, n) + struct.pack("<2I4s5I", 32, 4, b"DXT1" if alfa is None else b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0) + b"".join(D))

# nombre: (base, franja, zocalo); la franja va de z a z (m)
ESQUEMAS = dict(blanco_azul=((232, 234, 235), (24, 84, 160), (62, 66, 72)), amarillo_gris=((236, 184, 30), (52, 56, 62), (52, 56, 62)), rojo_crema=((176, 28, 32), (232, 222, 196), (60, 30, 30)), verde_blanco=((40, 124, 78), (236, 238, 234), (40, 52, 46)))
def pintura(nombre, sucio=0., franja=(.0, .0), zocalo=.6, W=2048, H=512):
    b, f, z = ESQUEMAS[nombre]; r = np.random.default_rng(len(nombre)); im = Image.new("RGB", (W, H), b); g = ImageDraw.Draw(im); Y = lambda m: H - m / 4.2 * H; X = lambda y: (y / 26 + .5) * W
    g.rectangle((0, Y(franja[1]), W, Y(franja[0])), f); g.rectangle((0, Y(franja[0]) + 5, W, Y(franja[0]) + 8), f); g.rectangle((0, Y(zocalo), W, H), z)
    a = np.asarray(im, float); n = np.asarray(Image.fromarray(r.integers(0, 255, (16, 64), "uint8")).resize((W, H), Image.BICUBIC), float) / 255 - .5; a += (n * 6)[..., None]; h = (np.arange(H)[::-1] / H * 4.2)[:, None]; po = np.clip(1.6 - h, 0, 1) * (.12 + .5 * sucio) + sucio * .22 * np.clip(h - 3.0, 0, 1); po = po * (.75 + .5 * (n + .5)); a = a * (1 - po[..., None]) + np.array([112, 100, 84]) * po[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype("uint8"))

LISO = dict(negro=(20, 21, 23), goma=(30, 31, 33), gris=(142, 146, 150), gris_osc=(62, 65, 70), gris_claro=(206, 208, 208), acero=(188, 192, 196), blanco=(238, 239, 238), amarillo=(236, 190, 34), piso=(104, 108, 114), piso_goma=(66, 69, 74), tela=(36, 74, 132), tela_b=(166, 40, 44), plastico=(188, 190, 190), techo=(228, 229, 227), naranja=(222, 110, 26), rojo=(190, 30, 32), azul=(34, 62, 112), llanta=(150, 153, 157), disco=(96, 98, 102), aluminio=(172, 176, 180), beige=(206, 192, 164), verde=(44, 120, 76), cobre=(158, 96, 56), ladrillo=(120, 62, 46), caucho=(26, 26, 28), aislador=(96, 48, 34), vidrio_osc=(34, 42, 50))
def piezas(S=128):
    im = Image.new("RGB", (8 * S, 8 * S), (128, 128, 128)); r = np.random.default_rng(5)
    for n, i in CELDA.items():
        c = LISO.get(n, (40, 42, 46)); t = Image.new("RGB", (S, S), c); g = ImageDraw.Draw(t); k = lambda d: tuple(int(np.clip(v + d, 0, 255)) for v in c)
        if n in ("tela", "tela_b"):
            for a in range(0, S, 16):
                for b in range(0, S, 16): g.rectangle((a + 4, b + 4, a + 9, b + 9), k(34 if (a + b) // 16 % 2 else -22))
        elif n == "rejilla": g.rectangle((0, 0, S, S), (54, 57, 61)); [g.rectangle((0, y, S, y + 5), (22, 23, 25)) for y in range(4, S, 12)]
        elif n == "fuelle": [g.rectangle((x, 0, x + 7, S), (26, 27, 29) if x // 8 % 2 else (52, 54, 58)) for x in range(0, S, 8)]
        elif n == "tablero":
            g.rectangle((0, 0, S, S), (34, 36, 40)); [g.ellipse((x, 14, x + 48, 62), (12, 13, 15), (190, 194, 198), 2) for x in (12, 68)]; [g.line((x + 24, 38, x + 10, 24), (230, 90, 40), 3) for x in (12, 68)]
            for a in range(6): g.rectangle((10 + a * 18, 82, 22 + a * 18, 94), [(200, 40, 40), (230, 180, 40), (60, 160, 80), (210, 212, 214), (60, 110, 200), (210, 212, 214)][a])
        elif n == "pantalla": g.rectangle((0, 0, S, S), (16, 18, 22)); g.rectangle((8, 8, S - 8, S - 8), (18, 44, 74)); [g.rectangle((16, 20 + 22 * a, 16 + 70 - 12 * a, 30 + 22 * a), (120, 190, 230)) for a in range(4)]
        elif n == "cartel": g.rectangle((0, 0, S, S), (12, 12, 13)); [g.point((x, y), (40, 34, 20)) for x in range(2, S, 3) for y in range(2, S, 3)]
        elif n == "disco": [g.ellipse((q, q, S - q, S - q), (96 + q, 98 + q, 102 + q)) for q in range(0, 50, 10)]
        a = np.asarray(t, float) + r.normal(0, 5 if n.startswith("piso") else 1.6, (S, S, 1)); im.paste(Image.fromarray(np.clip(a, 0, 255).astype("uint8")), (i % 8 * S, i // 8 * S))
    return im
def luces(on=False, S=128):
    """faro, cola, guiño, faro de tren: apagadas (con su lente) o, on, lo que brilla"""
    im = Image.new("RGB", (4 * S, S), (0, 0, 0) if on else (24, 25, 28)); g = ImageDraw.Draw(im)
    def e(i, x, y, r, c, l): x, y, r = (i + x) * S, y * S, r * S; g.ellipse((x - r, y - r, x + r, y + r), l if on else c) if not on or l else None
    e(0, .30, .5, .20, (196, 202, 208), (255, 246, 224)); e(0, .30, .5, .10, (236, 240, 244), (255, 252, 240)); e(0, .72, .5, .17, (180, 186, 192), None); g.rectangle((8, S - 20, S - 8, S - 12), (255, 246, 224) if on else (220, 224, 228))
    if not on: g.rectangle((S + 6, 6, 2 * S - 6, S - 6), (92, 14, 16)); g.rectangle((S + 6, 84, 2 * S - 6, S - 6), (120, 70, 14))
    for a in range(5): g.rectangle((S + 14 + 20 * a, 14, S + 26 + 20 * a, 74), (255, 34, 24) if on else (170, 24, 24))
    if not on: g.rectangle((2 * S, 0, 3 * S, S), (206, 118, 20))
    e(3, .5, .30, .22, (200, 206, 212), (255, 248, 230)); e(3, .5, .30, .12, (240, 243, 246), (255, 253, 244)); e(3, .5, .76, .15, (120, 18, 18), None); return im
def vidrio(): return Image.new("RGB", (64, 64), (62, 78, 84))
