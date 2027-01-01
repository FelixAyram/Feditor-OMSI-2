"""Los dos recolectores (carga trasera y carga lateral) y los tachos, hechos desde cero. Dentro de Blender, lo llama servicio.py.
x a la derecha, y hacia adelante, z arriba, el piso en 0. Cada pieza movil es una malla con sus animaciones; ENGANCHES dice donde toma cada tacho."""
import json, math, os
from types import SimpleNamespace as NS
import numpy as np
from mathutils import Vector
from mathutils.geometry import tessellate_polygon
from forma import *
from importa import Sopa, NADA, normales, OSCURO
from partes import persona
from livianos import pinta, bulto, uvr, lampara, agrega
import blender_coches as B, espaldas, rects as X, relojes

LARGO_T, ALTO_T = 11.0, 4.0                                                                      # lo que cubre serv_camion.dds
def caja_uv(C): return np.stack([C[..., 1] / LARGO_T + .5, 1 - np.clip(C[..., 2] / ALTO_T, .004, .996)], -1)
def chapa(P, T, filo=35): C = np.asarray(P, float)[np.asarray(T, int)]; g = np.linalg.norm(np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]), axis=1) > 1e-9; C = C[g]; return Sopa(C, normales(C, filo), caja_uv(C), np.full(len(C), CAJA))
def cj(c, h, bis=0.): return chapa(*caja(c, h, bis))
def quad(a, b, c, d, n="gris", doble=False, mat=SERV, m=(1, 1)):
    """a, b, c, d: abajo izquierda, abajo derecha, arriba derecha, arriba izquierda, mirando la cara de frente"""
    C = V([[a, b, c], [a, c, d]]); N = unit(np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0])); U = V([[[0, 1], [1, 1], [1, 0]], [[0, 1], [1, 0], [0, 0]]]); U = caja_uv(C) if mat == CAJA else np.broadcast_to(OSCURO, U.shape) if mat == VIDRIO else uvr(n, U); s = Sopa(C, np.repeat(N[:, None], 3, 1), U, np.full(2, mat)); return s.mas(Sopa(C[:, ::-1], -s.N, s.U[:, ::-1], s.M)) if doble else s
def ext(poli, x0, x1, n=None, bordes=True):
    """un perfil (y, z) corrido de x0 a x1"""
    q = [Vector((*p, 0)) for p in poli]; T = [tuple(t) for t in tessellate_polygon([q])]; k = len(poli); P = V([(x0, *p) for p in poli] + [(x1, *p) for p in poli]); t = T + [tuple(i + k for i in a) for a in T]
    if bordes: t += [a for i in range(k) for j in ((i + 1) % k,) for a in ((i, j, j + k), (i, j + k, i + k))]
    C = P[np.array(t)]; g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); m = len(T); C[:m][g[:m, 0] * (x0 - x1) < 0] = C[:m][g[:m, 0] * (x0 - x1) < 0][:, ::-1]; C[m:2 * m][g[m:2 * m, 0] * (x1 - x0) < 0] = C[m:2 * m][g[m:2 * m, 0] * (x1 - x0) < 0][:, ::-1]
    if bordes:
        a = sum(poli[i][0] * poli[(i + 1) % k][1] - poli[(i + 1) % k][0] * poli[i][1] for i in range(k)); mal = (a > 0) != (x1 > x0)
        if mal: C[2 * m:] = C[2 * m:][:, ::-1]
    n_ = unit(np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]))
    if n is None: return Sopa(C, np.repeat(n_[:, None], 3, 1), caja_uv(C), np.full(len(C), CAJA))
    return Sopa(C, np.repeat(n_[:, None], 3, 1), pinta(C.reshape(-1, 3), np.arange(3 * len(C)).reshape(-1, 3), n).U, np.full(len(C), SERV))
def lamina(poli, x0, x1, n=None, doble=True):
    """una chapa doblada por los puntos (y, z), de x0 a x1"""
    o = NADA()
    for (a, b), (c, d) in zip(poli, poli[1:]): o = o.mas(quad((x0, a, b), (x1, a, b), (x1, c, d), (x0, c, d), n or "gris", doble, CAJA if n is None else SERV))
    return o
def redondo(a, b, r, n="negro", k=8): return pinta(*tubo([V(a), V(b)], r, k), n)


# ------------------------------------------------------------------ las animaciones: sentidos medidos con comprueba.mueve
def gira(o, var, g): return B.anim(o, "anim_rot", var, g)                                         # (alrededor de x: g > 0 sube lo que esta atras, -y -> +z)
def gira_y(o, var, g): return B.anim(o, "anim_rot", var, g, ("z", 90))
def corre(var, d):
    """traslado: d (x, y, z) entero cuando la variable vale 1"""
    d = V(d); return "".join(B.anim((0, 0, 0), "anim_trans", var, d[i], *g) for i, g in ((0, ()), (1, (("z", -90),)), (2, (("y", 90),))) if abs(d[i]) > 1e-6)


def rueda(R, ancho, doble, k, lado):
    """con la cara para afuera hacia +x (lado 1) o -x"""
    w = ancho / 2; f = lambda *q: list(q); goma = f((-w, .60 * R), (-w, .93 * R), (-w * .8, R), (w * .8, R), (w, .93 * R), (w, .60 * R)); s = pinta(*torno((0, 0, 0), (1, 0, 0), goma, k), "goma"); h = -w * .5 if doble else w * .55; llanta = f((w, .60 * R), (w * .86, .56 * R), (h, .50 * R), (h, .30 * R), (h + .06, .24 * R), (h + .06, 0)); s = s.mas(pinta(*torno((0, 0, 0), (1, 0, 0), llanta, k), "llanta"))
    if doble: s = s.mas(s[s.C[..., 0].max(1) < w + 1].corre((-(ancho + .04), 0, 0))[:len(pinta(*torno((0, 0, 0), (1, 0, 0), goma, k), "goma"))])
    if k > 14: s = s.mas(*[bulto((h + .015, .40 * R * math.cos(a), .40 * R * math.sin(a)), (.016, .016, .016), "gris_osc") for a in np.arange(8) * math.pi / 4])
    c = s.C; g = np.cross(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]); m = s.medio; fuera = np.column_stack([np.where(np.hypot(m[:, 1], m[:, 2]) < .58 * R, 1., 0), m[:, 1] * (np.hypot(m[:, 1], m[:, 2]) > .9 * R), m[:, 2] * (np.hypot(m[:, 1], m[:, 2]) > .9 * R)]); fuera[(np.hypot(m[:, 1], m[:, 2]) >= .58 * R) & (np.hypot(m[:, 1], m[:, 2]) <= .9 * R), 0] = 1
    mal = (g * fuera).sum(1) < 0; ex = (m[:, 0] < 0) & (np.hypot(m[:, 1], m[:, 2]) < .97 * R) & (np.hypot(m[:, 1], m[:, 2]) > .6 * R); mal[ex] = g[ex, 0] > 0; s.C[mal] = s.C[mal][:, ::-1]; s.U[mal] = s.U[mal][:, ::-1]; s.N = normales(s.C, 45); return s if lado > 0 else s.espejo()


