"""Las piezas. Cada una es funcion de d: 0 de cerca, 1 a media distancia, 2 de lejos."""
import math
from base import *


# ---- terminal de tren: un tramo de fachada de 6 x 12 m, el portico de 48 x 43, la nave de 42 de luz
def muro(d):
    s = Pieza()
    if d == 2: s.pano(rect(-3, 3, -2, 12), 0, PIEDRA); s.pano(rect(-1.4, 1.4, 1.8, 8.4), .03, VENTANA); return s
    n = 10 if d == 0 else 5; h = arco(0, 2.8, 1.8, 8.6, n)
    s.muro(rect(-3, 3, -2, 12), [h], 0, .45, PIEDRA, canto=False, jamba=LISO); s.pano(h, -.42, VENTANA)
    for x in (-3, 2.45): s.caja((x, 0, 1.1), (x + .55, .22, 10.3), LISO, "yzZ" + ("x" if x < 0 else "X"))
    s.caja((-3, 0, -2), (3, .3, 1.1), PIEDRA, "yzxX"); s.caja((-3, 0, 10.3), (3, .5, 10.75), LISO, "yxX")
    if d: return s
    s.caja((-3, 0, 10.75), (3, .85, 11.1), LISO, "yxX"); s.caja((-3, 0, 9.55), (3, .3, 9.75), LISO, "yxX"); s.caja((-1.8, 0, 1.45), (1.8, .32, 1.8), LISO, "y")
    e = arco(0, 3.5, 5, 9.0, n)[1:-1]; f = arco(0, 2.8, 5, 8.6, n)[1:-1]
    for a, b, a2, b2 in zip(e, e[1:], f, f[1:]):
        s.cara([(b[0], .14, b[1]), (a[0], .14, a[1]), (a2[0], .14, a2[1]), (b2[0], .14, b2[1])], LISO); s.cara([(a[0], .14, a[1]), (b[0], .14, b[1]), (b[0], 0, b[1]), (a[0], 0, a[1])], LISO)
    s.caja((-.22, 0, 8.45), (.22, .3, 9.3), LISO, "y")
    for x in (-.47, .47): s.barra((x, -.36, 1.8), (x, -.36, 8.2), .09, HIERRO)
    for z in (4.2, 7.2): s.barra((-1.4, -.36, z), (1.4, -.36, z), .11, HIERRO)
    return s


def columna(s, x, y, z0, z1, r, n):
    a = z1 - z0; s.caja((x - r * 1.4, y - r * 1.4, z0), (x + r * 1.4, y + r * 1.4, z0 + r), LISO, "z")
    s.torno((x, y, 0), [(r * 1.25, z0 + r), (r, z0 + r * 1.8), (r * .86, z1 - r * 2.6), (r * 1.25, z1 - r)], n, LISO); s.caja((x - r * 1.45, y - r * 1.45, z1 - r), (x + r * 1.45, y + r * 1.45, z1), LISO, "Z")


