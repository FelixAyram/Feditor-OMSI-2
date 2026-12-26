"""Las maquinas: moto, scooter, bici, bici de paseo y monopatin electrico, por piezas (cuerpo, frente, ruedas, plato)."""
import math
import numpy as np
from forma import *
from tintas import *

NEGRO, HIERRO, ALU, CROMO = plastico(0.105), metal(0.30), metal(0.62), cromo()
_memo = {}


def memo(f):
    """la misma pieza una sola vez por nivel (y asi una sola vez en la textura)"""
    def g(*a):
        k = (f.__name__, NIVEL[0], a)
        if k not in _memo: _memo[k] = f(*a)
        return _memo[k]
    return g


def funde(gs, tinta, esc=1.0):
    gs = [g for g in gs if g is not None]
    if not gs: return None
    P, N, T, b = [], [], [], 0
    for g in gs: P.append(g.P); N.append(g.N); T.append(g.T + b); b += len(g.P)
    return G(np.concatenate(P), np.concatenate(N), np.concatenate(T), tinta, esc)


chico = lambda f, hasta=0: f() if NIVEL[0] <= hasta else None            # detalles que de lejos no estan
redondo = lambda a, b, r=0.35, n=12: [(a * abs(math.cos(t)) ** (r * 2) * (1 if math.cos(t) >= 0 else -1), b * abs(math.sin(t)) ** (r * 2) * (1 if math.sin(t) >= 0 else -1)) for t in (2 * math.pi * (i + 0.5) / por(n, 8, 4) for i in range(por(n, 8, 4)))]


# ------------------------------------------------------------------ ruedas
def cubierta(c, R, r, w, n, dibujo=26):
    q = [(-w * 0.74, R - 1.95 * r), (-w * 0.98, R - 1.30 * r), (-w * 0.98, R - 0.80 * r), (-w * 0.80, R - 0.32 * r), (-w * 0.42, R - 0.05 * r), (0, R)]
    if NIVEL[0]: q = [q[0], q[2], q[4], q[5]] if NIVEL[0] == 1 else [q[0], q[3], (0, R)]
    return revol(c, X_, q + [(-a, b) for a, b in q[-2::-1]], goma(c, R, dibujo, r * 0.36), n, 50)


X_ = (1, 0, 0)


def rueda_fundida(c, R, r, w, disco=True, n=36, cambio=1.0):
    """llanta de aleacion de 5 rayos en Y, con su franja, la maza y el disco"""
    c = V(c); p = Pieza().pon(cubierta(c, R, r, w, n)); Ri = R - 1.95 * r + 0.004
    ll = lambda p_, n_, col: metal(0.20)(p_, n_, col)
    def tl(p_, n_, col): b = metal(0.24)(p_, n_, col); rr = np.hypot(p_[:, 1] - c[1], p_[:, 2] - c[2]); return mez(b, V(col["franja"]), raya(rr - Ri + 0.004, 0.006, 0.001) * (np.abs(n_[:, 0]) > 0.6))
    if NIVEL[0]:
        def giro(p_, n_, col): rr = np.hypot(p_[:, 1] - c[1], p_[:, 2] - c[2]); k = 0.10 + 0.13 * raya(rr - Ri, 0.045, 0.01) + 0.16 * paso(0.075, 0.055, rr) + 0.10 * raya(rr - 0.115, 0.02, 0.01); return gris(1.0)[None] * k[:, None]
        for s in (-1, 1): p.pon(revol(c, (s, 0, 0), [(w * 0.62, Ri), (w * 0.35, 0.05), (w * 0.9, 0.045), (w * 0.9, 0.0)], giro, n))
        return p
    p.pon(revol(c, X_, [(w * 0.76, Ri + 0.006), (w * 0.76, Ri - 0.012), (w * 0.40, Ri - 0.022), (-w * 0.40, Ri - 0.022), (-w * 0.76, Ri - 0.012), (-w * 0.76, Ri + 0.006)], tl, n, 30))
    p.pon(revol(c, X_, [(-w * 1.25, 0), (-w * 1.25, 0.020), (-w * 0.95, 0.024), (-w * 0.95, 0.046), (-w * 0.5, 0.052), (w * 0.5, 0.052), (w * 0.95, 0.046), (w * 0.95, 0.024), (w * 1.25, 0.020), (w * 1.25, 0)], ll, 16))
    pf = redondo(1, 1, 0.3, 8); rs = []
    for i in range(5):
        a = 2 * math.pi * i / 5; d = lambda t: V(0, math.cos(t), math.sin(t))
        for s in (-1, 1): rs.append(barrido([c + d(a) * 0.035, c + d(a + s * 0.05) * (Ri * 0.55), c + d(a + s * 0.19) * (Ri - 0.008)], pf, ll, [(w * 0.42, 0.013), (w * 0.34, 0.0095), (w * 0.42, 0.012)], (1, 0, 0), 60, False))
    p.pon(funde(rs, ll, 0.9))
    if disco:
        def td(p_, n_, col): q = p_ - c; rr = np.hypot(q[:, 1], q[:, 2]); a = np.arctan2(q[:, 2], q[:, 1]); b = cromo((0.80, 0.81, 0.83), 0.8)(p_, n_, col) * 0.55 + 0.22; ho = paso(0.25, 0.35, np.hypot(((a * 18 / math.pi + (rr > 0.1) * 0.5) % 1 - 0.5) * 1.6, ((rr / 0.022) % 1 - 0.5))) ; return np.where((rr < 0.082)[:, None], gris(0.13), b * (0.35 + 0.65 * ho)[:, None])
        p.pon(revol(c - V(w * 1.02, 0, 0), X_, [(-0.002, 0.045), (-0.002, 0.118), (0.002, 0.118), (0.002, 0.045)], td, 28))
    p.pon(tubo([c + V(0, Ri - 0.02, 0), c + V(w * 0.5, Ri - 0.045, 0)], 0.003, NEGRO, 4, 1, fino=True)); return p


def rueda_rayos(c, R, r, n=44, disco=False):
    """de bici: 28 rayos cruzados, maza, llanta y reflectores"""
    c = V(c); p = Pieza().pon(cubierta(c, R, r, r, n, 60)); Ri = R - 1.95 * r + 0.002; w = r * 0.80
    p.pon(revol(c, X_, [(-w, Ri + 0.004), (-w, Ri - 0.014), (-w * 0.45, Ri - 0.020), (w * 0.45, Ri - 0.020), (w, Ri - 0.014), (w, Ri + 0.004)][::-1], cromo((0.80, 0.81, 0.83), 0.9) if NIVEL[0] == 0 else metal(0.55), n, 30))
    if NIVEL[0] < 2: p.pon(revol(c, X_, [(-0.050, 0), (-0.050, 0.009), (-0.034, 0.011), (-0.034, 0.026), (-0.030, 0.026), (-0.026, 0.014), (0.026, 0.014), (0.030, 0.026), (0.034, 0.026), (0.034, 0.011), (0.050, 0.009), (0.050, 0)], ALU, 12))
    if NIVEL[0] == 0:
        rs = []
        for i in range(28):
            s = 1 if i % 2 else -1; q = 1 if i % 4 < 2 else -1; a = 2 * math.pi * i / 28; d = lambda t: V(0, math.cos(t), math.sin(t)); rs.append(barrido([c + V(0.031 * s, 0, 0) + d(a + q * 1.25) * 0.023, c + d(a) * (Ri - 0.017)], circulo(3), CROMO, [0.00135, 0.00135], (1, 0, 0), 100, False))
        p.pon(funde(rs, cromo((0.75, 0.77, 0.80)), 0.35)); p.pon(tubo([c + V(0, Ri - 0.018, 0), c + V(0, Ri - 0.055, 0)], 0.0028, NEGRO, 4, 1))
        for a in (70, 250): d = V(0, math.cos(math.radians(a)), math.sin(math.radians(a))); p.pon(caja(c + d * R * 0.66, (0.004, 0.030, 0.010), color((0.95, 0.50, 0.08), 0.15), (a + 90, 0, 0), 0.002))
    return p


def rueda_chica(c, R, r, n=26, motor=False):
    """de monopatin: maciza, con la llanta de tres brazos o el motor en la maza"""
    c = V(c); p = Pieza().pon(cubierta(c, R, r, r * 1.05, n, 34)); Ri = R - 1.95 * r + 0.003; w = r * 0.8
    def tm(p_, n_, col): q = p_ - c; rr = np.hypot(q[:, 1], q[:, 2]); a = np.arctan2(q[:, 2], q[:, 1]); b = metal(0.34)(p_, n_, col); return b * (1 - 0.6 * raya(rr - Ri * 0.55, 0.004, 0.002) - 0.55 * paso(0.012, 0.009, np.hypot((((a * 6 / (2 * math.pi)) % 1) - 0.5) * 2 * math.pi / 6 * rr, rr - Ri * 0.74)))[:, None]
    if motor or NIVEL[0]: p.pon(revol(c, X_, [(-w * 1.1, 0), (-w * 1.1, 0.018), (-w * 0.75, 0.022), (-w * 0.9, Ri * 0.6), (-w * 0.6, Ri), (w * 0.6, Ri), (w * 0.9, Ri * 0.6), (w * 0.75, 0.022), (w * 1.1, 0.018), (w * 1.1, 0)], tm, n, 25)); return p
    p.pon(revol(c, X_, [(w * 0.85, Ri + 0.003), (w * 0.85, Ri - 0.008), (0, Ri - 0.014), (-w * 0.85, Ri - 0.008), (-w * 0.85, Ri + 0.003)], metal(0.34), n, 30), revol(c, X_, [(-w * 1.2, 0), (-w * 1.2, 0.013), (-w * 0.9, 0.020), (w * 0.9, 0.020), (w * 1.2, 0.013), (w * 1.2, 0)], metal(0.45), 12))
    p.pon(funde([barrido([c + V(0, math.cos(a), math.sin(a)) * 0.012, c + V(0, math.cos(a), math.sin(a)) * (Ri - 0.008)], redondo(1, 1, 0.3, 8), ALU, [(w * 0.5, 0.013), (w * 0.4, 0.010)], (1, 0, 0), 60, False) for a in (2 * math.pi * i / 5 for i in range(5))], metal(0.34)))
    return p


