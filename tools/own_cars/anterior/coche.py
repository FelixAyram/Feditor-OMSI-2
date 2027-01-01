"""Un coche a partir de sus medidas. Nada sale de un modelo existente: la carroceria es una superficie con formula (planta con
esquinas redondeadas x perfil de costado) y todo lo demas (puertas, vidrios, faros, interior) se corta o se apoya en ella.
NIVEL: 0 de cerca (puertas que se abren, interior entero), 1, 2 y 3 (una silueta de lejos)."""
import math
from dataclasses import dataclass, field
import numpy as np
from scipy.interpolate import PchipInterpolator
from forma import *


@dataclass
class Tipo:
    archivo: str; clase: str; es: str; en: str
    largo: float; ancho: float; alto: float; batalla: float; rueda: float; voladizo: float     # voladizo: el de adelante
    # la silueta, en metros desde la trompa hacia atras: base y tope del parabrisas, tope y base de la luneta
    cofre: float; techo_a: float; techo_b: float; cola: float
    z_trompa: float = 0.68; z_cofre: float = 0.93; z_cintura: float = 0.95; z_cola: float = 0.96
    despeje: float = 0.17; puertas: int = 4; tumba: float = 0.17                                # tumba: cuanto cierra el vidrio
    cuadrado: float = 4.6                                                                       # las esquinas: 2 redondo, 8 caja
    frente: str = "rejas"; faros: str = "finos"; colas: str = "verticales"; llanta: str = "cinco"
    extra: tuple = (); ventanas: str = "vidrio"                                                 # las de atras del todo: vidrio o chapa
    asientos: int = 4; masa: float = 1200; kw: float = 80; tope: float = 175; precio: int = 12000; caja: str = ""
    corona: float = 0.05; arco: float = 0.055; parante: float = 0.085


def suave(x): x = np.clip(x, 0, 1); return x * x * (3 - 2 * x)