def portico(d):
    """el cuerpo central: un gran arco vidriado entre dos torres, con atico y reloj; ocupa y de -9 a 2"""
    s = Pieza(); n = (28, 12, 6)[d]
    cu = [(-15.5, -2), (15.5, -2), (15.5, 31), (11, 33.5), (6.5, 36.5), (6.5, 40), (-6.5, 40), (-6.5, 36.5), (-11, 33.5), (-15.5, 31)]
    g = arco(0, 23, 7.2, 27.5, n); pu = [arco(x, 4.2, 0, 6.2, (8, 4, 2)[d]) for x in (-7.5, 0, 7.5)]
    s.muro(cu, [g] + (pu if d < 2 else []), 0, 1.6, PIEDRA, jamba=LISO); s.pano(g, -1.5, VENTANA)
    if d < 2:
        for h in pu: s.pano(h, -1.4, MADERA)
    s.caja((-15.5, -9, -2), (15.5, -1.5, 31), PIEDRA, "zxXY"); s.caja((-6.5, -4, 31), (6.5, -1.5, 40), LISO, "zY")
    for m in (-1, 1):                                       # las torres
        x0, x1 = sorted((m * 15.5, m * 24))
        P = Pieza(); w = [arco(0, 2.6, 9.5, 18, (8, 4, 2)[d]), arco(0, 2.6, 21.5, 27, (8, 4, 2)[d])] + ([rect(-1.2, 1.2, 1.5, 6)] if d < 2 else [])
        P.muro(rect(-4.25, 4.25, -2, 30), w, 1.2, .5, PIEDRA, canto=False, jamba=LISO)
        for h in w: P.pano(h, .72, VENTANA)
        s.mas(P, ((x0 + x1) / 2, 0, 0)); s.caja((x0, -9, -2), (x1, 1.2, 30), PIEDRA, "zY"); s.caja((x0 - .5, -9.5, 30), (x1 + .5, 1.8, 31.2), LISO)
        c = ((x0 + x1) / 2, -3.9, 0); r = 6.0
        s.torno(c, [(r, 31.2), (r * .86, 34), (r * .5, 37.2), (r * .28, 38.2)], 4, ZINC, math.pi / 4)
        if d < 2: s.caja((c[0] - 1.5, c[1] - 1.5, 38), (c[0] + 1.5, c[1] + 1.5, 38.5), LISO); s.torno(c, [(.14, 38.5), (.05, 43)], 4, HIERRO)
        for z, q in ((8.2, .5), (19.6, .4)):
            if d < 2: s.caja((x0 - .3, -9.2, z), (x1 + .3, 1.2 + q, z + .6), LISO)
        for x in (m * 14.1, m * 12.6) if d < 2 else ():
            columna(s, x, 1.0, 7.4, 24, .55, 10 if d == 0 else 5)
        s.caja(tuple(min(a, b) for a, b in zip((m * 11.6, 0, 24), (m * 15.5, 2, 26))), tuple(max(a, b) for a, b in zip((m * 11.6, 0, 24), (m * 15.5, 2, 26))), LISO, "y")
        s.caja((min(m * 11.6, m * 15.5), 0, 6.6), (max(m * 11.6, m * 15.5), 2, 7.4), LISO, "y")
        if d < 2:                                           # una figura sobre cada par de columnas: solo un bulto con manto
            s.torno((m * 13.5, 1, 26), [(.75, 0), (.8, .6), (.55, 1.8), (.62, 2.7), (.25, 3.1), (.32, 3.5), (.05, 3.95)], 8 if d == 0 else 5, LISO)
    s.caja((-15.9, 0, 29.6), (15.9, .8, 30.6), LISO, "y") if d < 2 else None
    s.caja((-7, -4.3, 40), (7, .7, 41), LISO)
    k = (16, 10, 6)[d]; c = [(2.6 * math.cos(2 * math.pi * i / k), 34.6 + 2.6 * math.sin(2 * math.pi * i / k)) for i in range(k)]
    s.cara([(x, .12, z) for x, z in c][::-1], RELOJ, uv=[(.5 - x / 5.4, .5 + (z - 34.6) / 5.4) for x, z in c][::-1])
    if d < 2:
        for i in range(k): a, b = c[i], c[(i + 1) % k]; s.barra((a[0], .1, a[1]), (b[0], .1, b[1]), .4, LISO)
        for x, z, r in ((-1.7, 41, .8), (0, 41, 1.05), (1.7, 41, .8)): s.torno((x, -1.6, z), [(r, 0), (r * .9, 1), (r * .6, 1.6), (r * .3, 2 if x == 0 else 1.7), (0.02, 2.4 if x == 0 else 2)], 7, LISO)
        # la reja del gran arco: abanico y anillos
        for i in range(1, 12): a = math.pi * i / 12; s.barra((-3 * math.cos(a), -1.35, 16 + 3 * math.sin(a)), (-11.4 * math.cos(a), -1.35, 16 + 11.4 * math.sin(a)), .22, HIERRO)
        for r in (3, 7.4):
            q = [(-r * math.cos(math.pi * i / n), 16 + r * math.sin(math.pi * i / n)) for i in range(n + 1)]
            for a, b in zip(q, q[1:]): s.barra((a[0], -1.35, a[1]), (b[0], -1.35, b[1]), .24, HIERRO)
        for x in range(-9, 10, 3): s.barra((x, -1.35, 7.2), (x, -1.35, 16), .2, HIERRO)
        s.barra((-11.5, -1.3, 16), (11.5, -1.3, 16), .5, HIERRO); s.barra((-11.5, -1.3, 11.5), (11.5, -1.3, 11.5), .2, HIERRO)
        s.caja((-11.6, 0, 6.6), (11.6, 1.2, 7.4), LISO, "y")
        for h in pu:                                        # las puertas, bajo una marquesina
            x = sum(p[0] for p in h) / len(h); s.barra((x, -1.3, 0), (x, -1.3, 6), .18, LISO); s.barra((x - 2.1, -1.3, 3.2), (x + 2.1, -1.3, 3.2), .18, LISO)
    return s


def perfil(n, w=21., z0=0., f=13.):                        # el arco de la nave, rebajado
    return [(-w * math.cos(math.pi * i / n), z0 + f * math.sin(math.pi * i / n) ** .8) for i in range(n + 1)]


