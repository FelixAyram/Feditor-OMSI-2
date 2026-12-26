"""De que esta hecho cada pedazo: funciones (p, n, c) -> color 0..1 de cada punto; c es la paleta del esquema de pintura."""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from forma import V, unit, ruido, paso, raya

LUZ, LADO = unit(V(0.0, 0.30, 1.0)), unit(V(0.6, 0.8, 0.0))
gris = lambda k: V(k, k, k * 1.015)


def lista(p, col): return np.tile(V(col), (len(p), 1))
def mez(a, b, t): t = np.asarray(t)[:, None]; return a * (1 - t) + b * t


def relieve(p, n, h, f=1.0, e=0.0016):
    """lo que cambia la luz de un relieve de altura h(p) (metros) que la malla no tiene"""
    g = np.empty_like(p)
    for i in range(3):
        d = np.zeros(3); d[i] = e; g[:, i] = (h(p + d) - h(p - d)) / (2 * e)
    g -= n * (g * n).sum(1)[:, None]; m = unit(n - g) - n
    return np.clip(1 + f * (m @ LUZ + 0.45 * np.abs(m @ LADO) * np.sign(m @ LADO)), 0.45, 1.5)


def cielo(n):
    """lo que refleja un cromado: cielo arriba, el horizonte claro, el piso oscuro"""
    z = n[:, 2] + 0.10 * n[:, 1]; k = np.interp(z, [-1, -0.45, -0.12, 0.02, 0.10, 0.35, 0.7, 1], [0.34, 0.20, 0.12, 0.30, 0.98, 0.78, 0.62, 0.90]); return k


def tinte(f, brilla=0.0, esc=1.0): f.brilla, f.esc = brilla, esc; return f       # (esc: cuanta textura se lleva)


def cromo(tono=(0.93, 0.95, 0.98), k=1.0): return lambda p, n, c: lista(p, tono) * (0.10 + 0.88 * cielo(n) * k)[:, None]


def metal(tono=0.58, frec=60):
    """aluminio o acero pintado: menos espejo, algo de mugre"""
    def f(p, n, c):
        b = lista(p, gris(tono) if np.isscalar(tono) else tono); return b * (0.66 + 0.42 * cielo(n) + 0.07 * ruido(p, frec, 3, 2) - 0.16 * paso(0.1, 0.6, ruido(p, 9, 5)))[:, None]
    return tinte(f, esc=0.75)


def plastico(tono=0.115, grano=0.10):
    def f(p, n, c):
        b = lista(p, gris(tono) if np.isscalar(tono) else tono); return b * (0.92 + 0.34 * paso(0.2, 1.0, n[:, 2]) + grano * ruido(p, 420, 7, 1) + 0.10 * ruido(p, 12, 2))[:, None]
    return tinte(f, esc=0.6)


def goma(c0, R, dibujo=26, cara=0.018):
    """una cubierta: el dibujo en la banda, letras claras apenas en el costado"""
    c0 = V(c0)
    def f(p, n, c):
        q = p - c0; a = np.arctan2(q[:, 2], q[:, 1]) / (2 * math.pi); r = np.hypot(q[:, 1], q[:, 2]); x = q[:, 0]; b = 0.105 + 0.02 * ruido(p, 40, 1, 2)
        banda = paso(R - cara, R - cara + 0.004, r); w = np.abs(((a * dibujo + np.sign(x) * 0.25 + np.abs(x) * 9) % 1) - 0.5)
        b = b * (1 - 0.62 * banda * paso(0.36, 0.42, w)) * (1 - 0.6 * banda * raya(x, 0.004, 0.002))
        b += 0.05 * (1 - banda) * (raya(r - (R - cara - 0.010), 0.0016) + raya(r - (R - cara - 0.022), 0.0016)) + 0.05 * banda * paso(0.3, 1, n[:, 2])
        return np.column_stack([b * 1.02, b, b * 0.98])
    return tinte(f, esc=0.6)


def pintura(que="pintura", extra=None, mate=0.0):
    """chapa pintada: el color, mas claro donde da el cielo, un brillo, y abajo tierra. extra(p, n, c, col) agrega franjas y letras"""
    def f(p, n, c):
        col = lista(p, c[que])
        if extra is not None: col = extra(p, n, c, col)
        z = n[:, 2]; bri = (np.exp(-((z - 0.80) / 0.13) ** 2) * 0.30 + np.exp(-((z - 0.10) / 0.10) ** 2) * 0.10) * (1 - mate)
        col = col * (0.80 + 0.26 * paso(-0.3, 1.0, z) + 0.02 * ruido(p, 25, 4, 2))[:, None]; col = col * (1 - bri[:, None]) + bri[:, None]
        t = paso(0.42, 0.10, p[:, 2] + 0.06 * ruido(p, 14, 9)) * 0.35; return mez(col, V(0.36, 0.33, 0.29), t)
    return f


def cuero(tono=0.105, costuras=None):
    def f(p, n, c):
        b = (tono * (1 + 0.16 * ruido(p, 300, 11, 1) + 0.18 * ruido(p, 16, 12)) + 0.06 * paso(0.5, 1, n[:, 2])); h = 1.0
        if costuras is not None: d = costuras(p); h = 1 - 0.5 * raya(d, 0.004, 0.003); b = b + 0.05 * raya(np.abs(d) - 0.007, 0.0016, 0.001)
        return gris(1.0)[None] * (b * h)[:, None]
    return tinte(f, esc=0.7)