# ------------------------------------------------------------------ cosas sueltas
def espejo(base, codo, cabeza, tam=(0.060, 0.013, 0.037), gira=(0, 0, 0)):
    """un retrovisor: la varilla, la carcasa y el vidrio mirando para atras"""
    M = rot(*gira); h = V(cabeza); p = Pieza().pon(tubo([base, codo, h + V(0, 0.010, -tam[2] * 0.7)], 0.0052, NEGRO, 6, 4), cuerpo(corta(lambda q: elip((0, 0, 0), (tam[0], tam[1] * 1.9, tam[2]))((q - h) @ M), lambda q: -((q - h) @ M)[:, 1] - 0.003), h - 0.08, h + 0.08, 0.007, 220, NEGRO))
    def vid(q, n, c): z = ((q - h) @ M)[:, 2] / tam[2]; k = np.interp(z, [-1, -0.15, 0.0, 0.12, 1], [0.24, 0.32, 0.55, 0.88, 0.70]); return np.column_stack([k * 0.93, k * 0.98, k * 1.04])
    if NIVEL[0] == 0: n = 18; a = 2 * math.pi * np.arange(n) / n; P = np.vstack([[0, -0.0035, 0], np.column_stack([np.cos(a) * tam[0] * 0.93, np.full(n, -0.0035), np.sin(a) * tam[2] * 0.92])]); p.pon(G(P @ M.T + h, np.tile(M @ V(0, -1, 0), (n + 1, 1)), [(0, 1 + i, 1 + (i + 1) % n) for i in range(n)], vid))
    return p


def guino(base, punta, eje, r=0.021):
    """la luz de giro en su varilla"""
    base, c = V(base), V(punta); e = unit(V(eje)); p = Pieza()
    p.pon(tubo([base, c - e * 0.004], 0.007, NEGRO, 6, 2, fino=True)); q = [(-r * 1.1, 0), (-r * 0.9, r * 0.62), (0, r)]
    if NIVEL[0] == 2: return p
    return p.pon(revol(c, e, q, NEGRO, 12, 60), revol(c, e, [(0, r * 0.98), (r * 0.45, r * 0.82), (r * 0.72, r * 0.45), (r * 0.80, 0)], lente((1.0, 0.52, 0.06), c, e, 0.6), 12, 80))


def reloj(c0, e, R):
    """la cara de un instrumento"""
    c0, e = V(c0), unit(V(e)); w = unit(np.cross(np.cross(e, (0, 0, 1)), e)); u = np.cross(w, e)
    def f(p, n, c):
        q = p - c0; a, b = q @ u / R, q @ w / R; r = np.hypot(a, b); g = np.arctan2(a, b); k = np.full(len(p), 0.045)
        k = k + 0.80 * (np.abs(g) < 2.35) * raya(r - 0.80, 0.12, 0.03) * paso(0.36, 0.42, np.abs(((g / 0.294) % 1) - 0.5)); col = gris(1.0)[None] * k[:, None]; ag = np.hypot(a * math.cos(-1.1) - b * math.sin(-1.1), 0 * b) < 0.035; return mez(col, V(0.95, 0.30, 0.10), ag * (a * math.sin(-1.1) + b * math.cos(-1.1) > -0.1) * (r < 0.70))
    return f


def guardabarros(c, R, w, a0, a1, tinta, k=9, alto=0.016, esc=1.0):
    """una chapa curva sobre la rueda, con espesor y los bordes para abajo"""
    q = [(-w, -alto), (-w * 0.86, -alto * 0.25), (-w * 0.45, 0), (0, alto * 0.18), (w * 0.45, 0), (w * 0.86, -alto * 0.25), (w, -alto)]
    if NIVEL[0]: q = [q[0], q[2], q[4], q[6]]
    q = q + [(x * 0.95, y - 0.0035) for x, y in q[::-1]]; a = np.radians(np.linspace(a0, a1, por(k, max(4, k // 2), 3)))
    return barrido([V(c) + V([0, math.cos(t), math.sin(t)]) * R for t in a], q, tinta, None, (0, 0, 1) if abs(math.cos(a[0])) > 0.02 else (0, 1, 0), 50, True, True, esc)


def tuercas(cs, eje, r=0.008): return chico(lambda: funde([revol(c, eje, [(0, r * 1.15), (r * 0.7, r), (r * 0.7, 0)], ALU, 6) for c in cs], metal(0.55)))


def resorte(a, b, r, tinta=None):
    """un amortiguador: el vastago y el resorte (las vueltas, pintadas)"""
    a, b = V(a), V(b); d = unit(b - a); L = np.linalg.norm(b - a); col = V(0.72, 0.10, 0.08) if tinta is None else tinta
    def f(p, n, c): t = ((p - a) @ d) / 0.0165 + np.arctan2(p[:, 0] - a[0], (p - a) @ np.cross(d, (1, 0, 0))) / (2 * math.pi); k = np.abs((t % 1) - 0.5) * 2; return lista(p, col) * (0.12 + 0.95 * paso(0.55, 0.05, k) * (0.7 + 0.4 * paso(-0.2, 0.9, n[:, 2])))[:, None]
    p = Pieza().pon(tubo([a, b], 0.011, CROMO, 8, 1)); return p.pon(barrido([a + d * L * 0.24, a + d * L * 0.86], circulo(por(10, 6, 3)), f, [r, r]), revol(a + d * L * 0.60, d, [(-L * 0.06, 0), (-L * 0.06, r * 0.80), (L * 0.30, r * 0.80), (L * 0.30, 0)], NEGRO, 10) if NIVEL[0] == 0 else None)


def cadena(a, ra, b, rb, x, tinta=None):
    """la cadena alrededor de los dos platos"""
    a, b = V(a), V(b); d = b - a; L = np.hypot(d[1], d[2]); u = math.atan2(d[2], d[1]); f = math.acos((ra - rb) / L); q = []
    for t in np.linspace(f, 2 * math.pi - f, por(9, 5, 3)): q.append(a + V(0, math.cos(u + t), math.sin(u + t)) * ra)
    for t in np.linspace(-f, f, por(7, 4, 3)): q.append(b + V(0, math.cos(u + t), math.sin(u + t)) * rb)
    q = [V(x, *s[1:]) for s in q]; q.append(q[0]); s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(V(q), axis=0), axis=1))])
    def f_(p, n, c): t = (p[:, 1] + p[:, 2] * 0.35) / 0.0127; return gris(1.0)[None] * (0.20 + 0.20 * paso(0.15, 0.3, np.abs((t % 1) - 0.5)) + 0.10 * paso(0.3, 1, n[:, 2]))[:, None]
    return barrido(q, [(-0.0035, -0.004), (0.0035, -0.004), (0.0035, 0.004), (-0.0035, 0.004)], tinta or f_, None, (1, 0, 0), 30, False)


def plato(c, R, x, dientes, w=0.0022, brazos=0, tono=0.5):
    c = V(c) + V(x, 0, 0)
    def f(p, n, col):
        q = p - c; r = np.hypot(q[:, 1], q[:, 2]); a = np.arctan2(q[:, 2], q[:, 1]); k = metal(tono)(p, n, col);
        if brazos: h = (np.abs(((a * brazos / (2 * math.pi)) % 1) - 0.5) < 0.30) & (r > R * 0.34) & (r < R * 0.76); k = np.where(h[:, None], k * 0.10, k)
        return k * (1 - 0.75 * (r > R * 0.93) * (((a * dientes / (2 * math.pi)) % 1) > 0.5))[:, None]
    return revol(c, X_, [(-w, 0.008), (-w, R), (w, R), (w, 0.008)], f, 28)


# ------------------------------------------------------------------ la moto
M_FR, M_TR, M_EJE, M_CAB, M_R = V(0, 0.66, 0.30), V(0, -0.64, 0.30), V(0, 0.405, 0.94), -22.0, 0.30


@memo
def moto_ruedas(): return rueda_fundida(M_FR, M_R, 0.046, 0.046), rueda_fundida(M_TR, M_R, 0.056, 0.058, False)