def nave(d):
    """una rebanada de 6 m de la nave: 42 de luz, 3 m de lucernario y 13 de flecha; el hierro en y = 0"""
    s = Pieza(); n = (12, 8, 6)[d]; q = perfil(n, z0=3)
    for m in (-1, 1):
        P = [(m * 21, y, z) for y, z in ((-3, 0), (3, 0), (3, 3), (-3, 3))]; s.cara(P if m > 0 else P[::-1], VIDRIO if d < 2 else ZINC); s.cara(P[::-1] if m > 0 else P, VIDRIO if d < 2 else ZINC)
    for i in range(n):
        a, b = q[i], q[i + 1]; P = [(a[0], -3, a[1]), (b[0], -3, b[1]), (b[0], 3, b[1]), (a[0], 3, a[1])]; l = ZINC if d == 2 or i in (0, n - 1) else VIDRIO
        s.cara(P, l)
        if d == 0: s.cara(P[::-1], l)
        if d == 2: continue
        s.barra((a[0], 0, a[1] - .1), (b[0], 0, b[1] - .1), .32, HIERRO, 4 if d == 0 else 3)
        if d == 0:
            c, e = (a[0] * .93, a[1] - 1.3 * (i > 0)), (b[0] * .93, b[1] - 1.3 * (i < n - 1)); s.barra((c[0], 0, c[1]), (e[0], 0, e[1]), .2, HIERRO, 3); s.barra((a[0], 0, a[1]), (e[0], 0, e[1]), .12, HIERRO, 3); s.barra((e[0], 0, e[1]), (b[0], 0, b[1]), .12, HIERRO, 3)
            s.barra((a[0], -3, a[1]), (a[0], 3, a[1]), .16, HIERRO, 3)
    z = 16
    s.caja((-3, -3, z - .15), (3, 3, z + 1.1), VENTANA if d < 2 else ZINC, "zyYZ"); s.caja((-3.6, -3, z + 1.1), (3.6, 3, z + 1.4), ZINC, "yY")
    if d < 2:
        for m in (-1, 1): s.barra((m * 21, 0, 0), (m * 21, 0, 3), .4, HIERRO)
    return s


def telon(d):
    """el extremo de la nave por donde entran los trenes: abanico vidriado, abierto por debajo"""
    s = Pieza(); n = (12, 8, 6)[d]; q = perfil(n, z0=3); c = [(-21, 0)] + q + [(21, 0)]
    s.pano(c, 0, VIDRIO if d < 2 else VENTANA); P = Pieza(); P.pano([(-x, z) for x, z in c], 0, VIDRIO if d < 2 else VENTANA); s.mas(P, giro=math.pi)
    if d == 2: return s
    for a, b in zip(q, q[1:]): s.barra((a[0], .05, a[1]), (b[0], .05, b[1]), .6, HIERRO)
    s.barra((-21, 0, 0), (21, 0, 0), .7, HIERRO)
    for x, z in q[1:-1]: s.barra((x, 0, 0), (x, 0, z), .22, HIERRO)
    if d == 0: s.barra((-20.6, 0, 4.5), (20.6, 0, 4.5), .2, HIERRO); s.barra((-17, 0, 9), (17, 0, 9), .2, HIERRO)
    return s


# ---- estacion de pueblo: tramos de 3.6 m, 9 de fondo (y de -4.5 a 4.5), dos plantas; el frente a +y, el anden a -y
def pueblo(d, punta=False):
    s = Pieza()
    for m in (1, -1):
        P = Pieza(); pu = arco(0, 1.5, 0, 3.1, (6, 3, 2)[d]) if not punta else arco(0, 1.2, 1, 2.9, (6, 3, 2)[d]); v = rect(-.55, .55, 4.9, 6.7)
        if d == 2: P.pano(rect(-1.8, 1.8, -1.5, 7.6), 4.5, REVOQUE); P.pano(pu, 4.53, MADERA if not punta else VENTANA); P.pano(v, 4.53, VENTANA)
        else:
            P.muro(rect(-1.8, 1.8, -1.5, 7.6), [pu, v], 4.5, .2, REVOQUE, canto=False, jamba=LISO); P.pano(pu, 4.32, MADERA if not punta else VENTANA); P.pano(v, 4.32, VENTANA)
            P.caja((-1.8, 4.5, 4.0), (1.8, 4.62, 4.22), LISO, "yxX"); P.caja((-1.8, 4.5, -1.5), (1.8, 4.58, .6), PIEDRA, "yxXz") if punta else None
        if d == 0:
            P.caja((-.75, 4.5, 4.72), (.75, 4.7, 4.9), LISO, "y"); P.caja((-.7, 4.5, 6.7), (.7, 4.64, 6.9), LISO, "y")
            for x in (-.98, .62): P.caja((x, 4.5, 4.92), (x + .36, 4.55, 6.68), HIERRO, "y")
        s.mas(P, giro=0 if m > 0 else math.pi)
    a = 5.1; h = 2.3
    if punta:                                              # el lado de +x, con su faldon
        P = Pieza(); w = [rect(x - .5, x + .5, z, z + 1.8) for x in (-2.2, 2.2) for z in (1, 4.9)]
        P.muro(rect(-4.5, 4.5, -1.5, 7.6), w if d < 2 else [], 1.8, .2, REVOQUE, canto=False, jamba=LISO)
        for q in w: P.pano(q, 1.62 if d < 2 else 1.83, VENTANA)
        if d < 2: P.caja((-4.5, 1.8, 4.0), (4.5, 1.92, 4.22), LISO, "y")
        s.mas(P, giro=-math.pi / 2)
        X = 2.4; s.cara([(X, -a, 7.6), (X, a, 7.6), (-1.8, 0, 7.6 + h)], TEJA); s.cara([(-1.8, -a, 7.6), (X, -a, 7.6), (-1.8, 0, 7.6 + h)], TEJA); s.cara([(X, a, 7.6), (-1.8, a, 7.6), (-1.8, 0, 7.6 + h)], TEJA)
    else:
        X = 1.8; s.cara([(-X, -a, 7.6), (X, -a, 7.6), (X, 0, 7.6 + h), (-X, 0, 7.6 + h)], TEJA); s.cara([(X, a, 7.6), (-X, a, 7.6), (-X, 0, 7.6 + h), (X, 0, 7.6 + h)], TEJA)
    if d < 2: s.cara([(-1.8, a, 7.6), (X, a, 7.6), (X, -a, 7.6), (-1.8, -a, 7.6)], LISO); s.caja((-1.8, -a - .1, 7.5), (X, -a, 7.66), ZINC, "x"); s.caja((-1.8, a, 7.5), (X, a + .1, 7.66), ZINC, "x")
    return s