def color(col, k=0.12, brilla=0.0):
    """parejo, con el cielo encima"""
    return tinte(lambda p, n, c: lista(p, c[col] if isinstance(col, str) else col) * (1 - k + 2 * k * paso(-1, 1, n[:, 2]))[:, None], brilla)


def lente(col, c0, eje=(0, -1, 0), brilla=0.75, paso_=0.0075):
    """una luz con su vidrio tallado"""
    c0, e = V(c0), unit(V(eje)); u = unit(np.cross(e, (0, 0, 1))); w = np.cross(e, u)
    def f(p, n, c):
        q = p - c0; a, b = q @ u, q @ w; t = 1 - 0.20 * np.maximum(raya((a / paso_ % 1) - 0.5, 0.18, 0.2), raya((b / paso_ % 1) - 0.5, 0.18, 0.2))
        return np.clip(lista(p, col) * (t * (0.80 + 0.35 * paso(0.0, 1.0, n @ e)))[:, None] + 0.18 * paso(0.75, 0.95, n[:, 2] * 0.6 + n @ e * 0.7)[:, None], 0, 1)
    return tinte(f, brilla)


def faro(c0, R, eje=(0, 1, 0), alto=1.0):
    """el faro: vidrio claro, el reflector con sus gajos y la lampara al medio"""
    c0, e = V(c0), unit(V(eje)); u = unit(np.cross(e, (0, 0, 1))); w = np.cross(e, u)
    def f(p, n, c):
        q = p - c0; a, b = q @ u / R, q @ w / R / alto; r = np.hypot(a, b); g = np.arctan2(b, a) / (2 * math.pi); k = 0.70 + 0.20 * np.cos(g * 2 * math.pi * 14) * paso(0.25, 0.7, r)
        k = k * (1 - 0.40 * paso(0.86, 1.0, r)) + 0.45 * np.exp(-(r / 0.24) ** 2) + 0.10 * paso(-0.2, 0.8, b); return np.clip(np.column_stack([k * 1.0, k * 0.995, k * 0.95]), 0, 1)
    return tinte(f, 0.6)


_fuentes = {}
def letras(txt, alto=64, negrita=True):
    """un texto como mascara (h, w) 0..1"""
    k = (txt, alto, negrita)
    if k not in _fuentes:
        try: fu = ImageFont.truetype("arialbd.ttf" if negrita else "arial.ttf", alto)
        except OSError: fu = ImageFont.load_default(alto)
        b = fu.getbbox(txt); im = Image.new("L", (b[2] - b[0] + 4, b[3] - b[1] + 4)); ImageDraw.Draw(im).text((2 - b[0], 2 - b[1]), txt, fill=255, font=fu); _fuentes[k] = np.asarray(im, float) / 255
    return _fuentes[k]


def estampa(m, x, y, ancho, alto):
    """la mascara m centrada en x = y = 0, de ancho x alto metros"""
    h, w = m.shape; i = ((x / ancho + 0.5) * w).astype(int); j = ((0.5 - y / alto) * h).astype(int); ok = (i >= 0) & (i < w) & (j >= 0) & (j < h); o = np.zeros(len(x)); o[ok] = m[j[ok], i[ok]]; return o


def patente(c0, gira=0.0, ancho=0.18, alto=0.115):
    """la chapa patente, de atras: x a la derecha del que mira es -x... (mirando hacia adelante, x va a la derecha)"""
    c0 = V(c0); w = V(0, -math.sin(math.radians(gira)), math.cos(math.radians(gira)))
    def f(p, n, c):
        q = p - c0; x, y = q[:, 0], q @ w; col = lista(p, (0.90, 0.91, 0.89)); atras = n[:, 1] < -0.4
        a, b = c["patente"]; m = np.maximum(estampa(letras(a), x, y - 0.022, ancho * 0.62, alto * 0.30), estampa(letras(b), x, y + 0.026, ancho * 0.74, alto * 0.36))
        borde = np.maximum(paso(ancho / 2 - 0.008, ancho / 2 - 0.006, np.abs(x)) * paso(ancho / 2 - 0.002, ancho / 2 - 0.004, np.abs(x)), paso(alto / 2 - 0.008, alto / 2 - 0.006, np.abs(y)) * paso(alto / 2 - 0.002, alto / 2 - 0.004, np.abs(y)))
        col = mez(col, V(0.08, 0.09, 0.12), np.maximum(m, borde * 0.8)); return np.where(atras[:, None], col, gris(0.16))
    return f


def pano(p, n, base, sem, arrugas=1.0, frec=(9, 9, 9), hilo=0.05):
    """base (k, 3) de tela: arrugas que toman la luz, hilado, un poco gastada donde sobresale"""
    h = lambda q: 0.0060 * np.abs(ruido(q, frec, sem, 3)) + 0.0020 * ruido(q, V(frec) * 3.1, sem + 5, 2)
    return base * (relieve(p, n, h, 1.05 * arrugas, 0.003) * (1 + hilo * ruido(p, 520, sem + 1, 1) + 0.07 * ruido(p, 7, sem + 2)) * (0.94 + 0.10 * paso(-0.2, 1, n[:, 2])))[:, None]