class Coche:
    def __init__(s, t, nivel):
        s.t, s.n = t, nivel; L = t.largo; s.yF, s.yR = L / 2, -L / 2
        s.eje_d = s.yF - t.voladizo; s.eje_t = s.eje_d - t.batalla
        s.yA, s.yAt, s.yDt, s.yD = s.yF - t.cofre, s.yF - t.techo_a, s.yF - t.techo_b, s.yF - t.cola
        s.Ra = t.rueda + t.arco; s.cl = min(0.55, t.voladizo - s.Ra - 0.03); s.clr = min(0.45, s.eje_t - s.Ra - 0.03 - s.yR)
        s.zt = PchipInterpolator(*zip(*sorted([(s.yR - 0.01, t.z_cola - 0.015), (max(s.yD, s.yR + 0.03), t.z_cola), (0.5 * (s.yA + s.yD), t.z_cintura), (s.yA, t.z_cofre), (0.5 * (s.yA + s.yF) + 0.1, 0.42 * t.z_trompa + 0.58 * t.z_cofre), (s.yF + 0.01, t.z_trompa)])))
        # las puertas: borde de adelante, parante del medio, borde de atras (y)
        s.pA = s.yA - t.parante
        hip = s.pA - (0.98 if t.clase != "furgoneta" else 0.80); s.cadera_y = hip; s.pB = hip - 0.20 if t.puertas == 4 else hip - 0.34
        s.pC = max(s.pB - 0.92, s.yD + 0.10, s.eje_t - 0.30) if t.puertas == 4 else None
        if "corrediza" in t.extra: s.pC = s.pB - 1.05
        s.bajo = 0.12                                                                            # el zocalo, en parte del alto del costado
        s.adentro = lambda m: np.column_stack([0 * m[:, 0], np.clip(m[:, 1], s.yR + 0.5, s.yF - 0.5), np.full(len(m), 0.55)])

    # -------------------------------------------------------------- la superficie del cuerpo
    def ancho(s, y):
        """medio ancho del costado"""
        t = s.t; y = np.asarray(y, float); m = 0.5 * (s.yF + s.yR); return 0.5 * t.ancho * (1 - 0.05 * suave((y - m) / (s.yF - m)) ** 2 - 0.045 * suave((m - y) / (m - s.yR)) ** 2)

    def planta(s, q):
        """q 0..1 cola (del medio a la esquina), 1..2 costado, 2..3 frente -> x, y, normal"""
        q = np.asarray(q, float); e = 2 / s.t.cuadrado; y1, y2 = s.yR + s.clr, s.yF - s.cl
        def p(q):
            a = np.radians(np.clip(q - 2, 0, 1) * 90); b = np.radians(np.clip(1 - q, 0, 1) * 90); c = lambda f: np.clip(f, 0, 1) ** e
            x = np.where(q > 2, s.ancho(y2) * c(np.cos(a)), np.where(q < 1, s.ancho(y1) * c(np.cos(b)), 0)); y = np.where(q > 2, y2 + s.cl * c(np.sin(a)), np.where(q < 1, y1 - s.clr * c(np.sin(b)), y1 + (y2 - y1) * (q - 1)))
            x = np.where((q >= 1) & (q <= 2), s.ancho(y), x); arco = 0.05                      # (frente y cola apenas curvos)
            y = np.where(q > 2, y - arco * (x / (0.5 * s.t.ancho)) ** 2 * np.clip(q - 2, 0, 1), np.where(q < 1, y + arco * (x / (0.5 * s.t.ancho)) ** 2 * np.clip(1 - q, 0, 1), y)); return x, y
        x, y = p(q); h = 1e-3; xa, ya = p(np.clip(q - h, 0, 3)); xb, yb = p(np.clip(q + h, 0, 3)); n = unit(np.stack([yb - ya, -(xb - xa)], -1))
        n = np.where((q < 1e-6)[..., None], [0, -1.0], np.where((q > 3 - 1e-6)[..., None], [0, 1.0], n)); return x, y, n

    COSTADO = ((0, .060), (.05, .030), (.12, .014), (.30, 0), (.55, .002), (.63, .004), (.67, .016), (.80, .022), (.93, .036), (1, .060))
    FRENTE = ((0, .12), (.06, .05), (.14, .015), (.36, 0), (.46, .004), (.50, .030), (.64, .042), (.80, .066), (.93, .11), (1, .17))
    VIEJO = ((0, .08), (.08, .05), (.14, .04), (.30, .03), (.5, .03), (.63, .03), (.67, .032), (.80, .036), (.93, .05), (1, .09))

    def fondo(s, y):
        """el borde de abajo: el despeje, o el arco de la rueda"""
        y = np.asarray(y, float); z = np.full(y.shape, s.t.despeje)
        if s.n < 3:
            for e in (s.eje_d, s.eje_t): d = np.abs(y - e); z = np.where(d < s.Ra, np.maximum(z, s.t.rueda + np.sqrt(np.maximum(s.Ra ** 2 - d ** 2, 0))), z)
        return z

    def piel(s, q, zn, z=None, fuera=0.0):
        """el punto del cuerpo en q y altura zn (0 abajo .. 1 cintura), o a la altura z en metros"""
        x, y, n = s.planta(q); a, b = s.t.despeje, s.zt(y)
        if z is not None: zn = np.clip((np.asarray(z) - a) / (b - a), 0, 1)
        f = np.interp(zn, *zip(*(s.VIEJO if s.t.clase == "clasico" else s.FRENTE))); c = np.interp(zn, *zip(*s.COSTADO)); f = f * np.where(np.asarray(q) < 1.5, 0.75, 1); y1, y2 = s.yR + s.clr, s.yF - s.cl
        # (achicar la planta y no correrla por su normal: asi la esquina queda siempre convexa)
        xx = x * (1 - c / s.ancho(y)); yy = np.where(y > y2, y2 + (y - y2) * (1 - f / s.cl), np.where(y < y1, y1 + (y - y1) * (1 - f / s.clr), y)); z = a + zn * (b - a)
        return np.stack(np.broadcast_arrays(np.maximum(xx + n[..., 0] * fuera, 0), yy + n[..., 1] * fuera, z), -1)

    def q_de(s, y): return 1 + (np.asarray(y, float) - (s.yR + s.clr)) / (s.yF - s.cl - s.yR - s.clr)
    def q_x(s, x, atras=False):
        """la q del frente (o de la cola) que queda a x metros del medio"""
        q = np.linspace(0, 1, 400) if atras else np.linspace(3, 2, 400); return float(np.interp(x, s.planta(q)[0], q))
    def y_de(s, q): return s.yR + s.clr + (q - 1) * (s.yF - s.cl - s.yR - s.clr)

    def columnas(s):
        """las q de la rejilla del cuerpo: pasan por los arcos y por los bordes de las puertas"""
        n = s.n; esq = {0: [0, .16, .3, .4, .47, .53, .6, .7, .82, .92], 1: [0, .3, .45, .55, .7, .9], 2: [0, .42, .6], 3: [0, .5]}[n]
        Q = set(esq) | {3 - e for e in esq} | {1.0, 2.0}; m = {0: 8, 1: 5, 2: 3}.get(n, 0); fijas = []
        if m:
            for e in (s.eje_d, s.eje_t): fijas += [e + s.Ra * math.cos(a) for a in np.linspace(0, math.pi, m + 1)]
        if n < 2: fijas += [y for y in (s.pA, s.pB, s.pC) if y is not None]
        fijas += [s.yA] + ([s.yD] if s.yD > s.yR + s.clr else [])
        q = sorted(Q | {round(float(s.q_de(y)), 9) for y in fijas if s.yR + s.clr < y < s.yF - s.cl}); paso = (0.2, 0.45, 9, 9)[n]; o = [q[0]]
        for b in q[1:]:
            a = o[-1]
            if b - a < 1e-3: continue
            if a >= 1 and b <= 2:
                k = max(1, math.ceil((s.y_de(b) - s.y_de(a)) / paso)); o += [a + (b - a) * i / k for i in range(1, k)]
            o.append(b)
        return np.array(o)

    def filas(s): return np.array({0: [0, .05, s.bajo, .30, .47, .55, .63, .67, .80, .93, 1], 1: [0, s.bajo, .36, .63, .67, .93, 1], 2: [0, .3, .65, 1], 3: [0, .4, 1]}[s.n])

    def cuerpo(s):
        """la piel de los costados, frente y cola: (cuerpo, {puerta: trozo}); la mitad derecha"""
        q, zn = s.columnas(), s.filas(); G = np.stack([s.piel(q, np.full(len(q), z)) for z in zn], 1); f = s.fondo(G[:, 0, 1]); tapa = f > s.t.despeje + 1e-4
        G[tapa, :, 2] = np.maximum(G[tapa, :, 2], f[tapa, None]); s.G, s.q, s.zn = G, q, zn; y = s.y_de(q); return G, q, y, zn

    # -------------------------------------------------------------- la cabina
    def yt(s, y):
        """la y del borde del techo que le toca a la y de la cintura"""
        c = 0.5 * (s.pB + (s.pC if s.pC else s.pB)); c2 = min(c, s.yDt + 0.5) if s.pC is None else None
        k = [(s.yD, s.yDt)] + ([(s.pC, max(s.pC, s.yDt + 0.12))] if s.pC and s.pC > s.yD + 0.05 else []) + [(s.pB, s.pB), (s.yA, s.yAt)]; k = sorted(k); return np.interp(y, *zip(*k))

    def zr(s, y):
        """el alto del borde del techo"""
        t = s.t; m = 0.5 * (s.yAt + s.yDt); h = max(s.yAt - m, 0.1); u = (np.asarray(y) - m) / h; return t.alto - t.corona - (0.045 if t.alto < 1.7 else 0.02) * np.abs(u) ** 2.2 - 0.03 * np.clip(-u, 0, 1) ** 2

    def xr(s, y): return s.ancho(y) - 0.075 - s.t.tumba * (1 + 0.10 * np.abs((np.asarray(y) - 0.5 * (s.yAt + s.yDt)) / 1.2) ** 2)

    def lado(s, y, v, dentro=0.0):
        """el costado de la cabina: y en la cintura, v 0 cintura .. 1 techo"""
        y, v = np.broadcast_arrays(np.asarray(y, float), np.asarray(v, float)); a, b = s.piel(s.q_de(y), 1.0), s.yt(y); A = a - np.stack([np.full(y.shape, 0.012), 0 * y, 0 * y], -1); B = np.stack([s.xr(b), b, s.zr(b)], -1)
        P = A + (B - A) * v[..., None]; P[..., 0] += 0.10 * s.t.tumba * 4 * v * (1 - v) - dentro; return P

    def franja(s, y0, y1, vs=None, k=None):
        """rejilla del costado de la cabina entre dos y de la cintura"""
        vs = np.array(vs if vs is not None else {0: [0, .25, .5, .75, 1], 1: [0, .5, 1], 2: [0, 1], 3: [0, 1]}[s.n]); k = k or max(1, math.ceil(abs(y1 - y0) / (0.3, 0.7, 9, 9)[s.n])); y = np.linspace(y0, y1, k + 1); return s.lado(y[:, None], vs[None, :])

    def hueco(s, y0, y1, m, hondo=0.012, arriba=0.06, abajo=0.03):
        """una ventana en el pano y0 (atras) .. y1 (adelante): el marco alrededor, el vidrio adentro. m: marcos atras y adelante (m)"""
        y0, y1 = min(y0, y1), max(y0, y1); K = max(1, math.ceil((y1 - y0) / (0.3, 0.6, 9, 9)[s.n])); vs = np.array({0: [0, .3, .6, 1], 1: [0, .5, 1]}.get(s.n, [0, 1])); u = np.linspace(0, 1, K + 1); h = float(np.mean(s.zr(s.yt(np.array([y0, y1]))) - s.zt(np.array([y0, y1]))))
        O = s.lado(y0 + (y1 - y0) * u[:, None], vs[None]); fa = m[0] / (y1 - y0); fb = m[1] / (y1 - y0); u2 = fa + (1 - fa - fb) * u; v2 = abajo / h + (1 - (abajo + arriba) / h) * vs
        I = s.lado(y0 + (y1 - y0) * u2[:, None], v2[None]); D = s.lado(y0 + (y1 - y0) * u2[:, None], v2[None], hondo)
        vuelta = lambda G: np.concatenate([G[:, 0], G[-1, 1:], G[::-1, -1][1:], G[0, ::-1][1:]]); return np.stack([vuelta(O), vuelta(I)], 1), np.stack([vuelta(I), vuelta(D)], 1), D

    def capo_(s, y, x, f, atras):
        """altura de la tapa (capo o baul) a la fraccion f del borde"""
        t = s.t; z = s.zt(y); L = (s.yF - s.yA) if not atras else max(s.yD - s.yR, 0.05); u = np.clip(((s.yF - y) if not atras else (y - s.yR)) / L, 0, 1); c = t.corona * 1.1 * suave(u * (1.7 if not atras else 3)) * (1 if not atras else 0.7); return z + c * (1 - np.abs(f) ** 2.4)

    def tapa(s, atras):
        """capo (o tapa del baul): del borde del cuerpo al medio"""
        q = s.q; y = s.G[:, -1, 1]; borde = s.G[:, -1]; lim = s.yD if atras else s.yA
        if atras: k = np.flatnonzero((q <= 1) | (y <= lim + 1e-4)); k = k[y[k] <= lim + 1e-4]
        else: k = np.flatnonzero((q >= 2) | (y >= lim - 1e-4)); k = k[y[k] >= lim - 1e-4]
        fs = {0: [1, .96, .86, .7, .5, .25, 0], 1: [1, .9, .6, 0], 2: [1, .7, 0], 3: [1, 0]}[s.n]; filas = []
        for f in fs: filas.append(s.tapa_p(borde[k], f, atras))
        return np.stack(filas, 1)

    COMBA = 0.13
    def tapa_p(s, b, f, atras):
        """el punto de la tapa a la fraccion f del borde b (hacia el medio)"""
        y0 = b[:, 1]; med = float(s.piel(0.0 if atras else 3.0, 1.0)[1]); h = f ** 4; y = np.maximum(y0, med + (y0 - med) * h) if atras else np.minimum(y0, med + (y0 - med) * h)      # (la esquina asoma mas que el medio: sin esto la tapa se pliega)
        lim = s.yD if atras else s.yA; u = np.clip((y - lim) / ((s.yR if atras else s.yF) - lim), 0, 1); comba = (-0.6 if atras else 1) * s.COMBA * (1 - f * f) * (1 - u) ** 2 * (0.0 if atras and s.t.caja else 1); yy = y + comba
        if atras: yy = np.maximum(yy, s.yR + 0.012 + 0.05 * f)
        return np.stack([b[:, 0] * f, yy, b[:, 2] - s.zt(y0) + s.capo_(y, None, f, atras)], -1)

    def cristal(s, atras):
        """parabrisas (o luneta): marco pegado a la chapa y vidrio; de borde a borde, en mitad derecha"""
        t = s.t; yb, y1 = (s.yD, s.yDt) if atras else (s.yA, s.yAt); fs = np.array({0: [0, .3, .6, .85, 1], 1: [0, .5, 1]}.get(s.n, [0, 1])); vs = np.array({0: [0, .33, .66, 1], 1: [0, .5, 1]}.get(s.n, [0, 1])); b0 = s.piel(s.q_de(yb), 1.0)
        def P(f, v, h=0.0):
            f, v = np.broadcast_arrays(np.asarray(f, float), np.asarray(v, float)); base = s.tapa_p(np.tile(b0, (f.size, 1)), f.ravel(), atras).reshape(f.shape + (3,)); lado = s.lado(np.full(f.shape, yb), v); base0 = s.lado(np.full(f.shape, yb), 0 * v); A = base; A[..., 0] = f * base0[..., 0]
            B = s.techo_p(np.full(f.shape, y1), f); C = A + (B - A) * v[..., None]; C[..., 0] = f * lado[..., 0]; C[..., 1] += (0.02 if not atras else -0.02) * 4 * v * (1 - v) + (-h if not atras else h); C[..., 2] += 0.012 * 4 * v * (1 - v) - 0.4 * h; return C
        ma, mb, ml = 0.03, 0.06, 0.055; F = lambda f: f * (1 - ml); W = lambda v: ma + (1 - ma - mb) * v; O = P(fs[:, None], vs[None]); I = P(F(fs)[:, None], W(vs)[None]); D = P(F(fs)[:, None], W(vs)[None], 0.006)
        vuelta = lambda G: np.concatenate([G[:, 0], G[-1, 1:], G[::-1, -1][1:]]); return np.stack([vuelta(O), vuelta(I)], 1), D

    def techo_p(s, y, f):
        """y: la del borde del techo"""
        t = s.t; y, f = np.broadcast_arrays(np.asarray(y, float), np.asarray(f, float)); m = 0.5 * (s.yAt + s.yDt); u = (y - m) / max(s.yAt - m, 0.1)
        return np.stack([s.xr(y) * f, y + (0.07 * np.clip(u, 0, 1) ** 2 - 0.05 * np.clip(-u, 0, 1) ** 2) * (1 - f * f), s.zr(y) + t.corona * (1 - np.abs(f) ** 2.6)], -1)

    def techo(s, abajo=0.0):
        ys = [s.yDt, s.yAt] + [float(s.yt(y)) for y in (s.pB, s.pC, 0.5 * (s.pB + s.pA)) if y is not None] if s.n < 2 else [s.yDt, 0.5 * (s.yDt + s.yAt), s.yAt]; y = np.array(sorted(set(np.round(ys, 5)))); y = y[(y >= s.yDt - 1e-6) & (y <= s.yAt + 1e-6)]
        if s.n == 0: y = np.array(sorted(set(np.round(np.concatenate([np.linspace(a, b, max(2, math.ceil((b - a) / .35) + 1)) for a, b in zip(y[:-1], y[1:])]), 5))))
        f = np.array({0: [1, .97, .9, .78, .55, .28, 0], 1: [1, .9, .6, 0], 2: [1, .7, 0], 3: [1, 0]}[s.n]); G = s.techo_p(y[:, None], f[None]); G[..., 2] -= abajo; G[..., 0] *= (1 - 0.6 * abajo); return G

    # -------------------------------------------------------------- cosas apoyadas en la piel
    def parche(s, q0, q1, z0, z1, celda, fuera=0.006, nq=5, nz=2, uv=True, mat=PIEZAS, filo=60):
        """un pano sobre el cuerpo, de q0 a q1 y de z0 a z1 (metros; uno o por columna)"""
        if s.n < 3: nz = max(nz, math.ceil(float(np.max(np.atleast_1d(z1)) - np.min(np.atleast_1d(z0))) / (.05, .08, .2)[s.n]))
        q = np.linspace(q0, q1, nq + 1); Z0, Z1 = (np.interp(np.linspace(0, 1, nq + 1), np.linspace(0, 1, len(np.atleast_1d(z))), np.atleast_1d(z)) for z in (z0, z1)); v = np.linspace(0, 1, nz + 1)
        G = np.stack([s.piel(q, None, z=Z0 + (Z1 - Z0) * k, fuera=fuera) for k in v], 1); P, T = rejilla(G); m = Malla(); m.pon(P, T, mat, uvs(nq + 1, nz + 1) if uv else None, celda, filo=filo, afuera=s.adentro)
        if s.n == 0 and fuera >= 0.01:                                                              # (el canto de lo que sobresale)
            H = np.stack([s.piel(q, None, z=Z0 + (Z1 - Z0) * k) for k in v], 1); a = np.concatenate([G[:, 0], G[-1, 1:], G[::-1, -1][1:], G[0, ::-1][1:]]); b = np.concatenate([H[:, 0], H[-1, 1:], H[::-1, -1][1:], H[0, ::-1][1:]]); P, T = rejilla(np.stack([a, b], 1)); m.pon(P, T, PIEZAS, None, "negro" if mat != PINTURA else "negro", afuera=G.reshape(-1, 3).mean(0) + 0 * a[0])
        return m