def pueblo_anden(d):
    """la marquesina, desde la pared (y = 0) hacia el anden, a -y"""
    s = Pieza()
    s.cara([(-1.8, -4.1, 3.75), (1.8, -4.1, 3.75), (1.8, 0, 4.0), (-1.8, 0, 4.0)], ZINC); s.cara([(-1.8, 0, 3.9), (1.8, 0, 3.9), (1.8, -4.1, 3.65), (-1.8, -4.1, 3.65)], BLANCO)
    s.caja((-1.8, -4.16, 3.35), (1.8, -4.08, 3.8), HIERRO, "xX")
    if d < 2: s.torno((-1.8, -3.6, 0), [(.16, -.5), (.13, .4), (.08, .6), (.07, 3.1), (.16, 3.65)], 8 if d == 0 else 4, HIERRO)
    if d == 0:
        for m in (-1, 1): s.barra((-1.8, -3.6, 2.9), (-1.8 + m * .7, -3.6, 3.65), .06, HIERRO)
    return s


def pueblo_reloj(d):
    s = Pieza(); s.caja((-1.5, 3.4, 7.3), (1.5, 4.75, 9.4), REVOQUE, "zy"); s.caja((-1.7, 3.2, 9.4), (1.7, 4.95, 9.62), LISO); s.torno((0, 4.05, 0), [(1.2, 9.62), (.02, 10.5)], 4, TEJA, math.pi / 4)
    c = [(.8 * math.cos(2 * math.pi * i / 12), 8.35 + .8 * math.sin(2 * math.pi * i / 12)) for i in range(12)]; s.cara([(x, 4.79, z) for x, z in c][::-1], RELOJ, uv=[(.5 - x / 1.66, .5 + (z - 8.35) / 1.66) for x, z in c][::-1])
    return s