def cabina(yf, d):
    """-> dict de piezas: cab (fijo), pu0, pu1, vid, vp0, vp1, volante. d: nivel de detalle 0..2"""
    W = 1.22; yb = yf - 1.75; yw = lambda z: yf - .02 - max(0, z - 1.5) * .17; Z0, ZT = 1.03, 2.72; o = NADA(); p = {}; A = lambda z: yf - .30 - max(0, z - 1.55) * .12; yp = yf - 1.28; E = SERV
    # frente: tres alturas, con el canto matado
    for z0, z1 in ((.62, 1.50),): o = o.mas(quad((1.12, yw(z0), z0), (-1.12, yw(z0), z0), (-1.12, yw(z1), z1), (1.12, yw(z1), z1), mat=CAJA))
    vz0, vz1, vx = 1.60, 2.50, 1.06; f = lambda x, z: (x, yw(z), z); a, b = [(-1.12, 1.5), (1.12, 1.5), (1.12, ZT), (-1.12, ZT)], [(-vx, vz0), (vx, vz0), (vx - .03, vz1), (-vx + .03, vz1)]
    for i in range(4): j = (i + 1) % 4; o = o.mas(quad(f(*a[j]), f(*a[i]), f(*b[i]), f(*b[j]), mat=CAJA))
    p["vid"] = quad(*[f(*b[i]) for i in (1, 0, 3, 2)], mat=VIDRIO)
    for l in (-1, 1):
        g = lambda a_, b_, c_, d_, **k: quad(*((a_, b_, c_, d_) if l > 0 else (b_, a_, d_, c_)), **k); sx = l * W; e = lambda z: yw(z) - .10
        for z0, z1 in ((.62, 1.5), (1.5, ZT)): o = o.mas(g((sx, e(z0), z0), (l * 1.12, yw(z0), z0), (l * 1.12, yw(z1), z1), (sx, e(z1), z1), mat=CAJA) if l < 0 else quad((l * 1.12, yw(z0), z0), (sx, e(z0), z0), (sx, e(z1), z1), (l * 1.12, yw(z1), z1), mat=CAJA)) if False else o.mas(cara_afuera(quad((l * 1.12, yw(z0), z0), (sx, e(z0), z0), (sx, e(z1), z1), (l * 1.12, yw(z1), z1), mat=CAJA), (0, yb, 1.6)))
        L_ = lambda q, m=CAJA, x=sx, n="tapizado": cara_afuera(quad(*[(x, *v) for v in q], n=n, mat=m), (0, yb + .8, 1.6))
        for z0, z1 in ((Z0, 1.55), (1.55, 2.62)): o = o.mas(L_([(A(z0), z0), (e(z0), z0), (e(z1), z1), (A(z1), z1)]))
        o = o.mas(L_([(yb, Z0), (yp, Z0), (yp, 2.62), (yb, 2.62)]), L_([(yb, 2.62), (e(2.62), 2.62), (e(ZT), ZT), (yb, ZT)]))
        # la puerta: abajo entera, arriba marco; por dentro, tapizada
        ou, iv = [(yp, 1.55), (A(1.55), 1.55), (A(2.62), 2.62), (yp, 2.62)], [(yp + .10, 1.64), (A(1.64) - .09, 1.64), (A(2.5) - .09, 2.50), (yp + .10, 2.50)]; q = L_([(yp, Z0), (A(Z0), Z0), ou[1], ou[0]])
        for i in range(4): j = (i + 1) % 4; q = q.mas(L_([ou[i], ou[j], iv[j], iv[i]]))
        if d == 0:
            dn = lambda s: Sopa((s.C - [l * .05, 0, 0])[:, ::-1], -s.N[:, ::-1], np.broadcast_to(uvr("tapizado"), s.U.shape), np.full(len(s), SERV)); q = q.mas(dn(q), bulto((sx + l * .02, yp + .16, 1.47), (.018, .08, .018), "negro", .006), bulto((sx - l * .09, yf - .8, 1.48), (.04, .30, .03), "gris_osc", .01))
        if d < 2: q = q.mas(bulto((sx + l * .17, A(2.0) + .10, 2.10), (.07, .035, .19), "negro", .02 if d == 0 else 0), redondo((sx, A(2.0) + .02, 2.0), (sx + l * .15, A(2.0) + .09, 2.0), .014, k=5), bulto((sx + l * .17, A(2.0) + .062, 2.10), (.06, .004, .17), "plata"))
        p[f"pu{0 if l < 0 else 1}"] = q; p[f"vp{0 if l < 0 else 1}"] = L_(iv, VIDRIO)
        # escalon, guardabarros, luces
        o = o.mas(bulto((l * 1.06, yf - .58, .72), (.155, .27, .29), "gris_osc", .03 if d == 0 else 0), bulto((l * .90, yf + .035, .60), (.17, .03, .10), "faro"), bulto((l * 1.13, yf + .02, .60), (.055, .04, .10), "guino"))
        if d == 0: o = o.mas(bulto((l * 1.19, yf - .58, .62), (.045, .22, .015), "chapa"), bulto((l * 1.19, yf - .58, .90), (.045, .22, .015), "chapa"))
        yr = yf - 1.40; an = np.linspace(math.radians(-8 if d else -10), math.radians(188), 11 - 3 * d); arc = [(yr + .585 * math.cos(a_), .50 + .585 * math.sin(a_)) for a_ in an]; o = o.mas(lamina(arc, l * .86, l * 1.245, "negro"))
    o = o.mas(bulto((0, yf - .12, .60), (1.20, .15, .19), "gris", .05 if d == 0 else 0), quad((.72, yf + .004, .86), (-.72, yf + .004, .86), (-.72, yf + .004, 1.36), (.72, yf + .004, 1.36), "parrilla"), quad((.21, yf + .045, .53), (-.21, yf + .045, .53), (-.21, yf + .045, .66), (.21, yf + .045, .66), "patente"))
    o = o.mas(cj((0, .5 * (yb + yw(ZT)), ZT + .05), (W, .5 * (yw(ZT) - yb), .055), .05 if d == 0 else 0), cara_afuera(quad((-W, yb, Z0), (W, yb, Z0), (W, yb, ZT), (-W, yb, ZT), mat=CAJA), (0, yf, 1.6)))
    if d < 2:
        o = o.mas(cj((0, yf + .02, 2.66), (1.10, .13, .035), .02 if d == 0 else 0), bulto((0, .5 * (yb + yf) - .02, 1.10), (W - .03, .5 * 1.62, .035), "negro"), cara_afuera(quad((-W + .02, yb + .05, 1.1), (W - .02, yb + .05, 1.1), (W - .02, yb + .05, ZT), (-W + .02, yb + .05, ZT), "tapizado"), (0, yb - 3, 1.6)), quad((-W, yb, ZT - .02), (W, yb, ZT - .02), (W, yw(ZT), ZT - .02), (-W, yw(ZT), ZT - .02), "gris", True), bulto((0, yf - .36, 1.42), (1.12, .22, .15), "gris_osc", .05 if d == 0 else 0))
        for x in (-.62, .62): o = o.mas(bulto((x, yf - 1.28, 1.40), (.25, .25, .08), "tapizado", .04 if d == 0 else 0), bulto((x, yf - 1.55, 1.78), (.24, .06, .34), "tapizado", .04 if d == 0 else 0, 10), bulto((x, yf - 1.32, 1.22), (.17, .18, .10), "negro"))
        if d == 0: o = o.mas(bulto((0, yf - 1.05, 1.28), (.20, .40, .15), "gris_osc", .04), bulto((-.62, yf - .52, 1.60), (.17, .05, .06), "negro", .02), *[redondo((x, yw(1.62) + .015, 1.60), (x + .62, yw(1.78) + .02, 1.80), .010, k=5) for x in (-.95, .10)], bulto((.45, yf - .34, 1.58), (.12, .10, .015), "papel"))
    inc = math.radians(48); n = V([0, -math.cos(inc), math.sin(inc)]); u, w = V([1, 0, 0]), np.cross(n, V([1, 0, 0])); a_ = np.linspace(0, 2 * math.pi, 19 if d == 0 else 9); ar = [.225 * (math.cos(t) * u + math.sin(t) * w) for t in a_]; p["volante"] = pinta(*tubo(ar, .015, 6 if d == 0 else 4, False), "negro").mas(pinta(*tubo([V([0, 0, 0]), -n * .22], .035, 6), "negro"), *[redondo((0, 0, 0), .22 * (math.cos(t) * u + math.sin(t) * w), .014, k=5) for t in (0, math.pi, -math.pi / 2)]); p["cab"] = o; return p


