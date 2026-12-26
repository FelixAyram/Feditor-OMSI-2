"""Los conductores: ropa, manos, pies, cabeza, pelo y cascos, como cuerpos suaves (forma.cuerpo)."""
import math
import numpy as np
from forma import *
from tintas import *

X = V(1, 0, 0)


def marco(H, K):
    """la espalda de H a K: hacia arriba, hacia adelante, y la matriz (costado, adelante, arriba)"""
    d = unit(V(K) - V(H)); fw = unit(np.cross(d, X)); return d, fw, np.column_stack([X, fw, d])


# ------------------------------------------------------------------ la ropa de arriba
def torso(H, K, S, E, ropa="campera", mujer=False, capucha=False, sem=1, tris=2600):
    """de la cintura al cuello con los brazos hasta el codo. H cadera, K base del cuello, S hombro y E codo derechos"""
    H, K, S, E = map(V, (H, K, S, E)); d, fw, M = marco(H, K); L = np.linalg.norm(K - H); at = lambda s, f=0.0, x=0.0: H + d * L * s + fw * f + X * x
    g = 0.010 if ropa in ("campera", "buzo") else 0.0; an = 0.90 if mujer else 1.0
    pecho = elip(at(0.66, -0.012), (0.150 * an + g, 0.106 + g, 0.185), M); vientre = elip(at(0.32, 0.0), ((0.118 if mujer else 0.140) + g, 0.100 + g, 0.17), M)
    cad = elip(at(0.06, -0.006), ((0.158 if mujer else 0.152) + g, 0.122 + g, 0.115), M); omo = cap(at(0.90, -0.02, 0.05), S, 0.058 + g * 0.6, 0.054 + g)
    trap = cap(at(1.02, -0.012), at(0.93, -0.02, 0.105), 0.050, 0.040); cue = cap(at(0.97), at(1.075, 0.006), 0.064 + g * 0.8, 0.054 + g * 0.6) if ropa != "remera" else cap(at(0.95), at(1.020, 0.002), 0.066, 0.057)
    corto = ropa == "remera"; ab = V(E - S); lb = np.linalg.norm(ab); ub = ab / lb
    tb = lambda p: ((np.column_stack([np.abs(p[:, 0]), p[:, 1:]]) - S) @ ub) / lb
    br = cap(S, E, 0.052 + g, 0.040 + g)
    if corto: br2 = cap(S, E, 0.042, 0.037); m1 = cap(S, S + ab * 0.55, 0.054, 0.052); br = lambda p: np.minimum(br2(p), m1(p))
    ps = [pecho, vientre, cad, omo, trap]
    if mujer: ps += [elip(at(0.62, 0.075, 0.062), (0.058, 0.052, 0.060), M)]
    f = une(0.055, *ps); f = une(0.030, f, br); f = une(0.018, f, cue)
    if capucha: f = une(0.030, f, elip(at(0.99, -0.085), (0.105, 0.060, 0.062), M), elip(at(0.93, -0.105), (0.085, 0.045, 0.075), M))
    f = corta(f, plano(at(-0.13), -d)); f = espejado(f)
    if g: f = con(f, lambda p: 0.0045 * ruido(p, (7, 7, 15), sem, 2) - 0.003)
    def t(p, n, c):
        q = p - H; s = q @ d / L; a = q @ fw; x = p[:, 0]; ax = np.abs(x); tt = tb(p); brazo = (tt > 0.10) & (ax > S[0] * 0.80) & (np.linalg.norm(np.column_stack([ax, p[:, 1:]]) - S - np.outer(np.clip(tt, 0, 1) * lb, ub), axis=1) < 0.072); del_ = (n @ fw) > 0.15; atras = (n @ fw) < -0.15
        base = lista(p, c["ropa"]); b2 = V(c["ropa2"]); e = c["estampa"]
        if ropa == "campera":
            # hombros y costados de otro tono, cierre, bolsillos, una banda que refleja
            base = mez(base, b2, np.where(brazo, raya(tt - 0.45, 0.34, 0.01) * (e == 1), paso(0.76, 0.775, s) * (e != 0))); base = mez(base, b2, (~brazo) * paso(0.112, 0.118, ax) * (e == 2))
            base = mez(base, V(0.80, 0.81, 0.78), np.where(brazo, raya(tt - 0.66, 0.05, 0.004), raya(s - 0.70, 0.030, 0.003) * atras))
            k = raya(x, 0.012, 0.002) * del_ * (~brazo); base = mez(base, V(0.05, 0.05, 0.055), k); base = mez(base, V(0.62, 0.63, 0.66), raya(x, 0.004, 0.001) * del_ * (~brazo) * ((s * L / 0.006) % 1 > 0.4))
            bol = raya((ax - 0.085) + (s - 0.22) * 0.10, 0.004, 0.0015) * del_ * (np.abs(s - 0.22) < 0.085) * (~brazo); base = mez(base, V(0.03, 0.03, 0.035), bol * 0.9)
            if e == 3: base = mez(base, b2, estampa(letras("RIDE", 80), x, (s - 0.86) * L, 0.17, 0.055) * atras * (~brazo))
        elif ropa == "buzo":
            base = mez(base, b2, (e == 1) * (~brazo) * raya(s - 0.62, 0.16, 0.004)); base = mez(base, b2, (e == 2) * brazo * paso(0.0, 0.1, tt))
            k = del_ * (~brazo); base = mez(base, base * 0.45, k * raya(np.abs(ax - 0.105 + np.clip(s - 0.10, 0, 1) * 0.16), 0.004, 0.0015) * (s < 0.36) * (s > 0.05)); base = mez(base, base * 0.5, k * raya(s - 0.36, 0.008, 0.002) * (ax < 0.066))
            base = mez(base, V(0.88, 0.88, 0.86), k * raya(ax - 0.030, 0.005, 0.0012) * (s > 0.70) * (s < 0.93))
            if e == 3: base = mez(base, b2, estampa(letras("84", 100), -x, (s - 0.62) * L, 0.15, 0.115) * del_ * (~brazo))
        elif ropa == "remera":
            z = s * L
            if e == 1: base = mez(base, b2, (~brazo) * paso(0.35, 0.5, np.abs((z / 0.052) % 1 - 0.5) * 2) + brazo * paso(0.35, 0.5, np.abs((tt * lb / 0.052) % 1 - 0.5) * 2))
            elif e == 2: base = mez(base, b2, del_ * (~brazo) * (raya(np.hypot(x, z - 0.62 * L) - 0.050, 0.014, 0.002) + estampa(letras("A", 100), -x, z - 0.62 * L, 0.050, 0.050)))
            elif e == 3:
                w1 = paso(0.25, 0.32, np.abs((x / 0.060) % 1 - 0.5)); w2 = paso(0.25, 0.32, np.abs((z / 0.060) % 1 - 0.5)); base = mez(base, b2, 0.45 * w1 + 0.45 * w2)
        dob = np.where(brazo, 0, raya(s + 0.115, 0.018, 0.003)) + raya(s - 1.0, 0.006, 0.002); base = base * (1 - 0.35 * np.clip(dob, 0, 1))[:, None]
        costura = raya(tt - 0.02 + 0.02 * n[:, 1], 0.018, 0.012) * (ax > S[0] * 0.7); base = base * (1 - 0.22 * costura)[:, None]
        r = pano(p, n, base, sem * 7, 1.0 if g else 0.8, (8, 10, 17))
        if corto:
            pl = piel(p, n, c); m = brazo & (tt > 0.555); r = np.where(m[:, None], pl * (1 - 0.45 * paso(0.60, 0.55, tt))[:, None], r)
        return r
    return cuerpo(f, (-E[0] - 0.09, min(H[1], K[1], E[1]) - 0.22, H[2] - 0.12), (E[0] + 0.09, max(H[1], K[1], E[1]) + 0.20, K[2] + 0.10), 0.0125, tris, t)