# ---- estacion de buses: tramo de 4.5 m; los buses a +y. Anden de 3.4 m (y de -3.4 a 0), techo que vuela sobre el bus
def darsena(d):
    s = Pieza(); P = [(-3.6, 3.25), (-2.2, 3.05), (.2, 3.35), (1.5, 3.75)]
    for a, b in zip(P, P[1:]):
        s.cara([(2.25, a[0], a[1] + .16), (2.25, b[0], b[1] + .16), (-2.25, b[0], b[1] + .16), (-2.25, a[0], a[1] + .16)], ZINC); s.cara([(-2.25, a[0], a[1]), (-2.25, b[0], b[1]), (2.25, b[0], b[1]), (2.25, a[0], a[1])], BLANCO)
    s.caja((-2.25, 1.44, 3.68), (2.25, 1.56, 4.12), CARTEL, "xX") if d == 2 else None
    if d < 2:
        s.caja((-2.25, 1.44, 3.7), (2.25, 1.54, 3.95), HIERRO, "xX"); s.caja((-2.25, -3.66, 3.2), (2.25, -3.58, 3.45), HIERRO, "xX")
        s.barra((0, -2.2, -.3), (0, -2.2, 3.1), .2, HIERRO); s.barra((0, -2.2, 2.2), (0, .9, 3.5), .13, HIERRO); s.barra((0, -2.2, 2.6), (0, -3.4, 3.2), .1, HIERRO)
    for y in (-3.3,):
        s.cara([(2.1, y, .35), (-2.1, y, .35), (-2.1, y, 2.5), (2.1, y, 2.5)], VIDRIO); s.cara([(-2.1, y, .35), (2.1, y, .35), (2.1, y, 2.5), (-2.1, y, 2.5)], VIDRIO)
    if d < 2:
        for z in (.3, 2.5): s.barra((-2.25, -3.3, z), (2.25, -3.3, z), .07, HIERRO)
        s.barra((-2.25, -3.3, -.2), (-2.25, -3.3, 3.2), .08, HIERRO)
        s.caja((-1.5, -3.05, .44), (1.5, -2.6, .5), MADERA)
    if d == 0:
        for x in (-1.2, 1.2): s.barra((x, -2.82, -.1), (x, -2.82, .44), .07, HIERRO)
        s.cara([(-1.5, -3.1, .55), (-1.5, -3.16, .95), (1.5, -3.16, .95), (1.5, -3.1, .55)][::-1], MADERA)
        s.caja((-.05, -1.25, 2.3), (.05, -.55, 3.0), CARTEL); [s.cara([(m * .06, -.9 - m * .3, 2.35), (m * .06, -.9 + m * .3, 2.35), (m * .06, -.9 + m * .3, 2.95), (m * .06, -.9 - m * .3, 2.95)], FOCOS, uv=PICTO) for m in (-1, 1)]; s.barra((0, -.9, 2.82), (0, -.9, 3.2), .05, HIERRO)   # la bandera de la darsena
        s.caja((-1.6, -1.2, 3.13), (1.6, -1.05, 3.2), BLANCO, "Zz"); s.cara([(-1.6, -1.05, 3.13), (1.6, -1.05, 3.13), (1.6, -1.2, 3.13), (-1.6, -1.2, 3.13)], FOCOS, uv=[(5.5 / 8, .5)] * 4)   # el tubo de luz
    return s


def apoyo(d):
    """la columna de un techo grande: 1 x 1 x 6, se estira a su altura"""
    s = Pieza()
    s.caja((-.45, -.45, -.4), (.45, .45, .8), CEMENTO, "z") if d < 2 else None
    s.torno((0, 0, 0), [(.22, .8 if d < 2 else -.4), (.2, 4.6), (.5, 6)], (8, 5, 3)[d], HIERRO)
    if d == 0:
        for m, n in ((1, 0), (-1, 0), (0, 1), (0, -1)): s.barra((0, 0, 4.4), (m * 2, n * 2, 5.95), .14, HIERRO)
    return s


# ---- Blackpool
def torre(d):
    """158 m, cuatro patas de hierro que se juntan, tres plataformas y el remate; el edificio del pie lo pone el mapa"""
    s = Pieza(); K = ((-1, -1), (1, -1), (1, 1), (-1, 1)); T = 116.
    m = lambda z: 1.9 + 12.6 * (1 - z / T) ** 1.75 if z < T else 1.9
    zs = [-1.]; nv = (17, 11, 6)[d]
    for k in range(nv): zs.append(T * (1 - (1 - (k + 1) / nv) ** 1.35))
    e = lambda i, z: (K[i % 4][0] * m(max(z, 0)), K[i % 4][1] * m(max(z, 0)), z); g = (1.0, 1.1, 1.5)[d]
    for a, b in zip(zs, zs[1:]):
        for i in range(4):
            s.barra(e(i, a), e(i, b), g, TORRE)
            p, q, r, t = V(e(i, a)), V(e(i + 1, a)), V(e(i, b)), V(e(i + 1, b)); s.barra(r, t, g * .5, TORRE, 4 if d == 0 else 3)
            if d == 0:                                     # patas de celosia: una segunda barra por dentro, y las cruces en dos
                f = .22 if a < 70 else .5; pi, qi, ri, ti = p.lerp(q, f), p.lerp(q, 1 - f), r.lerp(t, f), r.lerp(t, 1 - f)
                if a < 70: s.barra(pi, ri, .45, TORRE, 3); s.barra(qi, ti, .45, TORRE, 3); s.barra(p, ri, .3, TORRE, 3); s.barra(pi, r, .3, TORRE, 3); s.barra(q, ti, .3, TORRE, 3); s.barra(qi, t, .3, TORRE, 3)
                else: s.barra(p, t, .35, TORRE, 3); s.barra(q, r, .35, TORRE, 3)
            else: s.barra(p, t, g * .4, TORRE, 3); s.barra(q, r, g * .4, TORRE, 3)
    if d < 2:                                              # el gran arco entre las patas y el ascensor
        for k in range(4):
            q = [(-11 * math.cos(math.pi * i / 10), 16 + 9 * math.sin(math.pi * i / 10)) for i in range(11)]; w = 13.
            for a, b in zip(q, q[1:]): s.mas(barra_((a[0], -w + a[1] * .1, a[1]), (b[0], -w + b[1] * .1, b[1]), .5), giro=k * math.pi / 2)
        s.caja((-1.3, -1.3, 0), (1.3, 1.3, T), HIERRO, "zZ")
    for r, z0, z1, l in ((5.4, T, T + 1, TORRE), (4.7, T + 1, T + 4.4, VENTANA), (5.4, T + 4.4, T + 5.2, TORRE), (4.6, T + 5.2, T + 8.2, HIERRO), (5.0, T + 8.2, T + 9, TORRE), (3.1, T + 9, T + 12.4, VENTANA), (3.6, T + 12.4, T + 13, TORRE)):
        s.torno((0, 0, 0), [(r * 1.414, z0), (r * 1.414, z1)], 4, l, math.pi / 4, True)
        if d < 2 and l == TORRE: s.cara([(r, -r, z0), (-r, -r, z0), (-r, r, z0), (r, r, z0)], TORRE)
        if d == 0 and l == TORRE:
            for i in range(4): a, b = K[i], K[(i + 1) % 4]; s.barra((a[0] * r, a[1] * r, z1 + 1.1), (b[0] * r, b[1] * r, z1 + 1.1), .1, TORRE, 3)
    z = T + 13
    for i in range(4): s.barra((K[i][0] * 2.6, K[i][1] * 2.6, z), (K[i][0] * 1.3, K[i][1] * 1.3, z + 12), .4, TORRE); s.barra((K[i][0] * 2.6, K[i][1] * 2.6, z), (K[(i + 1) % 4][0] * 1.3, K[(i + 1) % 4][1] * 1.3, z + 12), .22, TORRE, 3)
    s.torno((0, 0, z), [(2.4, 12), (2.4, 12.8), (1.7, 13), (1.7, 15.4), (2.1, 15.6), (1.5, 17.3), (.5, 18.4), (.3, 19)], (12, 8, 4)[d], TORRE); s.barra((0, 0, z + 19), (0, 0, 158), .22, BLANCO)
    if d < 2:                                              # las luces de las aristas
        for i in range(4):
            for k in range(1, 30 if d == 0 else 12):
                zz = T * k / (30 if d == 0 else 12); p = e(i, zz); foco(s, (p[0] * 1.05, p[1] * 1.05, zz), .45, k % 8)
    return s


