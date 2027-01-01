"""Las imagenes de los pedidos del celular (assets/ui/trabajos): dibujos propios, hechos con formas simples trazadas por rayos.
    python trabajos.py <carpeta de salida> [nombre ...] [--chico]"""
import math, os, sys
import numpy as np, numba as nb
from PIL import Image
nb.set_num_threads(3)
J = dict(cache=False, fastmath=True, inline="never")

@nb.njit(**J)
def L(x, y, z): return math.sqrt(x * x + y * y + z * z)
@nb.njit(**J)
def caja(x, y, z, a, b, c, r):
    x, y, z = abs(x) - a + r, abs(y) - b + r, abs(z) - c + r
    return L(max(x, 0), max(y, 0), max(z, 0)) + min(max(x, y, z), 0) - r
@nb.njit(**J)
def cil(x, y, z, R, h, r):
    a, b = math.hypot(x, y) - R + r, abs(z) - h + r
    return math.hypot(max(a, 0), max(b, 0)) + min(max(a, b), 0) - r
@nb.njit(**J)
def cono(x, y, z, r0, r1, h, r):  # de z=0 (r0) a z=h (r1)
    k = min(max(z / h, 0.), 1.); R = r0 + (r1 - r0) * k; a = (math.hypot(x, y) - R + r) * h / math.hypot(h, r1 - r0); b = abs(z - h / 2) - h / 2 + r
    return math.hypot(max(a, 0), max(b, 0)) + min(max(a, b), 0) - r
@nb.njit(**J)
def caps(x, y, z, ax, ay, az, bx, by, bz, r):
    dx, dy, dz = bx - ax, by - ay, bz - az; t = min(max(((x - ax) * dx + (y - ay) * dy + (z - az) * dz) / (dx * dx + dy * dy + dz * dz), 0), 1)
    return L(x - ax - dx * t, y - ay - dy * t, z - az - dz * t) - r
@nb.njit(**J)
def elip(x, y, z, a, b, c):
    k = L(x / a, y / b, z / c); q = L(x / a / a, y / b / b, z / c / c)
    return k * (k - 1) / max(q, 1e-6)
@nb.njit(**J)
def toro(x, y, z, R, r): return math.hypot(math.hypot(x, y) - R, z) - r
@nb.njit(**J)
def gira(x, y, a): c, s = math.cos(a), math.sin(a); return x * c + y * s, y * c - x * s
@nb.njit(**J)
def rnd(i, k): v = math.sin(i * 127.1 + k * 311.7) * 43758.5453; return v - math.floor(v)

