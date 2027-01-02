"""Las texturas de los coches propios, dibujadas aca: la pintura (color, suciedad y desgaste), la paleta de piezas, el vidrio, la ropa."""
import functools, math, os, struct
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
import fuente
from forma import CELDA, LLANTAS, LOSA, ROPA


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
        else: r = np.zeros(len(o), [("x", "u1", 8), ("c", "u1", 8)]); r["x"][:, :2] = alfa if np.isscalar(alfa) else np.repeat([alfa], max(1, h // 4), 0)[:, np.arange(max(1, w // 4)) * 2 // max(1, w // 4)].reshape(-1, 1); r["c"] = np.frombuffer(o.tobytes(), "u1").reshape(-1, 8); datos.append(r.tobytes())
    cab = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, H, W, len(datos[0]), 0, n) + struct.pack("<2I4s5I", 32, 4, b"DXT1" if alfa is None else b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0); open(ruta, "wb").write(cab + b"".join(datos))


# nombre: (color, metalizado 0..1); los nombres solo para el .cti
COLORES = dict(blanco=(236, 237, 236), plata=(176, 181, 186), grafito=(76, 80, 86), negro=(22, 23, 26), rojo=(168, 24, 28), bordo=(88, 20, 30), azul=(26, 58, 122), celeste=(120, 160, 190), verde=(36, 74, 56), arena=(190, 176, 148), cobre=(150, 78, 40), oliva=(96, 100, 72), naranja=(206, 92, 22))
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


def paleta():
    K = 128; S = 3; im = Image.new("RGB", (8 * K * S, 8 * K * S)); d = ImageDraw.Draw(im); liso = dict(negro=(18, 18, 20), goma=(26, 26, 27), plastico=(44, 45, 48), gris=(120, 122, 125), plata=(186, 189, 193), cromo=(214, 218, 224), blanco=(232, 232, 228), crema=(236, 232, 214), ambar=(226, 122, 20), chapa=(150, 152, 156), tapizado=(58, 60, 66), tapizado_claro=(118, 114, 106), cuero=(116, 72, 44), tela=(66, 72, 86), tablero=(40, 41, 45), volante=(24, 24, 26), techo=(172, 168, 160), llanta=(182, 185, 190), llanta_negra=(46, 47, 50), disco=(132, 130, 128), piso=(48, 48, 50), madera=(112, 72, 40), vidrio_oscuro=(34, 42, 50), reversa=(230, 230, 226), espejo=(150, 168, 184), rojo=(150, 16, 18), luz_fina=(224, 234, 244), grafito=(70, 73, 78), marco=(16, 16, 18), caucho=(30, 30, 32), alfombra=(36, 36, 40), beige=(176, 160, 130), azul=(40, 70, 130))
    def c(n): k = CELDA[n]; return (k % 8) * K * S, (k // 8) * K * S
    def R(n, x0, y0, x1, y1, col, r=0): X, Y = c(n); q = K * S; d.rounded_rectangle([X + x0 * q, Y + y0 * q, X + x1 * q, Y + y1 * q], r * q, col)
    def O(n, x, y, r, col): X, Y = c(n); q = K * S; d.ellipse([X + (x - r) * q, Y + (y - r) * q, X + (x + r) * q, Y + (y + r) * q], col)
    for n, col in liso.items(): R(n, 0, 0, 1, 1, col)
    def lente(n, x, y, r, c=(150, 158, 168)): O(n, x, y, r, (22, 24, 28)); O(n, x, y, r * .90, c); O(n, x, y, r * .74, (56, 62, 72)); O(n, x, y, r * .60, (196, 206, 216)); O(n, x, y, r * .34, (246, 249, 252)); O(n, x - r * .25, y - r * .28, r * .16, (255, 255, 255))
    for n in ("faro", "faro_doble", "faro_led"): R(n, 0, 0, 1, 1, (44, 47, 52)); R(n, .02, .04, .98, .96, (96, 103, 112), .08); R(n, .02, .04, .98, .40, (120, 128, 138), .08)
    lente("faro", .30, .52, .25); lente("faro", .60, .50, .19); R("faro", .80, .10, .97, .90, (222, 134, 44), .05); R("faro", .04, .86, .78, .94, (236, 242, 248), .03)
    lente("faro_doble", .50, .30, .24); lente("faro_doble", .50, .72, .22); R("faro_doble", .82, .08, .97, .92, (222, 134, 44), .04); R("faro_doble", .04, .06, .12, .94, (232, 240, 248), .03)
    [lente("faro_led", x, .56, .125, (120, 128, 140)) for x in (.20, .44, .68)]; R("faro_led", .02, .08, .98, .22, (240, 246, 252), .04); R("faro_led", .88, .08, .98, .92, (240, 246, 252), .04)
    R("faro_viejo", 0, 0, 1, 1, (188, 192, 198)); R("faro_viejo", .04, .05, .96, .95, (206, 214, 220), .05); [R("faro_viejo", .06 + i * .075, .07, .065 + i * .075, .93, (172, 182, 192)) for i in range(12)]; O("faro_viejo", .5, .5, .26, (232, 238, 242)); O("faro_viejo", .5, .5, .14, (252, 252, 250))
    R("faro_redondo", 0, 0, 1, 1, (196, 200, 206)); O("faro_redondo", .5, .5, .5, (206, 212, 218)); O("faro_redondo", .5, .5, .43, (150, 160, 170)); O("faro_redondo", .5, .5, .20, (244, 246, 246))
    for i in range(9): R("faro_redondo", .12 + i * .09, .12, .125 + i * .09, .88, (182, 192, 202))
    for n in ("cola", "cola_curva", "cola_c", "cola_vieja"): R(n, 0, 0, 1, 1, (84, 6, 10)); R(n, .02, .03, .98, .97, (158, 14, 18), .06)
    R("cola", .05, .10, .62, .52, (206, 24, 26), .05); R("cola", .05, .60, .40, .90, (218, 216, 212), .04); R("cola", .44, .60, .95, .90, (226, 128, 36), .04); R("cola", .66, .10, .95, .52, (224, 40, 38), .05); [R("cola", .05 + i * .06, .06, .054 + i * .06, .94, (112, 8, 12)) for i in range(16)]
    O("cola_curva", .5, .28, .22, (226, 40, 38)); O("cola_curva", .5, .28, .12, (246, 96, 84)); R("cola_curva", .16, .56, .84, .72, (226, 130, 38), .05); R("cola_curva", .16, .78, .84, .92, (222, 220, 216), .05)
    R("cola_c", .06, .10, .94, .30, (244, 44, 40), .06); R("cola_c", .06, .10, .20, .90, (244, 44, 40), .06); R("cola_c", .06, .74, .60, .90, (244, 44, 40), .06); R("cola_c", .28, .40, .92, .64, (112, 10, 14), .05); R("cola_c", .66, .72, .94, .90, (220, 218, 214), .04)
    R("cola_vieja", .04, .06, .96, .36, (226, 130, 38), .02); R("cola_vieja", .04, .40, .96, .70, (200, 20, 22), .02); R("cola_vieja", .04, .74, .96, .94, (224, 222, 216), .02); [R("cola_vieja", 0, .06 + i * .055, 1, .064 + i * .055, (96, 20, 16)) for i in range(17)]
    R("cola_led", 0, 0, 1, 1, (70, 8, 12)); R("cola_led", 0, .30, 1, .70, (232, 32, 34)); R("cola_tira", 0, 0, 1, 1, (66, 8, 12)); R("cola_tira", 0, .28, 1, .60, (244, 46, 42)); R("cola_tira", .62, .66, .97, .92, (222, 128, 38), .02)
    R("panal", 0, 0, 1, 1, (10, 10, 11)); [d.regular_polygon((c("panal")[0] + (x + .5 * (y % 2)) * .143 * K * S, c("panal")[1] + y * .125 * K * S, .066 * K * S), 6, 0, (40, 41, 44)) for x in range(-1, 9) for y in range(10)]; [d.regular_polygon((c("panal")[0] + (x + .5 * (y % 2)) * .143 * K * S, c("panal")[1] + y * .125 * K * S, .050 * K * S), 6, 0, (12, 12, 13)) for x in range(-1, 9) for y in range(10)]
    for n in [x for x in CELDA if x.startswith("ll_")]:                                          # las llantas, para los niveles lejanos (la goma alrededor)
        q = K * S; X, Y = c(n); d.rectangle([X, Y, X + q - 1, Y + q - 1], (30, 30, 32)); r = .47 * (.63 if n == "ll_taza" else .66 if n == "ll_chapa" else .735); osc = n == "ll_disco"; cl = (74, 76, 80) if osc else (182, 185, 190); O(n, .5, .5, r, cl); O(n, .5, .5, r * .92, (24, 24, 26)); e = n[3:] if n[3:] in LLANTAS else "cinco" if osc else None
        if e:
            O(n, .5, .5, r * .62, (84, 84, 84)); k, bar = LLANTAS[e]
            for i in range(k):
                h = 2 * math.pi * i / k; dr, l = np.array([math.cos(h), -math.sin(h)]), np.array([-math.sin(h), -math.cos(h)])
                for b in bar: P = [dr * u + l * (o - a) for u, o, a in b] + [dr * u + l * (o + a) for u, o, a in b[::-1]]; d.polygon([(X + (.5 + p[0] * r) * q, Y + (.5 + p[1] * r) * q) for p in P], cl)
            O(n, .5, .5, r * .19, cl)
        elif e is None and n == "ll_chapa": O(n, .5, .5, r * .92, (150, 152, 156)); O(n, .5, .5, r * .72, (112, 114, 118)); [O(n, .5 + r * .63 * math.cos(h), .5 + r * .63 * math.sin(h), r * .08, (22, 22, 24)) for h in np.arange(8) * math.pi / 4]; O(n, .5, .5, r * .50, (172, 174, 178)); O(n, .5, .5, r * .24, (140, 142, 146))
        else: O(n, .5, .5, r * .92, (228, 222, 202)); O(n, .5, .5, r * .66, (214, 218, 224)); O(n, .5, .5, r * .46, (184, 190, 198)); O(n, .5, .5, r * .18, (230, 233, 238))
    R("rejilla", 0, 0, 1, 1, (20, 20, 22)); [R("rejilla", 0, .10 + i * .20, 1, .17 + i * .20, (126, 129, 134)) for i in range(5)]
    R("malla", 0, 0, 1, 1, (14, 14, 15)); [(R("malla", .04 + i * .12, 0, .06 + i * .12, 1, (46, 47, 50)), R("malla", 0, .04 + i * .12, 1, .06 + i * .12, (46, 47, 50))) for i in range(8)]
    R("pantalla", 0, 0, 1, 1, (12, 13, 16)); [(O("pantalla", x, .5, .20, (60, 66, 76)), O("pantalla", x, .5, .17, (18, 20, 24)), R("pantalla", x - .015, .36, x + .015, .52, (226, 70, 40))) for x in (.25, .75)]; R("pantalla", .44, .30, .56, .70, (70, 120, 150), .02)
    R("taxi", 0, 0, 1, 1, (244, 206, 60)); X, Y = c("taxi"); q = K * S; g = lambda x: X + x * q; f = lambda y: Y + y * q; tr = lambda *p: d.line([(g(a), f(b)) for a, b in p], (26, 26, 28), int(.045 * q), joint="curve")   # (TAXI, a trazos: ninguna letra ajena)
    tr((.10, .30), (.30, .30)); tr((.20, .30), (.20, .72)); tr((.33, .72), (.42, .29), (.51, .72)); tr((.365, .58), (.475, .58)); tr((.57, .30), (.75, .72)); tr((.75, .30), (.57, .72)); tr((.87, .28), (.87, .73))
    return im.resize((8 * K, 8 * K), Image.LANCZOS)


def _orig(n): return Image.open(os.path.join(fuente.GLB, "texturas", n + ".png")).convert("RGB")
def _aclara(im, g, k): return Image.fromarray((np.clip((np.asarray(im, float) / 255) ** g * k, 0, 1) * 255).astype(np.uint8))


def rueda(t, K=128):
    """la foto de costado de la rueda de t, sin fondo de coche"""
    C, N, U, m = fuente.ruedas(fuente.carga(t.glb))[3][0]; T = np.asarray(_orig(m), float); S = K * 3; R = np.abs(C[..., 1:]).max() / .97; X, Y = (C[..., 1] / R + 1) * S / 2, (1 - C[..., 2] / R) * S / 2; z = np.full((S, S), -9.); a = np.tile(np.array([24., 24, 25]), (S, S, 1)); d = (X[:, 1] - X[:, 0]) * (Y[:, 2] - Y[:, 0]) - (X[:, 2] - X[:, 0]) * (Y[:, 1] - Y[:, 0])
    for i in np.flatnonzero(d < -1e-6):
        x0, x1, y0, y1 = max(0, int(X[i].min())), min(S, int(X[i].max()) + 2), max(0, int(Y[i].min())), min(S, int(Y[i].max()) + 2); yy, xx = np.mgrid[y0:y1, x0:x1] + .5; w1 = ((xx - X[i, 0]) * (Y[i, 2] - Y[i, 0]) - (X[i, 2] - X[i, 0]) * (yy - Y[i, 0])) / d[i]; w2 = ((X[i, 1] - X[i, 0]) * (yy - Y[i, 0]) - (xx - X[i, 0]) * (Y[i, 1] - Y[i, 0])) / d[i]; w = np.stack([1 - w1 - w2, w1, w2], -1); p = w @ C[i, :, 0]; q = (w.min(-1) > -1e-6) & (p > z[y0:y1, x0:x1])
        if not q.any(): continue
        uv = w[q] @ U[i]; n = w[q] @ N[i]; h, v = T.shape[:2]; c = T[np.clip((uv[:, 1] * h).astype(int), 0, h - 1), np.clip((uv[:, 0] * v).astype(int), 0, v - 1)]; z[y0:y1, x0:x1][q] = p[q]; a[y0:y1, x0:x1][q] = c * (.45 + .45 * np.clip(n[:, 0], 0, 1) + .2 * np.clip(n[:, 2], 0, 1))[:, None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((K, K), Image.LANCZOS)


@functools.lru_cache(None)
def piezas():
    """2048: 4 x 4 losas de 512 (forma.LOSA). La 0 es la paleta; 8 y 9, las ruedas de cada coche"""
    from autos import TIPOS
    im = Image.new("RGB", (2048, 2048), (30, 30, 32)); im.paste(paleta().resize((512, 512), Image.LANCZOS), (0, 0))
    for n, k in LOSA.items(): q = _orig(n).resize((512, 512), Image.LANCZOS); im.paste(_aclara(q, .82, 1.12) if "Inter" in n else _aclara(q, .92, 1.05), (k % 4 * 512, k // 4 * 512))
    for i, t in enumerate(TIPOS): L = 8 + i // 16; im.paste(rueda(t), (L % 4 * 512 + i % 16 % 4 * 128, L // 4 * 512 + i % 16 // 4 * 128))
    return im


@functools.lru_cache(None)
def interior():
    """2048 x 1024: las dos fotos de interiores enteras (en coche_piezas.dds van a la mitad)"""
    im = Image.new("RGB", (2048, 1024)); [im.paste(_aclara(_orig(f"UCB_Interiors_{k + 1}"), .82, 1.12), (1024 * k, 0)) for k in (0, 1)]; return im


TAXI = (772, 836, 1012, 932)  # el cartel de taxi_a, en el hueco libre de las luces (de 1024)


@functools.lru_cache(None)
def luces(prendidas=False):
    q = _orig("UCB_Lights_and_Glass"); q = (_aclara(q, .75, 1.6) if prendidas else _aclara(q, .80, 1.25)).convert("RGB"); return cartel(q, prendidas)


def cartel(q, prendido):
    from PIL import ImageDraw, ImageFont
    q = q.copy(); g = ImageDraw.Draw(q); R = TAXI; g.rectangle((R[0] - 8, R[1] - 8, R[2] + 8, R[3] + 8), (255, 196, 84) if prendido else (214, 132, 14))
    g.text(((R[0] + R[2]) / 2, (R[1] + R[3]) / 2), "TAXI", (26, 19, 10), font=ImageFont.truetype("arialbd.ttf", 84), anchor="mm"); return q


def vidrio():
    """32 x 16: a la izquierda las ventanas, a la derecha lo claro de los faros"""
    im = Image.new("RGB", (32, 16), (40, 46, 50)); im.paste((190, 200, 208), (16, 0, 32, 16)); return im


GENTES = [dict(piel=(222, 178, 150), pelo=(58, 40, 28), remera=(48, 74, 118), pantalon=(40, 44, 56), piel2=(150, 104, 78), remera2=(196, 190, 180)), dict(piel=(236, 196, 170), pelo=(142, 98, 54), remera=(152, 44, 46), pantalon=(62, 66, 76), piel2=(208, 162, 130), remera2=(54, 92, 74)), dict(piel=(118, 80, 60), pelo=(20, 18, 18), remera=(214, 208, 196), pantalon=(48, 60, 84), piel2=(228, 184, 158), remera2=(58, 58, 64)), dict(piel=(206, 160, 128), pelo=(128, 128, 130), remera=(70, 96, 76), pantalon=(104, 94, 78), piel2=(238, 202, 178), remera2=(168, 104, 48))]


def gente(k):
    """4 x 4 celdas: lisas, y las dos caras dibujadas"""
    Q = 32; S = 6; q = Q * S; im = Image.new("RGB", (4 * q, 4 * q), (90, 90, 92)); d = ImageDraw.Draw(im); g = dict(GENTES[k], calzado=(34, 30, 28), pelo2=GENTES[(k + 2) % 4]["pelo"], cinturon=(30, 30, 32), cara=GENTES[k]["piel"], cara2=GENTES[k]["piel2"])
    for n, i in ROPA.items(): X, Y = (i % 4) * q, (i // 4) * q; d.rectangle([X, Y, X + q - 1, Y + q - 1], g[n])
    for n, pe in (("cara", "pelo"), ("cara2", "pelo2")):
        i = ROPA[n]; X, Y = (i % 4) * q, (i // 4) * q; c = np.array(g[n], float); f = lambda x: X + x * q; h = lambda y: Y + y * q; T = lambda v: tuple(int(u) for u in np.clip(v, 0, 255)); E = lambda x, y, a, b, col: d.ellipse([f(x - a), h(y - b), f(x + a), h(y + b)], T(col))
        for l in (-1, 1):
            E(.5 + l * .19, .46, .085, .040, c * .80); E(.5 + l * .19, .465, .062, .027, np.array([236, 234, 230])); E(.5 + l * .185, .465, .028, .028, np.array([52, 38, 28])); d.line([(f(.5 + l * .10), h(.395)), (f(.5 + l * .20), h(.37)), (f(.5 + l * .29), h(.40))], T(np.array(g[pe]) * .85), int(.030 * q), joint="curve"); E(.5 + l * .25, .62, .07, .05, c * [1.03, .93, .92])
        E(.5, .635, .055, .018, c * .78); d.line([(f(.38), h(.745)), (f(.5), h(.752)), (f(.62), h(.745))], T(c * [.62, .42, .40]), int(.026 * q)); d.line([(f(.42), h(.775)), (f(.58), h(.775))], T(c * [.92, .70, .68]), int(.024 * q)); E(.5, .86, .10, .012, c * .90)
    return im.resize((4 * Q, 4 * Q), Image.LANCZOS)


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