# ------------------------------------------------------------------ las piezas
def par(m): return Malla().suma(m, m.espejo())


def carroceria(s):
    """-> cuerpo (malla entera), {puerta: malla de la derecha}, vidrio del cuerpo, {puerta: vidrio}"""
    t, n = s.t, s.n; G, q, y, zn = s.cuerpo(); C, PU, VI, VP = Malla(), {}, Malla(), {}; pieles = {}; op = n > 1
    vid = lambda P, T, m, af=s.adentro: m.pon(P, T, PIEZAS if op else VIDRIO, None, "vidrio_oscuro" if op else None, afuera=af, filo=50)
    # el costado: celdas de la rejilla para el cuerpo o para una puerta
    tramo = [(1, s.pB, s.pA)] + ([(3, s.pC, s.pB)] if s.pC is not None and (t.puertas == 4 or "corrediza" in t.extra) else []); i = np.arange(G.shape[0] * G.shape[1]).reshape(G.shape[:2]); de = np.zeros((G.shape[0] - 1, G.shape[1] - 1), int); fz = np.flatnonzero(np.isclose(zn, s.bajo))
    if n < 2:
        for p, a, b in tramo:
            for c in range(G.shape[0] - 1):
                if 1 <= q[c] and q[c + 1] <= 2 and y[c] >= a - 1e-4 and y[c + 1] <= b + 1e-4: de[c, fz[0]:] = p
    def celdas(m): a, b = np.nonzero(m); q4 = np.stack([i[a, b], i[a + 1, b], i[a + 1, b + 1], i[a, b + 1]], -1); return np.concatenate([q4[:, [0, 1, 2]], q4[:, [0, 2, 3]]])
    C.pon(G.reshape(-1, 3), celdas(de == 0) if n == 0 else celdas(de >= 0), PINTURA, grupo="c", afuera=s.adentro)
    if n < 3:                                                                                  # el zocalo de plastico, con los arcos
        for a, b in ((s.eje_t + s.Ra + 0.01, s.eje_d - s.Ra - 0.01),): C.suma(s.parche(float(s.q_de(a)), float(s.q_de(b)), t.despeje, t.despeje + (0.07 if "campo" not in t.extra else 0.16), "plastico", 0.004, 1 if n else 5, 1, False))
    if n < 2:                                                                                  # el labio del arco y el hueco de la rueda
        for e in (s.eje_d, s.eje_t):
            h = np.linspace(0, math.pi, (13, 7)[n]); yy = e + s.Ra * np.cos(h); zz = np.maximum(t.rueda + s.Ra * np.sin(h), t.despeje); P = np.stack([s.piel(s.q_de(np.clip(yy, s.yR + s.clr, s.yF - s.cl)), None, z=np.maximum(zz, t.despeje)) for _ in (0,)], 1)[:, 0]; P[:, 1] = yy; P[:, 2] = zz; D = P * [1, 1, 1]; D[:, 0] = 0.5 * t.ancho - 0.36; R = np.column_stack([D[:, 0], yy * 0 + e, 0 * yy + t.rueda])
            Q, T = rejilla(np.stack([P, D], 1)); C.pon(Q, T, PIEZAS, None, "negro", afuera=lambda m, e=e: 2 * m - np.column_stack([m[:, 0], 0 * m[:, 0] + e, 0 * m[:, 0] + t.rueda])); Q, T = rejilla(np.stack([D, R], 1)); C.pon(Q, T, PIEZAS, None, "negro", afuera=V([0, e, t.rueda]))
            if "campo" in t.extra or "aletas" in t.extra:
                A = np.stack([P + [0.012, 0, 0], np.column_stack([P[:, 0] + 0.010, e + (yy - e) * (1 + .055 / s.Ra), t.rueda + (zz - t.rueda) * (1 + .055 / s.Ra)])], 1); Q, T = rejilla(A); C.pon(Q, T, PIEZAS if "campo" in t.extra else PINTURA, None, "plastico" if "campo" in t.extra else None, afuera=V([0, e, t.rueda]))
    P = np.stack([G[:, 0], G[:, 0] * [0, 1, 1]], 1); P[:, 1, 2] = t.despeje; P[:, 0, 2] = np.minimum(P[:, 0, 2], t.despeje); Q, T = rejilla(P); C.pon(Q, T, PIEZAS, None, "negro", afuera=V([0, 0, 1.0]))   # el piso, visto de abajo
    # capo, baul (o la caja de la pickup), techo
    for atras in (False, True):
        if atras and t.caja: continue
        Q, T = rejilla(s.tapa(atras)); C.pon(Q, T, PINTURA, grupo="c", afuera=lambda m, a=atras: m - [0, -1.0 if a else 1.0, 1.0])
    if t.caja: C.suma(caja_carga(s))
    Q, T = rejilla(s.techo()); C.pon(Q, T, PINTURA, grupo="c", afuera=lambda m: m - [0, 0, 1.0])
    # parabrisas y luneta
    for atras in (False, True):
        M, D = s.cristal(atras); Q, T = rejilla(M); C.pon(Q, T, PIEZAS if n < 2 else PIEZAS, None, "negro", afuera=V([0, 0, 0.6]))
        if atras and t.ventanas == "chapa": Q, T = rejilla(D); C.pon(Q, T, PINTURA, grupo="lu", afuera=V([0, 0, 0.6])); continue
        Q, T = rejilla(D); vid(Q, T, VI, V([0, 0, 0.6]))
    # el costado de la cabina
    def pano(a, b, m, dest, vdest, g, chapa=False, color=PINTURA):
        if chapa: Q, T = rejilla(s.franja(a, b)); dest.pon(Q, T, PINTURA, grupo=g, afuera=s.adentro); return
        M, J, D = s.hueco(a, b, m); Q, T = rejilla(M); dest.pon(Q, T, color, None, "negro" if color == PIEZAS else None, grupo=g, afuera=s.adentro)
        if n == 0: Q, T = rejilla(J); dest.pon(Q, T, PIEZAS, None, "goma", afuera=lambda p, c=D.reshape(-1, 3).mean(0): 2 * p - c)
        Q, T = rejilla(D); vid(Q, T, vdest)
    fb = s.pC if s.pC is not None and (3 in [p for p, *_ in tramo]) else s.pB
    if n < 2: Q, T = rejilla(s.franja(s.pA, s.yA, k=1)); C.pon(Q, T, PINTURA, grupo="c", afuera=s.adentro)          # el parante de adelante
    for p, a, b in tramo:
        m = Malla() if n == 0 else C; v = Malla() if n == 0 else VI; aa, bb = (a, b) if n < 2 else (a, s.yA if p == 1 else b); pano(aa, bb, (0.045, 0.05 if n < 2 else 0.12), m, v, "c%d" % (p if n == 0 else 0) if n == 0 else "c", chapa=p == 3 and t.ventanas == "chapa")
        if n == 0: PU[p], VP[p] = m, v
    if fb - s.yD > 0.02:
        ancho = fb - s.yD; chico = ancho < 0.42 or t.ventanas == "chapa" or t.caja or (t.clase in ("sedan", "taxi", "deportivo", "clasico") and t.puertas == 4 and ancho < 0.6)
        k = max(1, round(ancho / 1.4)) if not chico else 1
        for j in range(k): pano(s.yD + ancho * j / k, s.yD + ancho * (j + 1) / k, (0.10 + 0.05 * (j == 0) if ancho > 0.5 else 0.12, 0.05), C, VI, "c", chapa=bool(chico))
    # el costado de las puertas
    if n == 0:
        for p, a, b in tramo: PU[p].pon(G.reshape(-1, 3), celdas(de == p), PINTURA, grupo="c%d" % p, afuera=s.adentro); puerta(s, PU[p], a, b, de == p, p)
        for p, a, b in tramo: C.suma(marco(s, a, b))
        manija = lambda a: caja(s.piel(s.q_de(a), 0.80, fuera=0.012) + V([0.004, 0, 0]), (0.010, 0.075, 0.013), 0.006)
        for p, a, b in tramo: PU[p].pon(*manija(a + 0.17 if p == 1 or "corrediza" not in t.extra else b - 0.2), PIEZAS if "cromado" in t.extra else PINTURA, None, "cromo" if "cromado" in t.extra else None)
        for p, a, b in tramo:                                                                   # (la luz del corte: 4 mm de cada lado)
            c = 0.5 * (a + b); k = 1 - .008 / (b - a); ach = lambda P: np.column_stack([P[:, 0], c + (P[:, 1] - c) * k, np.where(P[:, 2] < .5, P[:, 2] + .004, P[:, 2])]); PU[p], VP[p] = PU[p].mueve(ach), VP[p].mueve(ach)
    if n == 1:                                                                                 # las puertas, dibujadas
        for y0 in {a for _, a, _ in tramo} | {b for _, _, b in tramo}: C.suma(s.parche(float(s.q_de(y0 - 0.006)), float(s.q_de(y0 + 0.006)), max(t.despeje + 0.1, float(s.fondo(y0)) + 0.02), float(s.zt(y0)) - 0.01, "negro", 0.003, 1, 3, False))
    if n == 0:                                                                                 # por el medio y por adentro: lo que se ve por los vidrios
        yy = np.array([v for v in y if s.yD + 0.02 < v < s.yA + 0.3]); zz = np.array([0.0, 0.5, 1.0])
        for a, b in zip(yy[:-1], yy[1:]):
            if any(b0 - 1e-3 <= a and b <= b1 + 1e-3 for _, b0, b1 in tramo): continue
            L = np.stack([[s.piel(s.q_de(v), None, z=0.30 + (float(s.zt(v)) - 0.30) * k, fuera=-0.06) for k in zz] for v in (a, b)]); Q, T = rejilla(L); C.pon(Q, T, PIEZAS, None, "tapizado", afuera=lambda p: p + [1.0, 0, 0])
        Q, T = rejilla(s.techo(0.035)); C.pon(Q, T, PIEZAS, None, "techo", afuera=lambda p: p + [0, 0, 1.0])
        for a, b in [(s.pA, s.yA)] + [(b0 - 0.05, b0 + 0.05) for _, b0, _ in tramo if b0 - 0.05 > s.yD] + ([(s.yD, s.yD + 0.14)] if fb - s.yD > 0.2 else []):
            G2 = s.lado(np.linspace(a, b, 2)[:, None], np.linspace(0, 1, 4)[None], 0.035); Q, T = rejilla(G2); C.pon(Q, T, PIEZAS, None, "techo", afuera=lambda p: p + [1.0, 0, 0])
    detalles(s, C); C = par(C)
    if "cartel" in t.extra and n < 3: cartel(s, C)
    return C, PU, par(VI), VP