@memo
def moto_cuerpo():
    p = Pieza()
    # tanque, con el hueco de las rodillas
    f = une(0.045, elip((0, 0.175, 0.862), (0.132, 0.190, 0.098)), elip((0, -0.005, 0.836), (0.098, 0.150, 0.072)), elip((0.070, 0.215, 0.820), (0.075, 0.120, 0.070)))
    f = saca(0.030, f, elip((0.212, -0.030, 0.815), (0.105, 0.150, 0.085))); f = corta(espejado(f), plano((0, 0.15, 0.772), (0, 0.10, -1)))
    def ex(q, n, c, col):
        x, y, z = q.T; ax = np.abs(x); lad = np.abs(n[:, 0]) > 0.25; h = z - 0.835 - 0.20 * (y - 0.10) - 0.10 * np.sin((y - 0.05) * 9) * 0.10
        col = mez(col, V(c["franja"]), lad * raya(h, 0.030, 0.0015)); col = mez(col, V(c["pintura2"]), lad * raya(h + 0.026, 0.010, 0.0015)); col = mez(col, V(c["franja"]), raya(x, 0.030, 0.002) * (n[:, 2] > 0.6) * (c["dibujo_m"] == 1))
        t = estampa(letras("ZONDA 150", 90), np.where(x > 0, 1, -1) * -(y - 0.20) * -1 * np.where(x > 0, 1, 1), z - 0.884, 0.150, 0.022) * lad; return mez(col, V(0.95, 0.95, 0.95) if np.mean(c["pintura"]) < 0.5 else V(0.08, 0.08, 0.09), t)
    p.pon(cuerpo(f, (-0.16, -0.18, 0.75), (0.16, 0.39, 0.98), 0.010, 1500, pintura("pintura", ex), 1.2)); p.pon(revol((0, 0.165, 0.948), (0, -0.05, 1), [(0, 0.036), (0.012, 0.034), (0.015, 0.026), (0.015, 0)], CROMO, 16))
    # asiento en dos alturas
    s = une(0.035, bloque((0, -0.215, 0.822), (0.118, 0.190, 0.034), 0.032), bloque((0, -0.060, 0.822), (0.080, 0.080, 0.028), 0.027), bloque((0, -0.555, 0.862), (0.098, 0.170, 0.034), 0.032)); s = con(s, lambda q: 0.012 * np.exp(-((q[:, 1] + 0.24) / 0.12) ** 2) * (q[:, 2] > 0.83) * -1)
    p.pon(cuerpo(s, (-0.14, -0.75, 0.77), (0.14, 0.04, 0.92), 0.011, 900, cuero(0.10, lambda q: np.minimum(np.abs(q[:, 1] + 0.395), np.abs(np.abs(q[:, 0]) - 0.092) + 0.05 * (q[:, 2] < 0.8)))))
    # colita y cachas
    f = une(0.03, elip((0, -0.55, 0.800), (0.104, 0.260, 0.052), rot(8, 0, 0)), elip((0, -0.74, 0.834), (0.072, 0.115, 0.038), rot(10, 0, 0)), elip((0.070, -0.30, 0.755), (0.045, 0.16, 0.055))); f = corta(espejado(f), plano((0, -0.55, 0.855), (0, 0.14, 1)))
    def ex2(q, n, c, col): x, y, z = q.T; h = z - 0.800 + 0.13 * (y + 0.5); return mez(mez(col, V(c["franja"]), (np.abs(n[:, 0]) > 0.3) * raya(h, 0.018, 0.0015) * (y < -0.35)), V(0.04, 0.04, 0.045), raya(y + 0.335 - 0.4 * (z - 0.78), 0.004, 0.0015))
    p.pon(cuerpo(f, (-0.14, -0.88, 0.70), (0.14, -0.10, 0.90), 0.010, 1000, pintura("pintura", ex2)))
    f = une(0.02, elip((0.088, -0.165, 0.665), (0.030, 0.130, 0.085), rot(10, 0, 0)), elip((0.080, -0.06, 0.70), (0.024, 0.07, 0.055)))
    def ex3(q, n, c, col): return mez(col, V(0.04, 0.04, 0.045), raya(np.hypot((q[:, 1] + 0.10) / 2.2, q[:, 2] - 0.655) - 0.022, 0.006, 0.0015))
    p.par(cuerpo(f, (0.03, -0.32, 0.55), (0.14, 0.04, 0.78), 0.010, 320, pintura("pintura2", ex3)))
    # motor: carter, tapas, cilindro con aletas, tapa de cilindro, carburador y caja de aire
    p.pon(cuerpo(une(0.02, bloque((0, 0.00, 0.375), (0.098, 0.170, 0.085), 0.045), bloque((0, 0.105, 0.410), (0.080, 0.075, 0.090), 0.035)), (-0.12, -0.20, 0.27), (0.12, 0.20, 0.52), 0.013, 420, metal(0.42)))
    p.pon(revol((0.092, 0.005, 0.385), X_, [(0, 0.098), (0.030, 0.092), (0.042, 0.076), (0.046, 0.030), (0.046, 0)], metal(0.60), 22), revol((-0.092, 0.045, 0.385), (-1, 0, 0), [(0, 0.084), (0.028, 0.080), (0.036, 0.066), (0.040, 0)], metal(0.50), 20))
    p.pon(tuercas([(0.128, 0.005 + 0.084 * math.cos(a), 0.385 + 0.084 * math.sin(a)) for a in np.arange(6) * math.pi / 3 + 0.3], X_), tuercas([(-0.122, 0.045 + 0.072 * math.cos(a), 0.385 + 0.072 * math.sin(a)) for a in np.arange(5) * 2 * math.pi / 5], (-1, 0, 0)))
    e0, e1 = V(0, 0.130, 0.475), V(0, 0.185, 0.660); gi = -math.degrees(math.atan2((e1 - e0)[1], (e1 - e0)[2])); aleta = lambda q, n, c: metal(0.52)(q, n, c) * (0.75 + 0.35 * paso(0.3, 0.9, np.abs(n[:, 1]) + np.abs(n[:, 0])))[:, None]
    if NIVEL[0] == 0: p.pon(funde([caja(e0 + (e1 - e0) * t, (0.078, 0.082, 0.0036), aleta, (gi, 0, 0), 0.0015) for t in np.linspace(0.05, 0.80, 9)], aleta, 0.8), caja(e0 * 0.5 + e1 * 0.5 - (e1 - e0) * 0.06, (0.060, 0.064, 0.085), metal(0.16), (gi, 0, 0), 0.003, 0.5))
    else: p.pon(caja(e0 * 0.5 + e1 * 0.5, (0.074, 0.078, 0.090), lambda q, n, c: metal(0.45)(q, n, c) * (0.45 + 0.55 * paso(0.2, 0.3, np.abs(((q @ unit(e1 - e0)) / 0.017 % 1) - 0.5)))[:, None], (gi, 0, 0)))
    p.pon(cuerpo(bloque(e1 + V(0, 0.002, 0.012), (0.072, 0.070, 0.036), 0.018, rot(gi, 0, 0)), e1 - 0.10, e1 + 0.10, 0.011, 160, metal(0.60))); p.pon(tubo([(-0.03, 0.262, 0.640), (-0.06, 0.290, 0.700), (-0.05, 0.22, 0.765)], 0.0045, NEGRO, 5, 4, fino=True))
    p.pon(tubo([(0, 0.110, 0.600), (0, 0.02, 0.615), (0, -0.06, 0.63)], [0.024, 0.030, 0.034], metal(0.35), 10, 2, fino=True), caja((0, -0.155, 0.645), (0.068, 0.115, 0.085), NEGRO, (6, 0, 0), 0.02))
    # cuadro
    p.pon(tubo([(0, 0.405, 0.905), (0, 0.375, 0.70), (0, 0.285, 0.38), (0, 0.18, 0.268), (0, -0.05, 0.262), (0, -0.20, 0.30)], 0.0185, NEGRO, 9, 3), tubo([(0, 0.405, 0.88), (0, 0.10, 0.765), (0, -0.30, 0.745)], 0.020, NEGRO, 8, 3))
    p.par(tubo([(0.055, -0.20, 0.30), (0.075, -0.24, 0.50), (0.085, -0.34, 0.735), (0.080, -0.70, 0.800)], 0.0135, NEGRO, 7, 3))
    # escape: el codo cromado, el tubo y el silenciador con su chapa
    p.pon(tubo([(0.040, 0.258, 0.625), (0.060, 0.335, 0.560), (0.082, 0.345, 0.430), (0.105, 0.250, 0.290), (0.128, 0.02, 0.245), (0.140, -0.22, 0.262)], 0.0185, cromo((0.90, 0.88, 0.84)), 12, 5, False))
    p.pon(tubo([(0.140, -0.20, 0.260), (0.146, -0.27, 0.270), (0.152, -0.33, 0.283), (0.166, -0.70, 0.362), (0.168, -0.735, 0.370)], [0.020, 0.038, 0.047, 0.050, 0.040], cromo((0.86, 0.87, 0.90), 0.92), 16, 3)); p.pon(tubo([(0.168, -0.730, 0.369), (0.169, -0.765, 0.376)], 0.015, metal(0.16), 10, 1, fino=True))
    p.pon(barrido([(0.181, -0.36, 0.300), (0.196, -0.50, 0.332), (0.196, -0.64, 0.362)], redondo(0.028, 0.006, 0.4, 10), lambda q, n, c: metal(0.13)(q, n, c) * (1 + 2.2 * paso(0.30, 0.2, np.hypot((q[:, 1] / 0.035 % 1) - 0.5, 0.0)) * 0.3)[:, None], None, (1, 0, 0), 50) if NIVEL[0] == 0 else None)
    # horquilla de atras, cadena, corona, amortiguadores, eje
    p.par(barrido([(0.070, -0.13, 0.330), (0.078, -0.35, 0.318), (0.080, -0.70, 0.300)], redondo(0.011, 0.020, 0.3, 8), ALU, None, (0, 0, 1), 50)); p.suma(resorte((0.103, -0.52, 0.335), (0.103, -0.375, 0.715), 0.026)); p.g[-3 if NIVEL[0] == 0 else -2:] = [z for g, _ in p.g[-3 if NIVEL[0] == 0 else -2:] for z in ((g, False), (g, True))]
    p.pon(tubo([(-0.10, -0.64, 0.30), (0.10, -0.64, 0.30)], 0.012, ALU, 8, 1), plato(M_TR, 0.098, -0.064, 40, 0.003) if NIVEL[0] == 0 else None, cadena((0, -0.02, 0.335), 0.036, M_TR, 0.097, -0.064) if NIVEL[0] < 2 else None)
    p.pon(chico(lambda: barrido([(-0.066, -0.16, 0.402), (-0.066, -0.40, 0.418), (-0.066, -0.66, 0.412)], redondo(0.012, 0.012, 0.3, 8), NEGRO, None, (0, 0, 1), 50)))
    # estribos, pedal, pata
    p.par(tubo([(0.080, 0.00, 0.300), (0.130, -0.01, 0.318), (0.215, -0.01, 0.322)], [0.010, 0.012, 0.014], NEGRO, 8, 2)); p.pon(tubo([(0.150, 0.00, 0.330), (0.158, 0.09, 0.345), (0.158, 0.155, 0.352)], 0.006, CROMO, 6, 3, fino=True), tubo([(-0.135, 0.02, 0.330), (-0.150, 0.13, 0.350)], 0.006, CROMO, 6, 2, fino=True), tubo([(-0.075, -0.06, 0.275), (-0.120, -0.30, 0.250), (-0.125, -0.345, 0.235)], 0.008, NEGRO, 6, 2, fino=True))
    p.par(tubo([(0.082, -0.40, 0.50), (0.120, -0.44, 0.455), (0.170, -0.44, 0.450)], 0.009, ALU, 6, 2, fino=True))
    # agarradera, guardabarros, patente y luces de atras
    p.par(tubo([(0.095, -0.40, 0.830), (0.125, -0.50, 0.862), (0.110, -0.74, 0.900), (0.045, -0.835, 0.905), (0, -0.840, 0.905)], 0.0095, ALU, 8, 4)); p.pon(guardabarros(M_TR, M_R + 0.050, 0.062, 58, 150, NEGRO, 8))
    p.pon(tubo([(0, -0.80, 0.790), (0, -0.865, 0.700), (0, -0.905, 0.560)], [0.020, 0.022, 0.016], NEGRO, 8, 3)); p.pon(caja((0, -0.918, 0.598), (0.092, 0.003, 0.060), patente((0, -0.918, 0.598), -14), (-14, 0, 0), 0.0015, 2.0))
    p.pon(cuerpo(corta(bloque((0, -0.815, 0.815), (0.062, 0.055, 0.028), 0.020), plano((0, -0.80, 0.815), (0, 1, 0))), (-0.08, -0.90, 0.77), (0.08, -0.78, 0.86), 0.008, 260, lente((0.86, 0.05, 0.04), (0, -0.87, 0.815)), 1.5))
    p.suma(par_de(guino((0.055, -0.800, 0.770), (0.158, -0.815, 0.760), (0, -1, 0.05)))); p.pon(chico(lambda: caja((0, -0.932, 0.515), (0.030, 0.004, 0.010), color((0.80, 0.08, 0.06)), (-14, 0, 0), 0.002)))
    return p


