"""La carroceria: dos mallas base (la caja de abajo y la cabina) que Blender alisa, y sobre ellas las puertas, los vidrios y los detalles.
Formas: las superficies de un tipo, iguales para todos los niveles. arma(F, n): las mallas del nivel n (0 cerca .. 3 lejos)."""
import math
import numpy as np
from forma import *
from superficie import *

# por fila de abajo hacia arriba (parte del alto): cuanto se mete el costado, y cuanto se atrasan el frente y la cola (m)
FILAS = (0, .10, .30, .52, .72, .87, 1)
COSTADO = dict(moderna=(.090, .034, .022, .036, .0, .014, .062), musculo=(.10, .035, .022, .040, .0, .010, .075), recta=(.06, .025, .012, .010, .0, .006, .035), vieja=(.075, .045, .030, .014, .0, .008, .045), chapa=(.05, .02, .01, .008, .004, .004, .018))
MORRO = dict(moderno=(.10, .02, .0, .010, .028, .055, .115), recto=(.09, .02, .0, .008, .012, .025, .075), cuna=(.05, .0, .015, .06, .13, .22, .36), viejo=(.07, .05, .04, .03, .015, .01, .045), van=(.08, .01, .0, .02, .05, .10, .18), corto=(.09, .015, .0, .02, .05, .10, .20))
POPA = dict(moderna=(.14, .03, .0, .025, .05, .035, .06), recta=(.09, .02, .0, .01, .015, .02, .035), vieja=(.10, .06, .04, .02, .01, .015, .05), cola=(.16, .05, .0, .03, .07, .03, .03))
ANG, PASO = (18, 27, 42, 75), (.42, .70, 1.4, 2.4); ANGF, PASOF = (20, 40, 62, 90), (.22, .45, .8, 2.0); FINO = (.055, .16, .5, 2)


def suave(x): x = np.clip(x, 0, 1); return x * x * (3 - 2 * x)