def piel(p, n, c, q=None):
    b = lista(p, c["piel"]); r = ruido(p, 26, 3); b = b * (1 + 0.05 * ruido(p, 160, 8, 2) + 0.05 * paso(0, 1, n[:, 2]))[:, None]; return mez(b, V(c["piel"]) * V(1.03, 0.80, 0.74), 0.25 * paso(0.0, 0.7, r))


# ------------------------------------------------------------------ brazo de abajo y mano, agarrada del puno
def antebrazo(E, g, eje, ropa="campera", guante=True, tris=900, sem=2):
    """del codo E al puno de centro g y direccion eje (para afuera), la mano cerrada alrededor"""
    E, g = V(E), V(g); a = unit(V(eje)); u = E - g; u = unit(u - a * (u @ a)); v = np.cross(a, u); v = v if v[2] > 0 else -v
    at = lambda f, s, R: g + a * s + (u * math.cos(math.radians(f)) + v * math.sin(math.radians(f))) * R
    W = g + u * 0.062 + v * 0.030 - a * 0.004; du = unit(E - W); gr = 0.0015 if guante else 0.0
    man = cap(E, W + du * 0.035, 0.046 if ropa != "remera" else 0.038, 0.034 if ropa != "remera" else 0.027)
    mu = elip((E * 0.70 + W * 0.30), (0.036, 0.036, 0.080), np.column_stack([unit(np.cross(np.cross(du, a), du)), unit(np.cross(du, a)), du])) if ropa == "remera" else None
    dedos = []
    for s in (-0.031, -0.0105, 0.010, 0.030):
        k = [at(58, s, 0.040), at(112, s, 0.0335), at(172, s, 0.0320), at(238, s, 0.0300)]; r = [0.0112, 0.0102, 0.0094, 0.0082]
        dedos.append(une(0.004, *[cap(k[i], k[i + 1], r[i] + gr, r[i + 1] + gr) for i in range(3)]))
    dorso = une(0.022, cap(W + du * 0.03, W, 0.026, 0.024), *[cap(W + a * s * 0.45, at(58, s, 0.038), 0.018 + gr, 0.0130 + gr) for s in (-0.030, -0.010, 0.010, 0.029)])
    pul = une(0.006, cap(W - a * 0.018, at(-28, -0.044, 0.036), 0.0135 + gr, 0.0115 + gr), cap(at(-28, -0.044, 0.036), at(-92, -0.040, 0.0315), 0.0110 + gr, 0.0090 + gr))
    f1 = une(0.012, dorso, lambda p: np.minimum.reduce([d(p) for d in dedos]), pul)
    if mu: man = une(0.03, man, mu)
    else: man = con(man, lambda p: 0.004 * ruido(p, (13, 13, 13), sem, 2))
    lo, hi = np.minimum(E, g) - 0.07, np.maximum(E, g) + 0.07; sd = lambda p: (p - W) @ du
    def tm(p, n, c):
        if ropa == "remera": return piel(p, n, c)
        buzo2 = ropa == "buzo" and c["estampa"] == 2; b = lista(p, c["ropa2" if buzo2 else "ropa"]); b = mez(b, V(c["ropa2"]), raya(sd(p) - 0.05, 0.035, 0.003) * (c["estampa"] in (1, 2))); return pano(p, n, b * (1 - 0.3 * raya(sd(p) - 0.044, 0.004, 0.002))[:, None], sem * 5, 1.0, (15, 15, 15))
    def th(p, n, c):
        if not guante:
            z = piel(p, n, c); return z
        b = lista(p, c["guante"]); z = pano(p, n, b, 9, 0.5, (30, 30, 30)); return mez(z, V(0.33, 0.34, 0.36), paso(0.55, 0.8, n @ unit(v + u * 0.5)) * 0.35 * paso(0.02, 0.0, sd(p)))
    return [cuerpo(man, lo, hi, 0.009, int(tris * 0.42), tm), cuerpo(f1, g - 0.10, g + 0.13, 0.0048, int(tris * 0.9), th, 1.25)]