def barra_(a, b, g): s = Pieza(); s.barra(a, b, g, TORRE); return s


def foco(s, c, r, color, y=None):
    """una bombita: un octaedro del color `color` (0 a 7) de la losa FOCOS"""
    x, y, z = c; P = [(x + r, y, z), (x, y + r, z), (x - r, y, z), (x, y - r, z)]; u = ((color + .5) / 8, .5)
    for i in range(4):
        for t in (1, -1): q = [P[i], P[(i + 1) % 4], (x, y, z + r * t)]; s.tri(q if t > 0 else q[::-1], FOCOS, uv=[u] * 3)


LETRA = {"B": "11110,10001,10001,11110,10001,10001,11110", "L": "10000,10000,10000,10000,10000,10000,11111", "A": "01110,10001,10001,11111,10001,10001,10001", "C": "01111,10000,10000,10000,10000,10000,01111",
         "K": "10001,10010,10100,11000,10100,10010,10001", "P": "11110,10001,10001,11110,10000,10000,10000", "O": "01110,10001,10001,10001,10001,10001,01110"}


def arco_bienvenida(d):
    """un arco sobre la calzada: 24 m de luz entre pilares (se estira), 6.4 m libres, el nombre de la ciudad en bombitas"""
    s = Pieza()
    for m in (-1, 1):
        s.caja((m * 12.6 - .9, -.9, -.6), (m * 12.6 + .9, .9, 1.1), LISO, "z"); s.caja((m * 12.6 - .6, -.6, 1.1), (m * 12.6 + .6, .6, 8.4), BLANCO, "z"); s.caja((m * 12.6 - .85, -.85, 8.4), (m * 12.6 + .85, .85, 8.9), ROJO)
        s.torno((m * 12.6, 0, 0), [(.6, 8.9), (.75, 9.4), (.55, 10), (.05, 10.9)], (10, 6, 4)[d], TORRE)
        if d == 0:
            for k in range(10): foco(s, (m * 12.6, .68, 1.6 + k * .68), .12, k % 8); foco(s, (m * 12.6, -.68, 1.6 + k * .68), .12, k % 8)
    n = (18, 10, 6)[d]; f = lambda x, z: z + 2.2 * (1 - (x / 12) ** 2)
    for i in range(n):
        a, b = -12 + 24 * i / n, -12 + 24 * (i + 1) / n
        for y in (-.4, .4): s.barra((a, y, f(a, 6.6)), (b, y, f(b, 6.6)), .18, ROJO); s.barra((a, y, f(a, 8.5)), (b, y, f(b, 8.5)), .18, ROJO); (s.barra((a, y, f(a, 6.6)), (a, y, f(a, 8.5)), .1, ROJO, 3) if d < 2 else None)
        for y in (.3, -.3): q = [(a, y, f(a, 6.7)), (b, y, f(b, 6.7)), (b, y, f(b, 8.4)), (a, y, f(a, 8.4))]; s.cara(q if y < 0 else q[::-1], CARTEL)
        if d < 2:
            for y in (.45, -.45): foco(s, (a, y, f(a, 8.75)), .13, i % 8); foco(s, ((a + b) / 2, y, f((a + b) / 2, 8.75)), .13, (i + 4) % 8)
    if d < 2:
        t = "BLACKPOOL"; p = .19
        for cara in (1, -1):
            for k, l in enumerate(t):
                for j, fila in enumerate(LETRA[l].split(",")):
                    for i, c in enumerate(fila):
                        if c == "1":
                            x = ((k - 4) * 1.42 + (i - 2) * p) * -cara; z = f(x, 6.95) + (6 - j) * p; y = .33 * cara; r = .075; q = [(x - r, y, z - r), (x + r, y, z - r), (x + r, y, z + r), (x - r, y, z + r)]
                            s.cara(q if cara < 0 else q[::-1], FOCOS, uv=[((5 + .5) / 8, .5)] * 4)
    return s