class Formas:
    def __init__(s, t):
        s.t = t; W, L = t.ancho / 2, t.largo; s.yF, s.yR = L / 2, -L / 2; s.eje_d = s.yF - t.voladizo; s.eje_t = s.eje_d - t.batalla; s.Ra = t.rueda + t.arco; s.yA, s.yAt, s.yDt, s.yD = s.yF - t.cofre, s.yF - t.techo_a, s.yF - t.techo_b, s.yF - t.cola
        s.pA = min(s.yA - t.parante, s.eje_d - s.Ra - .05); hip = s.pA - (.98 if t.clase != "furgoneta" else .82); s.cadera_y = hip; s.pB = hip - .18 if t.puertas == 4 else hip - .36; s.pC = max(s.pB - .94, s.yD + .10, s.eje_t - .28) if t.puertas == 4 else None
        if "corrediza" in t.extra: s.pC = s.pB - 1.05
        s.abajo(); s.arriba()

    def ancho(s, y): m = 0; y = np.asarray(y, float); return s.t.ancho / 2 * (1 - .060 * suave((y - m) / (s.yF - m)) ** 2 - .050 * suave((m - y) / (m - s.yR)) ** 2)
    def zt(s, y):
        """el alto del borde de la caja (la cintura)"""
        t = s.t; q = [(s.yR, t.z_cola - .01), (max(s.yD, s.yR + .12), t.z_cola), (.5 * (s.yA + s.yD), t.z_cintura), (s.yA, t.z_cofre), (.45 * s.yA + .55 * s.yF, .40 * t.z_trompa + .60 * t.z_cofre), (s.yF, t.z_trompa)]; return np.interp(y, *zip(*q))

    def abajo(s):
        t = s.t; e = 4; fx = np.array([0, .40, .74, .94, 1.0]); u = np.array([0, .10, .38, .72, 1.0]); q = np.array([0, 0, .03, .27, 1.0]); y1, y2 = s.yF - t.esquina, s.yR + t.esquina_t
        lados = [y1, y1 - .17]
        for y in (s.eje_d, s.eje_d - s.Ra - .12, .5 * (s.eje_d + s.eje_t), s.eje_t + s.Ra + .12, s.eje_t, y2 + .17):
            if y < lados[-1] - .13 and y > y2 + .13: lados.append(y)
        lados = np.array(lados + [y2]); m = len(lados) - 1; f = np.array(FILAS); cs, mo, po = (np.array(d[k]) for d, k in ((COSTADO, t.seccion), (MORRO, t.morro), (POPA, t.popa))); R = len(f); B = np.zeros((2 * e + 1 + m, R, 3)); C = len(B)
        def col(c, x, y, z0, z1, dx, dy): B[c, :, 0] = np.maximum(x - dx, 0); B[c, :, 1] = y - dy; B[c, :, 2] = z0 + f * (z1 - z0)
        for i in range(e + 1):
            k = 1 if i < 4 else .5; w = [0, 0, .15, .8, 1][i]; col(i, s.ancho(y1) * fx[i], s.yF - t.nariz * u[i] - t.esquina * q[i] * (1 - 0 * k), t.despeje + .02, s.zt(s.yF - t.nariz * u[i]) - (.012 if i > 2 else 0), cs * w, mo * k)
            col(C - 1 - i, s.ancho(y2) * fx[i], s.yR + .8 * t.nariz * u[i] + t.esquina_t * q[i], t.despeje + .05, s.zt(s.yR), cs * w, -po * k)
        for j in range(1, m): col(e + j, s.ancho(lados[j]), lados[j], t.despeje, s.zt(lados[j]), cs, 0)
        D = np.zeros((e + 1, m + 1, 3)); T = B[:, -1]
        for i in range(e + 1):
            for j in range(m + 1):
                a = T[e + j]; w1, w2 = max(0, 1 - j / 2.0), max(0, 1 - (m - j) / 2.0); y = a[1] + (T[i, 1] - T[e, 1]) * w1 * .8 + (T[C - 1 - i, 1] - T[C - 1 - e, 1]) * w2 * .8; D[i, j] = (a[0] * fx[i] / fx[-1], y, a[2] + t.corona * 1.15 * (1 - fx[i] ** 2.2) * min(1, .55 * j, .55 * (m - j)))
        s.L = L = Caja(B, D, e, [(4, e, C - 1 - e, t.linea), (-1, 0, C - 1, t.filo)]); kx = t.ancho / 2 / L.P[..., 0].max(); a, b = L.P[..., 1].min(), L.P[..., 1].max(); L.ajusta(lambda P: np.column_stack([P[:, 0] * kx, s.yR + (P[:, 1] - a) * (s.yF - s.yR) / (b - a), P[:, 2]])).listo(3)
        def arco(P):
            d = 0
            for y in (s.eje_d, s.eje_t): r = np.hypot(P[:, 1] - y, P[:, 2] - t.rueda); d = d + t.ensanche * np.exp(-(np.maximum(r - s.Ra - .012, 0) / .055) ** 2) * suave((P[:, 2] - t.rueda + .12) / .2) * suave((P[:, 0] - .30 * t.ancho) / .1)
            return d
        L.bulto = [arco]; s.sL = lambda y, z=.55: float(L.s_y(y, z)[0]); s.despeje_s = lambda S: L.base(S)
        if t.extra and "nervio" in t.extra: pass

    def arriba(s):
        t = s.t; L = s.L; e = 4; fx = np.array([0, .44, .80, .955, 1.0]); vs = np.array([0, .30, .62, .88, 1.0]); m0 = .5 * (s.yAt + s.yDt); h = max(s.yAt - m0, .1); borde = L.P[:, -1]; k = slice(L.e * K, (L.e + L.m) * K + 1); xb = lambda y: float(np.interp(-y, -borde[k, 1], borde[k, 0])) - t.hombro
        tapa = lambda x, y: float(L.arriba(x, y)[0][0, 2]); zr = lambda y: t.alto - t.corona - (.045 if t.alto < 1.75 else .02) * abs((y - m0) / h) ** 2.2 - .025 * max(0, -(y - m0) / h) ** 2
        ap = min(.5 * (s.yAt - s.yDt), .10); lados = [(s.yA, s.yAt), (s.yA - .13, s.yAt - ap * .8)]; fin = [(s.yD + .12, s.yDt + ap * .8), (s.yD, s.yDt)]; lim = (fin[0][1] + .12, lados[1][1] - .12)
        medios = [.5 * (lados[1][0] + s.pB), s.pB] + ([s.pC] if s.pC and s.pC > s.yD + .24 else []); medios += [.5 * (medios[-1] + fin[0][0])] if medios[-1] - fin[0][0] > .7 else []
        for y in medios:
            if lados[-1][0] - .1 > y > fin[0][0] + .1: f = (y - fin[0][0]) / (lados[1][0] - fin[0][0]); yt = np.clip(y, *lim) if lim[0] < lim[1] else sum(lim) / 2; yt = .75 * yt + .25 * (fin[0][1] + f * (lados[1][1] - fin[0][1])); lados.append((y, min(yt, lados[-1][1] - .06)))
        lados += fin; m = len(lados) - 1; R = len(vs); B = np.zeros((2 * e + 1 + m, R, 3)); C = len(B); ca, cd = .15, .13
        def col(c, x0, y0, z0, x1, y1, z1, bx=0.0, by=0.0): B[c, :, 0] = np.maximum(x0 + (x1 - x0) * vs ** 1.25 + bx * 4 * vs * (1 - vs), 0); B[c, :, 1] = y0 + (y1 - y0) * vs + by * 4 * vs * (1 - vs); B[c, :, 2] = z0 + (z1 - z0) * vs
        for j, (yb, yt) in enumerate(lados): col(e + j, xb(yb), yb, tapa(xb(yb), yb) - .05, xb(np.clip(yb, s.yD + .1, s.yA - .1)) - t.tumba * (1 + .12 * (yt - m0) ** 2), yt, zr(yt), .012)
        for i in range(e):
            for c, cc, yb, yt, comba, ct, sg in ((i, e, s.yA, s.yAt, ca, .06, 1), (C - 1 - i, C - 1 - e, s.yD, s.yDt, -cd * .8, -.05, -1)):
                g = 1 - fx[i] ** 2.2; y0 = yb + comba * g; y0 = max(y0, s.yR + .035) if sg < 0 else y0; x0, x1 = B[cc, 0, 0] * fx[i], B[cc, -1, 0] * fx[i]; col(c, x0, y0, tapa(x0, y0) - .05, x1, yt + ct * g, zr(yt) + t.corona * .55 * g, 0, .018 * sg)
        fr = B[:, -1]; D = np.zeros((e + 1, m + 1, 3))
        for i in range(e + 1):
            for j in range(m + 1): a = fr[e + j]; w = suave(min(j, m - j) / 1.5); y = a[1] + (fr[i, 1] - fr[e, 1]) * max(0, 1 - j / 2) + (fr[C - 1 - i, 1] - fr[C - 1 - e, 1]) * max(0, 1 - (m - j) / 2); D[i, j] = (a[0] * fx[i], y, a[2] + t.corona * (.55 + .45 * w) * (1 - fx[i] ** 2.4))
        s.H = H = Caja(B, D, e, [(-1, 0, C - 1, .12)] + [(0, 0, 0, 0)][:0]); zm = max(H.TP[..., 2].max(), H.P[..., 2].max()); zc = t.z_cintura + .02; H.ajusta(lambda P: np.column_stack([P[:, 0], P[:, 1], P[:, 2] + (t.alto - zm) * np.clip((P[:, 2] - zc) / (zm - zc), 0, 1.2)])).listo(2)
        S = np.linspace(0, H.S, 90); S = np.unique(np.concatenate([S, H.s[::K]])); Z = L.tope(np.clip(S * L.S / H.S, 0, L.S)) + .01
        for _ in range(5): P = H.en(S, Z)[0]; Z = L.arriba(P[:, 0], P[:, 1])[0][:, 2]
        s.bS, s.bZ, s.bP = S, Z, np.column_stack([P[:, :2], Z]); s.tZ = H.tope(S); s.base = lambda q: np.interp(q, S, Z); s.tope = lambda q: np.interp(q, S, s.tZ); k1, k2 = np.searchsorted(S, [H.E1, H.E2]); s.sH = lambda y: float(np.interp(-y, np.maximum.accumulate(-s.bP[k1:k2, 1]), S[k1:k2])); s.v = lambda q, v: s.base(q) + (s.tope(q) - s.base(q)) * v

    # lo que usan el interior y las cuentas de afuera
    def medio(s, y, z=None): S = s.sL(y); return float(s.L.en(S, s.L.tope(S)[0] - .02 if z is None else z)[0][0, 0])
    def zc(s, y): S = s.sL(y); return float(s.L.tope(S)[0])
    def techo(s, y, x=0.0): return float(s.H.arriba(x, y)[0][0, 2])
    def cinta(s, a, b, v0, v1, n=5):
        """un pano de la cabina entre dos s y dos alturas (partes)"""
        q = np.linspace(a, b, n); return np.concatenate([np.column_stack([q, s.v(q, v0)]), np.column_stack([q[::-1], s.v(q[::-1], v1)])])