def cara_afuera(s, c):
    """las caras dan la espalda al punto c"""
    m = ((s.C.mean(1) - V(c)) * np.cross(s.C[:, 1] - s.C[:, 0], s.C[:, 2] - s.C[:, 0])).sum(1) < 0; s.C, s.U, s.N = s.C.copy(), s.U.copy(), s.N.copy(); s.C[m] = s.C[m][:, ::-1]; s.U[m] = s.U[m][:, ::-1]; s.N[m] = -s.N[m][:, ::-1]
    if m.any() and (s.M == SERV).all(): pass
    return s


def cajon(y0, y1, zt, d, x0=-1.25, x1=1.25, z0=1.06):
    """la caja compactadora: seccion con los cantos de arriba matados, costillas, rotulo y rayas"""
    k = .16; S = [(x0 + .04, z0), (x0, z0 + .25), (x0, zt - .28), (x0 + k, zt), (x1 - k, zt), (x1, zt - .28), (x1, z0 + .25), (x1 - .04, z0)]; P = V([(x, y, z) for y in (y0, y1) for x, z in S]); n = len(S); T = [t for i in range(n) for j in ((i + 1) % n,) for t in ((i, j, j + n), (i, j + n, i + n))] + [(0, i, i + 1) for i in range(1, n - 1)] + [(n, n + i, n + i + 1) for i in range(1, n - 1)]; o = cara_afuera(chapa(P, T, 30), (0, .5 * (y0 + y1), .5 * (z0 + zt))); o.N = normales(o.C, 30)
    o = o.mas(quad((x0 + .10, y0 - .004, z0 + .10), (x1 - .10, y0 - .004, z0 + .10), (x1 - .10, y0 - .004, zt - .30), (x0 + .10, y0 - .004, zt - .30), "negro"))
    ym, an = .5 * (y0 + y1), min(3.0, abs(y1 - y0) * .62); h = an / 4
    for l in (-1, 1):
        x = l * 1.262; q = [(x, ym - l * an / 2, 1.98), (x, ym + l * an / 2, 1.98), (x, ym + l * an / 2, 1.98 + h), (x, ym - l * an / 2, 1.98 + h)]; o = o.mas(quad(*q, n="higiene"))
        if d < 2:
            for y in ([y0 + .05, ym - an / 2 - .10, ym + an / 2 + .10, y1 - .05]): o = o.mas(cj((l * 1.26, y, .5 * (z0 + .25 + zt - .28)), (.025, .04, .5 * (zt - .53 - z0))))
            o = o.mas(bulto((l * 1.262, ym, z0 + .20), (.006, .5 * abs(y1 - y0) - .1, .045), "reflect"))
    return o


def chasis(yf, ya, atras, d, hueco=None):
    o = NADA()
    for l in (-1, 1): o = o.mas(bulto((l * .42, .5 * (yf - .4 + atras), .87), (.05, .5 * (yf - .4 - atras), .13), "gris_osc"))
    if d == 3: return o
    y0, y1 = max(ya[1:]) + .75, yf - 2.10
    for l in (-1, 1):
        o = o.mas(bulto((l * 1.0, y1 - .45, .74), (.22, .42, .24), "plata" if l < 0 else "gris_osc", .06 if d == 0 else 0))
        if d < 2: o = o.mas(*[bulto((l * 1.20, .5 * (y0 + y1 - 1.0), z), (.015, .5 * (y1 - 1.0 - y0), .045), "plata") for z in (.58, .82)])
        o = o.mas(*[lamina([(y + .56 * math.cos(a), .50 + .56 * math.sin(a)) for a in np.radians(np.linspace(12, 168, 8 - 2 * d))], l * .62, l * 1.24, "negro") for y in ya[1:]])
    if d == 0: o = o.mas(*[redondo((-1.0, y, .5), (1.0, y, .5), .07, "negro", 8) for y in ya], *[bulto((0, y, .5), (.2, .2, .2), "negro", .08) for y in ya[1:]])
    return o


def luces_atras(y, d, x=1.02, z=.86):
    o = NADA()
    for l in (-1, 1): o = o.mas(bulto((l * x, y, z), (.075, .025, .15), "cola"), bulto((l * (x + .115), y, z), (.035, .025, .15), "guino"))
    return o.mas(quad((-.21, y - .02, z - .10), (.21, y - .02, z - .10), (.21, y - .02, z + .03), (-.21, y - .02, z + .03), "patente"))