def par_de(p):
    o = Pieza(); o.g = [z for g, e in p.g for z in ((g, e), (g, not e))]; return o


@memo
def moto_frente():
    p = Pieza(); fr = M_FR
    # horquilla: botella, barral, fuelle, tijas
    p.par(tubo([fr + V(0.084, 0.010, -0.030), fr + V(0.084, -0.105, 0.255)], [0.023, 0.026], ALU, 12, 1), tubo([fr + V(0.084, -0.10, 0.24), (0.084, 0.385, 0.985)], 0.0170, CROMO, 10, 1), revol(fr + V(0.084, -0.108, 0.262), (0, -0.375, 0.927), [(0, 0.027), (0.012, 0.031), (0.024, 0.026), (0.036, 0.031), (0.048, 0.026), (0.060, 0.030), (0.072, 0.025), (0.084, 0.029), (0.096, 0.022), (0.098, 0.017)] if NIVEL[0] == 0 else [(0, 0.029), (0.096, 0.024)], goma((9, 9, 9), 1), 12))
    p.pon(caja((0, 0.392, 0.962), (0.108, 0.036, 0.014), ALU, (22, 0, 0), 0.008), caja((0, 0.438, 0.795), (0.110, 0.034, 0.016), NEGRO, (22, 0, 0), 0.008), tubo([(-0.10, 0.66, 0.30), (0.10, 0.66, 0.30)], 0.011, ALU, 8, 1), tubo([(0, 0.44, 0.79), (0, 0.392, 0.96)], 0.026, NEGRO, 10, 1))
    # manubrio, punos, palancas, depositos, espejos
    p.pon(tubo([(-0.345, 0.238, 1.058), (-0.205, 0.312, 1.082), (-0.105, 0.372, 1.045), (-0.055, 0.385, 1.000), (0.055, 0.385, 1.000), (0.105, 0.372, 1.045), (0.205, 0.312, 1.082), (0.345, 0.238, 1.058)], 0.0115, cromo((0.85, 0.86, 0.88)), 8, 4)); ge = unit(V(0.140, -0.074, -0.024)); g0 = V(0.325, 0.2486, 1.0615)
    def tg(q, n, c): s = (q - g0) @ ge; return gris(1.0)[None] * (0.085 + 0.05 * paso(0.2, 0.3, np.abs((s / 0.0085 % 1) - 0.5)) + 0.04 * paso(0.2, 1, n[:, 2]))[:, None]
    p.par(tubo([g0 - ge * 0.062, g0 + ge * 0.066], 0.0175, tg, 10, 1), revol(g0 + ge * 0.066, ge, [(0, 0.0195), (0.016, 0.0195), (0.020, 0.012), (0.020, 0)], CROMO, 10) if NIVEL[0] == 0 else None, caja(g0 - ge * 0.082, (0.018, 0.017, 0.017), NEGRO, (0, 0, -28), 0.006), tubo([g0 - ge * 0.075 + V(0, 0.028, -0.004), g0 + ge * 0.0 + V(0.004, 0.062, -0.012), g0 + ge * 0.075 + V(0.004, 0.058, -0.014)], [0.0055, 0.0055, 0.0065], ALU, 6, 3, fino=True))
    p.pon(chico(lambda: caja((0.215, 0.335, 1.112), (0.026, 0.020, 0.016), NEGRO, (0, 0, -28), 0.006))); p.suma(par_de(espejo((0.236, 0.300, 1.082), (0.262, 0.318, 1.17), (0.318, 0.312, 1.262))))
    # faro, relojes, bocina, cables
    def cas(q, n, c): return pintura("pintura")(q, n, c)
    p.pon(revol((0, 0.470, 0.893), (0, 1, 0), [(-0.075, 0), (-0.070, 0.036), (-0.040, 0.072), (0.010, 0.090), (0.046, 0.094)], cas, 22, 60), revol((0, 0.516, 0.893), (0, 1, 0), [(0, 0.094), (0.010, 0.097), (0.016, 0.092), (0.012, 0.086)], CROMO, 22), revol((0, 0.526, 0.893), (0, 1, 0), [(0, 0.087), (0.012, 0.066), (0.019, 0.034), (0.021, 0)], faro((0, 0.53, 0.893), 0.087), 22, 80, 1.6))
    p.par(tubo([(0.084, 0.425, 0.88), (0.084, 0.475, 0.893)], 0.010, NEGRO, 6, 1, fino=True))
    er = unit(V(0, -0.60, 0.80)); p.par(revol((0.048, 0.435, 1.030), er, [(-0.045, 0), (-0.040, 0.030), (0.004, 0.041), (0.010, 0.041), (0.010, 0.036)], NEGRO, 16) if NIVEL[0] < 2 else None, revol(V(0.048, 0.435, 1.030) + er * 0.008, er, [(0, 0.036), (0.0005, 0)], reloj(V(0.048, 0.435, 1.030) + er * 0.008, er, 0.036), 18, 35, 1.8) if NIVEL[0] == 0 else None)
    p.pon(tubo([(0.225, 0.330, 1.075), (0.16, 0.47, 1.05), (0.06, 0.53, 0.99), (0.095, 0.50, 0.76), (0.105, 0.60, 0.42)], 0.0040, NEGRO, 5, 4, fino=True), tubo([(-0.225, 0.330, 1.075), (-0.15, 0.46, 1.04), (-0.04, 0.44, 0.96), (-0.03, 0.36, 0.86)], 0.0040, NEGRO, 5, 4, fino=True))
    # guardabarros, pinza del freno, guinos
    def exg(q, n, c, col): return mez(col, V(c["franja"]), raya(np.abs(q[:, 0]) - 0.020, 0.010, 0.0015) * (n[:, 2] > -0.5) * (c["dibujo_m"] == 1))
    p.pon(guardabarros(fr, M_R + 0.026, 0.060, 24, 158, pintura("pintura", exg), 12, 0.030)); p.par(tubo([fr + V(0.060, -0.05, 0.300), fr + V(0.074, -0.060, 0.210)], 0.006, ALU, 5, 1, fino=True))
    p.pon(chico(lambda: cuerpo(bloque(fr + V(-0.064, -0.098, 0.066), (0.020, 0.030, 0.045), 0.012, rot(-52, 0, 0)), fr + V(-0.10, -0.17, -0.02), fr + V(-0.02, -0.03, 0.15), 0.009, 180, plastico(V(0.55, 0.42, 0.12))))); p.suma(par_de(guino((0.090, 0.445, 0.895), (0.178, 0.452, 0.895), (0, 1, 0)))); return p


M_GRIP, M_GEJE = V(0.325, 0.2486, 1.0615), V(0.140, -0.074, -0.024)


# ------------------------------------------------------------------ el scooter
S_R = 0.232; S_FR, S_TR, S_EJE, S_CAB = V(0, 0.64, S_R), V(0, -0.60, S_R), V(0, 0.445, 0.86), -22.0


@memo
def scooter_ruedas(): return rueda_fundida(S_FR, S_R, 0.050, 0.050, n=32), rueda_fundida(S_TR, S_R, 0.052, 0.056, False, 32)