def par(m): return Malla().suma(m, m.espejo())
Z_ = lambda mat, celda=None, uv=None, hondo=0.0, pared="negro", rev=False: dict(mat=mat, celda=celda, uv=uv, hondo=hondo, pared=pared, rev=rev)


def emite(P2, T, w, z, sube, zonas, fijos=None, sal=None):
    """del dibujo plano a las mallas: {pano: Malla}. sube: (a, b) -> puntos, normales. fijos: {2D: (P, N)} de los bordes compartidos"""
    sal = {} if sal is None else sal; P, N = sube(P2[:, 0], P2[:, 1])
    if fijos is not None:
        F2, F3 = fijos
        for i, p in enumerate(P2):
            d = np.abs(F2 - p).sum(1); k = d.argmin()
            if d[k] < 2e-3: P[i] = F3[k]
    a, b, c = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]; mal = (np.cross(b - a, c - a) * N[T].mean(1)).sum(1) < 0; T = T.copy(); T[mal] = T[mal][:, [0, 2, 1]]
    for (pw, pz) in sorted(set(zip(w.tolist(), z.tolist()))):
        t = T[(w == pw) & (z == pz)]; q = zonas.get(pz) or Z_(PINTURA); m = sal.setdefault((pw, "v") if q["mat"] == VIDRIO else (pw, "m"), Malla()); us = np.unique(t); re = np.full(len(P), -1); re[us] = np.arange(len(us)); X = P[us] - N[us] * q["hondo"]; uv = None
        if q["uv"] is not None: x0, z0, x1, z1 = q["uv"]; uv = np.clip(np.column_stack([(P2[us, 0] - x0) / (x1 - x0), 1 - (P2[us, 1] - z0) / (z1 - z0)]), 0, 1); uv[:, 0] = 1 - uv[:, 0] if q["rev"] else uv[:, 0]
        m.pon(X, re[t], q["mat"], uv, q["celda"], N=N[us])
        if q["hondo"] != 0:
            e = bordes(t); e = e[~((P[e[:, 0], 0] < 1e-3) & (P[e[:, 1], 0] < 1e-3))]; A, B = P[e[:, 0]], P[e[:, 1]]; A2, B2 = A - N[e[:, 0]] * q["hondo"], B - N[e[:, 1]] * q["hondo"]; n = len(e); Q = np.concatenate([A, B, B2, A2]); i = np.arange(n); TT = np.concatenate([np.column_stack([i, i + n, i + 2 * n]), np.column_stack([i, i + 2 * n, i + 3 * n])]); m0 = sal.setdefault((pw, "m"), Malla()); m0.pon(Q, TT, PIEZAS if q["pared"] else PINTURA, None, q["pared"])
    return sal