def puerta(s, m, a, b, celdas, p):
    """el lado de adentro de la puerta: tapizado, cantos y apoyabrazos"""
    t = s.t; ys = np.linspace(a + 0.006, b - 0.006, 7); z0 = np.maximum(t.despeje + s.bajo * (s.zt(ys) - t.despeje), s.fondo(ys) + 0.004) + 0.006; f = np.linspace(0, 1, 5); g = 0.075
    for e, dentro in ((None, True),):
        I = np.stack([s.piel(s.q_de(ys), None, z=z0 + (s.zt(ys) - z0) * k, fuera=-g) for k in f], 1); Q, T = rejilla(I); m.pon(Q, T, PIEZAS, None, "tapizado", afuera=lambda q: q + [1.0, 0, 0])
        E = np.stack([s.piel(s.q_de(ys), None, z=z0 + (s.zt(ys) - z0) * k) for k in f], 1); v = lambda G: np.concatenate([G[:, 0], G[-1, 1:], G[::-1, -1][1:], G[0, ::-1][1:]]); Q, T = rejilla(np.stack([v(E), v(I)], 1)); m.pon(Q, T, PINTURA, afuera=E.reshape(-1, 3).mean(0))
    M, _, D = s.hueco(a, b, (0.045, 0.05)); D2 = np.stack([M[:, 0], M[:, 1]], 1) - [0.032, 0, 0]
    if not (p == 3 and t.ventanas == "chapa"): Q, T = rejilla(D2); m.pon(Q, T, PIEZAS, None, "negro", afuera=lambda q: q + [1.0, 0, 0]); Q, T = rejilla(np.stack([M[:, 0], D2[:, 0]], 1)); m.pon(Q, T, PINTURA, afuera=M[:, 0].mean(0))
    c = s.piel(s.q_de(0.5 * (a + b)), None, z=0.70 if t.alto < 1.7 else 0.95, fuera=-g - 0.02); m.pon(*caja(c, (0.03, 0.22, 0.025), 0.01), PIEZAS, None, "plastico")