# ------------------------------------------------------------------ de la cintura para abajo
def tela_pantalon(eje_a, eje_b, sem=0):
    """jean o tela segun la paleta; eje de la pierna para las costuras"""
    a, b = V(eje_a), V(eje_b); d = unit(b - a); L = np.linalg.norm(b - a)
    def f(p, n, c):
        base = lista(p, c["pantalon"]); jean = c["jean"]; s = (p - a) @ d / L; q = p - a - np.outer((p - a) @ d, d); lado = np.abs(n[:, 0])
        gas = paso(0.25, 0.75, ruido(p, (9, 9, 5), 21 + sem)) * paso(-0.2, 0.8, n[:, 1] + n[:, 2] * 0.6) * jean; base = mez(base, V(c["pantalon"]) * 1.55 + 0.06, 0.42 * gas)
        base = base * (1 - 0.35 * raya(q[:, 1] - 0.004, 0.0035, 0.002) * (lado > 0.75))[:, None]; base = mez(base, V(0.72, 0.52, 0.28), 0.5 * jean * raya(np.abs(q[:, 1] - 0.004) - 0.006, 0.0014, 0.0008) * (lado > 0.75))
        return pano(p, n, base, 31 + sem, 1.15, (13, 13, 9), 0.09)
    return f


def pelvis(C, H, K, mujer=False, tris=700):
    """la cadera sentada: C el nacimiento de la pierna derecha"""
    C, H, K = V(C), V(H), V(K); d, fw, M = marco(H, K); m = V(0, C[1], C[2])
    f = une(0.05, elip(H * 0.5 + m * 0.5 - fw * 0.01, (0.150 if not mujer else 0.156, 0.118, 0.110), M), cap(m + X * 0.03, C, 0.098, 0.088), elip(C + V(-0.010, -0.052, -0.012), (0.080, 0.082, 0.080)), cap(H, H + d * 0.05, 0.114, 0.106))
    def t(p, n, c):
        r = tela_pantalon(C, C + V(0, 0.3, -0.2), 3)(p, n, c); s = (p - H) @ d; r = mez(r, V(0.10, 0.075, 0.055), raya(s - 0.045, 0.030, 0.003)); a = np.abs(p[:, 0])
        return r * (1 - 0.35 * (n[:, 1] < -0.2) * (raya(a - 0.105, 0.004, 0.002) + raya(a - 0.035, 0.004, 0.002)) * (np.abs(s + 0.05) < 0.055) - 0.3 * raya(p[:, 0], 0.004, 0.002))[:, None]
    return cuerpo(espejado(f), (-0.24, min(C[1], H[1]) - 0.20, min(C[2], H[2]) - 0.14), (0.24, max(C[1], H[1]) + 0.18, H[2] + 0.12), 0.013, tris, t)


def pierna(C, R, T, tris=1000, ancho=1.0, sem=0):
    """entera, con la rodilla doblada"""
    C, R, T = V(C), V(R), V(T); d = unit(T - R); u = unit(C - R); atras = unit(-(d + u) * 1.0 + 1e-6)
    pan = elip(R + (T - R) * 0.30 - atras * 0.0 + unit(np.cross(X, d)) * 0.0, (0.050 * ancho, 0.056 * ancho, 0.13), np.column_stack([X, unit(np.cross(d, X)), d]))
    f = une(0.035, cap(C, R, 0.086 * ancho, 0.060 * ancho), cap(R, T, 0.056 * ancho, 0.050 * ancho), pan, elip(R, (0.058 * ancho,) * 3)); f = con(f, lambda p: 0.0045 * ruido(p, (9, 9, 16), 40 + sem, 2))
    f = corta(f, plano(T + d * 0.045, d)); lo, hi = np.minimum.reduce([C, R, T]) - 0.10, np.maximum.reduce([C, R, T]) + 0.10; ta, tb = tela_pantalon(C, R, sem), tela_pantalon(R, T, sem)
    def t(p, n, c):
        w = paso(-0.02, 0.02, (p - R) @ unit(d - u)); r = mez(ta(p, n, c), tb(p, n, c), w); h = (p - T) @ d; return r * (1 - 0.35 * raya(h - 0.030, 0.003, 0.002) * w - 0.10 * raya(((p - R) @ unit(d - u)) - 0.03, 0.03, 0.03))[:, None]
    return cuerpo(f, lo, hi, 0.012, tris, t)