BRAZO, PORTON = "serv_brazo", "serv_porton"
def trasera(d):
    """camion de carga trasera: 8,95 x 2,50 x 3,45 m, tres ejes, unos 15 m3"""
    yf = 4.45; ya = [yf - 1.40, -1.15, -2.45]; p = cabina(yf, d); yb = -2.35; H = (0, yb, 3.38); o = {}; subir = gira(H, PORTON, 88); W = 1.17
    p["cab"] = p["cab"].mas(cajon(yb, yf - 1.95, 3.40, d), chasis(yf, ya, -3.3, d)); o["fijo"] = (p["cab"], "")
    # el porton: mejillas, campana, batea
    G = [(yb, 3.38), (-3.15, 3.32), (-3.55, 2.55), (-4.28, 1.55), (-4.40, 1.26), (-4.34, .80), (-3.90, .62), (yb, .80)]; g = NADA()
    for l in (-1, 1): g = g.mas(ext(G, l * W, l * (W + .075)))
    g = g.mas(lamina(G[:3], -W, W), lamina([(-4.40, 1.26), (-4.34, .80)], -W, W, "rayas"), lamina([(-4.34, .80), (-3.90, .62), (yb, .80)], -W, W, "gris_osc"), lamina([(-4.38, 1.26), (-4.22, 1.0), (-3.85, .84), (-3.25, .86), (-2.75, 1.10), (-2.42, 1.55)], -W, W, "acero", False), bulto((0, -4.40, 1.27), (W + .08, .035, .03), "amarillo"), luces_atras(-4.42, d, 1.0, .98) if False else NADA())
    for l in (-1, 1):
        g = g.mas(bulto((l * 1.06, -4.415, .74), (.07, .03, .11), "cola"), bulto((l * 1.185, -4.415, .74), (.04, .03, .11), "guino"), bulto((l * .98, -4.56, .44), (.22, .17, .02), "chapa"), bulto((l * .98, -4.40, .56), (.03, .03, .13), "gris_osc"))
        if d < 2: g = g.mas(redondo((l * 1.27, -4.05, 1.25), (l * 1.27, -4.05, 2.0), .016, "amarillo", 5), redondo((l * 1.27, -3.0, 1.2), (l * 1.27, -2.62, 2.9), .05, "gris", 6), redondo((l * 1.27, -2.8, 2.1), (l * 1.27, -2.55, 3.1), .03, "plata", 6))
    g = g.mas(quad((-.21, -4.402, .68), (.21, -4.402, .68), (.21, -4.402, .80), (-.21, -4.402, .80), "patente"))
    if d == 0: g = g.mas(bulto((1.262, -3.75, 1.45), (.02, .07, .10), "negro", .01), *[redondo((1.27, -3.72 - .05 * i, 1.49 - .05 * i), (1.30, -3.72 - .05 * i, 1.49 - .05 * i), .018, c, 6) for i, c in enumerate(("rojo", "verde"))])
    o["porton"] = (g, subir); piv = V([0, -3.05, 2.15]); baja = V([0, -.26, -.70])
    pl = lamina([(-2.72, 3.10), (-2.98, 2.72), (-3.05, 2.15)], -1.12, 1.12, "acero").mas(bulto((0, -2.93, 2.62), (1.10, .05, .05), "gris_osc"), bulto((0, -3.05, 2.15), (1.12, .05, .05), "gris_osc")); o["placa"] = (pl, corre("serv_placa", baja) + subir)
    pa = lamina([(-3.05, 2.15), (-3.38, 2.14), (-3.64, 2.28)], -1.12, 1.12, "acero").mas(bulto((0, -3.63, 2.285), (1.12, .025, .02), "amarillo")); o["pala"] = (pa, gira(piv, "serv_pala", -105) + corre("serv_placa", baja) + subir)
    ba = pinta(*rejilla([[(x, y, 1.06 + .10 * math.sin(3 * x + 5 * y) + .22 * (y + 4.3) / 1.6 * (1 if y > -3.4 else .6)) for x in np.linspace(-1.15, 1.15, 7 - 2 * d)] for y in (-4.24, -3.8, -3.3, -2.8)][::-1]), "basura"); ba = cara_afuera(ba, (0, -3.4, -5)); ba.C[..., 2] -= .28; o["basura"] = (ba, corre("serv_carga", (0, 0, .42)) + subir)
    # el elevador: eje en el labio, dos brazos y el peine
    e = V([0, -4.50, 1.20]); el = redondo((-.95, *e[1:]), (.95, *e[1:]), .035, "gris", 8)
    for x in (-.70, 0, .70): el = el.mas(ext([(-4.46, 1.24), (-4.53, 1.24), (-4.60, .98), (-4.60, .70), (-4.55, .70), (-4.53, .96)], x - .03, x + .03, "naranja"))
    pe = bulto((0, -4.63, .84), (.92, .025, .08), "naranja").mas(bulto((0, -4.63, .62), (.92, .02, .03), "negro"), *[bulto((x, -4.66, .945), (.018, .03, .035), "acero") for x in np.linspace(-.88, .88, 17 if d == 0 else 9)])
    gir = gira(e, BRAZO, 150); o["brazo"] = (el, gir + subir); o["peine"] = (pe, corre("serv_peine", (0, 0, .30)) + gir + subir)
    return o, p, ya, yf, 3.45, dict(faro=yf + .07, atras=-4.46, z_at=.74, x_at=1.06, trabajo=(0, -3.22, 3.30))