def marco(s, a, b):
    """el marco de la puerta en la carroceria: negro, por donde se ve el corte"""
    t = s.t; m = Malla(); f = np.linspace(0, 1, 5); g = 0.10; ys = np.linspace(a, b, 5)
    for y0, d in ((a, 1), (b, -1)):
        z0 = max(t.despeje + s.bajo * (float(s.zt(y0)) - t.despeje), float(s.fondo(y0))); E = np.stack([s.piel(s.q_de(y0), None, z=z0 + (float(s.zt(y0)) - z0) * k, fuera=-0.004) for k in f]); I = E - [g, 0, 0]; Q, T = rejilla(np.stack([E, I], 1)); m.pon(Q, T, PIEZAS, None, "negro", afuera=lambda q, d=d: q + [0, -d, 0]); E = s.lado(np.full(5, y0), f, 0.004); Q, T = rejilla(np.stack([E, E - [0.05, 0, 0]], 1)); m.pon(Q, T, PIEZAS, None, "negro", afuera=lambda q, d=d: q + [0, -d, 0])
    z0 = np.maximum(t.despeje + s.bajo * (s.zt(ys) - t.despeje), s.fondo(ys)); E = s.piel(s.q_de(ys), None, z=z0, fuera=-0.004); Q, T = rejilla(np.stack([E, E - [0.16, 0, 0]], 1)); m.pon(Q, T, PIEZAS, None, "negro", afuera=lambda q: q - [0, 0, 1.0]); return m


def caja_carga(s):
    """la caja de la pickup: el borde y el hueco"""
    t = s.t; m = Malla(); y0, y1 = s.yR + 0.07, s.yD - 0.02; k = np.flatnonzero(s.G[:, -1, 1] <= s.yD + 1e-4); B = s.G[k, -1]; zf = 0.62; q = s.q[k]
    I = B.copy(); I[:, 0] = np.minimum(B[:, 0], s.ancho(B[:, 1]) - 0.15); I[:, 1] = np.clip(B[:, 1], y0, None)
    Q, T = rejilla(np.stack([B, I + [0, 0, 0.012]], 1)); m.pon(Q, T, PIEZAS, None, "plastico", afuera=V([0, 0, 0]))
    F = I.copy(); F[:, 2] = zf; Q, T = rejilla(np.stack([I + [0, 0, 0.012], F], 1)); m.pon(Q, T, PINTURA, grupo="cj", afuera=lambda p: 2 * p - np.column_stack([0 * p[:, 0], 0 * p[:, 0] + 0.5 * (y0 + y1), p[:, 2]])); Q, T = rejilla(np.stack([F, F * [0, 1, 1]], 1)); m.pon(Q, T, PIEZAS, None, "plastico", afuera=V([0, 0, 0]))
    x = float(I[:, 0].max()); z = float(s.zt(s.yD)) + 0.03; m.pon(V([0, s.yD - 0.01, zf], [x, s.yD - 0.01, zf], [x, s.yD - 0.01, z], [0, s.yD - 0.01, z]), [(0, 1, 2), (0, 2, 3)], PINTURA, afuera=V([0, s.yD + 1, zf]))
    if s.n < 2: a = .5 * t.ancho; z1 = t.rueda + s.Ra + .03; m.pon(*caja((a - .27, s.eje_t, (zf + z1) / 2), (.13, s.Ra + .03, (z1 - zf) / 2), .03 if s.n == 0 else 0), PINTURA)      # (los pasarruedas)
    return m