def hueso(a, b, ra, rb, tris=420, sem=0, corte=True, gemelo=False):
    """un tramo solo (muslo o canilla de la bici)"""
    a, b = V(a), V(b); d = unit(b - a); f = cap(a, b, ra, rb)
    if gemelo: f = une(0.03, f, elip(a + (b - a) * 0.30 - unit(np.cross(X, d)) * -0.018, (ra * 0.92, ra * 1.02, 0.12), np.column_stack([X, unit(np.cross(d, X)), d])))
    f = con(f, lambda p: 0.004 * ruido(p, (10, 10, 15), 50 + sem, 2))
    if corte: f = corta(f, plano(b + d * 0.02, d))
    def t(p, n, c): return tela_pantalon(a, b, sem)(p, n, c) * (1 - 0.35 * raya((p - b) @ d - 0.006, 0.003, 0.002) * corte)[:, None]
    return cuerpo(f, np.minimum(a, b) - 0.10, np.maximum(a, b) + 0.10, 0.011, tris, t)


def zapato(T, inclina=0.0, abre=0.0, bota=False, tris=620, ladeo=0.0):
    """el pie con el tobillo en T: 9 cm del tobillo a la suela, 26 de largo"""
    T = V(T); M = rot(0, ladeo, 0) @ rot(0, 0, -abre) @ rot(inclina, 0, 0)
    e = lambda y, z, x=0.0: V(x, y, z)
    f = une(0.028, elip(e(-0.040, -0.046), (0.034, 0.044, 0.044)), cap(e(-0.012, -0.030), e(0.105, -0.058), 0.036, 0.030), elip(e(0.128, -0.062, 0.003), (0.043, 0.062, 0.032)), elip(e(0.05, -0.066), (0.036, 0.085, 0.026)))
    f = une(0.020, f, cap(e(-0.016, -0.045), e(-0.012, 0.075 if bota else 0.012), 0.040, 0.041)); f = corta(f, plano(e(0, -0.076), (0, 0, -1)))
    sue = corta(con(une(0.03, elip(e(-0.036, -0.080), (0.040, 0.050, 0.05)), elip(e(0.045, -0.080), (0.038, 0.10, 0.05)), elip(e(0.128, -0.080, 0.003), (0.047, 0.066, 0.05))), lambda p: 0.0), plano(e(0, -0.090), (0, 0, -1)), plano(e(0, -0.070), (0, 0, 1)))
    h = une(0.003, f, sue); w = lambda p: h((p - T) @ M)
    def t(p, n, c):
        q = (p - T) @ M; m = n @ M; b = lista(p, c["zapato"]); y, z = q[:, 1], q[:, 2]; ax = np.abs(q[:, 0]); s = paso(-0.071, -0.073, z)
        if not bota: b = mez(b, V(c["zapato2"]), raya(ax - 0.0 - 0.034, 0.02, 0.01) * raya(y - 0.03 + (z + 0.05) * 0.6, 0.016, 0.003) * (np.abs(m[:, 0]) > 0.5)); b = mez(b, V(c["zapato2"]), paso(0.155, 0.160, y) * 0.7)
        lac = (m[:, 2] > 0.25) * (ax < 0.017) * (y > 0.015) * (y < 0.105) * paso(0.2, 0.3, np.abs((y / 0.016) % 1 - 0.5)); b = mez(b, V(0.86, 0.86, 0.84), lac * (0.0 if bota else 1)); r = pano(p, n, b, 61, 0.45, (30, 30, 30))
        return mez(r, V(c["suela"]) * (0.92 + 0.10 * ruido(p, 200, 5, 1))[:, None], s) * (1 - 0.35 * raya(z + 0.0705, 0.003, 0.002))[:, None]
    lo = np.array([T + M @ V(x, y, z) for x in (-0.06, 0.06) for y in (-0.10, 0.21) for z in (-0.095, 0.12)]); return cuerpo(w, lo.min(0), lo.max(0), 0.0065, tris, t)