def lateral(d):
    """camion de carga lateral: 9,6 x 2,50 x 3,70 m, tres ejes; el brazo, del lado de la vereda (derecha), entre la cabina y la caja"""
    yf = 4.80; ya = [yf - 1.40, -1.55, -2.85]; p = cabina(yf, d); yb, y1, yc = -4.20, .60, 1.80; o = {}; H = (0, yb, 3.62); s = p["cab"].mas(cajon(yb, y1, 3.66, d), chasis(yf, ya, -4.3, d))
    # la tolva, abierta arriba, y el hueco del brazo
    x0, x1, z1, a, b = -1.24, .16, 2.50, y1 + .04, 2.92; t = NADA()
    for q in (((x0, b), (x0, a)), ((x1, a), (x1, b)), ((x1, b), (x0, b)), ((x0, a), (x1, a))): (u, v), (w, h) = q; f = quad((u, v, 1.06), (w, h, 1.06), (w, h, z1), (u, v, z1), mat=CAJA); f = cara_afuera(f, (.5 * (x0 + x1), .5 * (a + b), 1.8)); de = Sopa(f.C[:, ::-1] * [.97, 1, 1] , -f.N, np.broadcast_to(uvr("acero"), f.U.shape), np.full(len(f), SERV)); t = t.mas(f, de)
    t = t.mas(quad((x0, a, 1.12), (x1, a, 1.12), (x1, b, 1.12), (x0, b, 1.12), "gris_osc"), *[bulto(c, h, "amarillo") for c, h in (((x0, .5 * (a + b), z1), (.03, .5 * (b - a), .03)), ((x1, .5 * (a + b), z1), (.03, .5 * (b - a), .03)))], bulto((.70, .5 * (a + b), 1.02), (.54, .5 * (b - a), .035), "chapa"), bulto((.70, .5 * (a + b), .90), (.50, .07, .08), "gris_osc"))
    if d < 2: t = t.mas(quad((x0 - .012, 2.9, 1.5), (x0 - .012, .7, 1.5), (x0 - .012, .7, 1.75), (x0 - .012, 2.9, 1.75), "rayas"), *[bulto((.68, y, 1.075), (.50, .035, .02), "acero") for y in (yc - .28, yc + .28)])
    o["fijo"] = (s.mas(t), "")
    # el porton de descarga
    g = (ext([(yb, 3.62), (yb - .30, 3.40), (yb - .48, 2.4), (yb - .44, 1.3), (yb, 1.08)], -1.23, 1.23)); g = g.mas(Sopa((g.C * [.99, 1, .99] + [0, .015, .02])[:, ::-1], -g.N[:, ::-1], np.broadcast_to(uvr("gris_osc"), g.U.shape), np.full(len(g), SERV)) if d < 2 else NADA(), bulto((0, yb - .47, 1.75), (1.15, .03, .05), "gris"), quad((-1.1, yb - .462, 1.32), (1.1, yb - .462, 1.32), (1.1, yb - .47, 1.55), (-1.1, yb - .47, 1.55), "rayas")); o["porton"] = (g, gira(H, PORTON, 88)); s2 = bulto((0, yb - .30, .80), (1.20, .05, .12), "gris").mas(luces_atras(yb - .36, d, .95, .80)); o["fijo"] = (o["fijo"][0].mas(s2), "")
    o["placa"] = (bulto((.5 * (x0 + x1), 2.82, 1.58), (.5 * (x1 - x0) - .05, .05, .44), "acero").mas(bulto((.5 * (x0 + x1), 2.76, 1.98), (.5 * (x1 - x0) - .05, .10, .02), "amarillo")), corre("serv_placa", (0, -1.75, 0)))
    ba = cara_afuera(pinta(*rejilla([[(x, y, 1.20 + .10 * math.sin(5 * x + 3 * y)) for x in np.linspace(x0 + .05, x1 - .05, 5 - d)] for y in np.linspace(a + .03, b - .03, 6 - d)]), "basura"), (0, 1.8, -5)); o["basura"] = (ba, corre("serv_carga", (0, 0, .85)))
    # el brazo: el mastil sale con el carro; la viga sube y vuelca; las pinzas cierran
    sale = corre("serv_brazo_sale", (2.0, 0, 0)); sube = corre("serv_brazo_sube", (0, 0, 2.25)); P = V([.40, yc, 1.10]); vu = gira_y(P, "serv_brazo_vuelca", -150); m = NADA()
    for y in (yc - .28, yc + .28): m = m.mas(bulto((.30, y, 2.25), (.055, .05, 1.20), "naranja", .01 if d == 0 else 0))
    m = m.mas(*[bulto((.30, yc, z), (.045, .28, .05), "naranja") for z in (1.12, 2.3, 3.42)], bulto((.42, yc, 1.11), (.22, .34, .04), "gris_osc"), redondo((.24, yc, 1.1), (.24, yc, 3.3), .035, "plata", 8)); o["mastil"] = (m, sale)
    o["carro"] = (bulto((.375, yc, 1.10), (.03, .36, .16), "gris_osc").mas(redondo((.40, yc - .40, 1.10), (.40, yc + .40, 1.10), .045, "plata", 8)), sube + sale)
    o["viga"] = (bulto((.46, yc, 1.10), (.05, 1.02, .07), "naranja", .015 if d == 0 else 0).mas(bulto((.515, yc, .72), (.02, .70, .05), "negro"), *[bulto((.49, yc + q, .90), (.03, .04, .20), "naranja") for q in (-.5, .5)]), vu + sube + sale)
    for n, l in (("pinza_a", -1), ("pinza_b", 1)):
        y = yc + l * 1.09; q = bulto((.80, y, 1.10), (.36, .035, .065), "naranja", .01 if d == 0 else 0).mas(bulto((1.10, y - l * .05, 1.055), (.075, .035, .02), "acero"), bulto((1.03, y - l * .05, 1.10), (.015, .035, .06), "acero"), bulto((1.17, y - l * .05, 1.10), (.015, .035, .06), "acero")); o[n] = (q, corre("serv_pinza", (0, -l * .08, 0)) + vu + sube + sale)
    return o, p, ya, yf, 3.70, dict(faro=yf + .07, atras=yb - .40, z_at=.80, x_at=.95, trabajo=(1.0, y1 + .02, 3.30))


# donde toma cada tacho, en el camion (con todo en 0) y en el tacho; el resto es mover las variables
ENGANCHES = {
    "recolector_a": {"toma": "peine (eje serv_brazo, altura serv_peine)", "punto_en_reposo": [0, -4.66, .98], "z_del_borde": ".98 + .30 * serv_peine", "lugares_x": {"tacho_240": [-.42, .42], "contenedor_1100": [0]}, "eje_del_volteo": [0, -4.50, 1.20], "grados": 150, "tachos": ["tacho_240", "contenedor_1100"], "rumbo_del_tacho": "igual al del camion", "ayudantes": [[-.98, -4.56, .46], [.98, -4.56, .46]]},
    "recolector_b": {"toma": "dos pinzas a los pernos de los costados", "punto_en_reposo": [1.10, 1.80, 1.10], "x_con_brazo": "1.10 + 2.0 * serv_brazo_sale", "z_con_brazo": "1.10 + 2.25 * serv_brazo_sube", "eje_del_volteo": [.40, 1.80, 1.10], "grados": 150, "tachos": ["contenedor_3200"], "rumbo_del_tacho": "su cara +y mira al camion: el rumbo del camion menos 90 grados"},
    "tacho_240": {"punto": [0, .365, .98], "capacidad_l": 240}, "contenedor_1100": {"punto": [0, .535, 1.18], "capacidad_l": 1100}, "contenedor_3200": {"pernos": [[-.98, 0, 1.10], [.98, 0, 1.10]], "punto": [0, 0, 1.10], "capacidad_l": 3200}}
CAMIONES = dict(recolector_a=(trasera, "Recolector de carga trasera", "Rear-loading refuse truck", 14500, 176, 90, 145000, 3.45), recolector_b=(lateral, "Recolector de carga lateral", "Side-loading refuse truck", 16500, 206, 90, 198000, 3.70))


def rueda_simple(R, l, k=9):
    """para lejos: la goma y el disco de la llanta, 34 triangulos"""
    s = pinta(*torno((0, 0, 0), (1, 0, 0), [(-.30, R), (0, R)], k), "goma").mas(pinta(*disco((0, 0, 0), (1, 0, 0), R, k), "goma"), pinta(*disco((.008, 0, 0), (1, 0, 0), .56 * R, k), "llanta")); s = cara_afuera(s, (-.15, 0, 0)); return s if l > 0 else s.espejo()


def sin_chicas(s, n):
    """tira las piezas mas chicas (por la superficie de cada isla) hasta que queden n triangulos: reducir cajas las rompe"""
    from importa import islas
    k = islas(s.C); a = np.linalg.norm(np.cross(s.C[:, 1] - s.C[:, 0], s.C[:, 2] - s.C[:, 0]), axis=1); u = np.unique(k); por = V([a[k == i].sum() / (k == i).sum() for i in u]); o = np.ones(len(s), bool)
    for i in u[np.argsort(por)]:
        if o.sum() <= n: break
        o[k == i] = False
    return s[o]