def tira(p, w):
    """una linea (2D) hecha pano, de ancho w"""
    p = np.asarray(p, float); t = unit(np.gradient(p, axis=0)); n = np.column_stack([-t[:, 1], t[:, 0]]) * w / 2; return np.concatenate([p + n, (p - n)[::-1]])


def carta_abajo(F, n, puertas):
    """el dibujo de la caja: arcos, puertas, faros... -> carta, zonas, s del borde de arriba"""
    from detalles import frente, cola
    t, L = F.t, F.L; R = F.Ra; arcos = []; k = (15, 9, 6, 0)[n]
    if k:
        for e in (F.eje_d, F.eje_t):
            h = np.linspace(0, math.pi, k + 1); y, z = e + R * np.cos(h), t.rueda + R * np.sin(h); y = np.concatenate([[e + R], y, [e - R]]); z0 = L.base(np.array([F.sL(e + R, t.rueda), F.sL(e - R, t.rueda)])); z = np.concatenate([[z0[0]], z, [z0[1]]]); S = L.s_y(y, np.maximum(z, .02)); S[0], S[-1] = S[1], S[-2]; arcos.append(np.column_stack([S, z]))
    fijas = [F.sL(y, 9) for y in puertas]; St = L.pasos(ANG[n], PASO[n], fijas); lim = [(a[0, 0], a[-1, 0]) for a in arcos]; Sb = L.pasos(ANG[n], PASO[n], [x for l in lim for x in l] + ([L.s_y(F.pB, .3)[0]] if n == 0 else [])); bajo = []; i = 0
    for q in Sb:
        for j, l in enumerate(lim):
            if abs(q - l[0]) < 1e-5: bajo += list(arcos[j])
        if not any(l[0] - 1e-5 <= q <= l[1] + 1e-5 for l in lim): bajo.append((q, L.base(q)[0]))
    top = np.column_stack([St, L.tope(St)]); fil = L.filas(ANGF[n], PASOF[n]); med = lambda q: L.nudos([q], fil[1:-1]) if n < 3 else np.empty((0, 2)); C = Carta(np.vstack([np.array(bajo), med(L.S), top[::-1], med(0.0)[::-1]])); C.puntos(L.nudos(L.pasos(ANG[n], PASO[n]), fil[1:-1])); zo = {}
    bz = lambda q, a: L.base(q) + a
    if n < 2:                                                                                     # las hileras del costado enteras: asi la luz corre pareja por la chapa, y el filo no se pierde
        q = St[(St > L.E1 + .04) & (St < L.E2 - .04)]; col = L._col(q)[0][..., 2]; nf = col.shape[1] - 1; f4 = 4 * K / nf
        for f in [f4] + [f for f in fil[1:-1] if abs(f - f4) > (.07 if n == 0 else .2)]:
            z = col[:, int(round(f * nf))]; p = np.column_stack([q, z]); y = L._col(q)[0][:, 0, 1]; libre = np.ones(len(q), bool)
            for e in (F.eje_d, F.eje_t): libre &= (y - e) ** 2 + (z - t.rueda) ** 2 > (R + .03) ** 2
            k0 = np.flatnonzero(libre); [C.linea(p[g]) for g in np.split(k0, np.flatnonzero(np.diff(k0) > 1) + 1) if len(g) > 1]
    if n < 3:                                                                                     # el zocalo de plastico, y los arcos si es de campo
        campo = "campo" in t.extra; q = L.pasos(ANG[n], PASO[n], []); q = np.concatenate([[-.05], q[1:-1], [L.S + .05]]); C.zona("zoc", np.concatenate([np.column_stack([q, bz(q, -.1)]), np.column_stack([q, bz(q, .15 if campo else .035 if "viejo" not in t.morro else .02)])[::-1]])); zo["zoc"] = Z_(PIEZAS, "plastico")
        if campo:
            for i, e in enumerate((F.eje_d, F.eje_t)): h = np.linspace(-.35, math.pi + .35, k + 5); y, z = e + (R + .06) * np.cos(h), t.rueda + (R + .06) * np.sin(h); C.zona("zoc", np.column_stack([L.s_y(y, z), z]))
    if n < 3: frente(F, n, C, zo)
    else: q = L.E1; C.zona("fa", [(q * .62, t.z_trompa - .17), (q + .08, t.z_trompa - .17), (q + .08, t.z_trompa - .07), (q * .62, t.z_trompa - .07)]); zo["fa"] = Z_(PIEZAS, "crema")
    cola(F, n, C, zo); return C, zo, St, arcos