def figura(k):
    """el contorno de cada adorno, en un cuadro de 2.4 m: puntos, y de que color va cada linea"""
    c = lambda x, z, r, n=12, a=0, b=360: [(x + r * math.cos(math.radians(a + (b - a) * i / n)), z + r * math.sin(math.radians(a + (b - a) * i / n))) for i in range(n + 1)]
    if k == 0: return [([(math.sin(math.pi * i / 5) * (1.2 if i % 2 == 0 else .5), math.cos(math.pi * i / 5) * (1.2 if i % 2 == 0 else .5)) for i in range(11)], 1), (c(0, 0, .3), 5)]                               # estrella
    if k == 1: return [([(-.35, -.8), (-.35, .5), (0, 1.2), (.35, .5), (.35, -.8), (-.35, -.8)], 0), ([(-.35, -.3), (-.8, -.9), (-.35, -.8)], 3), ([(.35, -.3), (.8, -.9), (.35, -.8)], 3), ([(-.2, -.85), (0, -1.3), (.2, -.85)], 6), (c(0, .3, .18, 8), 7)]   # cohete
    if k == 2: return [([(-1.1, -.5), (1.1, -.5), (1.1, .1), (-1.1, .1), (-1.1, -.5)], 5), ([(-.95, .1), (-.85, .8), (.85, .8), (.95, .1)], 1), (c(-.6, -.65, .2, 8), 7), (c(.6, -.65, .2, 8), 7), ([(-.4, .1), (-.4, .8)], 1), ([(.2, .1), (.2, .8)], 1), ([(0, .8), (.35, 1.25), (-.2, 1.25)], 0)]   # tranvia
    if k == 3: return [([(-1, .35), (-.35, .35), (0, 1), (.35, .35), (1, .35)], 2), (c(0, .1, 1.05, 10, 200, 340), 3), (c(0, .3, .8, 8, 200, 340), 7), (c(0, .5, .55, 6, 200, 340), 5)]                                   # fuente
    if k == 4: return [([(x / 5 - 1.2, .35 * math.sin(x * .9) + .5) for x in range(13)], 7), ([(x / 5 - 1.2, .35 * math.sin(x * .9 + .6) - .05) for x in range(13)], 3), ([(x / 5 - 1.2, .35 * math.sin(x * .9 + 1.2) - .6) for x in range(13)], 2)]    # olas
    return [([(.1, 1.1), (.55, .85), (.3, .6), (.5, .1), (.35, -.4), (0, -.8), (-.35, -.75), (-.3, -.45), (-.05, -.45)], 4), ([(.1, 1.1), (-.35, .75), (-.7, .6), (-.3, .45), (-.25, 0), (0, -.3)], 4), ([(.5, .1), (.85, .25), (.8, -.25), (.35, -.4)], 6)]    # caballito de mar