def silueta(s, yf, yb, ya, lateral):
    """la cabina y la caja de lejos: el perfil sale de las mallas del nivel 2, a tiros desde arriba y desde abajo"""
    from importa import arbol, tiro
    b = arbol(s); arr = lambda y: max([p[2] for x in (0, .6, 1.12, 1.2) if (p := tiro(b, (x, y, 6), (0, 0, -1), 9.)) is not None], default=None); aba = lambda y: (lambda p: p[2] if p is not None and p[2] < 1.6 else .95)(tiro(b, (1.15, y, .55), (0, 0, 1), 9.))
    ys = np.linspace(ya + .03, yb - .05, 60); z = np.array([v if (v := arr(y)) is not None else np.nan for y in ys]); m = z > 1.5; ys, z = ys[m], z[m]; el = [0, len(ys) - 1]
    while len(el) < (9 if lateral else 7):
        f = np.abs(np.interp(ys, ys[el], z[el]) - z); f[el] = 0
        if f.max() < .05: break
        el = sorted(el + [int(f.argmax())])
    ab = [aba(ys[0]), 1.0]; return cj((0, yf - .875, 1.68), (1.22, .86, 1.09)).mas(ext([(ys[0], ab[0]), (ys[-1], ab[1])] + [(ys[i], z[i]) for i in el[::-1]], -1.24, 1.24))


def un_camion(a):
    fn, es, en, masa, kw, tope, precio, alto = CAMIONES[a]; cu = {n: 0 for n in range(4)}; cfg = [f"{B.PRO.split(';')[0]}: {en}\n\n[CTC]\nColorscheme\nTexture\\serv_recolectores\n0\n\n[CTCTexture]\nserv_camion\nserv_camion.dds\n\n[CTCTexture]\ncoche_gente\ncoche_gente.dds\n\n[LOD]\n0.01\n"]; n1 = []
    def malla(nom, m, nivel, *extra, ver=None, cuenta=True):
        m = m if isinstance(m, Malla) else m.malla(); _, tr, tx = o3d(os.path.join(B.SAL, "model", f"{a}_{nom}.o3d"), m); cu[nivel] += tr if cuenta else 0; v, q = ver or ("coche_nivel", nivel); cfg.append(f"\n[mesh]\n{a}_{nom}.o3d\n" + "".join(B.matl(x) for x in tx) + f"\n[visible]\n{v}\n{q}\n" + "".join(extra)); nivel == 1 and ver is None and n1.append((f"{a}_{nom}.o3d", tx))
    R, an = .50, .30; o, p, ya, yf, _, lz = fn(0); t = NS(archivo=a, es=es, en=en, clase="recolector", ancho=2.5, largo=yf - lz["atras"], alto=alto, batalla=ya[0] - .5 * (ya[1] + ya[2]), trocha=2.06, rueda=R, masa=masa, kw=kw, tope=tope, precio=precio, extra=(), talla=1., piso=1.14, volante=V([-.62, yf - .66, 1.86]), incl=48., hip=[V([-.62, yf - 1.30, 1.56]), V([.62, yf - 1.30, 1.56])], puertas=2)
    luz = B.luz; L = ""
    for l in (1, -1): g = "R" if l > 0 else "L"; L += luz((l * .90, lz["faro"], .60), 1, (255, 244, 220), .24, "AI_Light", 1) + luz((l * 1.13, lz["faro"], .60), 1, (255, 150, 10), .12, f"coche_guino_{g}", .9) + luz((l * lz["x_at"], lz["atras"], lz["z_at"]), -1, (255, 14, 8), .14, "AI_Light", .6) + luz((l * lz["x_at"], lz["atras"], lz["z_at"] + .06), -1, (255, 14, 8), .24, "AI_Brakelight", 1) + luz((l * (lz["x_at"] + .12), lz["atras"], lz["z_at"]), -1, (255, 150, 10), .14, f"coche_guino_{g}", .9)
    def eje(e, l, k): return rueda(R, an if e == 0 else .27, e > 0, k, l).corre((l * (1.22 - .5 * (an if e == 0 else .27)), ya[e], R))
    bis = [(V([l * 1.20, yf - .30, 0]), l) for l in (-1, 1)]
    for n in (0, 1):
        if n: o, p, *_ = fn(1)
        x = "m" * n
        for k, (s, q) in o.items(): malla(x + k, s, n, q, *([L] if k == "fijo" else []))
        for j, (h, l) in enumerate(bis): q = B.anim(h, "anim_rot", f"coche_puerta_{j}", l * 62, ("y", -90)); malla(f"{x}p{j}", p[f"pu{j}"], n, q); malla(f"{x}v{j}", p[f"vp{j}"], n, q)
        malla(x + "volante", p["volante"].corre(t.volante), n, B.anim(t.volante, "anim_rot", "Axle_Steering_0_L", 860, ("x", t.incl), ("z", 90)))
        for e, y in enumerate(ya):
            for l, g in ((1, "R"), (-1, "L")):
                h = (l * 1.07, y, R); q = B.anim(h, "anim_rot", f"Wheel_Rotation_{e}_{g}", 57.2958) + (B.anim(h, "anim_rot", f"Axle_Steering_0_{g}", 57.2958, ("y", 90)) if e == 0 else ""); malla(f"{x}r{e}{g}", eje(e, l, 20 if n == 0 else 8), n, q)
        if n == 0:
            for k in range(2):
                for quien in ((1, 2) if k == 0 else (2,)): malla(f"g{k}_{quien}", persona(t, 0, k, quien), 0, ver=(f"coche_ver_{k}", quien if k == 0 else 1), cuenta=quien != 2 or k > 0)
        else: [malla(f"mg{k}", persona(t, 1, k, 1 + k), 1, ver=(f"coche_ver_{k}", 11)) for k in range(2)]
        malla(x + "vidrio", p["vid"], n)
    # (el tablero con sus relojes, solo en el que maneja el jugador: apunta a sus ojos, por encima del centro del volante)
    c = V([-.62, yf - .48, 1.85]); nn = unit(V([-.62, yf - 1.30, 2.34]) - c); pl, ags = relojes.tablero((c, V([0, nn[2], -nn[1]]), nn, .30, .13), a + ".ovh", tope)
    malla("relojes", pl.mas(bulto(c + [0, .055, -.075], (.17, .045, .125), "negro", .015), bulto((-.62, yf - .455, 1.60), (.17, .075, .165), "negro", .02)), 0, ver=("coche_cuerpo", 2), cuenta=False)
    for k, (m, q, inc, var, gr) in enumerate(ags): malla(f"aguja{k}", m, 0, B.anim(q, "anim_rot", var, gr, ("x", inc), ("z", 90)), ver=("coche_cuerpo", 2), cuenta=False)
    osc = lambda s: Sopa(s.C, s.N, np.broadcast_to(uvr("vidrio"), s.U.shape), np.full(len(s), SERV)); o, p, *_ = fn(2); m2 = NADA().mas(*[s for k, (s, _) in o.items()], *[p[k] for k in ("pu0", "pu1")], *[osc(p[k]) for k in ("vid", "vp0", "vp1")]); rs = NADA().mas(*[rueda_simple(R, l).corre((l * 1.21, y, R)) for y in ya for l in (1, -1)]); rs6 = NADA().mas(*[rueda_simple(R, l, 7).corre((l * 1.21, y, R)) for y in ya for l in (1, -1)]); m2 = sin_chicas(m2, 1000 - len(rs)).mas(rs)
    m2, h0, h1 = espaldas.tapa(m2, 1250); print("COCHE", a, f"huecos de lejos {h0:.1f} -> {h1:.1f} %"); malla("l", m2, 2, L); yb = yf - 1.75; q = silueta(m2, yf, yb, lz["atras"], fn is lateral).mas(bulto((0, yf - .012, 2.05), (1.05, .02, .44), "vidrio"), *[bulto((l * 1.222, yf - .80, 2.05), (.01, .40, .42), "vidrio") for l in (-1, 1)], bulto((0, 0, .85), (.5, 4.2, .15), "negro"), rs6); malla("lejos", q, 3, L)
    y = yf - .95; luces, lejos, flash = {}, {}, []
    for v, l in (("serv_baliza_A", -1), ("serv_baliza_B", 1)): luces[v] = pinta(*torno((l * .85, y, 2.82), (0, 0, 1), [(0, .075), (.13, .070), (.16, .04), (.165, 0)], 12), "b_ambar", BALIZA, X.B); luces[v] = cara_afuera(luces[v], (l * .85, y, 2.86)); lejos[v] = bulto((l * .85, y, 2.90), (.07, .07, .08), "b_ambar", mat=BALIZA, D=X.B); flash += [(v, V([l * .85, y, 2.91]), d_, (255, 160, 30), .45) for d_ in (1, -1)]
    luces["serv_trabajo"] = bulto(lz["trabajo"], (.12, .05, .05), "b_blanco", .01, mat=BALIZA, D=X.B); lejos["serv_trabajo"] = bulto(lz["trabajo"], (.12, .05, .05), "b_blanco", mat=BALIZA, D=X.B); flash.append(("serv_trabajo", V(lz["trabajo"]) + [0, -.07, 0], -1, (255, 250, 235), .4))
    B.txt(f"model/{a}.cfg", "".join(cfg)); agrega(t, cu, luces, flash, lejos); ov = B.ovh; B.sonido = lambda q: "diesel"; ov(t, t.hip, ya)
    s = f"{B.PRO.split(';')[0]}\n\n[friendlyname]\nFeditor {en}\n\n[groups]\n2\nFeditor\nService\n\n[CTC]\nColorscheme\nTexture\\serv_recolectores\n0\n\n[CTCTexture]\nserv_camion\nserv_camion.dds\n"; q = lambda lod, ms: f"\n[LOD]\n{lod}\n" + "".join(f"\n[mesh]\n{f}\n" + "".join(B.matl(x).split("\n[matl_lightmap]")[0] for x in tx) for f, tx in ms); B.txt(a + ".sco", s + q(.05, n1) + q(.005, [(f"{a}_l.o3d", o3d_tex(f"{a}_l.o3d"))]) + f"\n[collision_mesh]\n{a}_lejos.o3d\n")
    F = B.F; lin = [f"coche {a}.ovh recolector {F(t.ancho)} {F(t.largo)} {F(t.alto)} {F(t.batalla)} {F(t.trocha)} {F(R)} {masa} {kw} {tope} {precio} {round(precio * .0032 / 5) * 5} " + " ".join(str(cu[n]) for n in range(4)), f"es {es}", f"en {en}"] + [f"asiento {F(h[0])} {F(h[1])} {F(h[2])} 0 10 {k}" for k, h in enumerate(t.hip)] + [f"puerta {j} {F(h[0])} {F(h[1])} 0 0.98 1.03 2.62 {l} 62 0" for j, (h, l) in enumerate(bis)]
    open(os.path.join(B.SAL, f"_{a}.txt"), "w", encoding="utf-8").write("servicio\n" + "\n".join(lin) + "\n"); print("COCHE", a, *[cu[n] for n in range(4)], flush=True)