def panos_puerta(F, C, zs):
    """los panos de las puertas en la carta de abajo"""
    t, L = F.t, F.L; A, B = F.sL(F.pA, 9), F.sL(F.pB, 9); arr = 9.0; C.pano("p1", [(A, arr), (A, zs), (B, zs), (B, arr)])
    if F.pC is None: return
    c = F.sL(F.pC, 9); r = F.Ra + .05; y0 = F.eje_t + math.sqrt(max(r * r - (zs - t.rueda) ** 2, 0)); p = [(B, arr), (B, zs)]
    if F.pC < y0:
        a0 = math.atan2(zs - t.rueda, y0 - F.eje_t); a1 = math.acos(np.clip((F.pC - F.eje_t) / r, -1, 1)); h = np.linspace(a0, a1, 7); z = t.rueda + r * np.sin(h); S = L.s_y(F.eje_t + r * np.cos(h), z); S[-1] = c; p += list(np.column_stack([S, z]))
    else: p += [(c, zs)]
    C.pano("p3", p + [(c, arr)])


def carroceria(F, n):
    """-> cuerpo (media, sin espejar), {puerta: malla de la derecha}, vidrio del cuerpo, {puerta: vidrio}"""
    from detalles import tapa, cabina, sueltos
    t, L, H = F.t, F.L, F.H; op = n > 1; ptas = [F.pA, F.pB] + ([F.pC] if F.pC is not None else []); M = {}
    C, zo, St, arcos = carta_abajo(F, n, ptas if n < 2 else [])
    zs = t.despeje + (.17 if "campo" in t.extra else .10)
    if n == 0: panos_puerta(F, C, zs)
    if n == 1:
        D = Carta([(0, 0), (1, 0), (0, 1)]); panos_puerta(F, D, zs)
        for _, p in D.panos: q = p[1:-1]; C.zona("li", tira(np.vstack([p[0], densa(q, .5), p[-1]]) if 0 else np.vstack([[p[1][0], L.tope(p[1][0])[0] - .012], q, [p[-1][0], L.tope(p[-1][0])[0] - .012]]), .011))
        zo["li"] = Z_(PIEZAS, "negro")
    E = L.en(St, L.tope(St) + 1); r = C.tri((.07, .12, .15, .1)[n]); emite(*r, L.en, zo, (np.column_stack([St, L.tope(St)]), E[0]), M)
    # la tapa: capo, el borde bajo los vidrios y el baul, con el hueco de la cabina
    yl = [float(np.interp(F.sL(y, 9), St, E[0][:, 1])) for y in ptas]; cor = [F.sH(y) for y in yl]; Sh = H.pasos(ANG[n], PASO[n] * .9, cor if n < 2 else []); Bh = np.column_stack([np.interp(Sh, F.bS, F.bP[:, k]) for k in range(3)]); Bh[[0, -1], 0] = 0
    borde = E[0][:, :2].copy(); borde[[0, -1], 0] = 0; cen = lambda a, b: np.array([(0, y) for y in np.linspace(a, b, max(1, int(abs(a - b) / (.17, .35, .8, 9)[n])) + 1)[1:-1]]).reshape(-1, 2); C = Carta(np.vstack([borde, cen(borde[-1, 1], Bh[-1, 1]), Bh[::-1, :2], cen(Bh[0, 1], borde[0, 1])])); zo = {}; fijos = (np.vstack([borde, Bh[:, :2]]), np.vstack([E[0], Bh]))
    # (el borde de la cabina es parte del contorno: la tapa es una C alrededor)
    y = E[0][:, 1]; x = E[0][:, 0]; ok = (St > L.E1) & (St < L.E2); fr = {0: (.0, .3, .6, .84, .95), 1: (.0, .5, .88), 2: (.0, .7), 3: (0,)}[n]; C.puntos(np.concatenate([np.column_stack([x[ok] * f, y[ok]]) for f in fr]))
    if n < 2: q = np.linspace(.12, .88, 3 if n == 0 else 1); y0 = F.yF - .12; C.puntos([(a * t.ancho * .42, F.yF - t.nariz - d) for a in q for d in (.16, .30)] + ([(a * t.ancho * .42, F.yR + d) for a in (0, .3, .6, .88) for d in (.13, .24)] if F.yD - F.yR > .3 else []))
    if n == 0:
        for i, a, b in [(1, yl[0], yl[1])] + ([(3, yl[1], yl[2])] if len(yl) > 2 else []): C.pano(f"p{i}", [(.25, a), (2, a), (2, b), (.25, b)])
    tapa(F, n, C, zo); r = C.tri((.05, .1, .2, .3)[n]); emite(*r, L.arriba, zo, fijos, M)
    # la cabina
    C, zo = cabina(F, n, Sh, cor); Et = H.en(Sh, H.tope(Sh) + 1); fijos = (np.vstack([np.column_stack([Sh, F.base(Sh)]), np.column_stack([Sh, F.tope(Sh)])]), np.vstack([Bh, Et[0]])); r = C.tri((.05, .1, .2, .3)[n]); emite(*r, H.en, zo, fijos, M)
    # el techo
    b = Et[0][:, :2].copy(); b[[0, -1], 0] = 0; C = Carta(np.vstack([b, cen(b[-1, 1], b[0, 1])])); y = Et[0][:, 1]; ok = (Sh > H.E1) & (Sh < H.E2); C.puntos(np.concatenate([np.column_stack([Et[0][ok, 0] * f, y[ok]]) for f in {0: (0, .3, .62, .88), 1: (0, .6), 2: (0, .75), 3: (0,)}[n]])); r = C.tri((.05, .1, .2, .3)[n]); emite(*r, H.arriba, {}, (b, Et[0]), M)
    cu, vi = M.get(("c", "m"), Malla()), M.get(("c", "v"), Malla()); PU, VP = {}, {}; dn = t.despeje
    # el piso visto de abajo
    q = L.pasos(ANG[max(n, 1)], PASO[n], []); q = q if n < 2 else q[::1]; P = L.en(q, 0)[0]; P[[0, -1], 0] = 0; P[:, 2] = np.maximum(P[:, 2], dn); Q, T = rejilla(np.stack([P, P * [0, 1, 1]], 1)); cu.pon(Q, T, PIEZAS, None, "negro", afuera=lambda m: m + [0, 0, 1.0])
    for a, e in zip(arcos, (F.eje_d, F.eje_t)):                                                   # el labio del arco y el hueco de la rueda
        P = L.en(a[:, 0], a[:, 1])[0]; ce = V([0, e, t.rueda]); D0 = P - [.035, 0, 0]; D = P.copy(); D[:, 0] = .5 * t.ancho - .36; R_ = np.column_stack([D[:, 0], 0 * D[:, 0] + e, 0 * D[:, 0] + t.rueda]); dentr = lambda m, c=ce: 2 * m - np.column_stack([m[:, 0], 0 * m[:, 0] + c[1], 0 * m[:, 0] + c[2]])
        if n == 0: Q, T = rejilla(np.stack([P, D0], 1)); cu.pon(Q, T, PIEZAS if "campo" in t.extra else PINTURA, None, "plastico" if "campo" in t.extra else None, afuera=dentr); P = D0
        Q, T = rejilla(np.stack([P, D], 1)); cu.pon(Q, T, PIEZAS, None, "negro", afuera=dentr); Q, T = rejilla(np.stack([D, R_], 1)); cu.pon(Q, T, PIEZAS, None, "negro", afuera=ce)
    if n == 0:
        for p in (1, 3):
            m, v = M.get((f"p{p}", "m")), M.get((f"p{p}", "v"))
            if m is None: continue
            PU[p], VP[p] = m, v or Malla(); X = [(P, T) for P, T, mt, *_ in m.t + VP[p].t]; k = 0; PP, TT = [], []
            for P, T in X: PP.append(P); TT.append(T + k); k += len(P)
            contorno(F, M, p, cu, PU[p])
        sueltos(F, n, cu, PU)
        for p in PU:
            a, b = (F.pB, F.pA) if p == 1 else (F.pC, F.pB); c = .5 * (a + b); kk = 1 - .007 / (a - b if a > b else b - a); ach = lambda P: np.column_stack([P[:, 0], c + (P[:, 1] - c) * kk, P[:, 2] + np.interp(P[:, 2], [zs, zs + .1, t.alto - .2, t.alto], [.004, 0, 0, -.003])]); PU[p], VP[p] = PU[p].mueve(ach), VP[p].mueve(ach)
    elif n < 3: sueltos(F, n, cu, PU)
    if n < 2: forro(F, n, cu)
    cu = par(cu)
    if "cartel" in t.extra and n < 3: from detalles import cartel; cartel(F, cu)
    return cu, PU, par(vi), VP