# ------------------------------------------------------------------ la cabeza
def cabeza(c0, mira=0.0, barba=True, orejas=True, tris=1500, esc=2.1, cuello=(0, -0.03, -0.17)):
    """cabeza y cuello, con la cara pintada; c0 el medio de la cabeza, mira: grados hacia arriba"""
    c0 = V(c0); M = rot(mira, 0, 0); e = lambda x, y, z: V(x, y, z)
    f = une(0.030, elip(e(0, -0.012, 0.030), (0.076, 0.096, 0.092)), elip(e(0, 0.018, -0.040), (0.060, 0.070, 0.070)), elip(e(0, 0.052, -0.082), (0.030, 0.028, 0.024)), elip(e(0.040, 0.046, -0.012), (0.026, 0.028, 0.026)))
    f = une(0.012, f, elip(e(0.022, 0.082, 0.026), (0.026, 0.010, 0.008))); f = saca(0.012, f, elip(e(0.031, 0.094, 0.008), (0.018, 0.012, 0.011)))
    f = une(0.008, f, cap(e(0, 0.081, 0.012), e(0, 0.103, -0.022), 0.0075, 0.0115), elip(e(0.0095, 0.092, -0.026), (0.0085, 0.010, 0.0075))); f = une(0.006, f, elip(e(0, 0.080, -0.0475), (0.023, 0.012, 0.0062)), elip(e(0, 0.079, -0.0575), (0.019, 0.012, 0.0062)))
    if orejas: f = une(0.006, f, saca(0.006, elip(e(0.077, -0.012, -0.002), (0.011, 0.020, 0.031), rot(0, 0, -20)), elip(e(0.090, -0.006, 0.000), (0.009, 0.011, 0.018))))
    ck = V(cuello); f = une(0.028, f, cap(e(0, -0.018, -0.045), ck, 0.052, 0.050)); w = lambda p: espejado(f)((p - c0) @ M)
    def t(p, n, c):
        q = (p - c0) @ M; x = np.abs(q[:, 0]); y, z = q[:, 1], q[:, 2]; fr = y > 0.045; b = piel(p, n, c); pl = V(c["piel"]); pel = V(c["pelo"])
        b = mez(b, pl * V(1.05, 0.72, 0.66), 0.35 * np.exp(-(((x - 0.043) / 0.018) ** 2 + ((z + 0.022) / 0.016) ** 2)) * fr + 0.25 * np.exp(-((x / 0.012) ** 2 + ((z + 0.022) / 0.012) ** 2)) * (y > 0.095))
        b = b * (1 - 0.30 * np.exp(-(((x - 0.030) / 0.017) ** 2 + ((z - 0.010) / 0.012) ** 2)) * fr)[:, None]
        bb = c["barba"] * paso(-0.030, -0.040, z + 0.030 * paso(0.045, 0.07, x) * -1 - 0.0) * paso(-0.03, 0.0, y) * paso(-0.118, -0.108, z) * (1 - np.exp(-((x / 0.020) ** 2 + ((z + 0.052) / 0.0075) ** 2)) * fr); b = mez(b, pel * 0.9, np.clip(bb * (0.62 + 0.38 * ruido(p, 260, 4, 2)), 0, 1))
        lb = np.exp(-((x / 0.0215) ** 4 + ((z + 0.0525) / 0.0090) ** 4)) * fr; b = mez(b, pl * V(0.92, 0.50, 0.46) if not c["mujer"] else V(0.70, 0.22, 0.24), 0.75 * lb); b = b * (1 - 0.65 * raya(z + 0.0525 - 0.10 * x * x / 0.02 * 0.02, 0.0018, 0.0012) * (x < 0.023) * fr)[:, None]
        b = b * (1 - 0.6 * np.exp(-(((x - 0.0085) / 0.0042) ** 2 + ((z + 0.0325) / 0.0028) ** 2)) * fr)[:, None]
        ex, ez = (x - 0.0310) / 0.0140, (z - 0.0085) / 0.0066; r = ex ** 2 + ez ** 2; o = paso(1.12, 0.92, r) * fr; b = mez(b, V(0.90, 0.89, 0.87), o); ir = np.hypot(x - 0.0310, z - 0.0090); b = mez(b, V(c["ojo"]), o * paso(0.0068, 0.0060, ir)); b = mez(b, V(0.03, 0.03, 0.03), o * paso(0.0034, 0.0027, ir))
        b = mez(b, V(0.98, 0.98, 0.98), o * paso(0.0017, 0.0010, np.hypot(q[:, 0] - np.sign(q[:, 0]) * 0.0310 - 0.0022, z - 0.0115))); b = mez(b, V(0.10, 0.07, 0.06), fr * raya(np.sqrt(np.maximum(r, 1e-6)) - 1.04, 0.24, 0.12) * paso(-0.1, 0.25, ez) * 0.9)
        cz = z - 0.0290 - 0.004 * (1 - ((x - 0.034) / 0.022) ** 2); b = mez(b, pel * 0.8, fr * raya(cz, 0.0062 if not c["mujer"] else 0.0040, 0.0022) * (x > 0.0115) * (x < 0.0520) * 0.88)
        an = c["anteojos"]
        if an:
            gx, gz = (x - 0.0325) / 0.0255, (z - 0.0060) / 0.0195; rr = (np.abs(gx) ** 3 + np.abs(gz) ** 3); den = paso(1.05, 0.95, rr) * fr; b = mez(b, V(0.05, 0.055, 0.07) + 0.16 * paso(-0.5, 1.0, ez * 0.3 + ex * 0.2)[:, None], den * (0.95 if an == 2 else 0.12))
            bo = np.clip(raya(rr ** (1 / 3) - 1.03, 0.15, 0.07) * fr + raya(z - 0.012, 0.0045, 0.0015) * ((x < 0.010) * fr + (x > 0.052) * (y > -0.015)), 0, 1); b = mez(b, V(0.04, 0.04, 0.045), bo)
        cap_ = c["pelo_corto"] * paso(0.0, 0.012, np.where(y > 0.02, z - 0.062 - 0.05 * (0.075 - np.minimum(x, 0.075)) * 0.2, z + 0.015 - (y + 0.02) * 0.65)) ; b = mez(b, pel * (0.85 + 0.3 * ruido(p, (90, 90, 40), 5, 2))[:, None], np.clip(cap_, 0, 1))
        return b
    return cuerpo(w, c0 + V(-0.10, -0.13, -0.20), c0 + V(0.10, 0.13, 0.14), 0.0048, tris, t, esc)