@memo
def scooter_cuerpo(con_caja):
    p = Pieza()
    # el escudo: lomo al medio, los costados hacia atras; de atras, plastico
    f = une(0.045, bloque((0, 0.445, 0.560), (0.180, 0.030, 0.235), 0.030, rot(12, 0, 0)), elip((0, 0.498, 0.600), (0.088, 0.078, 0.275), rot(12, 0, 0)), elip((0, 0.400, 0.795), (0.125, 0.045, 0.110), rot(12, 0, 0))); f = con(f, lambda q: -0.9 * np.maximum(0, np.abs(q[:, 0]) - 0.07) ** 2 * 1.0); f = saca(0.02, f, elip((0, 0.30, 0.62), (0.150, 0.110, 0.230), rot(12, 0, 0)))
    f = saca(0.02, espejado(f), lambda q: np.hypot(q[:, 1] - S_FR[1], q[:, 2] - S_FR[2]) - (S_R + 0.035))
    def te(q, n, c):
        x, y, z = q.T; ax = np.abs(x); at = n[:, 1] < -0.15
        def ex(q, n, c, col):
            col = mez(col, V(c["franja"]), raya(ax - 0.098 - 0.10 * (z - 0.6), 0.016, 0.002) * (c["dibujo_m"] == 1) + raya(z - 0.70 - 0.25 * ax, 0.030, 0.002) * (c["dibujo_m"] == 2)); col = mez(col, V(0.03, 0.03, 0.035), (ax < 0.055) * (z > 0.40) * (z < 0.475) * paso(0.18, 0.28, np.abs((z / 0.016 % 1) - 0.5))); col = mez(col, V(0.88, 0.89, 0.90), raya(np.hypot(x, z - 0.735) - 0.017, 0.007, 0.0015)); return mez(col, V(0.05, 0.05, 0.055), raya(ax - 0.060 - 0.03 * np.abs(z - 0.55), 0.0035, 0.0015) * (z < 0.80))
        return np.where(at[:, None], plastico(0.12)(q, n, c) * (1 - 0.5 * raya(z - 0.72, 0.004, 0.002) * (ax < 0.12) - 0.5 * raya(ax - 0.12, 0.004, 0.002) * (z > 0.5) * (z < 0.72))[:, None], pintura("pintura", ex)(q, n, c))
    p.pon(cuerpo(f, (-0.24, 0.24, 0.28), (0.24, 0.62, 0.92), 0.011, 1700, te, 1.1))
    # el piso con sus tiras de goma, y los costados pintados
    def tp(q, n, c): b = plastico(0.13)(q, n, c); return b * (1 - 0.55 * (n[:, 2] > 0.7) * paso(0.25, 0.32, np.abs((q[:, 0] / 0.026 % 1) - 0.5)) * (np.abs(q[:, 0]) < 0.14))[:, None]
    p.pon(cuerpo(une(0.02, bloque((0, 0.140, 0.300), (0.150, 0.270, 0.032), 0.024), bloque((0, 0.385, 0.345), (0.130, 0.060, 0.045), 0.035)), (-0.18, -0.15, 0.25), (0.18, 0.47, 0.41), 0.013, 420, tp)); p.par(cuerpo(elip((0.148, 0.120, 0.290), (0.030, 0.300, 0.036)), (0.10, -0.20, 0.24), (0.19, 0.44, 0.34), 0.011, 240, pintura("pintura2")))
    # la carroceria de atras, con el hueco de la rueda, tapas y rejilla
    f = une(0.055, elip((0, -0.235, 0.545), (0.158, 0.275, 0.185)), elip((0, -0.560, 0.665), (0.128, 0.300, 0.095), rot(-6, 0, 0)), elip((0.075, -0.40, 0.60), (0.085, 0.30, 0.10), rot(-10, 0, 0))); f = corta(espejado(f), plano((0, -0.35, 0.745), (0, 0.06, 1)), plano((0, -0.1, 0.335), (0, 0, -1)))
    f = saca(0.020, f, lambda q: np.maximum(np.hypot(q[:, 1] - S_TR[1], q[:, 2] - S_TR[2]) - (S_R + 0.055), np.abs(q[:, 0]) - 0.092))
    def exb(q, n, c, col):
        x, y, z = q.T; lad = np.abs(n[:, 0]) > 0.35; h = z - 0.585 + 0.28 * (y + 0.30); col = mez(col, V(c["franja"]), lad * (raya(h, 0.020, 0.0015) * (c["dibujo_m"] > 0) * (y < -0.12))); col = mez(col, V(0.03, 0.03, 0.035), lad * (raya(h + 0.050, 0.0035, 0.0015) * (y < -0.05) + raya(y + 0.02 - 0.3 * (z - 0.55), 0.0035, 0.0015)))
        col = mez(col, V(0.03, 0.03, 0.035), lad * (np.abs(y + 0.155) < 0.045) * (np.abs(z - 0.450) < 0.028) * paso(0.15, 0.25, np.abs((z / 0.014 % 1) - 0.5))); t = estampa(letras("125 i", 90), np.where(x > 0, 1, -1) * (y + 0.50), z - 0.685, 0.110, 0.030) * lad; return mez(col, V(0.92, 0.93, 0.94) if np.mean(c["pintura"]) < 0.5 else V(0.10, 0.10, 0.12), t)
    p.pon(cuerpo(f, (-0.18, -0.90, 0.33), (0.18, 0.06, 0.79), 0.0115, 2000, pintura("pintura", exb), 1.1))
    # asiento
    s = une(0.04, bloque((0, -0.215, 0.772), (0.140, 0.190, 0.036), 0.034), bloque((0, -0.030, 0.768), (0.100, 0.070, 0.028), 0.027), bloque((0, -0.560, 0.798), (0.118, 0.185, 0.036), 0.034)); p.pon(cuerpo(s, (-0.16, -0.77, 0.72), (0.16, 0.06, 0.86), 0.011, 900, cuero(0.115, lambda q: np.minimum(np.abs(q[:, 1] + 0.385), np.abs(np.abs(q[:, 0]) - 0.112)))))
    # motor y transmision (a la izquierda), arranque, escape (a la derecha), amortiguador, caballete
    p.pon(cuerpo(une(0.015, bloque((-0.112, -0.400, 0.262), (0.034, 0.250, 0.058), 0.030), revol_sd((-0.112, -0.590, 0.250), 0.082, 0.036), revol_sd((-0.112, -0.215, 0.268), 0.072, 0.036)), (-0.17, -0.70, 0.15), (-0.06, -0.12, 0.36), 0.011, 420, lambda q, n, c: metal(0.36)(q, n, c) * (1 - 0.5 * raya(np.hypot(q[:, 1] + 0.590, q[:, 2] - 0.25) - 0.058, 0.004, 0.002) - 0.5 * raya(np.hypot(q[:, 1] + 0.215, q[:, 2] - 0.268) - 0.048, 0.004, 0.002))[:, None]))
    p.pon(tubo([(-0.150, -0.215, 0.268), (-0.162, -0.30, 0.232), (-0.175, -0.375, 0.215)], [0.012, 0.008, 0.010], NEGRO, 7, 2, fino=True), caja((0.02, -0.32, 0.330), (0.080, 0.130, 0.080), metal(0.20), (0, 0, 0), 0.02))
    p.pon(tubo([(0.095, -0.180, 0.245), (0.130, -0.300, 0.235), (0.150, -0.390, 0.262), (0.158, -0.450, 0.280), (0.166, -0.735, 0.345), (0.167, -0.765, 0.352)], [0.017, 0.019, 0.040, 0.056, 0.058, 0.044], plastico(0.16), 14, 3)); p.pon(tubo([(0.167, -0.760, 0.351), (0.168, -0.790, 0.358)], 0.013, CROMO, 9, 1, fino=True), barrido([(0.205, -0.47, 0.300), (0.224, -0.58, 0.325), (0.222, -0.70, 0.352)], redondo(0.034, 0.006, 0.4, 10), cromo((0.78, 0.79, 0.82), 0.8), None, (1, 0, 0), 50) if NIVEL[0] == 0 else None)
    p.suma(resorte((-0.112, -0.640, 0.300), (-0.098, -0.560, 0.560), 0.024, V(0.80, 0.80, 0.82))); p.par(tubo([(0.06, -0.22, 0.262), (0.130, -0.245, 0.150), (0.135, -0.300, 0.140)], 0.0085, NEGRO, 6, 2, fino=True)); p.pon(tubo([(-0.10, -0.60, S_R), (0.09, -0.60, S_R)], 0.012, ALU, 8, 1, fino=True))
    # guardabarros de atras, patente, luces
    p.pon(guardabarros(S_TR, S_R + 0.040, 0.070, 100, 168, NEGRO, 7)); p.pon(tubo([(0, -0.80, 0.66), (0, -0.885, 0.575), (0, -0.915, 0.46)], [0.045, 0.040, 0.030], NEGRO, 8, 2)); p.pon(caja((0, -0.958, 0.505), (0.092, 0.003, 0.060), patente((0, -0.958, 0.505), -10), (-10, 0, 0), 0.0015, 2.0))
    p.pon(cuerpo(corta(bloque((0, -0.835, 0.672), (0.090, 0.040, 0.032), 0.022), plano((0, -0.82, 0.67), (0, 1, 0.1))), (-0.11, -0.90, 0.62), (0.11, -0.80, 0.72), 0.008, 300, lente((0.86, 0.05, 0.04), (0, -0.88, 0.672)), 1.4)); la = lente((1.0, 0.52, 0.06), (0.118, -0.82, 0.672), (0.4, -1, 0), 0.6)
    p.par(cuerpo(elip((0.110, -0.810, 0.672), (0.034, 0.048, 0.024), rot(0, 0, 25)), (0.06, -0.88, 0.63), (0.16, -0.74, 0.71), 0.008, 160, la)); p.par(cuerpo(elip((0.138, 0.470, 0.640), (0.032, 0.022, 0.044), rot(12, 0, -25)), (0.09, 0.43, 0.58), (0.19, 0.52, 0.70), 0.008, 160, lente((1.0, 0.52, 0.06), (0.138, 0.485, 0.64), (0.3, 1, 0), 0.6)))
    p.pon(chico(lambda: caja((0, -0.955, 0.425), (0.030, 0.004, 0.010), color((0.80, 0.08, 0.06)), (-10, 0, 0), 0.002)))
    # agarradera o portacajas
    p.par(tubo([(0.110, -0.50, 0.765), (0.135, -0.62, 0.800), (0.115, -0.80, 0.852), (0.050, -0.880, 0.860), (0, -0.885, 0.860)], 0.0105, ALU if not con_caja else NEGRO, 8, 4))
    if con_caja:
        c0, h = V(0, -0.800, 1.090), V(0.215, 0.205, 0.205); p.pon(caja((0, -0.79, 0.868), (0.130, 0.140, 0.008), NEGRO, (0, 0, 0), 0.004)); p.par(tubo([(0.09, -0.62, 0.790), (0.10, -0.70, 0.860)], 0.009, NEGRO, 6, 1, fino=True))
        f = une(0.006, bloque(c0, h, 0.030), bloque(c0 + V(0, 0, h[2] * 0.62), h * V(1.035, 1.035, 0.10), 0.018)); f = con(f, lambda q: -0.05 * np.maximum(0, c0[2] - q[:, 2]) * 0.6)
        def tc(q, n, c):
            x, y, z = (q - c0).T; b = lista(q, c["caja"]); fr = np.abs(n[:, 2]) < 0.6; atr, lad = n[:, 1] < -0.6, np.abs(n[:, 0]) > 0.6; lg = V(c["logo"]); im = letras("ENVIOS", 110); b = mez(b, lg, estampa(im, x, z + 0.005, 0.330, 0.085) * atr); b = mez(b, lg, estampa(im, np.where(x > 0, y, -y), z + 0.005, 0.310, 0.080) * lad)
            b = mez(b, V(0.90, 0.90, 0.87), fr * raya(z + 0.150, 0.030, 0.002)); b = mez(b, V(0.80, 0.10, 0.08), fr * raya(z + 0.150, 0.030, 0.002) * ((((x + y) / 0.06) % 1) > 0.5)); b = b * (1 - 0.65 * raya(z - h[2] * 0.52, 0.006, 0.002) * fr)[:, None]; b = mez(b, V(0.12, 0.12, 0.13), atr * (np.abs(x) < 0.030) * (np.abs(z - h[2] * 0.56) < 0.022)); return b * (0.80 + 0.28 * paso(-0.3, 1, n[:, 2]) + 0.03 * ruido(q, 30, 6))[:, None]
        p.pon(cuerpo(f, c0 - h - 0.02, c0 + h + 0.02, 0.015, 700, tc, 0.8))
    return p