# cada escena: distancia y material (indice de COL)
@nb.njit(**J)
def escena(q, x, y, z):
    d, m = z, 0.0
    def_ = 1e9
    if q == 0:  # hamburguesa, papas y vaso
        X, Y = x + .35, y; r = math.hypot(X, Y); a = math.atan2(Y, X)
        e = elip(X, Y, z - .78, 1.02, 1.02, .62); e = max(e, .80 - z) - .03
        if e < d: d, m = e, 1
        for i in range(34):
            t = i * 2.39996; s = .16 + .68 * math.sqrt((i + .5) / 34); h = .78 + .62 * math.sqrt(max(0, 1 - (s / 1.02) ** 2)); u, v = gira(X - s * math.cos(t), Y - s * math.sin(t), t * 1.7)
            e = elip(u, v, z - h - .02, .055, .032, .025)
            if e < d: d, m = e, 2
        e = (cil(X, Y, z - .70 - .035 * math.sin(a * 11), 1.07 + .05 * math.sin(a * 7), .035, .03)) * .7
        if e < d: d, m = e, 3
        e = cil(X, Y, z - .62, .98, .05, .04)
        if e < d: d, m = e, 4
        u, v = gira(X, Y, .5); e = caja(u, v, z - .545 + .05 * max(0, r - .85), .86, .86, .022, .02) * .8
        if e < d: d, m = e, 5
        e = cil(X, Y, z - .42, 1.0 + .012 * math.sin(a * 23), .115, .08) * .85
        if e < d: d, m = e, 6
        e = cil(X, Y, z - .17, 1.0, .15, .11)
        if e < d: d, m = e, 1
        u, v = gira(x - 1.25, y - .5, .35); e = cono(u, v, z, .36, .52, 1.05, .03); e = max(e, z - .82 - .5 * v * v * 1.4)
        if e < d: d, m = e, 7
        for i in range(22):
            px, py = (rnd(i, 1) - .5) * .56, (rnd(i, 2) - .5) * .42 + .04; h = 1.05 + .5 * rnd(i, 3); w, t = u - px - (z - .6) * (rnd(i, 4) - .5) * .35, v - py - (z - .6) * (rnd(i, 5) - .5) * .35
            e = caja(w, t, z - h * .5 - .2, .045, .045, h * .5, .012) * .9
            if e < d: d, m = e, 8
        u, v = x - 2.35, y + .15; e = cono(u, v, z, .34, .47, 1.35, .03)
        if e < d: d, m = e, 9
        e = cil(u, v, z - 1.4, .50, .05, .03)
        if e < d: d, m = e, 10
        e = caps(u, v, z, .1, 0, 1.4, .22, .05, 2.15, .035)
        if e < d: d, m = e, 7
    elif q == 1:  # helado
        X, Y = x + .1, y; e = cono(X, Y, z, .62, .86, .9, .04); e = max(e, -cono(X, Y, z - .1, .58, .80, 1.0, .02))
        if e < d: d, m = e, 11 if .30 < z < .62 else 10
        for i, (bx, by, bz, c) in enumerate(((-.38, .18, .98, 12), (.38, .2, .98, 13), (.0, -.32, 1.0, 14), (.02, .1, 1.52, 15))):
            a = math.atan2(Y - by, X - bx); n = .02 * math.sin(X * 23 + i) * math.sin(Y * 19) * math.sin(z * 21)
            e = L(X - bx, Y - by, z - bz) - .47 + n; e = min(e, toro(X - bx, Y - by, z - bz + .22, .42 + .03 * math.sin(a * 9 + i), .08)) * .85
            if e < d: d, m = e, c
        u, w = gira(X - .55, z - 1.55, .42); e = cil(u, Y - .25, w, .09, .62, .02) * .95
        if e < d: d, m = e, 16
        u, w = gira(X + .52, z - 1.45, -.5); e = max(caja(u, Y - .1, w, .30, .03, .42, .02), 0 - 9) + .006 * math.sin(u * 60) * math.sin(w * 60)
        if e * .8 < d: d, m = e * .8, 17
        e = L(X - .02, Y - .1, z - 2.05) - .12
        if e < d: d, m = e, 18
        e = caps(X, Y, z, .02, .1, 2.14, .16, .1, 2.42, .014)
        if e < d: d, m = e, 3
    elif q == 2:  # cena para varios: fuentes y cajas
        for i, (bx, by) in enumerate(((-1.35, .15), (.15, -.45))):
            X, Y = x - bx, y - by; e = cono(X, Y, z, .55, .86, .52, .05); e = max(e, -cono(X, Y, z - .1, .52, .83, .6, .02))
            if e < d: d, m = e, 19
            e = cil(X, Y, z - .34, .74, .06, .05)
            if e < d: d, m = e, 20 if i else 3
            for k in range(26):
                t = k * 2.39996; s = .62 * math.sqrt((k + .5) / 26); R = .13 + .05 * rnd(k, 7 + i)
                e = elip(X - s * math.cos(t), Y - s * math.sin(t), z - .44 - .12 * (1 - s), R, R * .9, R * .75)
                if e < d: d, m = e, (21 + (k * 7) % 4) if i == 0 else (24 + (k * 5) % 3)
        for i in range(3):
            u, v = gira(x - 1.55, y - .35, .25 + .12 * (i - 1)); h = .27 + i * .50; e = caja(u, v, z - h, .68 - .02 * i, .58, .235, .04)
            if e < d: d, m = e, 11
            e = caja(u, v, z - h - .2, .70 - .02 * i, .60, .03, .02)
            if e < d: d, m = e, 27
        for s in (0., .13):
            e = caps(x, y, z, -.75 + s, -1.25, .045, 1.35 + s * .4, -1.45 - s, .045, .035)
            if e < d: d, m = e, 28
    elif q == 3:  # cafe y facturas
        X, Y = x + 1.15, y - .15; e = cono(X, Y, z, .42, .60, 1.55, .03)
        if e < d: d, m = e, 10
        e = cono(X, Y, z - .42, .478, .572, .70, .02) - .018
        if e < d: d, m = e, 11
        e = min(cil(X, Y, z - 1.57, .64, .055, .03), cil(X, Y, z - 1.66, .53, .06, .03))
        if e < d: d, m = e, 29
        e = cil(x - .85, y, z - .05, 1.35, .05, .04); e = max(e, -cil(x - .85, y, z - .14, 1.2, .08, .05))
        if e < d: d, m = e, 10
        for i, (bx, by, g, h) in enumerate(((.35, -.25, .3, .28), (1.35, -.2, -.5, .28), (.85, .55, 1.9, .28), (.88, .0, .95, .62))):
            u, v = gira(x - bx, y - by, g); R = .44; a = math.atan2(u, v + .30); r = math.hypot(u, v + .30); t = min(abs(a) / 1.35, 1); w = .22 * (1 - .78 * t * t) + .012 * math.sin(a * 17)
            w += .018 * abs(math.sin(a * 6.5)); e = math.hypot(math.hypot(r - R, z - h) - w, max(abs(a) - 1.35, 0) * R) if abs(a) > 1.35 else math.hypot(r - R, (z - h) * 1.1) - w
            if e * .75 < d: d, m = e * .75, 1 if math.sin(a * 13) > -.82 else 2
    elif q == 4:  # pizza en su caja
        e = caja(x, y, z - .06, 1.75, 1.55, .06, .02); e = min(e, max(caja(x, y, z - .16, 1.75, 1.55, .16, .02), -caja(x, y, z - .3, 1.70, 1.50, .25, .01)))
        if e < d: d, m = e, 11
        c, s = math.cos(.10), math.sin(.10); w, t = (y - 1.55) * s + (z - .3) * c, (y - 1.55) * c - (z - .3) * s
        e = caja(x, t * 1.0, w - 1.3, 1.75, .025, 1.3, .02)
        if e < d: d, m = e, 11
        for k in range(2):
            X, Y = (x, y) if k == 0 else (x - .27, y + .20); r, a = math.hypot(X, Y), math.atan2(Y, X); dentro = -.98 < a < -.22; bor = min(abs(a + .98), abs(a + .22)) * r
            f = (bor if (dentro == (k == 0)) else -bor); f = f + .018
            if k == 1 and not dentro: f = max(f, .02)
            n = .012 * math.sin(X * 17) * math.sin(Y * 15)
            for (e, mm) in ((cil(X, Y, z - .17, 1.36, .05, .03), 1), (toro(X, Y, z - .23, 1.27, .115 + .015 * math.sin(a * 9)) , 1), (cil(X, Y, z - .235 + n, 1.22, .03, .02), 30 if math.sin(X * 9 + 2 * math.sin(Y * 7)) * math.sin(Y * 8 + X * 3) > -.45 else 31)):
                e = max(e, f) * .8
                if e < d: d, m = e, mm
            for i in range(13):
                t = i * 2.39996 + .3; s = 1.0 * math.sqrt((i + .6) / 13); e = max(cil(X - s * math.cos(t), Y - s * math.sin(t), z - .28, .165, .02, .015), f)
                if e < d: d, m = e, 32
            for i in range(7):
                t = i * 2.1 + 1.1; s = .35 + .7 * rnd(i, 9); u, v = gira(X - s * math.cos(t), Y - s * math.sin(t), t * 2); e = max(elip(u, v, z - .31 - .06 * u * u * 9, .15, .085, .02), f) * .7
                if e < d: d, m = e, 3
    elif q == 5:  # documentos
        for i in range(5):
            u, v = gira(x + .35, y - .25, .22 + .05 * math.sin(i * 2.3)); e = caja(u, v, z - .03 - .028 * i, .95, 1.28, .012, .004)
            if e < d: d, m = e, 33 if i == 4 else 10
        u, v = gira(x - .35, y + .15, -.18); e = caja(u, v, z - .24, 1.45, 1.02, .055, .03)
        if e < d: d, m = e, 11
        f = -.05 - .42 * (1 - abs(u) / 1.45); e = max(caja(u, v - .5, z - .305, 1.44, .58, .016, .01), f - v + .0) if True else 0
        if e < d: d, m = e, 27
        for by in (.10, -.32):
            e = cil(u, v - by + .08, z - .335, .10, .02, .01)
            if e < d: d, m = e, 34
        e = caps(u, v, z, 0, .02, .35, 0, -.40, .35, .012)
        if e < d: d, m = e, 34
        u, v = gira(x - 1.75, y + 1.0, .95); e = caps(u, v, z, -.75, 0, .08, .62, 0, .08, .075)
        if e < d: d, m = e, 35
        e = caps(u, v, z, .62, 0, .08, .82, 0, .055, .03)
        if e < d: d, m = e, 36
    elif q == 6:  # caja
        u, v = gira(x, y, .5); e = caja(u, v, z - .8, 1.05, .82, .8, .03); e = max(e, .008 - abs(v)) if z > 1.55 else e
        if e < d: d, m = e, 11
        e = caja(u, v, z - .8, 1.056, .16, .806, .03)
        if e < d and (z > 1.25): d, m = e, 28
        e = caja(u - .42, v + .82, z - .95, .42, .012, .30, .005)
        if e < d: d, m = e, 37
        u, v = gira(x - 1.55, y + .75, -.2); e = caja(u, v, z - .33, .5, .42, .33, .03)
        if e < d: d, m = e, 27
        e = caja(u, v, z - .33, .505, .09, .336, .03)
        if e < d: d, m = e, 28
    elif q == 7:  # flores
        w, X, Y = z, x, y; r = math.hypot(X, Y); a = math.atan2(Y, X); R = .16 + .42 * max(0, w)
        e = abs(r - R - .03 * math.sin(a * 9) * min(1, max(0, w))) - .018; e = max(e, w - 1.62 - .08 * math.sin(a * 5), .05 - w) * .7; Z = z
        if e < d: d, m = e, 38
        e = toro(X, Y, w - .42, .35, .05)
        if e < d: d, m = e, 18
        for i in range(19):
            t = i * 2.39996; s = .74 * math.sqrt((i + .4) / 19); h = 1.95 - .55 * s * s; px, py = s * math.cos(t), s * math.sin(t); u, v, k = X - px, Y - py, w - h; R = L(u, v, k); 
            if R > .45: e = R - .32
            else:
                b = math.atan2(v, u); f = math.hypot(u, v); e = R - .215 + .035 * math.sin(b * 5 + f * 26 + i) * min(1, f * 9) - .02 * math.sin(k * 28); e *= .55
            if e < d: d, m = e, (18, 39, 15, 40)[i % 4]
        for i in range(14):
            t = i * 2.39996 + 1; px, py = .72 * math.cos(t), .72 * math.sin(t); e = elip(X - px, Y - py, w - 1.5 - .1 * (i % 3), .17, .17, .30) * .8
            if e < d: d, m = e, 3
    elif q == 8:  # remedios
        X, Y = x + .75, y - .1; e = cil(X, Y, z - .72, .56, .72, .09)
        if e < d: d, m = e, 41 if .3 < z < 1.02 else 10
        e = cil(X, Y, z - 1.62, .50 + .012 * math.sin(math.atan2(Y, X) * 36), .20, .04) * .9
        if e < d: d, m = e, 42
        u, v = gira(x - .75, y - .45, -.3); e = caja(u, v, z - .75, .62, .26, .75, .02)
        if e < d:
            d, m = e, 10
            if v < 0 and ((abs(u) < .10 and abs(z - .95) < .30) or (abs(u) < .30 and abs(z - .95) < .10)): m = 42
            if z < .32: m = 42
        u, v = gira(x - .85, y + .85, .25); e = caja(u, v, z - .05, .82, .42, .02, .015)
        if e < d: d, m = e, 36
        for i in range(10):
            px, py = -.62 + .31 * (i % 5), -.18 + .36 * (i // 5); e = elip(u - px, v - py, z - .07, .12, .12, .09)
            if e < d: d, m = e, (18 if i % 2 else 10)
        for i, (px, py, g) in enumerate(((-.35, -1.05, .4), (-.75, -.85, 1.5))):
            u, v = gira(x - px, y - py, g); e = caps(u, v, z, -.13, 0, .09, .13, 0, .09, .09)
            if e < d: d, m = e, 18 if u > 0 else 10
    elif q == 9:  # torta
        e = min(cil(x, y, z - .30, 1.55, .035, .03), cono(x, y, z, .62, .22, .3, .02))
        if e < d: d, m = e, 10
        r, a = math.hypot(x, y), math.atan2(y, x); e = cil(x, y, z - .74, 1.22, .40, .07)
        if e < d: d, m = e, 43
        g = 1.14 - .20 - .13 * math.sin(a * 13) - .05 * math.sin(a * 7); e = max(cil(x, y, z - .76, 1.255, .42, .08), g - z) * .75
        if e < d: d, m = e, 44
        e = cil(x, y, z - 1.46, .74, .32, .07)
        if e < d: d, m = e, 43
        g = 1.60 - .10 * math.sin(a * 9 + 1); e = max(cil(x, y, z - 1.48, .77, .34, .08), g - z) * .75
        if e < d: d, m = e, 44
        for i in range(16):
            t = i * math.tau / 16 if False else i * 6.2831853 / 16; e = L(x - 1.03 * math.cos(t), y - 1.03 * math.sin(t), z - 1.25) - .105
            if e < d: d, m = e, 18 if i % 2 else 10
            e = L(x - 1.24 * math.cos(t), y - 1.24 * math.sin(t), z - .40) - .075
            if e < d: d, m = e, 10
        for i in range(6):
            t = i * 6.2831853 / 6 + .3; px, py = .42 * math.cos(t), .42 * math.sin(t); e = cil(x - px, y - py, z - 2.06, .035, .26, .01)
            if e < d: d, m = e, (18, 45, 42)[i % 3]
            e = elip(x - px, y - py, z - 2.42, .045, .045, .10)
            if e < d: d, m = e, 46
    elif q == 10:  # compra
        u, v = gira(x, y, .35); k = .02 * math.sin(z * 9 + u * 3) ; e = caja(u, v, z - .85, .82 + k, .52 + k * .6, .85, .03) ; e = max(e, -caja(u, v, z - 1.2, .79, .49, .8, .02)) * .85; e = max(e, z - 1.62 - .03 * math.sin(u * 22) - .03 * math.sin(v * 22))
        if e < d: d, m = e, 11
        for i, (ax, ay, bx, by, h) in enumerate(((-.42, .12, -.68, .2, 2.55), (-.2, .25, -.28, .38, 2.7))):
            e = caps(u, v, z, ax, ay, 1.0, bx, by, h, .15) - .012 * math.sin(z * 14 + i)
            if e * .85 < d: d, m = e * .85, 1 if math.sin(z * 14 + u * 9 + i) > -.75 else 2
        X, Y = u - .42, v - .12; e = caja(X, Y, z - 1.45, .24, .24, .52, .02)
        if e < d: d, m = e, 10 if z > 1.75 else 35
        w = max(0, z - 1.97); e = max(caja(X, Y, z - 2.08, .24, max(.02, .24 - w * .95), .12, .01), -9.) * .7
        if e < d: d, m = e, 10
        for i in range(12):
            t = i * 2.39996; s = .22 * math.sqrt((i + .5) / 12); e = elip(u - .02 - s * math.cos(t) - .3 * (z - 1.6) * math.cos(t) * .5, v + .22 - s * math.sin(t), z - 1.82 - .12 * rnd(i, 3), .10, .10, .30) * .8
            if e < d: d, m = e, 3 if i % 3 else 47
        for i, (px, py, R, c) in enumerate(((1.35, -.55, .30, 18), (1.75, .05, .29, 47), (1.02, -1.05, .27, 48))):
            X, Y = x - px, y - py; r = math.hypot(X, Y); e = L(X, Y, (z - R * .93) * 1.06) - R + .05 * math.exp(-r * r * 90) * (1 if z > R else 0); e *= .8
            if e < d: d, m = e, c
            e = caps(X, Y, z, 0, 0, R * 1.75, .05, .02, R * 2.25, .018)
            if e < d: d, m = e, 44
    return d, m

COL = np.array([[.90, .89, .87, .05], [.80, .47, .17, .25], [.93, .80, .56, .1], [.22, .50, .12, .2], [.80, .12, .08, .5], [1.0, .68, .10, .35], [.24, .11, .06, .25], [.82, .10, .08, .35], [.97, .76, .28, .15], [.86, .13, .10, .45],
    [.93, .92, .90, .3], [.71, .51, .32, .06], [.95, .87, .66, .15], [.36, .19, .11, .2], [.93, .52, .60, .2], [.96, .93, .86, .15], [.80, .56, .28, .15], [.84, .58, .27, .1], [.82, .06, .10, .6], [.16, .17, .19, .4],
    [.62, .40, .16, .3], [.86, .18, .10, .5], [.96, .74, .22, .3], [.30, .58, .16, .3], [.90, .52, .16, .3], [.93, .80, .55, .2], [.62, .30, .12, .3], [.61, .42, .25, .06], [.80, .66, .42, .25], [.17, .14, .13, .4],
    [.98, .80, .38, .35], [.83, .28, .10, .45], [.70, .10, .07, .4], [.93, .93, .92, .1], [.55, .22, .14, .3], [.10, .28, .62, .6], [.74, .76, .80, .8], [.95, .95, .94, .1], [.86, .74, .55, .08], [.96, .55, .20, .2],
    [.88, .36, .62, .2], [.96, .96, .95, .3], [.10, .56, .34, .4], [.98, .90, .86, .15], [.27, .13, .07, .6], [.98, .78, .20, .4], [1., .72, .25, .0], [.40, .66, .16, .5], [.96, .55, .10, .4]])

@nb.njit(**J)
def dib(q, x, y, z, m, col):  # lo impreso
    a, b, c = col[0], col[1], col[2]
    if m == 33:  # renglones
        u, v = gira(x + .35, y - .25, .22 + .05 * math.sin(4 * 2.3))
        if abs(u) < .75 and abs(v) < 1.05 and (v * 9 + 50) % 1 < .42 and not (u > .3 and int(v * 9 + 50) % 4 == 0): a, b, c = .45, .47, .52
    if m == 37:
        u, v = gira(x, y, .5); u -= .42; w = z - .95
        if (abs(u) < .33 and abs(w + .13) < .08 and math.sin(u * 95) + math.sin(u * 41) > 0) or (abs(u + .08) < .24 and (abs(w - .18) < .022 or abs(w - .08) < .022)): a = b = c = .1
    if m == 9 and abs(z - .75) < .16: a, b, c = .96, .94, .9
    if m == 41:
        t = math.atan2(y - .1, x + .75)
        if .42 < z < .90:
            if .74 < z < .84: a, b, c = .10, .50, .32
            elif (z * 14) % 1 < .4 and -2.3 < t < -.9: a, b, c = .5, .52, .55
    if m == 11 and q == 3 and abs(z - .77) < .035: a, b, c = .36, .22, .12
    return a, b, c

@nb.njit(**J)
def marcha(q, ox, oy, oz, dx, dy, dz, lejos):
    t = .5
    for i in range(170):
        d, m = escena(q, ox + dx * t, oy + dy * t, oz + dz * t)
        if d < .0012 * max(1, t * .25): return t, m
        t += d * .92
        if t > lejos: break
    return -1., 0.
@nb.njit(**J)
def sombra(q, x, y, z, a, b, c, k):
    r, t = 1., .03
    for i in range(48):
        d, m = escena(q, x + a * t, y + b * t, z + c * t); r = min(r, .5 + .5 * k * d / t)
        if r <= 0 or t > 7: break
        t += min(max(d * .8, .02), .4)
    r = max(r, 0); return r * r * (3 - 2 * r)

@nb.njit(parallel=True, fastmath=True)
def pinta(q, W, H, ss, ojo, f, r, u, lz, fov, COL):
    out = np.zeros((H, W, 3)); k = .5 * H / math.tan(fov * .5)
    for j in nb.prange(H):
        for i in range(W):
            s0 = s1 = s2 = 0.
            for n in range(ss * ss):
                a, b = (i + (n % ss + .5) / ss - W / 2) / k, (H / 2 - j - (n // ss + .5) / ss) / k; dx, dy, dz = f[0] + r[0] * a + u[0] * b, f[1] + r[1] * a + u[1] * b, f[2] + r[2] * a + u[2] * b; l = L(dx, dy, dz); dx, dy, dz = dx / l, dy / l, dz / l
                t, m = marcha(q, ojo[0], ojo[1], ojo[2], dx, dy, dz, 26.); fo = .93 - .16 * (j / H)
                if t < 0: c0, c1, c2 = fo, fo * .985, fo * .965
                else:
                    x, y, z = ojo[0] + dx * t, ojo[1] + dy * t, ojo[2] + dz * t; e = .0015; g0 = g1 = g2 = 0.
                    for (p0, p1, p2) in ((1, -1, -1), (-1, -1, 1), (-1, 1, -1), (1, 1, 1)): h = escena(q, x + p0 * e, y + p1 * e, z + p2 * e)[0]; g0 += p0 * h; g1 += p1 * h; g2 += p2 * h
                    l = L(g0, g1, g2) + 1e-12; nx, ny, nz = g0 / l, g1 / l, g2 / l; col = COL[int(m)]; A, B, C = dib(q, x, y, z, m, col); A, B, C = A ** 1.9, B ** 1.9, C ** 1.9
                    ao = 1.
                    for (h, w) in ((.05, .35), (.13, .30), (.30, .25), (.6, .18)): ao -= w * max(0, h - escena(q, x + nx * h, y + ny * h, z + nz * h)[0]) / h
                    ao = max(ao, .08); nl = nx * lz[0] + ny * lz[1] + nz * lz[2]; so = sombra(q, x + nx * .006, y + ny * .006, z + nz * .006, lz[0], lz[1], lz[2], 7.) if nl > 0 else 0.
                    di = max(nl, 0) * so; ci = (.5 + .5 * nz) * ao; re = max(0., .55 * nx - .3 * ny + .1) * ao; hx, hy, hz = lz[0] - dx, lz[1] - dy, lz[2] - dz; l = L(hx, hy, hz); nh = max(0, (nx * hx + ny * hy + nz * hz) / l); br = col[3]
                    nv = max(0, -(nx * dx + ny * dy + nz * dz)); fr = (1 - nv) ** 4; rz = dz - 2 * (nx * dx + ny * dy + nz * dz) * nz; env = min(max(rz * 1.6 + .25, 0), 1); sp = br * (nh ** (12 + 180 * br) * so * (.35 + 1.1 * br) + (.05 + .55 * fr) * env * ao)
                    c0, c1, c2 = A * (1.75 * di + .62 * ci + .25 * re) + sp, B * (1.66 * di + .64 * ci + .24 * re) + sp, C * (1.50 * di + .70 * ci + .24 * re) + sp
                    if m == 46: c0, c1, c2 = 1.9, 1.25, .45
                    c0, c1, c2 = min(c0, 4.), min(c1, 4.), min(c2, 4.); c0, c1, c2 = (1 - math.exp(-1.55 * c0)) ** .52, (1 - math.exp(-1.55 * c1)) ** .52, (1 - math.exp(-1.55 * c2)) ** .52
                    if m == 0: w = 1 - math.exp(-(max(0., t - 5.5) / 6) ** 1.5); c0, c1, c2 = c0 * (1 - w) + fo * w, c1 * (1 - w) + fo * .985 * w, c2 * (1 - w) + fo * .965 * w
                s0 += c0; s1 += c1; s2 += c2
            out[j, i, 0] = s0 / ss / ss; out[j, i, 1] = s1 / ss / ss; out[j, i, 2] = s2 / ss / ss
    return out

V = {"comida_0": (0, (.75, 0, .72), 5.9, 14, 14), "comida_1": (1, (0, 0, 1.18), 6.2, -12, 12), "comida_2": (2, (.1, -.1, .72), 6.2, 6, 26), "comida_3": (3, (.15, 0, .72), 5.6, 8, 20), "comida_4": (4, (0, .1, .72), 7.0, 12, 34),
     "paquete_0": (5, (.35, -.05, .1), 5.4, 8, 42), "paquete_1": (6, (.35, 0, .72), 6.0, -6, 20), "paquete_2": (7, (0, 0, 1.12), 6.2, 10, 24), "paquete_3": (8, (.1, 0, .75), 5.6, 4, 18), "paquete_4": (9, (0, 0, 1.24), 6.9, 0, 16), "paquete_5": (10, (.35, 0, 1.3), 7.4, 6, 12)}
if __name__ == "__main__":
    sal = sys.argv[1]; chico = "--chico" in sys.argv; quien = [a for a in sys.argv[2:] if a[0] != "-"] or list(V); W, H, ss = (360, 140, 1) if chico else (900, 350, 2)
    for n in quien:
        q, c, D, az, el = V[n]; a, e = math.radians(az), math.radians(el); c = np.array(c, float); ojo = c + D * np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)])
        f = c - ojo; f /= np.linalg.norm(f); r = np.array([f[1], -f[0], 0.]); r /= np.linalg.norm(r); lz = np.array([-.52, -.48, .80]); lz /= np.linalg.norm(lz)
        im = pinta(q, W, H, ss, ojo, f, r, np.cross(r, f), lz, .47, COL); Image.fromarray((np.clip(im, 0, 1) * 255 + .5).astype(np.uint8)).save(os.path.join(sal, n + ".jpg"), quality=88); print(n, flush=True)