def cuello(K, c0, tris=160):
    """lo que se ve entre la campera y el casco cerrado: un cuello de abrigo"""
    K, c0 = V(K), V(c0); d = c0 - K; return cuerpo(cap(K - d * 0.10, K + d * 0.55, 0.062, 0.060), np.minimum(K, c0) - 0.08, np.maximum(K, c0) + 0.08, 0.012, tris, lambda p, n, c: pano(p, n, lista(p, c["guante"]), 19, 1.2, (12, 12, 40)))


def pelo(c0, mira=0.0, corte="corto", tris=900, casco=False):
    """corto, largo, cola, rulos; con casco solo lo que asoma por debajo"""
    c0 = V(c0); M = rot(mira, 0, 0); e = lambda x, y, z: V(x, y, z); g = dict(corto=0.007, largo=0.012, cola=0.007, rulos=0.018)[corte]
    f = elip(e(0, -0.014, 0.032), (0.078 + g, 0.097 + g, 0.094 + g))
    cara = bloque(e(0, 0.115, -0.045), (0.066, 0.085, 0.108), 0.045); f = saca(0.010, f, cara) if corte != "rulos" else saca(0.02, f, bloque(e(0, 0.125, -0.050), (0.066, 0.085, 0.108), 0.045))
    if corte in ("corto", "rulos"): f = saca(0.012, f, bloque(e(0, 0.02, -0.115), (0.2, 0.078, 0.10), 0.02), bloque(e(0, 0.0, -0.18), (0.2, 0.2, 0.10), 0.02))
    if corte == "largo": f = une(0.03, f, cap(e(0.052, -0.045, 0.0), e(0.066, -0.055, -0.155), 0.045, 0.030), cap(e(0, -0.085, 0.0), e(0, -0.105, -0.190), 0.050, 0.030), cap(e(0.030, -0.080, -0.02), e(0.045, -0.095, -0.185), 0.045, 0.028)); f = saca(0.012, f, bloque(e(0, 0.075, -0.14), (0.070, 0.090, 0.10), 0.03))
    if corte == "cola": f = saca(0.012, f, bloque(e(0, 0.03, -0.125), (0.2, 0.085, 0.10), 0.02)); f = une(0.012, f, cap(e(0, -0.100, 0.030), e(0, -0.128, 0.020), 0.020, 0.026), cap(e(0, -0.128, 0.020), e(0, -0.150, -0.080), 0.030, 0.026), cap(e(0, -0.150, -0.080), e(0, -0.140, -0.165), 0.026, 0.010))
    if casco: f = corta(f, plano(e(0, 0, -0.005 if corte == "largo" else 0.0), (0, 0, 1)))
    am, fr = (0.012, (48, 48, 48)) if corte == "rulos" else (0.0035, (46, 46, 9) if corte != "corto" else (60, 22, 60)); f = con(f, lambda p: am * ruido(p, fr, 77, 2)); w = lambda p: espejado(f)((p - c0) @ M)
    def t(p, n, c):
        q = (p - c0) @ M; b = lista(p, c["pelo"]); k = ruido(q, (150, 150, 14) if corte != "corto" else (150, 26, 90), 6, 3); s = np.exp(-((n[:, 2] - 0.72) / 0.22) ** 2); return b * (0.86 + 0.42 * k + 0.55 * s * (0.6 + 0.4 * k))[:, None]
    return cuerpo(w, c0 + V(-0.13, -0.19, -0.23), c0 + V(0.13, 0.12, 0.17), 0.0075, tris, t, 1.1)


# ------------------------------------------------------------------ los cascos
def _brillo(n): return np.exp(-((n[:, 2] - 0.78) / 0.14) ** 2) * 0.42