def detalles(s, C):
    """faros, colas, parrilla, patente, espejos: mitad derecha"""
    t, n = s.t, s.n; zt, zF = float(s.zt(s.yF)), s.t.z_trompa; d = t.despeje; q = lambda x: x; f0 = 0.012 if n == 0 else 0.008; nq = (6, 3, 2, 1)[n]
    if n == 3: C.suma(s.parche(2.30, 2.72, zF - 0.17, zF - 0.06, "crema", 0.01, 1, 1, False)); C.suma(s.parche(0.42, 0.70, t.z_cola - 0.26, t.z_cola - 0.10, "rojo", 0.01, 1, 1, False)); return
    a, b = {"finos": (zF - 0.175, zF - 0.065), "altos": (zF - 0.26, zF - 0.09), "led": (zF - 0.13, zF - 0.07), "cuadrados": (zF - 0.24, zF - 0.08), "redondos": (zF - 0.25, zF - 0.07)}[t.faros]
    if t.faros == "redondos":
        q0 = 2.62; c = s.piel(q0, None, z=0.5 * (a + b), fuera=0.012); P, T = torno(c, (0.10, 1, 0), [(-0.03, .098), (0.012, .098), (0.012, .083)], (16, 9, 6)[n]); C.pon(P, T, PIEZAS, None, "cromo", afuera=c - V([0, .1, 0])); m = 16 if n == 0 else 9 if n == 1 else 6; an = np.linspace(0, 2 * math.pi, m + 1)[:-1]; R = np.column_stack([np.cos(an), np.sin(an)]); P = c + np.column_stack([-R[:, 0] * .084, 0.012 + 0 * an + 0.1 * R[:, 0] * .084, R[:, 1] * .084]); P = np.vstack([c + V([0, 0.022, 0]), P]); C.pon(P, [(0, 1 + i, 1 + (i + 1) % m) for i in range(m)], PIEZAS, np.vstack([[.5, .5], .5 + .46 * R]), "faro_redondo", afuera=c - V([0, 1, 0])); C.suma(s.parche(2.42, 2.50, a + .03, b - .04, "ambar", f0, 2, 1, False))
    else:
        q0, q1 = {"finos": (2.30, 2.72), "altos": (2.34, 2.66), "led": (2.30, 2.74), "cuadrados": (2.44, 2.72)}[t.faros]; za, zb = ([a + .03, a, a - .012], [b + .012, b, b - .012]) if t.faros in ("finos", "led") else ([a + .06, a, a], [b + .015, b, b - .005]) if t.faros == "altos" else (a, b)
        if n == 0: C.suma(s.parche(q0 - 0.012, q1 + 0.008, np.array(za) - .012, np.array(zb) + .012, "negro", 0.005, nq, 1, False))
        C.suma(s.parche(q0, q1, za, zb, "faro", f0, nq, 1 if n else 2))
        if t.faros == "cuadrados": C.suma(s.parche(2.36, 2.435, a, b, "ambar", f0, 2, 1, False))
        if t.faros == "led": C.suma(s.parche(2.36, 2.62, d + .27, d + .37, "faro", f0, nq, 1))
    x0 = 3.0                                                                                   # la parrilla, del medio hacia afuera
    if t.frente == "rejas": C.suma(s.parche(2.76, x0, a + .005, b - .01, "rejilla", 0.004, 3 if n < 2 else 1, 1)); C.suma(s.parche(2.60, x0, d + .10, d + .24, "malla", 0.003, 4 if n < 2 else 1, 1))
    elif t.frente == "boca": C.suma(s.parche(2.66, x0, [d + .16, d + .10, d + .10], [zF - .20, zF - .17, zF - .17], "malla", 0.016, 4 if n < 2 else 1, 1)); C.suma(s.parche(2.44, 2.60, d + .12, d + .26, "malla", 0.004, 2, 1))
    elif t.frente == "liso": C.suma(s.parche(2.55, x0, d + .07, d + .16, "malla", 0.003, 4 if n < 2 else 1, 1)); C.suma(s.parche(2.76, x0, zF - .10, zF - .09, "luz_fina", 0.005, 2, 1, False))
    elif t.frente == "barras": C.suma(s.parche(2.72, x0, a, b, "rejilla", 0.010, 3 if n < 2 else 1, 1)); C.suma(s.parche(2.52, x0, d + .10, d + .20, "malla", 0.003, 4 if n < 2 else 1, 1))
    elif t.frente == "clasica": C.suma(s.parche(2.76, x0, a + .01, b - .02, "rejilla", 0.010, 3 if n < 2 else 1, 1))
    if "cromado" in t.extra or t.clase == "clasico":
        for qa, qb, lado in ((2.0, 3.0, 1), (0.0, 1.0, 0)):                                    # los paragolpes de barra
            Z = d + .20; Q = np.linspace(qa + (.02 if lado else 0), qb - (.02 if not lado else 0), (12, 6, 4)[n]); E = s.piel(Q, None, z=np.full(len(Q), Z), fuera=0.045); o = np.array([[-.03, -.055], [.03, -.045], [.045, 0], [.03, .045], [-.03, .055]]); x, yy, nn = s.planta(Q); G = np.stack([E + np.column_stack([nn[:, 0] * u, nn[:, 1] * u, 0 * u + np.full(len(Q), w)]) for u, w in o], 1); P, T = rejilla(G); C.pon(P, T, PIEZAS, None, "cromo", afuera=s.adentro)
    if n < 2:                                                                                  # patentes y antinieblas
        zp = (t.z_cola - .28) if t.clase != "clasico" else d + .30
        if n == 0: C.suma(s.parche(s.q_x(.262), 3.0, d + .158, d + .292, "negro", .019, 1, 1, False)); C.suma(s.parche(0, s.q_x(.262, True), zp - .012, zp + .122, "negro", .008, 1, 1, False))
        C.suma(s.parche(s.q_x(.25), 3.0, d + .17, d + .28, "blanco", 0.023, 1, 1, False)); C.suma(s.parche(0, s.q_x(.25, True), zp, zp + .11, "blanco", 0.012, 1, 1, False))
        C.suma(s.parche(0.40, 0.56, d + .12, d + .16, "rojo", 0.005, 2, 1, False)); C.suma(s.parche(0, 0.45, d + .02, d + .10, "plastico", 0.004, 4, 1, False))
    # colas
    zc = t.z_cola; F = dict(verticales=(0.42, 0.72, [zc - .30] * 2, [zc - .05] * 2), anchas=(0.26, 0.76, [zc - .19, zc - .20, zc - .17], [zc - .08, zc - .07, zc - .09]), tira=(0.0, 0.76, [zc - .115] * 2, [zc - .075] * 2), altas=(0.50, 0.78, [zc - .36] * 2, [zc + .0] * 2), redondas=(0.42, 0.58, [zc - .26] * 2, [zc - .10] * 2))[t.colas]
    if n == 0: C.suma(s.parche(max(F[0] - .012, 0), F[1] + .012, np.array(F[2]) - .012, np.array(F[3]) + .008, "negro", 0.004, nq, 1, False))
    C.suma(s.parche(F[0], F[1], F[2], F[3], "cola_led" if t.colas == "tira" else "cola", f0, nq, 1 if n else 2))
    if n < 2 or t.clase != "deportivo":                                                          # espejos
        p = s.lado(s.yA - 0.10, 0.10) + V([0.10, -0.02, 0.03 if t.alto < 1.7 else 0.10]); alto = 0.065 if t.alto < 1.8 else 0.13; P, T = esfera(p, (.105, .06, alto), (10, 6, 4)[n], (7, 4, 3)[n]); P[:, 1] = np.maximum(P[:, 1], p[1] - 0.028); C.pon(P, T, PINTURA if "campo" not in t.extra and t.clase != "furgoneta" and t.clase != "clasico" else PIEZAS, None, "plastico" if t.clase != "clasico" else "cromo", afuera=p)
        if n == 0:
            a = np.linspace(0, 2 * math.pi, 13)[:-1]; R = np.column_stack([.090 * np.cos(a), 0 * a - .0295, (alto - .012) * np.sin(a)]) + p; C.pon(np.vstack([p + V([0, -.0295, 0]), R]), [(0, 1 + i, 1 + (i + 1) % 12) for i in range(12)], PIEZAS, None, "espejo", afuera=p + V([0, 1, 0])); C.pon(*tubo([p + V([-.13, .02, -.035]), p + V([-.04, .01, -.02])], .018, 6), PIEZAS, None, "negro")
    if n == 0:
        w0 = s.tapa_p(s.piel(s.q_de(s.yA), 1.0)[None], 0.55, False)[0]; w1 = s.techo_p(s.yAt, 0.0); k = 0.42; w = w0 + (w1 - w0) * k; w[0] = -0.05; C.pon(*tubo([w0 + V([0, .012, .004]), w + V([0, .016, .014])], .007, 4), PIEZAS, None, "negro"); C.pon(*tubo([V([.42, s.yR + .10, d + .02]), V([.42, s.yR + .005, d + .015])], .028, 8), PIEZAS, None, "plata")
    if "barras_techo" in t.extra and n < 2:
        yy = np.linspace(s.yDt + .12, s.yAt - .18, 5); E = s.techo_p(yy, 0.90); E[:, 2] += [.0, .045, .05, .045, .0]; C.pon(*tubo(E, .014, 6 if n == 0 else 4), PIEZAS, None, "plata")
    if "aleron" in t.extra and n < 3:
        E = s.techo_p(s.yDt, np.linspace(1, 0, 4)); P, T = rejilla(np.stack([E + [0, .05, .006], E + [0, -.13, .012], E + [0, -.12, -.02], E + [0, .02, -.03]], 1)); C.pon(P, T, PINTURA, afuera=V([0, s.yDt, t.alto - .10]))
    if "alita" in t.extra and n < 3: zz = float(s.zt(s.yR + .1)) + .05; C.pon(*caja((.30, s.yR + .14, zz + .10), (.32, .10, .012), .008, -6), PINTURA); C.pon(*caja((.44, s.yR + .15, zz + .03), (.02, .05, .07)), PIEZAS, None, "negro")


def cartel(s, C):
    """el cartel del techo (entero, sin espejar: lleva letras)"""
    c = s.techo_p(0.5 * (s.pB + s.yAt), 0.0); h, w = .15, .23; x = [-w, w]
    for d in (1, -1): C.pon(c + V([-w * d, -.075 * -d, 0], [w * d, .075 * d, 0], [w * .9 * d, .045 * d, h], [-w * .9 * d, .045 * d, h]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(1, 1), (0, 1), (0, 0), (1, 0)], "taxi", afuera=c + V([0, 0, .05]))
    for d in (1, -1): C.pon(c + V([w * d, -.075, 0], [w * d, .075, 0], [w * .9 * d, .045, h], [w * .9 * d, -.045, h]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(.04, .95)] * 4, "taxi", afuera=c + V([0, 0, .05]))
    C.pon(c + V([-w * .9, -.045, h], [w * .9, -.045, h], [w * .9, .045, h], [-w * .9, .045, h]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(.04, .95)] * 4, "taxi", afuera=c)