def revol_sd(c, R, w):
    """un disco grueso redondeado alrededor de x, como cuerpo"""
    c = V(c); return lambda q: (lambda a, b: np.minimum(np.maximum(a, b), 0) + np.hypot(np.maximum(a, 0), np.maximum(b, 0)) - 0.012)(np.hypot(q[:, 1] - c[1], q[:, 2] - c[2]) - R + 0.012, np.abs(q[:, 0] - c[0]) - w + 0.012)


S_GRIP, S_GEJE = V(0.312, 0.286, 1.0135), V(0.150, -0.080, -0.010)


@memo
def scooter_frente():
    p = Pieza(); fr = S_FR
    p.par(tubo([fr + V(0.084, 0.004, -0.024), fr + V(0.084, -0.060, 0.190)], [0.021, 0.025], ALU, 11, 1)); p.pon(tubo([fr + V(-0.086, -0.068, 0.215), fr + V(0.086, -0.068, 0.215)], 0.028, NEGRO, 9, 1), tubo([fr + V(0, -0.066, 0.215), (0, 0.415, 0.96)], 0.024, HIERRO, 9, 1), tubo([(-0.10, 0.64, S_R), (0.10, 0.64, S_R)], 0.011, ALU, 8, 1))
    def exg(q, n, c, col): return mez(col, V(c["franja"]), raya(q[:, 0], 0.034, 0.002) * (c["dibujo_m"] == 1))
    p.pon(guardabarros(fr, S_R + 0.026, 0.066, 18, 152, pintura("pintura", exg), 15, 0.036))
    # el carenado del manubrio con el faro y el tablero
    f = une(0.035, elip((0, 0.420, 1.000), (0.140, 0.098, 0.068), rot(-8, 0, 0)), elip((0, 0.485, 0.985), (0.085, 0.052, 0.058)), cap((0.09, 0.390, 1.010), (0.200, 0.345, 1.018), 0.044, 0.026)); f = espejado(f)
    er = unit(V(0, -0.62, 0.78)); cr = V(0, 0.352, 1.046)
    def tf(q, n, c): v = (q - cr); d = np.hypot(v[:, 0] / 1.5, v @ np.cross(er, X_)); pl = (n @ er > 0.55) & (np.abs(v[:, 0]) < 0.105); b = pintura("pintura", lambda q, n, c, col: mez(col, V(0.05, 0.05, 0.055), raya(np.hypot(q[:, 0] / 1.45, q[:, 2] - 0.985) - 0.058, 0.005, 0.0015) * (n[:, 1] > 0.2)))(q, n, c); re = reloj(cr, er, 0.044)(q, n, c); return np.where(pl[:, None], np.where((d < 0.045)[:, None], re, gris(0.085)), b)
    p.pon(cuerpo(f, (-0.24, 0.28, 0.92), (0.24, 0.56, 1.09), 0.0095, 1200, tf, 1.2)); fa = espejado(lambda q: elip((0, 0.492, 0.985), (0.080, 0.056, 0.050))(q)); p.pon(cuerpo(corta(fa, plano((0, 0.500, 0.985), (0, -1, 0))), (-0.10, 0.49, 0.92), (0.10, 0.57, 1.05), 0.008, 260, faro((0, 0.54, 0.985), 0.080, (0, 1, 0), 0.62), 1.6))
    ge, g0 = unit(S_GEJE), S_GRIP
    def tg(q, n, c): s = (q - g0) @ ge; return gris(1.0)[None] * (0.085 + 0.05 * paso(0.2, 0.3, np.abs((s / 0.0085 % 1) - 0.5)) + 0.04 * paso(0.2, 1, n[:, 2]))[:, None]
    p.par(tubo([g0 - ge * 0.066, g0 + ge * 0.066], 0.0180, tg, 10, 1), revol(g0 + ge * 0.066, ge, [(0, 0.0195), (0.014, 0.0195), (0.018, 0.012), (0.018, 0)], CROMO, 10) if NIVEL[0] == 0 else None, tubo([g0 - ge * 0.085 + V(0, 0.026, -0.002), g0 + V(0.004, 0.060, -0.012), g0 + ge * 0.075 + V(0.004, 0.056, -0.014)], [0.0055, 0.0055, 0.0065], ALU, 6, 3, fino=True), caja(g0 - ge * 0.088, (0.022, 0.018, 0.018), NEGRO, (0, 0, -28), 0.006))
    p.suma(par_de(espejo((0.195, 0.352, 1.038), (0.235, 0.372, 1.12), (0.300, 0.366, 1.225)))); p.pon(chico(lambda: cuerpo(bloque(fr + V(-0.066, -0.080, 0.052), (0.018, 0.026, 0.038), 0.010, rot(-50, 0, 0)), fr + V(-0.10, -0.14, -0.02), fr + V(-0.03, -0.02, 0.12), 0.009, 160, plastico(0.16)))); return p


# ------------------------------------------------------------------ la bici
B_R = 0.34; B_FR, B_TR, B_EJE, B_CAB, BB = V(0, 0.60, B_R), V(0, -0.50, B_R), V(0, 0.375, 0.86), -19.0, V(0, -0.05, 0.29)
B_CU, B_CD = V(0, 0.368, 0.88), V(0, 0.410, 0.758)


@memo
def bici_ruedas(): return rueda_rayos(B_FR, B_R, 0.021), rueda_rayos(B_TR, B_R, 0.021)


def _cano_pintado(letra=None):
    def ex(q, n, c, col):
        return col
    return pintura("pintura", ex)


