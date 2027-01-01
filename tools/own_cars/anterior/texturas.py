"""Las texturas de los coches propios, dibujadas aca: la pintura (color, suciedad y desgaste), la paleta de piezas, el vidrio, la ropa."""
import math, os, struct
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from forma import CELDA, ROPA


def _b(a):
    h, w = a.shape[:2]; return a.reshape(h // 4, 4, w // 4, 4, -1).transpose(0, 2, 1, 3, 4).reshape(-1, 16, a.shape[2])


def dxt1(a):
    """a (h, w, 3) 0..255 -> bloques DXT1 (extremos por el eje principal)"""
    b = _b(a[:, :, :3]).astype(float); m = b.mean(1, keepdims=True); d = b - m; c = np.einsum("nij,nik->njk", d, d); v = np.ones((len(b), 3)) / math.sqrt(3)
    for _ in range(6): v = np.einsum("njk,nk->nj", c, v) + 1e-9; v /= np.linalg.norm(v, axis=1, keepdims=True)
    p = np.einsum("nij,nj->ni", d, v); hi = m[:, 0] + v * p.max(1, keepdims=True); lo = m[:, 0] + v * p.min(1, keepdims=True); q = lambda x: (np.clip(np.round(x[:, 0] * 31 / 255), 0, 31).astype(int) << 11) | (np.clip(np.round(x[:, 1] * 63 / 255), 0, 63).astype(int) << 5) | np.clip(np.round(x[:, 2] * 31 / 255), 0, 31).astype(int)
    e0, e1 = q(hi), q(lo); e0, e1 = np.maximum(e0, e1), np.minimum(e0, e1); u = lambda e: np.stack([(e >> 11) * 255 / 31, ((e >> 5) & 63) * 255 / 63, (e & 31) * 255 / 31], -1); c0, c1 = u(e0), u(e1); pal = np.stack([c0, c1, (2 * c0 + c1) / 3, (c0 + 2 * c1) / 3], 1)
    k = ((b[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1); k[e0 == e1] = 0; bits = (k.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1).astype("<u4"); o = np.zeros(len(b), [("a", "<u2"), ("b", "<u2"), ("c", "<u4")]); o["a"], o["b"], o["c"] = e0, e1, bits; return o


def dds(ruta, im, alfa=None):
    """im PIL RGB -> DXT1 con mips; alfa (0..255, parejo) -> DXT5"""
    W, H = im.size; n = int(math.log2(max(W, H))) + 1; datos = []
    for i in range(n):
        w, h = max(1, W >> i), max(1, H >> i); a = np.asarray(im.resize((w, h), Image.BOX) if i else im.convert("RGB")); a = np.tile(a, (math.ceil(4 / h) if h < 4 else 1, math.ceil(4 / w) if w < 4 else 1, 1)); o = dxt1(a)
        if alfa is None: datos.append(o.tobytes())
        else: r = np.zeros(len(o), [("x", "u1", 8), ("c", "u1", 8)]); r["x"][:, :2] = alfa; r["c"] = np.frombuffer(o.tobytes(), "u1").reshape(-1, 8); datos.append(r.tobytes())
    cab = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, H, W, len(datos[0]), 0, n) + struct.pack("<2I4s5I", 32, 4, b"DXT1" if alfa is None else b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0); open(ruta, "wb").write(cab + b"".join(datos))


# nombre: (color, metalizado 0..1); los nombres solo para el .cti
COLORES = dict(blanco=(236, 237, 236), plata=(176, 181, 186), grafito=(76, 80, 86), negro=(22, 23, 26), rojo=(168, 24, 28), bordo=(88, 20, 30), azul=(26, 58, 122), celeste=(120, 160, 190), verde=(36, 74, 56), arena=(190, 176, 148), cobre=(150, 78, 40), oliva=(96, 100, 72))
VIEJOS = dict(crema=(226, 214, 180), turquesa=(92, 156, 152), verde_agua=(150, 186, 164), ladrillo=(150, 62, 44), azul_noche=(30, 42, 74), mostaza=(196, 152, 56))


def pintura(color, sucio, gasto, seed, techo=None):
    """128 x 64: a lo largo el largo del coche, para abajo el alto. sucio y gasto 0..1"""
    r = np.random.default_rng(seed); W, H = 128, 64; c = np.array(color, float); a = np.tile(c, (H, W, 1)); z = (1 - (np.arange(H) + .5) / H) * 2.4; y = np.arange(W) / W
    def nube(k): return np.asarray(Image.fromarray((r.random((k, 2 * k)) * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), float) / 255
    a *= (0.97 + 0.05 * np.clip(z / 1.4, 0, 1))[:, None, None]
    if techo is not None: a[z > 1.12] = techo
    if gasto > 0:
        n = nube(9); opaco = np.clip((n - .35) * 1.6, 0, 1)[..., None] * gasto * .45; a = a * (1 - opaco) + (0.55 * a + 0.45 * np.array([170, 168, 162])) * opaco; oxido = (np.clip((nube(16) - (.80 - .16 * gasto)) * 9, 0, 1) * np.clip(1.1 - z / .75, 0, 1)[:, None])[..., None]; a = a * (1 - oxido) + np.array([104, 62, 38]) * oxido
        if gasto > .7: x0 = int(r.uniform(.60, .66) * W); a[(z < .92), x0:x0 + 14] = np.array([128, 126, 122]) + r.normal(0, 3, 3)                     # (un panel con antioxido)
    s = (np.clip(1.15 - z / (.40 + .55 * sucio), 0, 1)[:, None] ** 1.4 * sucio * (0.6 + .6 * nube(12)))[..., None]; s = np.clip(s, 0, .85); a = a * (1 - s) + np.array([118, 106, 88]) * s
    return Image.fromarray(np.clip(a + r.normal(0, 1.0, (H, W, 1)), 0, 255).astype(np.uint8))


def piezas():
    K = 64; S = 4; im = Image.new("RGB", (8 * K * S, 8 * K * S)); d = ImageDraw.Draw(im); liso = dict(negro=(18, 18, 20), goma=(26, 26, 27), plastico=(44, 45, 48), gris=(120, 122, 125), plata=(186, 189, 193), cromo=(214, 218, 224), blanco=(232, 232, 228), crema=(236, 232, 214), ambar=(226, 122, 20), chapa=(150, 152, 156), tapizado=(58, 60, 66), tapizado_claro=(118, 114, 106), cuero=(116, 72, 44), tela=(66, 72, 86), tablero=(40, 41, 45), volante=(24, 24, 26), techo=(172, 168, 160), llanta=(182, 185, 190), llanta_negra=(46, 47, 50), disco=(132, 130, 128), piso=(48, 48, 50), madera=(112, 72, 40), vidrio_oscuro=(34, 42, 50), reversa=(230, 230, 226), marco=(30, 30, 32), espejo=(150, 168, 184), rojo=(150, 16, 18), luz_fina=(220, 232, 244), caucho=(30, 30, 32), alfombra=(36, 36, 40), beige=(176, 160, 130), azul=(40, 70, 130))
    def c(n): k = CELDA[n]; return (k % 8) * K * S, (k // 8) * K * S
    def R(n, x0, y0, x1, y1, col, r=0): X, Y = c(n); q = K * S; d.rounded_rectangle([X + x0 * q, Y + y0 * q, X + x1 * q, Y + y1 * q], r * q, col)
    def O(n, x, y, r, col): X, Y = c(n); q = K * S; d.ellipse([X + (x - r) * q, Y + (y - r) * q, X + (x + r) * q, Y + (y + r) * q], col)
    for n, col in liso.items(): R(n, 0, 0, 1, 1, col)
    R("faro", 0, 0, 1, 1, (58, 62, 68)); R("faro", .03, .06, .97, .94, (150, 158, 168), .1); R("faro", .06, .12, .94, .88, (92, 98, 106), .1)
    for x in (.70, .42): O("faro", x, .5, .17, (196, 204, 212)); O("faro", x, .5, .13, (70, 78, 90)); O("faro", x, .5, .09, (236, 242, 248)); O("faro", x - .03, .46, .03, (255, 255, 255))
    R("faro", .08, .22, .20, .78, (224, 140, 50), .04); R("faro", .06, .84, .94, .92, (238, 244, 250))
    R("faro_redondo", 0, 0, 1, 1, (196, 200, 206)); O("faro_redondo", .5, .5, .5, (206, 212, 218)); O("faro_redondo", .5, .5, .43, (150, 160, 170)); O("faro_redondo", .5, .5, .20, (244, 246, 246))
    for i in range(9): R("faro_redondo", .12 + i * .09, .12, .125 + i * .09, .88, (182, 192, 202))
    R("cola", 0, 0, 1, 1, (120, 10, 14)); R("cola", .04, .05, .96, .36, (196, 22, 24), .05); R("cola", .04, .40, .96, .58, (222, 130, 36), .04); R("cola", .04, .62, .60, .95, (170, 14, 18), .05); R("cola", .64, .62, .96, .95, (214, 214, 212), .05)
    for i in range(12): R("cola", .06 + i * .076, .05, .064 + i * .076, .95, (104, 8, 12))
    R("cola_led", 0, 0, 1, 1, (70, 8, 12)); R("cola_led", 0, .30, 1, .70, (232, 32, 34))
    R("rejilla", 0, 0, 1, 1, (20, 20, 22)); [R("rejilla", 0, .10 + i * .20, 1, .17 + i * .20, (126, 129, 134)) for i in range(5)]
    R("malla", 0, 0, 1, 1, (14, 14, 15)); [(R("malla", .04 + i * .12, 0, .06 + i * .12, 1, (46, 47, 50)), R("malla", 0, .04 + i * .12, 1, .06 + i * .12, (46, 47, 50))) for i in range(8)]
    R("pantalla", 0, 0, 1, 1, (12, 13, 16)); [(O("pantalla", x, .5, .20, (60, 66, 76)), O("pantalla", x, .5, .17, (18, 20, 24)), R("pantalla", x - .015, .36, x + .015, .52, (226, 70, 40))) for x in (.25, .75)]; R("pantalla", .44, .30, .56, .70, (70, 120, 150), .02)
    R("taxi", 0, 0, 1, 1, (244, 206, 60)); X, Y = c("taxi"); q = K * S; g = lambda x: X + x * q; f = lambda y: Y + y * q; tr = lambda *p: d.line([(g(a), f(b)) for a, b in p], (26, 26, 28), int(.045 * q), joint="curve")   # (TAXI, a trazos: ninguna letra ajena)
    tr((.10, .30), (.30, .30)); tr((.20, .30), (.20, .72)); tr((.33, .72), (.42, .29), (.51, .72)); tr((.365, .58), (.475, .58)); tr((.57, .30), (.75, .72)); tr((.75, .30), (.57, .72)); tr((.87, .28), (.87, .73))
    return im.resize((8 * K, 8 * K), Image.LANCZOS)


GENTES = [dict(piel=(222, 178, 150), pelo=(58, 40, 28), remera=(48, 74, 118), pantalon=(40, 44, 56), piel2=(150, 104, 78), remera2=(196, 190, 180)), dict(piel=(236, 196, 170), pelo=(142, 98, 54), remera=(152, 44, 46), pantalon=(62, 66, 76), piel2=(208, 162, 130), remera2=(54, 92, 74)), dict(piel=(118, 80, 60), pelo=(20, 18, 18), remera=(214, 208, 196), pantalon=(48, 60, 84), piel2=(228, 184, 158), remera2=(58, 58, 64)), dict(piel=(206, 160, 128), pelo=(128, 128, 130), remera=(70, 96, 76), pantalon=(104, 94, 78), piel2=(238, 202, 178), remera2=(168, 104, 48))]


def gente(k):
    im = Image.new("RGB", (32, 16)); d = ImageDraw.Draw(im); g = dict(GENTES[k], calzado=(34, 30, 28)); g["labio"] = tuple(int(v * .78) for v in g["piel"])
    for n, i in ROPA.items(): x, y = (i % 4) * 8, (i // 4) * 8; d.rectangle([x, y, x + 7, y + 7], g[n])
    return im


def cielo():
    """el reflejo: una esfera de cielo y calle, dibujada"""
    n = 128; y, x = (np.mgrid[0:n, 0:n] + .5) / n * 2 - 1; r = np.clip(x * x + y * y, 0, 1); nz = 2 * (1 - r) - 1; ny = -y * 2 * np.sqrt(np.clip(1 - r, 0, 1)); h = ny; t = np.clip(h, 0, 1)[..., None]; s = (1 - t ** .6) * np.array([214, 222, 230]) + t ** .6 * np.array([96, 138, 190]); g = np.clip(-h, 0, 1)[..., None]; p = (1 - g) * np.array([112, 112, 112]) + g * np.array([58, 58, 60]); a = np.clip((h + .03) / .06, 0, 1)[..., None]; c = p * (1 - a) + s * a; b = np.exp(-((h - .10) / .07) ** 2)[..., None] * .25 * (np.sin(x * 9) > .2)[..., None]; return Image.fromarray(np.clip(c * (1 - b) + 90 * b, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2))


def sombra(ruta):
    """la sombra de contacto: negro con alfa, 64 x 128, DXT5"""
    H, W = 128, 64; datos = []; n = 8
    y, x = (np.mgrid[0:H, 0:W] + .5); a = 1 / (1 + np.exp(-(np.minimum(np.minimum(x, W - x) / W * 2.3, np.minimum(y, H - y) / H * 5.0) - .42) * 11)); a = np.clip((a - a[0, 0]) / (a.max() - a[0, 0]), 0, 1) * 185; b = a
    for i in range(n):
        q = np.tile(b, (math.ceil(4 / b.shape[0]) if b.shape[0] < 4 else 1, math.ceil(4 / b.shape[1]) if b.shape[1] < 4 else 1)); B = _b(q[..., None])[..., 0]; o = b""
        for t in B:
            hi, lo = int(round(t.max())), int(round(t.min())); pal = np.array([hi, lo] + [((7 - i) * hi + i * lo) / 7 for i in range(1, 7)]); k = np.abs(t[:, None] - pal[None]).argmin(1) if hi > lo else np.zeros(16, int); o += bytes([hi, lo]) + sum(int(v) << (3 * i) for i, v in enumerate(k)).to_bytes(6, "little") + bytes(8)
        datos.append(o); b = b[0::2] if b.shape[1] == 1 and b.shape[0] > 1 else b if b.size == 1 else (b[0::2, 0::2] + b[1::2, 0::2] + b[0::2, 1::2] + b[1::2, 1::2]) / 4
    cab = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, H, W, len(datos[0]), 0, n) + struct.pack("<2I4s5I", 32, 4, b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0); open(ruta, "wb").write(cab + b"".join(datos))