def integral(c0, mira=0.0, tris=1700):
    c0 = V(c0); M = rot(mira, 0, 0); e = lambda x, y, z: V(x, y, z)
    f = une(0.030, elip(e(0, -0.012, 0.022), (0.121, 0.148, 0.130)), elip(e(0, 0.036, -0.062), (0.101, 0.108, 0.072)), elip(e(0, -0.045, -0.055), (0.104, 0.098, 0.075))); f = une(0.012, f, elip(e(0, 0.134, -0.066), (0.044, 0.020, 0.028)), elip(e(0, -0.112, 0.100), (0.050, 0.036, 0.012)))
    vis = lambda p: np.maximum(np.abs(p[:, 2] - 0.012 - 0.10 * np.maximum(0, 0.04 - p[:, 1]) * 0) - 0.041 - 0.10 * np.clip(p[:, 1] - 0.05, 0, 0.1) * 0.12, 0.012 - p[:, 1])
    f0 = f; f = lambda p: f0(p) + 0.0028 * np.exp(-(vis(p) / 0.0035) ** 2) - 0.0015 * (vis(p) < 0); f = corta(f, plano(e(0, 0, -0.118), (0, 0.10, -1)))
    w = lambda p: espejado(f)((p - c0) @ M)
    def t(p, n, c):
        q = (p - c0) @ M; m = n @ M; v = vis(q); b = lista(p, c["casco"]); x, y, z = q[:, 0], q[:, 1], q[:, 2]; ax = np.abs(x); k = c["dibujo"]
        if k == 1: b = mez(b, V(c["casco2"]), raya(x, 0.052, 0.002) * (z > 0.0) + 0.0); b = mez(b, V(0.92, 0.92, 0.92), raya(ax - 0.031, 0.006, 0.0015) * (z > 0.0))
        if k == 2: h = z + 0.055 - 0.35 * (0.05 - y); b = mez(b, V(c["casco2"]), raya(h, 0.040, 0.002)); b = mez(b, V(0.92, 0.92, 0.92), raya(h - 0.028, 0.007, 0.0015))
        if k == 3: b = mez(b, V(c["casco2"]), paso(0.0, 0.004, -(z - 0.030) + 0.55 * (y + 0.02)) * (y < 0.05) + paso(0, 0.004, -z - 0.045) * (y >= 0.05))
        r = b * (0.80 + 0.26 * paso(-0.3, 1, n[:, 2]))[:, None]; r = r * (1 - _brillo(n)[:, None]) + _brillo(n)[:, None]
        ne = cielo(n) * 0.62; vz = V(0.045, 0.055, 0.075) + (ne * 0.62)[:, None] * V(0.75, 0.88, 1.0); r = mez(r, vz, paso(0.0, -0.002, v)); r = mez(r, V(0.035, 0.035, 0.04), raya(v - 0.001, 0.006, 0.002))
        r = mez(r, V(0.05, 0.05, 0.055), np.clip(paso(-0.108, -0.111, z + 0.1 * y * 0) + (y > 0.12) * raya(z + 0.072, 0.022, 0.003) * (ax < 0.030) * (0.55 + 0.45 * ((x / 0.008) % 1 > 0.35)) + raya(np.hypot(y - 0.012, z - 0.012) - 0.011, 0.004, 0.0015) * (ax > 0.09), 0, 1)); return r
    return cuerpo(w, c0 + V(-0.15, -0.19, -0.14), c0 + V(0.15, 0.20, 0.17), 0.0066, tris, t, 1.5)


def jet(c0, mira=0.0, tris=1300, visera=True):
    """abierto, con la cara a la vista"""
    c0 = V(c0); M = rot(mira, 0, 0); e = lambda x, y, z: V(x, y, z)
    f = une(0.03, elip(e(0, -0.014, 0.024), (0.120, 0.146, 0.128)), elip(e(0, -0.045, -0.050), (0.106, 0.100, 0.072))); hue = elip(e(0, -0.012, 0.004), (0.096, 0.122, 0.112))
    abre = une(0.02, bloque(e(0, 0.125, -0.050), (0.086, 0.105, 0.092), 0.045), bloque(e(0, 0.05, -0.150), (0.075, 0.09, 0.09), 0.03)); f = saca(0.008, f, hue, abre); f = corta(f, plano(e(0, 0, -0.105), (0, 0, -1)))
    if visera: f = une(0.006, f, corta(saca(0.004, elip(e(0, 0.085, 0.062), (0.105, 0.125, 0.030)), elip(e(0, 0.080, 0.056), (0.110, 0.130, 0.027))), plano(e(0, 0.085, 0), (0, -1, 0))))
    w = lambda p: espejado(f)((p - c0) @ M)
    def t(p, n, c):
        q = (p - c0) @ M; m = n @ M; b = lista(p, c["casco"]); x, y, z = q[:, 0], q[:, 1], q[:, 2]; k = c["dibujo"]
        if k == 1: b = mez(b, V(c["casco2"]), raya(np.abs(x) - 0.030, 0.016, 0.002) * (z > 0))
        if k >= 2: b = mez(b, V(c["casco2"]), raya(z - 0.010 + 0.25 * y, 0.028, 0.002) * (y < 0.05))
        r = b * (0.80 + 0.26 * paso(-0.3, 1, n[:, 2]))[:, None]; r = r * (1 - _brillo(n)[:, None]) + _brillo(n)[:, None]; dentro = (m * unit(q - V(0, -0.012, 0.010))).sum(1) < 0.1; r = np.where(dentro[:, None], gris(0.09), r)
        return mez(r, V(0.06, 0.06, 0.065), np.clip(paso(-0.097, -0.100, z) + (y > 0.09) * (z > 0.02) * paso(0.02, 0.0, np.abs(z - 0.058)) * 1.0, 0, 1))
    return cuerpo(w, c0 + V(-0.15, -0.19, -0.14), c0 + V(0.15, 0.22, 0.17), 0.0066, tris, t, 1.4)