@memo
def bici_cuerpo(paseo):
    p = Pieza(); s0 = V(0, -0.215, 0.800); du = unit(BB - B_CD)
    def exd(q, n, c, col):                    # el cano de abajo, con su franja y su nombre
        s = (q - B_CD) @ du; w = np.cross(du, X_); v = (q - B_CD) @ w; col = mez(col, V(c["franja"]), raya(s - 0.075, 0.012, 0.0015) + raya(s - 0.100, 0.005, 0.0015) + raya(s - 0.450, 0.012, 0.0015)); return mez(col, V(c["franja"]), estampa(letras("PAMPA", 80), np.where(q[:, 0] > 0, 1, -1) * -(s - 0.27) * -1 * -1, -v * -1, 0.190, 0.024) * (np.abs(n[:, 0]) > 0.35))
    pin, pd = pintura("pintura"), pintura("pintura", exd); p.pon(tubo([B_CU + V(0, -0.003, 0.010), B_CD - V(0, -0.004, 0.012)], 0.0225, pin, 12, 1), tubo([(0, 0.402, 0.785), BB], 0.0190, pd, 12, 1, esc=1.5), tubo([BB, s0], 0.0165, pin, 11, 1))
    if paseo: p.pon(tubo([(0, 0.390, 0.822), (0, 0.18, 0.640), (0, -0.115, 0.520)], 0.0165, pin, 11, 4))
    else: p.pon(tubo([(0, 0.374, 0.850), s0 + V(0, 0.0, -0.030)], 0.0165, pin, 11, 1))
    p.pon(revol(B_CU, (0, -0.33, 0.945), [(-0.004, 0.025), (0.012, 0.025), (0.016, 0.018)], NEGRO, 12) if NIVEL[0] == 0 else None, tubo([BB - V(0.036, 0, 0), BB + V(0.036, 0, 0)], 0.022, pin, 12, 1), tubo([s0, (0, -0.250, 0.930)], 0.0135, CROMO, 9, 1), chico(lambda: tubo([s0 + V(0, 0.003, -0.012), s0 + V(0, -0.005, 0.012)], 0.0200, ALU, 10, 1)))
    p.par(tubo([BB + V(0.020, -0.01, 0), BB + V(0.036, -0.14, 0.012), B_TR + V(0.050, 0.02, 0)], [0.0110, 0.0105, 0.0085], pin, 8, 2), tubo([s0 + V(0.014, 0, -0.030), s0 + V(0.036, -0.075, -0.150), B_TR + V(0.050, 0.008, 0.010)], [0.0085, 0.0085, 0.0075], pin, 7, 2), chico(lambda: caja(B_TR + V(0.050, 0.005, 0.0), (0.003, 0.020, 0.018), HIERRO, (0, 0, 0), 0.002)))
    # asiento
    f = une(0.03, elip((0, -0.300, 0.952), (0.080, 0.075, 0.024)), elip((0, -0.180, 0.948), (0.026, 0.110, 0.018))) if not paseo else une(0.03, elip((0, -0.300, 0.955), (0.098, 0.080, 0.032)), elip((0, -0.185, 0.950), (0.030, 0.105, 0.022))); p.pon(cuerpo(f, (-0.12, -0.40, 0.90), (0.12, -0.04, 1.0), 0.010, 420, cuero(0.10) if not paseo else (lambda q, n, c: lista(q, (0.38, 0.22, 0.12)) * (0.85 + 0.3 * paso(0, 1, n[:, 2]) + 0.10 * ruido(q, 200, 3))[:, None])))
    p.par(tubo([(0.012, -0.10, 0.938), (0.022, -0.22, 0.922), (0.030, -0.33, 0.932)], 0.0036, CROMO, 5, 2, fino=True)); p.par(revol((0.035, -0.335, 0.905), (0, 0, 1), [(0, 0.012), (0.036, 0.012)], resorte_t(), 8) if paseo and NIVEL[0] == 0 else None)
    # guardabarros de atras, portaequipaje, luz, patita
    p.pon(guardabarros(B_TR, B_R + 0.020, 0.029, 42, 178, pin, 14, 0.012)); p.par(tubo([B_TR + V(0.054, 0, 0.012), (0.030, -0.80, 0.548)], 0.0024, CROMO, 4, 1, fino=True))
    p.par(tubo([(0.010, -0.215, 0.742), (0.052, -0.300, 0.752), (0.058, -0.66, 0.752), (0.035, -0.690, 0.752), (0, -0.692, 0.752)], 0.0055, metal(0.22), 6, 3), tubo([(0.056, -0.560, 0.750), B_TR + V(0.056, -0.004, 0.018)], 0.0050, metal(0.22), 6, 1)); p.pon(chico(lambda: funde([tubo([(-0.055, y, 0.753), (0.055, y, 0.753)], 0.0042, HIERRO, 5, 1) for y in (-0.36, -0.46, -0.56)] + [tubo([(0, -0.30, 0.756), (0, -0.69, 0.756)], 0.0042, HIERRO, 5, 1)], metal(0.22))))
    p.pon(cuerpo(bloque((0, -0.708, 0.722), (0.036, 0.014, 0.020), 0.010), (-0.05, -0.73, 0.69), (0.05, -0.68, 0.75), 0.007, 140, lente((0.88, 0.05, 0.04), (0, -0.72, 0.722)), 1.4) if NIVEL[0] < 2 else None, tubo([BB + V(-0.030, -0.095, -0.005), BB + V(-0.105, -0.215, -0.085)], 0.0070, ALU, 6, 1, fino=True))
    # transmision fija: pinon, cambio, cadena; frenos, cables, botella
    p.pon(plato(B_TR, 0.044, 0.036, 18, 0.006) if NIVEL[0] == 0 else None, cadena(BB, 0.094, B_TR, 0.043, 0.047) if NIVEL[0] < 2 else None)
    p.pon(chico(lambda: funde([caja(B_TR + V(0.052, -0.012, -0.045), (0.007, 0.012, 0.026), HIERRO, (20, 0, 0), 0.004), revol(B_TR + V(0.046, 0.008, -0.078), X_, [(-0.004, 0), (-0.004, 0.016), (0.004, 0.016), (0.004, 0)], HIERRO, 10)], metal(0.24))))
    p.pon(chico(lambda: caja(s0 + V(0, -0.068, -0.076), (0.036, 0.010, 0.012), HIERRO, (-30, 0, 0), 0.004)), tubo([(0.020, 0.36, 0.835), (0.022, 0.15, 0.823), (0.020, -0.15, 0.780), (0.020, -0.255, 0.735)] if not paseo else [(0.020, 0.36, 0.800), (0.022, 0.16, 0.640), (0.024, -0.09, 0.525), (0.026, -0.18, 0.62)], 0.0026, NEGRO, 4, 3, fino=True))
    if not paseo:
        q0 = BB * 0.52 + B_CD * 0.48; n_ = unit(np.cross(du, X_)); n_ = n_ if n_[2] > 0 else -n_; p.pon(chico(lambda: revol(q0 + n_ * 0.058 + du * 0.09, -du, [(0, 0), (0, 0.034), (0.128, 0.034), (0.140, 0.024), (0.158, 0.022), (0.162, 0.013), (0.180, 0.012), (0.180, 0)], lambda q, n, c: mez(lista(q, c["botella"]), V(0.10, 0.10, 0.11), paso(0.140, 0.143, (q - (q0 + n_ * 0.058 + du * 0.09)) @ -du)) * (0.80 + 0.3 * paso(0, 1, n[:, 2]))[:, None], 14)))
    return p


def resorte_t(): return lambda q, n, c: gris(1.0)[None] * (0.15 + 0.65 * paso(0.1, 0.35, np.abs((q[:, 2] / 0.008 % 1) - 0.5)))[:, None]


@memo
def bici_frente(paseo):
    p = Pieza(); fr = B_FR; pin = pintura("pintura"); cd = B_CD
    p.par(tubo([cd + V(0.004, 0.006, -0.028), cd + V(0.042, 0.020, -0.052), cd + V(0.050, 0.048, -0.135), fr + V(0.050, 0, 0)], [0.013, 0.0145, 0.0135, 0.0085], pin, 9, 4), chico(lambda: caja(fr + V(0.050, 0, 0), (0.003, 0.012, 0.014), HIERRO, (0, 0, 0), 0.002))); p.pon(tubo([fr - V(0.058, 0, 0), fr + V(0.058, 0, 0)], 0.0060, ALU, 7, 1, fino=True))
    p.pon(tubo([B_CU + V(0, -0.002, 0.006), (0, 0.345, 0.985), (0, 0.352, 1.020), (0, 0.362, 1.036)], [0.0125, 0.0125, 0.0135, 0.0155], cromo((0.80, 0.81, 0.83)), 10, 2))
    if paseo: q = [(0, 0.362, 1.036), (0.070, 0.372, 1.046), (0.170, 0.345, 1.075), (0.235, 0.260, 1.082), (0.262, 0.130, 1.068)]
    else: q = [(0, 0.362, 1.036), (0.090, 0.362, 1.046), (0.170, 0.330, 1.062), (0.240, 0.262, 1.066), (0.300, 0.183, 1.060)]
    p.pon(tubo([(-a, b, c_) for a, b, c_ in q[:0:-1]] + q, 0.0112, cromo((0.80, 0.81, 0.83)) if paseo else plastico(0.13), 9, 4)); g0, ge = (B_GRIP_P, unit(B_GEJE_P)) if paseo else (B_GRIP, unit(B_GEJE))
    def tg(q_, n, c): s = (q_ - g0) @ ge; return (lista(q_, (0.36, 0.21, 0.12)) if paseo else gris(0.10)[None]) * (0.85 + 0.45 * paso(0.2, 0.3, np.abs((s / 0.008 % 1) - 0.5)) + 0.25 * paso(0.2, 1, n[:, 2]))[:, None]
    p.par(tubo([g0 - ge * 0.062, g0 + ge * 0.066], 0.0165, tg, 9, 1), tubo([g0 - ge * 0.080 + V(0, 0.010, -0.014), g0 - ge * 0.010 + V(0.018, 0.040, -0.028), g0 + ge * 0.055 + V(0.016, 0.036, -0.030)], [0.0055, 0.0050, 0.0055], ALU, 6, 3, fino=True), chico(lambda: caja(g0 - ge * 0.078, (0.013, 0.013, 0.013), NEGRO, (0, 0, -40), 0.005)))
    p.pon(guardabarros(fr, B_R + 0.020, 0.029, 22, 160, pin, 14, 0.012)); p.par(tubo([fr + V(0.054, 0, 0.008), fr + V(0.030, -0.325, 0.145)], 0.0024, CROMO, 4, 1, fino=True)); y0 = 0.452
    p.pon(revol((0, y0, 0.905), (0, 1, 0), [(-0.040, 0), (-0.036, 0.018), (-0.010, 0.032), (0.012, 0.035)], NEGRO if not paseo else CROMO, 14, 60), revol((0, y0 + 0.012, 0.905), (0, 1, 0), [(0, 0.033), (0.005, 0.022), (0.007, 0)], faro((0, y0 + 0.012, 0.905), 0.033), 14, 80, 1.6)) if NIVEL[0] < 2 else None; p.pon(tubo([(0, 0.392, 0.895), (0, 0.425, 0.905)], 0.008, NEGRO, 6, 1, fino=True))
    p.pon(chico(lambda: caja(cd + V(0, 0.045, -0.118), (0.040, 0.012, 0.012), HIERRO, (18, 0, 0), 0.004)), chico(lambda: revol((-0.120, 0.352, 1.070), (0, -0.3, 1), [(-0.008, 0.019), (0.004, 0.021), (0.013, 0.013), (0.015, 0)], CROMO, 12)))
    p.pon(tubo([(0.205, 0.330, 1.045), (0.120, 0.440, 1.03), (0.030, 0.450, 0.99), (0.014, 0.405, 0.84)], 0.0026, NEGRO, 4, 4, fino=True), tubo([(-0.205, 0.330, 1.045), (-0.110, 0.445, 1.03), (-0.010, 0.485, 0.93), (0, 0.462, 0.66)], 0.0026, NEGRO, 4, 4, fino=True))
    if paseo and NIVEL[0] < 2:                 # la canasta de adelante, tejida (el tejido, pintado)
        c0 = V(0, 0.545, 1.000); q = redondo(1, 1, 0.33, 16)
        def tm(q_, n, c): u = np.where(np.abs(n[:, 0]) > np.abs(n[:, 1]), q_[:, 1], q_[:, 0]); a, b = (u / 0.022) % 1, (q_[:, 2] / 0.014) % 1; k = np.where((np.floor(u / 0.022) + np.floor(q_[:, 2] / 0.014)) % 2 > 0, np.sin(a * math.pi), np.sin(b * math.pi)); return lista(q_, (0.62, 0.43, 0.24)) * (0.40 + 0.70 * k + 0.05 * ruido(q_, 60, 2))[:, None]
        p.pon(barrido([c0 - V(0, 0, 0.100), c0 - V(0, 0, 0.098), c0 + V(0, 0, 0.095)], q, tm, [(0.130, 0.085), (0.132, 0.088), (0.158, 0.110)], (0, 1, 0), 50, True), barrido([c0 + V(0, 0, 0.0955), c0 - V(0, 0, 0.085)], q, tm, [(0.150, 0.102), (0.126, 0.082)], (0, 1, 0), 50, False) if False else None, barrido([c0 + V(0, 0, 0.088), c0 + V(0, 0, 0.102)], q, tm, [(0.164, 0.116), (0.164, 0.116)], (0, 1, 0), 50, True))
        p.pon(cuerpo(une(0.02, elip(c0 + V(-0.03, 0.0, 0.105), (0.085, 0.060, 0.045)), elip(c0 + V(0.06, 0.01, 0.100), (0.055, 0.055, 0.040))), c0 - V(0.14, 0.10, 0), c0 + V(0.14, 0.10, 0.17), 0.012, 200, lambda q_, n, c: pano(q_, n, lista(q_, c["ropa2"]), 14, 1.0)))
    return p