def contorno(F, M, p, cu, pu):
    """el canto de la puerta, el marco en la carroceria y el tapizado: del contorno de la puerta misma"""
    t = F.t; P, T, k = [], [], 0
    for q in M["bordes"][p] if "bordes" in M else [(x[0], x[1]) for x in pu.t if x[6] is not None and x[2] != VIDRIO]: P.append(q[0]); T.append(q[1] + k); k += len(q[0])
    P, T = suelda(np.concatenate(P), np.concatenate(T), 2e-4); e = bordes(T); c = P[e.ravel()].mean(0)
    # (afuera quedan los bordes de las ventanas: se distinguen porque su lazo no toca el piso de la puerta)
    sig = {}
    for a, b in e: sig.setdefault(a, []).append(b)
    lazos = []; usados = set()
    for a, b in e:
        if (a, b) in usados: continue
        l = [a]; x, y = a, b
        while (x, y) not in usados:
            usados.add((x, y)); l.append(y); s2 = [q for q in sig.get(y, []) if (y, q) not in usados]
            if not s2: break
            x, y = y, s2[0]
        lazos.append(l)
    l = max(lazos, key=lambda l: np.ptp(P[l][:, 2]) * np.ptp(P[l][:, 1])); B = P[l]; g = .065; c = B.mean(0); I = B.copy(); I[:, 0] -= np.where(B[:, 2] > F.zc(c[1]) - .02, .032, g)
    Q, TT = rejilla(np.stack([B, I], 1)); pu.pon(Q, TT, PINTURA, afuera=lambda m: np.column_stack([m[:, 0], 0 * m[:, 0] + c[1], np.clip(m[:, 2], .6, .9)]))
    J = B - [.004, 0, 0]; J2 = B - [.11, 0, 0]; Q, TT = rejilla(np.stack([J, J2], 1)); cu.pon(Q, TT, PIEZAS, None, "negro", afuera=lambda m: 2 * m - np.column_stack([m[:, 0], 0 * m[:, 0] + c[1], np.clip(m[:, 2], .6, .9)]))
    # el tapizado: la misma chapa, mas basta, corrida para adentro
    a, b = (F.pA, F.pB) if p == 1 else (F.pB, F.pC); L = F.L; sa, sb = F.sL(a, 9), F.sL(b, 9); zs = B[:, 2].min(); S = np.linspace(sa + .008, sb - .008, 7); y = L.en(S, .5)[0][:, 1]; zb = np.full(7, zs + .006)
    if p == 3: r = F.Ra + .056; d = np.abs(y - F.eje_t); zb = np.where(d < r, np.maximum(zb, t.rueda + np.sqrt(np.maximum(r * r - d * d, 0))), zb)
    zt = L.tope(S) - .004; G = np.stack([L.en(S, zb + (zt - zb) * k)[0] for k in np.linspace(0, 1, 5)], 1); G[..., 0] -= g; Q, TT = rejilla(G); pu.pon(Q, TT, PIEZAS, None, "tapizado", afuera=lambda q: q + [1.0, 0, 0])
    e = np.stack([G[:, -1], G[:, -1] + [.045, 0, .012]], 1); Q, TT = rejilla(e); pu.pon(Q, TT, PIEZAS, None, "plastico", afuera=lambda q: q - [0, 0, 1.0])
    m = G[3, 2]; z = .70 if t.alto < 1.65 else t.z_cintura - .22; pu.pon(*blando((m[0] - .025, m[1], z), (.035, .24, .03), fino=2), PIEZAS, None, "plastico"); pu.pon(*blando((m[0] - .004, m[1] + .1, z - .26), (.03, .20, .055), fino=2), PIEZAS, None, "negro")