def rueda(s, der):
    """una rueda de costado (la cara para afuera), con su centro en el origen"""
    t, n = s.t, s.n; R, w = t.rueda, 0.105 if t.clase != "deportivo" else 0.125; r = R * (0.68 if t.clase != "clasico" else 0.62); k = (22, 14, 8)[n]; m = Malla(); cel = "llanta_negra" if "llanta_oscura" in t.extra else "llanta"; ce = V([-.3, 0, 0])
    per = [(-w, r * .9), (-w, R * .95), (-w * .8, R), (w * .8, R), (w, R * .95), (w * .98, r)] if n == 0 else [(-w, R * .97), (w * .85, R), (w, r)] if n == 1 else [(-w, R), (w, R), (w, r)]
    m.pon(*torno((0, 0, 0), (1, 0, 0), per, k), PIEZAS, None, "caucho", filo=50, afuera=lambda p: np.column_stack([np.clip(p[:, 0], -.03, .03), p[:, 1] * .8, p[:, 2] * .8]))
    if n == 2: m.pon(*disco((w * .9, 0, 0), (1, 0, 0), r, k), PIEZAS, None, cel, afuera=ce); return m
    m.pon(*torno((0, 0, 0), (1, 0, 0), [(w * .98, r), (w * .92, r * .93), (0.02, r * .88)], k), PIEZAS, None, cel, afuera=lambda p: 2 * p - np.column_stack([p[:, 0] - .02, 0 * p[:, 0], 0 * p[:, 0]])); m.pon(*disco((0.02, 0, 0), (1, 0, 0), r * .88, k), PIEZAS, None, "negro", afuera=ce)
    if n == 0: m.pon(*torno((0, 0, 0), (1, 0, 0), [(0.03, r * .62), (0.032, r * .2)], 20), PIEZAS, None, "disco", afuera=ce)
    def rayos(c, a0, a1, x0=.92, x1=.80):
        for i in range(c):
            h = 2 * math.pi * i / c; d, l = V([0, math.cos(h), math.sin(h)]), V([0, -math.sin(h), math.cos(h)]); e = V([w, 0, 0]); q = [d * r * .12 + l * a0 + e * x1, d * r * .95 + l * a1 + e * x0, d * r * .95 - l * a1 + e * x0, d * r * .12 - l * a0 + e * x1]; P = V(q); D = P - e * .32 + 0; I = np.vstack([P, D]); m.pon(I, [(0, 1, 2), (0, 2, 3), (0, 4, 5), (0, 5, 1), (3, 2, 6), (3, 6, 7)], PIEZAS, None, cel, filo=20, afuera=I.mean(0) - e * .1)
    if t.llanta == "cinco": rayos(5, .030, .046)
    elif t.llanta == "diez": rayos(10, .012, .017)
    elif t.llanta == "doble": [rayos(5, .012, .018)]; rayos(7 if False else 5, .040, .012, .92, .78)
    elif t.llanta == "turbina": rayos(8, .010, .040)
    elif t.llanta == "chapa": m.pon(*torno((0, 0, 0), (1, 0, 0), [(w * .80, r * .93), (w * .55, r * .72), (w * .72, r * .50), (w * .60, r * .25), (w * .60, 0)], k if n else 24), PIEZAS, None, "gris" if t.clase == "furgoneta" else cel, afuera=ce)
    elif t.llanta == "taza": m.pon(*torno((0, 0, 0), (1, 0, 0), [(w * .70, r * .93), (w * .55, r * .70), (w * .55, r * .62)], k), PIEZAS, None, "crema", afuera=ce); m.pon(*torno((0, 0, 0), (1, 0, 0), [(w * .60, r * .64), (w * .95, r * .45), (w * 1.05, 0)], k), PIEZAS, None, "cromo", filo=60, afuera=ce)
    m.pon(*torno((0, 0, 0), (1, 0, 0), [(w * .78, r * .19), (w * .90, r * .16), (w * .92, 0)], 10 if n == 0 else 6), PIEZAS, None, cel, afuera=ce); return m


def asientos(s):
    """caderas: [(x, y, z)] conductor, acompanante, atras izquierda, atras derecha"""
    t = s.t; piso = t.despeje + 0.13; x = 0.215 * t.ancho; zc = {"furgoneta": .82, "pickup": .72, "suv": .64}.get(t.clase, .50); zc = min(zc, t.alto - .055 - .83 * (1 if t.clase != "deportivo" else .955)); a = [(-x, s.cadera_y, zc), (x, s.cadera_y, zc)]
    if t.asientos > 2: a += [(-x * .98, s.cadera_y - .80, zc + .015), (x * .98, s.cadera_y - .80, zc + .015)]
    return a


def interior(s):
    """tablero, butacas y piso; el volante va aparte (se mueve)"""
    t, n = s.t, s.n; m = Malla(); A = asientos(s); piso = t.despeje + 0.12; hx, hy, hz = A[1]; w = float(s.ancho(hy)) - .09; tap = "cuero" if "cuero" in t.extra else "tapizado_claro" if t.masa % 200 < 100 else "tela"
    fondo = max(s.yD + .05, (A[2][1] if len(A) > 2 else hy) - .45); fr = s.yA + .12
    if n == 1:
        zt = float(s.zt(hy)) - .02; m.pon(V([-w, fondo, zt - .10], [w, fondo, zt - .10], [w, fr, zt - .10], [-w, fr, zt - .10]), [(0, 1, 2), (0, 2, 3)], PIEZAS, None, "negro", afuera=V([0, 0, 0]))
        for x, y, z in A[:2]: m.pon(*caja((x, y - .17, z + .30), (.22, .06, .33), 0, 18), PIEZAS, None, tap)
        if len(A) > 2: m.pon(*caja((0, A[2][1] - .17, A[2][2] + .25), (w * .85, .06, .30), 0, 20), PIEZAS, None, tap)
        m.pon(*caja((0, s.yA - .12, float(s.zt(s.yA)) - .06), (w * .95, .22, .07)), PIEZAS, None, "tablero"); return m
    m.pon(V([-w, fondo, piso], [w, fondo, piso], [w, fr, piso], [-w, fr, piso]), [(0, 1, 2), (0, 2, 3)], PIEZAS, None, "alfombra", afuera=V([0, 0, -1]))
    def butaca(x, y, z, a=.235):
        m.pon(*caja((x, y + .16, z - .13), (a, .27, .075), .04, 6), PIEZAS, None, tap); m.pon(*caja((x, y - .20, z + .22), (a * .97, .065, .33), .045, 18), PIEZAS, None, tap); m.pon(*caja((x, y - .34, z + .65), (.13, .045, .085), .035, 12), PIEZAS, None, tap); m.pon(*caja((x, y + .12, z - .28), (a * .8, .22, max((z - .2 - piso) / 2, .02))), PIEZAS, None, "negro")
        for l in (-.05, .05): m.pon(*tubo([(x + l, y - .31, z + .52), (x + l, y - .335, z + .60)], .008, 4, False), PIEZAS, None, "plata")
    for a in A[:2]: butaca(*a)
    if len(A) > 2:
        x, y, z = 0, A[2][1], A[2][2]; a = min(w * .93, .66); m.pon(*caja((0, y + .14, z - .13), (a, .27, .08), .04, 5), PIEZAS, None, tap); m.pon(*caja((0, y - .19, z + .20), (a, .06, .32), .045, 20), PIEZAS, None, tap); m.pon(*caja((0, y + .08, (piso + z - .2) / 2), (a, .18, max((z - .2 - piso) / 2, .02))), PIEZAS, None, "negro")
        for q in A[2:]: m.pon(*caja((q[0], y - .335, z + .57), (.12, .04, .07), .03, 14), PIEZAS, None, tap)
        if y - .45 - s.yD > .1 or not t.caja: b = y - .33; z1 = float(s.zt(max(b - .1, s.yD))) - .01; m.pon(V([-w, s.yD + .02, z1], [w, s.yD + .02, z1], [w, b, z1], [-w, b, z1]), [(0, 1, 2), (0, 2, 3)], PIEZAS, None, "negro", afuera=V([0, 0, 0]))
    else:
        b = hy - .46; z1 = min(float(s.zt(b)) + .0, hz + .4); alta = t.ventanas == "chapa"; zm = min(float(s.zt(b)), z1) - .02; wa = float(s.xr(b)) - .06 if alta else w; za = t.alto - .10 if alta else z1; m.pon(V([-w, b, piso], [w, b, piso], [w, b, zm], [wa, b, za], [-wa, b, za], [-w, b, zm]), [(0, 1, 2), (0, 2, 5), (5, 2, 3), (5, 3, 4)], PIEZAS, None, "gris", afuera=V([0, b - 1, 0]))
        if not (alta or t.caja): m.pon(V([-w, s.yD + .02, z1], [w, s.yD + .02, z1], [w, b, z1], [-w, b, z1]), [(0, 1, 2), (0, 2, 3)], PIEZAS, None, "negro", afuera=V([0, 0, 0]))
    # el tablero: un perfil de punta a punta
    zc = float(s.zt(s.yA)) + .0; yd = hy + .70; W = w + .0; per = [(s.yA + .10, zc + .005), (s.yA - .05, zc + .015), (max(yd + .06, s.yA - .45), zc + .01), (max(yd, s.yA - .5), zc - .04), (max(yd + .02, s.yA - .48), zc - .20), (max(yd + .10, s.yA - .40), zc - .32), (s.yA - .02, zc - .36)]; P = np.stack([V([[k * W * (1 - .0 * j), y, z] for y, z in per]) for j, k in enumerate((-1, -.4, .4, 1))]); Q, T = rejilla(P); m.pon(Q, T, PIEZAS, None, "tablero", filo=50, afuera=lambda p: np.column_stack([p[:, 0], 0 * p[:, 0] + s.yA + .1, 0 * p[:, 0] + zc - .18]))
    y0 = max(yd, s.yA - .5); m.pon(*caja((-abs(hx), y0 + .02, zc + .03), (.17, .07, .035), .02, 0), PIEZAS, None, "plastico"); m.pon(V([-abs(hx) - .13, y0 - .052, zc - .005], [-abs(hx) + .13, y0 - .052, zc - .005], [-abs(hx) + .13, y0 - .048, zc + .055], [-abs(hx) - .13, y0 - .048, zc + .055]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(0, 1), (1, 1), (1, 0), (0, 0)], "pantalla", afuera=V([0, y0 + 1, zc]))
    m.pon(*caja((0, y0 - .005, zc - .085), (.12, .012, .06), .005), PIEZAS, None, "negro")
    if t.clase != "furgoneta": m.pon(*caja((0, hy + .22, hz - .10), (.075, .42, .09), .03), PIEZAS, None, "tablero"); m.pon(*tubo([(0, hy + .34, hz - .02), (0, hy + .35, hz + .09)], .014, 6), PIEZAS, None, "negro"); m.pon(*esfera((0, hy + .35, hz + .10), .028, 7, 5), PIEZAS, None, "negro")
    e = s.techo_p(s.yAt - .10, 0.0); m.pon(*caja((0, e[1], e[2] - .115), (.11, .012, .03), .008), PIEZAS, None, "negro"); return m