def o3d_tex(n): _, _, _, t, m = lee_o3d(os.path.join(B.SAL, "model", n)); return [TEXTURA[i] for i in sorted(set(m.tolist()))]


# ------------------------------------------------------------------ los tachos: el origen en el piso, al medio; +y es la cara por donde los toma el camion
def tronco(w0, d0, w1, d1, z0, z1, frente, lado, y0=0., y1=0.):
    """un balde de boca mas ancha: medios anchos abajo (w0, d0) y arriba (w1, d1)"""
    A = [(-w0, y0 - d0, z0), (w0, y0 - d0, z0), (w0, y0 + d0, z0), (-w0, y0 + d0, z0)]; C = [(-w1, y1 - d1, z1), (w1, y1 - d1, z1), (w1, y1 + d1, z1), (-w1, y1 + d1, z1)]; o = NADA()
    for i, n in enumerate((frente, lado, frente, lado)): j = (i + 1) % 4; o = o.mas(quad(A[i], A[j], C[j], C[i], n))
    return o.mas(quad(A[3], A[2], A[1], A[0], "gris_osc"))
def dentro(s, k=.985): c = V([0, 0, 0]); return Sopa((s.C * [k, k, 1])[:, ::-1], -s.N[:, ::-1], np.broadcast_to(uvr("negro"), s.U.shape), s.M)


def dos(s): return s.mas(Sopa(s.C[:, ::-1], -s.N[:, ::-1], s.U[:, ::-1], s.M))


def tacho_240(d):
    b = tronco(.225, .27, .285, .335, .09, .98, "tacho", "tacho_lado", 0, .0); o = b.mas(dentro(b[:8]), bulto((0, .35, .965), (.29, .022, .025), "verde_osc"), bulto((0, -.35, .965), (.29, .022, .025), "verde_osc"), quad((-.2725, -.3215, .80), (.2725, -.3215, .80), (.2725, .3215, .80), (-.2725, .3215, .80), "basura"))
    if d < 2: o = o.mas(*[cara_afuera(pinta(*torno((l * .255, -.27, .10), (1, 0, 0), [(-.025, 0), (-.025, .095), (.025, .095), (.025, 0)], 12 - 5 * d), "goma"), (l * .255, -.27, .10)) for l in (-1, 1)], redondo((-.24, -.27, .10), (.24, -.27, .10), .012, "acero", 5), redondo((-.24, -.42, .98), (.24, -.42, .98), .016, "verde_osc", 6), *[bulto((l * .24, -.385, .985), (.015, .04, .018), "verde_osc") for l in (-1, 1)], bulto((0, .25, .045), (.17, .05, .045), "verde_osc"))
    t = bulto((0, .005, 1.015), (.295, .375, .022), "tapa", .015 if d == 0 else 0).mas(bulto((0, .02, 1.05), (.22, .28, .015), "tapa", .012) if d == 0 else NADA()); return o, t, V([0, -.37, 1.0])