def forro(F, n, cu):
    """por adentro: el cielo, los parantes y los costados de atras"""
    t, H, L = F.t, F.H, F.L; tapiz = "techo"; hasta = .955
    S = np.linspace(H.E1 - .02, H.E2 + .02, 9 if n == 0 else 5); E = H.en(S, H.tope(S) + 1)[0]; f = np.array([1, .5, 0]); G = np.stack([np.column_stack([E[:, 0] * k * .97, E[:, 1], 0 * k + E[:, 2] - .03]) for k in f], 1)
    for i in range(len(S)): G[i, 1:, 2] = [F.techo(float(np.clip(E[i, 1], F.yDt + .01, F.yAt - .01)), float(E[i, 0] * k)) - .035 for k in f[1:]]
    Q, T = rejilla(G); cu.pon(Q, T, PIEZAS, None, tapiz, afuera=lambda p: p + [0, 0, 1.0])
    if n: return
    cor = [F.sH(y) for y in (F.pA, F.pB, F.pC) if y is not None]
    for a, b, v1 in [(H.E1 - .035, cor[0] + .02, 1)] + [(c - .05, c + .05, 1) for c in cor[1:] if c < H.E2 - .1] + [(H.E2 - .07, H.E2 + .03, 1)]:
        q = np.array([a, b]); G = np.stack([H.en(q, F.v(q, v))[0] for v in np.linspace(0, v1, 4)], 1); c = V([0, 0, 1.1]); d = unit((c - G) * [1, .4, 0]); Q, T = rejilla(G + d * .03); cu.pon(Q, T, PIEZAS, None, tapiz, afuera=lambda p: p + (p - [0, 0, 1.1]) * [1, 1, 0])
    s0 = F.sL(F.pC if F.pC is not None and (t.puertas == 4) else F.pB, 9) + .01; S = np.linspace(s0, max(F.sL(max(F.yD, F.yR + .2), 9), s0 + .1), 5); zt = L.tope(S) - .003; y = L.en(S, .6)[0][:, 1]; zb = np.full(5, .32); G = np.stack([L.en(S, zb + (zt - zb) * k)[0] - [.05, 0, 0] for k in (0, .5, 1)], 1); Q, T = rejilla(G); cu.pon(Q, T, PIEZAS, None, "tapizado", afuera=lambda p: p + [1.0, 0, 0])