def volante_centro(s): x, y, z = asientos(s)[0]; return V([x, y + (.44 if s.t.clase != "furgoneta" else .42), z + (.27 if s.t.clase != "deportivo" else .29)])
INCLINA = 24.0                                                                                 # del volante, grados desde la vertical


def volante(s):
    m = Malla(); R = .185; a = math.radians(INCLINA); eje = V([0, -math.cos(a), math.sin(a)]); u = V([1, 0, 0]); w = np.cross(eje, u); h = np.linspace(0, 2 * math.pi, 17); m.pon(*tubo([R * (math.cos(q) * u + math.sin(q) * w) for q in h], .014, 5, False, arriba=eje), PIEZAS, None, "volante"); m.pon(*torno((0, 0, 0), eje, [(-.03, .06), (.015, .055), (.022, 0)], 10), PIEZAS, None, "volante", afuera=-eje * .05)
    for q in (0, math.pi, -math.pi / 2): d = math.cos(q) * u + math.sin(q) * w; m.pon(*tubo([d * .04, d * (R - .005)], .013, 4, False, chato=.5, arriba=eje), PIEZAS, None, "plata")
    return m


def persona(s, k, quien):
    """sentada en el asiento k. quien 1 pelo corto, 2 pelo largo y mas menuda"""
    t, n = s.t, s.n; x, y, z = asientos(s)[k]; m = Malla(); e = (1.0 if quien == 1 else .94) * (1 if t.clase != "deportivo" else .955); o = V([x, y, z]); p = lambda a, b, c: o + V([a, b, c]) * e; L = 1.0 if n == 0 else .5; g = lambda a, b: a if n == 0 else b
    piel, rem = ("piel", "remera") if (k + quien) % 2 else ("piel2", "remera2"); hw = .185 if quien == 1 else .165; piso = t.despeje + .14
    # el torso: elipses de la cadera al cuello
    f = [(0, -.02, -.07, .17, .12), (0, -.04, .06, .155, .115), (0, -.10, .25, .165, .115), (0, -.155, .40, hw, .10), (0, -.175, .475, .11, .075), (0, -.165, .54, .052, .055)] if n == 0 else [(0, -.02, -.07, .17, .12), (0, -.12, .30, .17, .115), (0, -.165, .47, .13, .08)]
    an = np.linspace(0, 2 * math.pi, g(10, 5) + 1); Q, T = rejilla([p(a, b, c) + e * np.column_stack([ra * np.cos(an), rb * np.sin(an), 0 * an]) for a, b, c, ra, rb in f]); m.pon(Q, T, GENTE, None, rem, afuera=lambda q: np.column_stack([0 * q[:, 0] + x, np.interp(q[:, 2], [o[2], o[2] + .5], [y - .02, y - .17]), q[:, 2]]), filo=70)
    c = p(0, -.135, .655); m.pon(*esfera(c, V([.075, .095, .115]) * e, g(10, 6), g(8, 4)), GENTE, None, piel, afuera=c, filo=80); h = c + V([0, -.015, .018]); q, T = esfera(h, V([.084, .102, .115]) * e, g(10, 6), g(7, 3), -.15 if quien == 1 else -.75); r = q - h; fr = (r[:, 1] > .045) & (r[:, 2] < .055); q[fr, 1] = h[1] + .045; m.pon(q, T, GENTE, None, "pelo", afuera=h, filo=80)
    if n == 0: m.pon(*esfera(c + V([0, .095, -.008]) * e, .014, 5, 4), GENTE, None, piel); m.pon(*caja(c + V([0, .082, -.052]) * e, (.022, .008, .005)), GENTE, None, "labio"); [m.pon(*caja(c + V([l * .031, .084, .014]) * e, (.012, .006, .006)), GENTE, None, "pelo") for l in (-1, 1)]
    vc = volante_centro(s); a = math.radians(INCLINA); w = V([0, math.sin(a), math.cos(a)])
    for l in (-1, 1):
        ho = p(l * (hw + .005), -.155, .40)
        if k == 0: ma = vc + V([l * .175, -.01, 0]) + w * .04; co = 0.5 * (ho + ma) + V([l * .07, -.06, -.13])
        else: ma = p(l * .10, .27, .07); co = p(l * (hw + .05), -.02, .15)
        m.pon(*tubo([ho, co] if n else [ho, 0.55 * ho + .45 * co, co], [.05, .042] if n else [.055, .05, .042], g(6, 4)), GENTE, None, rem, filo=70); m.pon(*tubo([co, ma], [.036, .026], g(6, 4)), GENTE, None, piel, filo=70)
        if n == 0: m.pon(*esfera(ma, (.034, .045, .034), 6, 4), GENTE, None, piel)
        if n == 0:
            ro = V([x + l * .13, y + .43 * e, max(z + .10, piso + .30)]); pi = V([x + l * .11, min(y + .74 * e, s.yA + .10), piso + .05]); m.pon(*tubo([p(l * .09, .0, -.02), ro], [.085, .062], 6), GENTE, None, "pantalon", filo=70); m.pon(*tubo([ro, pi], [.058, .042], 6), GENTE, None, "pantalon", filo=70); m.pon(*caja(pi + V([0, .06, -.015]), (.045, .11, .035), .015), GENTE, None, "calzado")
    return m


def lejos(s):
    """niveles 2 y 3: una sola malla, con las ruedas y todo, sin vidrio transparente"""
    C, _, VI, _ = carroceria(s); t = s.t
    for e in (s.eje_d, s.eje_t):
        x = .5 * t.ancho - .11 - (0 if s.n == 2 else -.10)
        if s.n == 2: r = rueda(s, True).mueve(lambda P, e=e: P + [x, e, t.rueda]); C.suma(par(r))
        else: a = np.linspace(0, 2 * math.pi, 7)[:-1]; P = np.column_stack([0 * a + .5 * t.ancho + .004, e + t.rueda * np.cos(a), t.rueda + t.rueda * np.sin(a)]); m = Malla(); m.pon(P, [(0, 1, 2), (0, 2, 3), (0, 3, 4), (0, 4, 5)], PIEZAS, None, "caucho", afuera=V([0, e, t.rueda])); C.suma(par(m))
    return C.suma(VI)