def contenedor_1100(d):
    b = tronco(.60, .43, .68, .50, .22, 1.18, "conten", "conten_lado"); o = b.mas(dentro(b[:8]), bulto((0, .52, 1.165), (.69, .025, .03), "verde_osc"), bulto((0, -.52, 1.165), (.69, .025, .03), "verde_osc"), *[bulto((l * .69, 0, 1.165), (.02, .50, .03), "verde_osc") for l in (-1, 1)], quad((-.663, -.485, .98), (.663, -.485, .98), (.663, .485, .98), (-.663, .485, .98), "basura"))
    if d < 2: o = o.mas(*[cara_afuera(pinta(*torno((x * .50, y * .33, .10), (1, 0, 0), [(-.025, 0), (-.025, .10), (.025, .10), (.025, 0)], 12 - 5 * d), "goma"), (x * .50, y * .33, .10)).mas(bulto((x * .50, y * .33, .19), (.05, .06, .03), "acero")) for x in (-1, 1) for y in (-1, 1)], *[redondo((l * .70, 0, 1.02), (l * .76, 0, 1.02), .022, "acero", 6) for l in (-1, 1)])
    a = np.linspace(0, math.pi, 9 - 3 * d); t = lamina([(-.52 * math.cos(q), 1.20 + .15 * math.sin(q)) for q in a], -.69, .69, "tapa"); per = [(-.52 * math.cos(q), 1.20 + .15 * math.sin(q)) for q in a]; t = t.mas(ext(per, -.692, -.69, "tapa", False), ext(per, .69, .692, "tapa", False)); return o, t, V([0, -.52, 1.20])
def contenedor_3200(d):
    b = tronco(.84, .62, .92, .72, .06, 1.42, "conten", "conten_lado"); o = b.mas(dentro(b[:8]), *[bulto((0, l * .73, 1.40), (.94, .02, .04), "verde_osc") for l in (-1, 1)], *[bulto((l * .93, 0, 1.40), (.02, .72, .04), "verde_osc") for l in (-1, 1)], quad((-.9035, -.70, 1.15), (.9035, -.70, 1.15), (.9035, .70, 1.15), (-.9035, .70, 1.15), "basura"))
    for l in (-1, 1): o = o.mas(redondo((l * .89, 0, 1.10), (l * 1.045, 0, 1.10), .035, "acero", 10 - 3 * d), bulto((l * .905, 0, 1.10), (.02, .12, .12), "gris"))
    if d < 2: o = o.mas(*[bulto((x * .7, y * .52, .03), (.10, .10, .03), "negro") for x in (-1, 1) for y in (-1, 1)], bulto((0, .80, .22), (.32, .06, .02), "chapa"), *[bulto((l * .28, .74, .22), (.02, .08, .02), "gris") for l in (-1, 1)])
    per = [(-.73, 1.44), (-.55, 1.68), (-.10, 1.76), (.35, 1.70), (.73, 1.44)]; t = lamina(per, -.93, .93, "tapa"); t = t.mas(ext(per, -.932, -.93, "tapa", False), ext(per, .93, .932, "tapa", False), bulto((0, .60, 1.60), (.40, .03, .04), "naranja") if d < 2 else NADA()); return o, t, V([0, -.73, 1.44])
def cesto_vereda(d):
    k = 12 - 4 * d; a = np.linspace(0, 2 * math.pi, k + 1); G = V([[(r * math.cos(q), r * math.sin(q), z) for q in a] for r, z in ((.165, .42), (.205, .92))]); P, T = rejilla(G); C = P[T]; U = V([[j / k, 1 - i] for i in range(2) for j in range(k + 1)]) * [2, 1]; U = (U[T] - np.floor(U[T].mean(1, keepdims=True))).clip(0, 1); s = cara_afuera(Sopa(C, normales(C, 60), uvr("cesto", U), np.full(len(C), SERV)), (0, 0, .7)); o = s.mas(dentro(s, .97), cara_afuera(pinta(*disco((0, 0, .42), (0, 0, 1), .165, k), "verde_osc"), (0, 0, 1)), cara_afuera(pinta(*disco((0, 0, .80), (0, 0, 1), .19, k), "basura"), (0, 0, 0)), dos(pinta(*torno((0, 0, .92), (0, 0, 1), [(-.015, .20), (-.015, .222), (.015, .222), (.015, .20)], k), "verde_osc")), redondo((0, -.25, 0), (0, -.25, 1.12), .03, "verde_osc", 8 - 2 * d), *([bulto((0, -.225, z), (.03, .03, .02), "gris_osc") for z in (.5, .85)] if d < 2 else [])); return o, None, None


def tachos():
    for a, (fn, es, en) in dict(cesto_vereda=(cesto_vereda, "Cesto de vereda", "Litter bin"), tacho_240=(tacho_240, "Tacho con ruedas de 240 l", "Wheelie bin 240 l"), contenedor_1100=(contenedor_1100, "Contenedor de 1100 l con ruedas", "Wheeled container 1100 l"), contenedor_3200=(contenedor_3200, "Contenedor grande de 3200 l", "Large container 3200 l")).items():
        s = f"Tacho del editor (Feditor), tools/own_cars; diseno propio\n\n[friendlyname]\nFeditor {en}\n\n[groups]\n2\nFeditor\nService\n\n[varnamelist]\n1\nscript\\serv_tacho_varlist.txt\n"; n = []
        for d, lod in ((0, .10), (1, .03), (2, .004)):
            o, t, h = fn(d); s += f"\n[LOD]\n{lod}\n"; n.append(0)
            for k, m, q in (("", o, ""), ("_tapa", t, gira(h, "serv_tapa", -115) if h is not None else "")):
                if m is None: continue
                _, tr, tx = o3d(os.path.join(B.SAL, "model", f"{a}{k}_{d}.o3d"), m.malla()); n[-1] += tr; s += f"\n[mesh]\n{a}{k}_{d}.o3d\n" + "".join(f"\n[matl]\n{x}\n0\n" for x in tx) + q
        B.txt(a + ".sco", s + f"\n[collision_mesh]\n{a}_2.o3d\n"); print("TACHO", a, *n, flush=True)
    B.txt("script/serv_tacho_varlist.txt", "serv_tapa\n")


def todo(ARG):
    for a in CAMIONES:
        if len(ARG) < 2 or a in ARG[1:]: un_camion(a)
    if len(ARG) < 2 or "tachos" in ARG[1:]: tachos()
    json.dump(ENGANCHES, open(os.path.join(ARG[0], "enganches.json"), "w", encoding="utf-8"), indent=1, ensure_ascii=False)