B_GRIP, B_GEJE = V(0.278, 0.212, 1.0625), V(0.060, -0.079, -0.006)
B_GRIP_P, B_GEJE_P = V(0.252, 0.176, 1.0735), V(0.027, -0.130, -0.014)
MANI = 0.17


@memo
def bici_plato():
    p = Pieza().pon(plato(BB, 0.096, 0.047, 44, 0.0022, 5, 0.55), tubo([BB - V(0.066, 0, 0), BB + V(0.066, 0, 0)], 0.010, HIERRO, 8, 1))
    for s in (1, -1): p.pon(barrido([BB + V(0.062 * s, 0, 0), BB + V(0.068 * s, MANI * 0.5 * s, 0), BB + V(0.076 * s, MANI * s, 0)], redondo(0.0075, 0.013, 0.35, 8), metal(0.60), [1.15, 0.9, 0.95], (0, 0, 1), 50), tubo([BB + V(0.076 * s, MANI * s, 0), BB + V(0.172 * s, MANI * s, 0)], 0.0075, HIERRO, 6, 1, fino=True), revol(BB + V(0.128 * s, MANI * s, 0), X_, [(-0.044, 0), (-0.044, 0.0165), (-0.040, 0.0185), (0.040, 0.0185), (0.044, 0.0165), (0.044, 0)], lambda q, n, c: gris(1.0)[None] * (0.09 + 0.10 * paso(0.25, 0.35, np.abs((q[:, 0] / 0.012 % 1) - 0.5)))[:, None], 8, 20))
    return p


# ------------------------------------------------------------------ el monopatin
P_R = 0.127; P_FR, P_TR, P_EJE, P_CAB = V(0, 0.500, P_R), V(0, -0.470, P_R), V(0, 0.420, 0.420), -14.0
P_GRIP, P_GEJE = V(0.205, 0.246, 1.085), V(1.0, -0.12, -0.02)
P_PISO = 0.172


@memo
def mono_ruedas(): return rueda_chica(P_FR, P_R, 0.026, motor=True), rueda_chica(P_TR, P_R, 0.026)


@memo
def mono_cuerpo():
    p = Pieza(); zt = P_PISO
    f = une(0.020, bloque((0, -0.020, zt - 0.031), (0.086, 0.345, 0.031), 0.014), bloque((0, 0.345, zt + 0.010), (0.036, 0.080, 0.034), 0.022, rot(24, 0, 0)), bloque((0, -0.390, zt - 0.030), (0.052, 0.060, 0.020), 0.012))
    def td(q, n, c):
        x, y, z = q.T; b = metal(0.13)(q, n, c); arr = (n[:, 2] > 0.7) & (z > zt - 0.006) & (np.abs(x) < 0.080) & (y < 0.300) & (y > -0.350); li = plastico(0.075, 0.35)(q, n, c) * (1 + 0.5 * raya(((x + y * 0.5) / 0.045 % 1) - 0.5, 0.10, 0.03))[:, None]; li = mez(li, V(c["pintura"]), estampa(letras("CHISPA", 90), x, y - 0.03, 0.110, 0.030) + (np.abs(y - 0.03) > 0.0) * raya(np.abs(x) - 0.066, 0.004, 0.0015) * 0.9)
        b = mez(b, V(c["pintura"]), raya(z - (zt - 0.030), 0.012, 0.0015) * (np.abs(n[:, 0]) > 0.6) * (np.abs(y) < 0.30)); b = mez(b, V(0.95, 0.55, 0.08), (np.abs(n[:, 0]) > 0.6) * (np.abs(y - 0.315) < 0.014) * (np.abs(z - zt + 0.030) < 0.011)); return np.where(arr[:, None], li, b)
    p.pon(cuerpo(f, (-0.10, -0.47, 0.09), (0.10, 0.45, 0.27), 0.0095, 1300, td, 1.5))
    # la horquilla de atras, el guardabarros que frena, la luz, la patita
    p.par(barrido([(0.040, -0.400, zt - 0.032), (0.046, -0.440, P_R + 0.006), (0.044, -0.475, P_R)], redondo(0.006, 0.016, 0.3, 8), metal(0.15), None, (0, 0, 1), 50)); p.pon(guardabarros(P_TR, P_R + 0.017, 0.037, 48, 172, NEGRO, 9, 0.016), tubo([(-0.055, -0.47, P_R), (0.055, -0.47, P_R)], 0.008, ALU, 7, 1))
    p.pon(cuerpo(bloque((0, -0.612, 0.176), (0.026, 0.009, 0.013), 0.006, rot(35, 0, 0)), (-0.04, -0.64, 0.15), (0.04, -0.58, 0.21), 0.006, 120, lente((0.90, 0.05, 0.04), (0, -0.62, 0.176)), 1.8)); p.pon(tubo([(-0.070, 0.06, zt - 0.055), (-0.082, -0.075, zt - 0.052)], 0.0065, ALU, 6, 1, fino=True)); return p


@memo
def mono_frente():
    p = Pieza(); fr = P_FR; e = unit(V(0, math.sin(math.radians(P_CAB)), math.cos(math.radians(P_CAB)))); at = lambda s: P_EJE + e * s; top = at(0.690)
    p.par(barrido([fr + V(0.047, 0, 0), fr + V(0.047, -0.014, 0.075), fr + V(0.040, -0.030, 0.140), fr + V(0.0, -0.036, 0.165)], redondo(0.0075, 0.016, 0.3, 8), metal(0.15), [1.0, 1.0, 1.1, 1.2], (0, 1, 0), 50)); p.pon(tubo([fr - V(0.058, 0, 0), fr + V(0.058, 0, 0)], 0.008, ALU, 7, 1), guardabarros(fr, P_R + 0.016, 0.036, 38, 150, NEGRO, 9, 0.016))
    def ts(q, n, c): s = (q - P_EJE) @ e; b = metal(0.13)(q, n, c); b = mez(b, V(c["pintura"]), raya(s - 0.02, 0.09, 0.002) + raya(s - 0.60, 0.006, 0.0015)); return mez(b, V(0.90, 0.91, 0.92), estampa(np.rot90(letras("CHISPA", 90)), np.where(q[:, 0] > 0, 1, -1) * (q[:, 1] - (P_EJE + np.outer(s, e))[:, 1]), s - 0.34, 0.022, 0.130) * (np.abs(n[:, 0]) > 0.5))
    p.pon(tubo([at(-0.165), at(-0.06), at(0.02), top], [0.030, 0.029, 0.0235, 0.0205], ts, 14, 1, esc=1.6), chico(lambda: caja(at(-0.010) + V(0, -0.034, 0), (0.014, 0.012, 0.040), HIERRO, (14, 0, 0), 0.005)))
    p.pon(tubo([(-P_GRIP[0] - 0.045, 0.241, 1.084), (-0.10, 0.255, 1.087), (0, 0.257, 1.090), (0.10, 0.255, 1.087), (P_GRIP[0] + 0.045, 0.241, 1.084)], 0.0115, NEGRO, 9, 3)); ge, g0 = unit(P_GEJE), P_GRIP
    def tg(q, n, c): s = (q - g0) @ ge; return gris(1.0)[None] * (0.085 + 0.06 * paso(0.2, 0.3, np.abs((s / 0.008 % 1) - 0.5)) + 0.04 * paso(0.2, 1, n[:, 2]))[:, None]
    p.par(tubo([g0 - ge * 0.056, g0 + ge * 0.060], 0.0165, tg, 9, 1)); p.pon(tubo([(-0.125, 0.270, 1.082), (-0.17, 0.302, 1.074), (-0.245, 0.300, 1.066)], 0.0050, ALU, 6, 3, fino=True), tubo([(0.128, 0.262, 1.084), (0.140, 0.232, 1.064)], [0.010, 0.007], NEGRO, 7, 1, fino=True), chico(lambda: revol((-0.095, 0.258, 1.110), (0, -0.2, 1), [(-0.012, 0.014), (0, 0.017), (0.010, 0.010), (0.012, 0)], CROMO, 12)))
    # tablero y faro
    er = unit(V(0, -0.45, 0.89)); cp = V(0, 0.246, 1.106)
    def tt(q, n, c): v = q - cp; a, b = v[:, 0], v @ np.cross(X_, er) * -1; k = gris(0.05)[None] * np.ones((len(q), 1)); m = (n @ er) > 0.7; return mez(k, V(0.55, 0.95, 0.90), m * (estampa(letras("22", 90), a, -b - 0.004, 0.030, 0.022) + raya(np.abs(a) - 0.024, 0.003, 0.001) * (np.abs(b) < 0.012)))
    p.pon(cuerpo(bloque(cp, (0.036, 0.026, 0.012), 0.009, np.column_stack([X_, np.cross(er, X_), er])), cp - 0.05, cp + 0.05, 0.007, 180, tt, 1.8) if NIVEL[0] < 2 else None)
    lf = V(0, 0.315, 1.030); p.pon(tubo([lf + V(0, -0.055, 0), lf], [0.020, 0.0235], NEGRO, 12, 1) if NIVEL[0] < 2 else None, revol(lf, (0, 1, 0), [(0, 0.022), (0.004, 0.015), (0.005, 0)], faro(lf, 0.022), 12, 80, 1.8) if NIVEL[0] < 2 else None)
    p.pon(tubo([(-0.12, 0.285, 1.070), (-0.03, 0.330, 0.98), (0.012, 0.355, 0.80), (0.020, 0.410, 0.52), (0.022, 0.425, 0.34)], 0.0028, NEGRO, 4, 4, fino=True)); return p