def adorno(d, k):
    """un poste de la costanera, 7.5 m, con el adorno de bombitas a cada lado (se ve al andar por la calle, que corre a lo largo de y)"""
    s = Pieza(); s.torno((0, 0, 0), [(.16, -.4), (.15, .9), (.09, 1.1), (.065, 8)], (8, 5, 3)[d], HIERRO); s.barra((-.05, 0, 7.6), (1.75, 0, 7.6), .07, HIERRO, 3); s.barra((-.05, 0, 5.0), (1.75, 0, 5.0), .05, HIERRO, 3)
    for li, col in figura(k):
        P = [(1.45 + x, 6.3 + z) for x, z in li]
        for a, b in zip(P, P[1:]):
            l = math.hypot(b[0] - a[0], b[1] - a[1])
            if d < 2: s.barra((a[0], 0, a[1]), (b[0], 0, b[1]), .035, HIERRO, 3)
            u = ((col + .5) / 8, .5); t = V((b[0] - a[0], 0, b[1] - a[1])).normalized(); w = V((-t.z, 0, t.x)) * (.05 if d == 1 else .07); A, B = V((a[0], 0, a[1])), V((b[0], 0, b[1]))
            if d: 
                for y in (.03, -.03): q = [A - w, B - w, B + w, A + w]; q = [V((v.x, y, v.z)) for v in q]; s.cara(q if y < 0 else q[::-1], FOCOS, uv=[u] * 4)
            else:
                m = max(1, round(l / .2))
                for i in range(m): foco(s, (a[0] + (b[0] - a[0]) * i / m, 0, a[1] + (b[1] - a[1]) * i / m), .055, col)
    return s


# ---- el refugio y el poste rojos: la calle a +y, 4 x 1.6 m
def refugio(d):
    s = Pieza()
    for x in (-1.95, 1.85): s.caja((x, -1.5, -.2), (x + .1, -1.4, 2.45), ROJO, "zZ"); s.caja((x, -.3, -.2), (x + .1, -.2, 2.45), ROJO, "zZ")
    P = [(-1.65, 2.42), (-.6, 2.62), (.25, 2.5)]
    for a, b in zip(P, P[1:]):
        s.cara([(2.1, a[0], a[1] + .12), (2.1, b[0], b[1] + .12), (-2.1, b[0], b[1] + .12), (-2.1, a[0], a[1] + .12)], ROJO); s.cara([(-2.1, a[0], a[1]), (-2.1, b[0], b[1]), (2.1, b[0], b[1]), (2.1, a[0], a[1])], BLANCO)
        for m in (-1, 1): q = [(m * 2.1, a[0], a[1]), (m * 2.1, b[0], b[1]), (m * 2.1, b[0], b[1] + .12), (m * 2.1, a[0], a[1] + .12)]; s.cara(q if m > 0 else q[::-1], ROJO)
    s.caja((-2.1, .25, 2.42), (2.1, .33, 2.72), ROJO); s.caja((-2.1, -1.7, 2.36), (2.1, -1.65, 2.56), ROJO)
    for q in ([(-1.85, -1.45, .3), (1.85, -1.45, .3), (1.85, -1.45, 2.25), (-1.85, -1.45, 2.25)], [(-1.9, -1.4, .3), (-1.9, -.3, .3), (-1.9, -.3, 2.25), (-1.9, -1.4, 2.25)]): s.cara(q, VIDRIO); s.cara(q[::-1], VIDRIO)
    s.caja((1.82, -1.4, .25), (1.98, -.3, 2.3), ROJO);
    for x, m in ((1.81, -1), (1.99, 1)): q = [(x, -1.3, .4), (x, -.4, .4), (x, -.4, 2.15), (x, -1.3, 2.15)]; s.cara(q if m > 0 else q[::-1], BLANCO)     # el panel del plano
    s.caja((-1.6, -1.3, .42), (1.2, -.92, .48), MADERA)
    if d == 0:
        for z in (.3, 2.25): s.barra((-1.9, -1.45, z), (1.9, -1.45, z), .06, ROJO); s.barra((-1.9, -1.45, z), (-1.9, -.25, z), .06, ROJO)
        for x in (-1.3, .9): s.barra((x, -1.1, -.1), (x, -1.1, .42), .07, HIERRO)
        s.barra((0, -1.45, .3), (0, -1.45, 2.25), .04, ROJO)
    return s


def poste(d):
    s = Pieza(); s.caja((-.07, -.07, -.3), (.07, .07, 2.95), ROJO, "z"); s.caja((-.32, -.09, 2.2), (.32, .09, 2.95), ROJO); s.caja((-.24, -.09, 1.0), (.24, .09, 1.85), ROJO)
    for y in (.095, -.095):
        q = [(-.27, y, 2.26), (.27, y, 2.26), (.27, y, 2.88), (-.27, y, 2.88)]; s.cara(q if y < 0 else [q[1], q[0], q[3], q[2]], FOCOS, uv=PICTO)
        q = [(-.2, y, 1.05), (.2, y, 1.05), (.2, y, 1.8), (-.2, y, 1.8)]; s.cara(q if y < 0 else q[::-1], BLANCO)
    return s


TODAS = dict(muro=muro, portico=portico, nave=nave, telon=telon, pueblo=pueblo, pueblo_punta=lambda d: pueblo(d, True), pueblo_anden=pueblo_anden, pueblo_reloj=pueblo_reloj, darsena=darsena, apoyo=apoyo, torre=torre, arco=arco_bienvenida,
             refugio=refugio, poste=poste, **{f"adorno{k}": (lambda d, k=k: adorno(d, k)) for k in range(6)})