def ciclista(c0, mira=0.0, tris=1200, urbano=False):
    """de bici, con sus aberturas; urbano: redondo y liso, de monopatin"""
    c0 = V(c0); M = rot(mira, 0, 0); e = lambda x, y, z: V(x, y, z); lim = por(0.945, 0.86, 0.60)       # (lo de adentro de las aberturas, oscuro)
    f = elip(e(0, -0.016, 0.052), (0.104, 0.140, 0.092)) if not urbano else une(0.02, elip(e(0, -0.014, 0.048), (0.106, 0.128, 0.094)), elip(e(0, -0.075, 0.000), (0.085, 0.062, 0.055)))
    bajo = lambda p: 0.044 - 0.018 * paso(0.0, 0.09, p[:, 1]) * -1 - p[:, 2] - 0.045 * paso(0.02, -0.09, p[:, 1]); f = corta(saca(0.004, f, elip(e(0, -0.014, 0.032), (0.084, 0.104, 0.088))), bajo)
    if not urbano:
        ran = [cap(e(x, 0.080, 0.128 - 1.6 * x * x * 4), e(x * 1.12, -0.090, 0.135 - 1.5 * x * x * 4), 0.0115, 0.0100) for x in (0.0, 0.034, 0.066)]; f = saca(0.005, f, *ran); f = une(0.006, f, corta(elip(e(0, 0.100, 0.052), (0.070, 0.062, 0.010)), plano(e(0, 0.10, 0), (0, -1, 0))))
    else: f = une(0.005, f, corta(elip(e(0, 0.090, 0.046), (0.072, 0.066, 0.009)), plano(e(0, 0.085, 0), (0, -1, 0))))
    w = lambda p: espejado(f)((p - c0) @ M)
    def t(p, n, c):
        q = (p - c0) @ M; b = lista(p, c["casco"]); x, y, z = np.abs(q[:, 0]), q[:, 1], q[:, 2]; m = n @ M; af = (m * unit(q - V(0, -0.014, 0.032))).sum(1)
        b = mez(b, V(c["casco2"]), raya(x - 0.050 - 0.02 * y, 0.013, 0.002) * (c["dibujo"] in (1, 3)) + (c["dibujo"] == 2) * paso(-0.01, -0.014, y + 0.4 * (z - 0.08)))
        r = b * (0.80 + 0.26 * paso(-0.3, 1, n[:, 2]))[:, None]; br = _brillo(n) * (0.8 if not urbano else 0.35); r = r * (1 - br[:, None]) + br[:, None]; dentro = np.linalg.norm((q - V(0, -0.016, 0.052)) / V(0.104, 0.140, 0.092), axis=1) < lim
        if urbano: dentro = af < 0.0
        r = np.where(dentro[:, None], gris(0.075), r); return mez(r, V(0.06, 0.06, 0.065), (y > 0.110) * (z < 0.066) * 1.0)
    return cuerpo(w, c0 + V(-0.13, -0.18, -0.08), c0 + V(0.13, 0.19, 0.17), 0.0062, tris, t, 1.3)


def correas(c0, mira=0.0):
    c0 = V(c0); M = rot(mira, 0, 0); q = lambda *l: [c0 + M @ V(a) for a in l]
    return tubo(q((0.080, 0.020, 0.040), (0.079, 0.012, -0.020), (0.062, 0.030, -0.075), (0.022, 0.046, -0.105)), 0.0035, plastico(0.06), 5, 3, fino=True)


# ------------------------------------------------------------------ lo que llevan
def mochila(c0, h, incl, que="mochila", termica=False, tris=900):
    """una mochila comun (redonda) o una caja termica de reparto"""
    c0, h = V(c0), V(h); M = rot(incl, 0, 0)
    f = bloque((0, 0, 0), h, 0.014 if termica else 0.055)
    if not termica: f = une(0.02, f, bloque((0, -h[1] * 0.75, -h[2] * 0.35), (h[0] * 0.72, h[1] * 0.55, h[2] * 0.45), 0.035)); f = con(f, lambda p: 0.004 * ruido(p, 12, 88, 2))
    w = lambda p: f((p - c0) @ M)
    def t(p, n, c):
        q = (p - c0) @ M; m = n @ M; b = lista(p, c[que]); x, y, z = q.T
        if termica:
            co = np.maximum(raya(np.abs(x) - h[0] + 0.004, 0.014, 0.002) * (np.abs(m[:, 0]) < 0.8), raya(np.abs(z) - h[2] + 0.004, 0.014, 0.002) * (np.abs(m[:, 2]) < 0.8)); b = b * (1 - 0.45 * co)[:, None]
            b = mez(b, V(0.86, 0.87, 0.84), raya(z + h[2] * 0.52, 0.035, 0.002) * (np.abs(m[:, 2]) < 0.5)); b = mez(b, V(0.06, 0.06, 0.065), raya(z - h[2] * 0.72, 0.007, 0.0015) * (np.abs(m[:, 2]) < 0.5))
            lg = V(c["logo"]); im = letras("ENVIOS", 110); b = mez(b, lg, estampa(im, x, z - 0.01, h[0] * 1.55, h[2] * 0.40) * (m[:, 1] < -0.6)); b = mez(b, lg, estampa(im, np.where(x > 0, y, -y), z - 0.01, h[1] * 1.60, h[2] * 0.32) * (np.abs(m[:, 0]) > 0.6))
            return pano(p, n, b, 71, 0.55, (7, 7, 7), 0.05)
        b = b * (1 - 0.5 * raya(np.abs(y + h[1] * 0.10), 0.006, 0.002) - 0.45 * raya(z - h[2] * 0.05, 0.005, 0.002) * (m[:, 1] < -0.3))[:, None]; b = mez(b, V(0.80, 0.80, 0.76), raya(z + h[2] * 0.30, 0.012, 0.002) * (m[:, 1] < -0.3) * (np.abs(x) < h[0] * 0.5)); return pano(p, n, b, 72, 0.9, (11, 11, 11), 0.09)
    return cuerpo(w, c0 - np.linalg.norm(h) - 0.03, c0 + np.linalg.norm(h) + 0.03, 0.013, tris, t, 0.8)


def tiradores(pts, r=0.011): return tubo(pts, r, plastico(0.075), 6, 4, arriba=(1, 0, 0))
