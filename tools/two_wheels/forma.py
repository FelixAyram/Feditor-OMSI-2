"""Formas para los modelos de dos ruedas: x a la derecha, y hacia adelante, z arriba, el piso en z = 0, metros.
Cada forma (G) lleva su `tinta`: una funcion (p, n, c) -> color de cada punto, que hornea.py pasa a la textura.
NIVEL[0] es el nivel de detalle con que se arma todo: 0 de cerca, 1 desde 25 m, 2 desde 80 m."""
import math
import numpy as np, numba as nb
import fast_simplification
from skimage.measure import marching_cubes

NIVEL = [0]
V = lambda *a: np.array(a if len(a) > 1 else a[0], float)
por = lambda *a: a[min(NIVEL[0], len(a) - 1)]            # el valor de este nivel


def unit(a):
    a = np.asarray(a, float)
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-9)


def rot(ax=0, ay=0, az=0):
    ax, ay, az = map(math.radians, (ax, ay, az))
    X = V([[1, 0, 0], [0, math.cos(ax), -math.sin(ax)], [0, math.sin(ax), math.cos(ax)]])
    Y = V([[math.cos(ay), 0, math.sin(ay)], [0, 1, 0], [-math.sin(ay), 0, math.cos(ay)]])
    Z = V([[math.cos(az), -math.sin(az), 0], [math.sin(az), math.cos(az), 0], [0, 0, 1]])
    return Z @ Y @ X


class G:
    """una malla con su tinta; esc: cuanta textura se lleva (1 = lo normal)"""
    def __init__(s, P, N, T, tinta, esc=1.0):
        s.P, s.N, s.T, s.tinta, s.esc = np.asarray(P, float), unit(N), np.asarray(T, np.int64).reshape(-1, 3), tinta, esc * getattr(tinta, "esc", 1.0)
        a, b, c = s.P[s.T[:, 0]], s.P[s.T[:, 1]], s.P[s.T[:, 2]]; g = np.cross(b - a, c - a)
        ok = np.linalg.norm(g, axis=1) > 1e-11; s.T, g = s.T[ok], g[ok]
        mal = (g * s.N[s.T].sum(1)).sum(1) < 0; s.T[mal] = s.T[mal][:, [0, 2, 1]]        # (todas mirando para el lado de sus normales)

    def tam(s): return np.linalg.norm(s.P.max(0) - s.P.min(0)) if len(s.P) else 0.0


sirve = lambda g: g is not None and len(g.T) > 0 and g.tam() >= por(0.0, 0.06, 0.22)          # (lo chico, de lejos no esta)


class Pieza:
    """lo que se mueve junto: formas, cada una derecha o espejada (la espejada usa la misma textura)"""
    def __init__(s): s.g = []
    def pon(s, *gs):
        s.g += [(g, False) for g in gs if sirve(g)]; return s
    def par(s, *gs):
        for g in gs:
            if sirve(g): s.g += [(g, False), (g, True)]
        return s
    def izq(s, *gs):
        s.g += [(g, True) for g in gs if sirve(g)]; return s
    def suma(s, *ps):
        for p in ps: s.g += p.g
        return s
    def espejo(s):
        o = Pieza(); o.g = [(g, not e) for g, e in s.g]; return o


# ------------------------------------------------------------------ formas de barrido
def curva(q, m):
    """los puntos q con m pasos entre uno y otro, suave (Catmull-Rom)"""
    q = V(q)
    if m <= 1 or len(q) < 3: return q
    d = np.diff(q, axis=0); L = np.maximum(np.linalg.norm(d[:, :3], axis=1), 1e-6)[:, None]; v = d / L; w = np.vstack([v[:1], (v[:-1] * L[1:] + v[1:] * L[:-1]) / (L[:-1] + L[1:]), v[-1:]]); o = []
    for i in range(len(d)):                    # (la tangente, por el largo de cada tramo: con tramos muy distintos no se pasa de largo)
        for t in np.arange(m) / m: o.append(q[i] * (2 * t ** 3 - 3 * t ** 2 + 1) + q[i + 1] * (3 * t ** 2 - 2 * t ** 3) + w[i] * L[i] * (t ** 3 - 2 * t ** 2 + t) + w[i + 1] * L[i] * (t ** 3 - t ** 2))
    return V(o + [q[-1]])


def barrido(camino, perfil, tinta, escala=None, arriba=(0, 0, 1), duro=40, tapas=True, cerrado=True, esc=1.0):
    """perfil (costado, arriba) a lo largo del camino; escala (k,) o (k, 2); duro: desde que angulo un canto es filo"""
    c = V(camino); k = len(c); pf = V(perfil); n = len(pf)
    e = np.ones((k, 2)) if escala is None else V(escala)
    if e.ndim == 1: e = np.column_stack([e, e])
    t = unit(np.gradient(c, axis=0)); up = V(arriba)
    lado = np.cross(t[0], up)
    if np.linalg.norm(lado) < 0.05: lado = np.cross(t[0], (0, 1, 0))
    marcos = []
    for i in range(k):
        lado = unit(lado - t[i] * (lado @ t[i])); marcos.append((lado, np.cross(lado, t[i])))
    # el sentido del perfil, y las normales de sus lados
    sig = np.roll(pf, -1, 0); area = (pf[:, 0] * sig[:, 1] - sig[:, 0] * pf[:, 1]).sum()
    d = sig - pf; nl = unit(np.column_stack([d[:, 1], -d[:, 0]]) * (1 if area > 0 or not cerrado else -1))
    P, N, T = [], [], []
    lados = n if cerrado else n - 1; cd = math.cos(math.radians(duro))
    dl = np.gradient(e, axis=0) / np.maximum(np.linalg.norm(np.gradient(c, axis=0), axis=1), 1e-6)[:, None]
    for j in range(lados):
        nj, na, ns = nl[j], nl[j - 1], nl[(j + 1) % n]
        n0 = unit(nj + na) if (cerrado or j > 0) and nj @ na > cd else nj
        n1 = unit(nj + ns) if (cerrado or j < lados - 1) and nj @ ns > cd else nj
        for q, m in ((pf[j], n0), (sig[j], n1)):
            for i in range(k):
                a, b = marcos[i]
                P.append(c[i] + a * q[0] * e[i, 0] + b * q[1] * e[i, 1])
                N.append(a * m[0] / max(e[i, 0], 1e-3) + b * m[1] / max(e[i, 1], 1e-3) - t[i] * (dl[i] @ (np.abs(q) * np.abs(m))) / max(min(e[i]), 1e-3))
        o = 2 * k * j
        T += [x for i in range(k - 1) for x in ((o + i, o + i + 1, o + k + i + 1), (o + i, o + k + i + 1, o + k + i))]
    if tapas and cerrado:
        for i, s in ((0, -1), (k - 1, 1)):
            if min(e[i]) < 0.02: continue
            a, b = marcos[i]; o = len(P); P.append(c[i] + a * pf[:, 0].mean() * e[i, 0] + b * pf[:, 1].mean() * e[i, 1]); N.append(t[i] * s)
            for q in pf: P.append(c[i] + a * q[0] * e[i, 0] + b * q[1] * e[i, 1]); N.append(t[i] * s)
            T += [(o, o + 1 + j, o + 1 + (j + 1) % n) for j in range(n)]
    return G(P, N, T, tinta, esc)


circulo = lambda n: [(math.cos(2 * math.pi * i / n), math.sin(2 * math.pi * i / n)) for i in range(n)]


def tubo(q, r, tinta, n=10, liso=4, tapas=True, esc=1.0, fino=False, arriba=(0, 0, 1)):
    """un cano por los puntos q, de radio r (uno, o uno por punto). fino: no hace falta de lejos"""
    if fino and NIVEL[0] > 0: return None
    if NIVEL[0] == 2 and np.max(r) < 0.006: return None
    m = por(max(1, liso - 1) if liso < 5 else liso - 2, max(1, liso // 2), 1); rr = np.broadcast_to(V([r] * len(q) if np.isscalar(r) else r), (len(q),))
    w = curva(np.column_stack([V(q), rr]), m)
    n = por(max(4, round(n * 0.75)), max(4, round(n * 0.4)), 3); f = 1.0 / math.cos(math.pi / n) if n < 6 else 1.0
    return barrido(w[:, :3], circulo(n), tinta, w[:, 3] * f, arriba, 100, tapas, esc=esc)


def revol(c, eje, perfil, tinta, n=24, duro=35, esc=1.0, cerrado=False):
    """el perfil (a lo largo del eje, radio) dado vuelta alrededor del eje"""
    e = unit(V(eje)); u = unit(np.cross(e, (0, 0, 1) if abs(e[2]) < 0.9 else (0, 1, 0))); w = np.cross(e, u); c = V(c)
    n = por(max(6, round(n * 0.86)), max(6, round(n * 0.45)), max(5, n // 4)); q = V(perfil); cd = math.cos(math.radians(duro)); m = len(q) if cerrado else len(q) - 1
    d = np.roll(q, -1, 0) - q; nl = unit(np.column_stack([-d[:, 1], d[:, 0]])); P, N, T = [], [], []
    a = 2 * math.pi * np.arange(n + 1) / n; R = np.outer(np.cos(a), u) + np.outer(np.sin(a), w)
    for j in range(m):
        x = nl[j]; s = (j + 1) % len(q)
        n0 = unit(x + nl[j - 1]) if (cerrado or j > 0) and x @ nl[j - 1] > cd else x
        n1 = unit(x + nl[s]) if (cerrado or j < m - 1) and x @ nl[s] > cd else x
        for v, k in ((q[j], n0), (q[s], n1)):
            P.append(c + e * v[0] + R * v[1]); N.append(e * k[0] + R * k[1])
        o = 2 * (n + 1) * j
        T += [x for i in range(n) for x in ((o + i, o + i + 1, o + n + 1 + i + 1), (o + i, o + n + 1 + i + 1, o + n + 1 + i))]
    return G(np.concatenate(P), np.concatenate(N), T, tinta, esc)


def caja(c, h, tinta, gira=(0, 0, 0), bisel=0.004, esc=1.0):
    """una caja de medios lados h con los cantos matados"""
    M = rot(*gira); c, h = V(c), V(h); b = min(bisel, 0.45 * h.min()) if NIVEL[0] == 0 else 0.0
    P, N, ix = [], [], {}
    for a in range(3):
        for s in (-1, 1):
            for q in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                o = [i for i in range(3) if i != a]; g = [0, 0, 0]; g[a] = s; g[o[0]], g[o[1]] = q
                p = V(g) * h; p[o[0]] -= q[0] * b; p[o[1]] -= q[1] * b; m = np.zeros(3); m[a] = s
                ix[(a, tuple(g))] = len(P); P.append(p); N.append(m)
    T = []
    for a in range(3):
        o = [i for i in range(3) if i != a]
        for s in (-1, 1):
            f = [ix[(a, tuple(s if i == a else (q[0] if i == o[0] else q[1]) for i in range(3)))] for q in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
            T += [(f[0], f[1], f[2]), (f[0], f[2], f[3])]
    if b > 0:
        for a in range(3):                                       # los cantos a lo largo de cada eje
            o = [i for i in range(3) if i != a]
            for s0 in (-1, 1):
                for s1 in (-1, 1):
                    g = lambda z: tuple(z if i == a else (s0 if i == o[0] else s1) for i in range(3))
                    f = [ix[(o[0], g(-1))], ix[(o[0], g(1))], ix[(o[1], g(1))], ix[(o[1], g(-1))]]; T += [(f[0], f[1], f[2]), (f[0], f[2], f[3])]
        for x in (-1, 1):
            for y in (-1, 1):
                for z in (-1, 1): T.append(tuple(ix[(a, (x, y, z))] for a in range(3)))
    P, N = V(P), V(N); T = np.array(T); n = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    mal = (n * P[T].mean(1)).sum(1) < 0; T[mal] = T[mal][:, [0, 2, 1]]
    return G(P @ M.T + c, N @ M.T, T, tinta, esc)


arco = lambda c, R, a0, a1, k: [V(c) + V([0, math.cos(a), math.sin(a)]) * R for a in np.radians(np.linspace(a0, a1, por(k, max(3, k // 2), 3)))]


# ------------------------------------------------------------------ cuerpos: distancia con signo, y su piel
largo = lambda p: np.sqrt((p * p).sum(-1))


def cap(a, b, ra, rb):
    a, b = V(a), V(b); d = b - a; dd = d @ d
    def f(p):
        t = np.clip(((p - a) @ d) / dd, 0, 1); return largo(p - a - t[:, None] * d) - (ra + (rb - ra) * t)
    return f


def elip(c, r, M=None):
    c, r = V(c), V(r)
    def f(p):
        q = p - c
        if M is not None: q = q @ M
        k0 = largo(q / r); k1 = largo(q / r ** 2); return np.where(k0 < 1e-3, -r.min(), k0 * (k0 - 1) / np.maximum(k1, 1e-6))
    return f


def bloque(c, h, r, M=None):
    c, h = V(c), V(h) - r
    def f(p):
        q = p - c
        if M is not None: q = q @ M
        q = np.abs(q) - h; return largo(np.maximum(q, 0)) + np.minimum(q.max(-1), 0) - r
    return f


def une(k, *fs):
    def f(p):
        d = fs[0](p)
        for g in fs[1:]:
            e = g(p); h = np.clip(0.5 + 0.5 * (e - d) / k, 0, 1); d = e * (1 - h) + d * h - k * h * (1 - h)
        return d
    return f


def saca(k, a, *bs):
    def f(p):
        d = a(p)
        for g in bs:
            e = -g(p); h = np.clip(0.5 - 0.5 * (e - d) / k, 0, 1); d = e * (1 - h) + d * h + k * h * (1 - h)
        return d
    return f


espejado = lambda f: (lambda p: f(np.column_stack([np.abs(p[:, 0]), p[:, 1:]])))
plano = lambda c, n: (lambda p, c=V(c), n=unit(V(n)): (p - c) @ n)         # adentro: del lado contrario a n
corta = lambda a, *bs: (lambda p: np.maximum.reduce([a(p)] + [b(p) for b in bs]))
con = lambda f, h: (lambda p: f(p) - h(p))                                  # la superficie corrida h hacia afuera


def grad(f, p, e=0.002):
    g = np.empty_like(p)
    for i in range(3):
        d = np.zeros(3); d[i] = e; g[:, i] = f(p + d) - f(p - d)
    return g / (2 * e)


def cuerpo(f, lo, hi, h, tris, tinta, esc=1.0):
    """la piel de f < 0 dentro de la caja lo..hi: paso h, unos `tris` triangulos de cerca"""
    h = h * por(1.0, 1.7, 2.6); tris = int(tris * por(0.56, 0.11, 0.028)); lo, hi = V(lo) - 2 * h, V(hi) + 2 * h
    ax = [np.arange(lo[i], hi[i] + h, h) for i in range(3)]; g = np.stack(np.meshgrid(*ax, indexing="ij"), -1); s = g.shape[:3]
    vol = f(g.reshape(-1, 3)).reshape(s)
    if not (vol.min() < 0 < vol.max()): return None
    p, t, _, _ = marching_cubes(vol, 0.0, spacing=(h, h, h)); p = p + lo
    a, b, c = p[t[:, 0]], p[t[:, 1]], p[t[:, 2]]
    if (np.cross(a, b) * c).sum() < 0: t = t[:, ::-1]
    if len(t) > tris: p, t = fast_simplification.simplify(p.astype(np.float32), t.astype(np.int32), target_count=max(8, tris), agg=5.0); p = p.astype(float)
    e = 0.0025 * por(1, 2, 5)
    for _ in range(2):
        n = grad(f, p, e); p = p - n * np.clip(f(p), -h, h)[:, None] / np.maximum((n * n).sum(1), 0.25)[:, None] * 0.9
    n = unit(grad(f, p, e)); g = G(p, n, t, tinta, esc); return g


# ------------------------------------------------------------------ ruido
@nb.njit(cache=True)
def _ruido(P, sem, oct):
    o = np.zeros(len(P))
    for i in range(len(P)):
        amp, tot, f = 1.0, 0.0, 1.0
        for k in range(oct):
            x, y, z = P[i, 0] * f + 17.3 * k + sem, P[i, 1] * f + 5.1 * k, P[i, 2] * f + 9.7 * k
            ix, iy, iz = int(np.floor(x)), int(np.floor(y)), int(np.floor(z)); fx, fy, fz = x - ix, y - iy, z - iz
            fx, fy, fz = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy), fz * fz * (3 - 2 * fz); v = 0.0
            for a in range(2):
                for b in range(2):
                    for c in range(2):
                        h = ((ix + a) * 374761393 + (iy + b) * 668265263 + (iz + c) * 2147483647 + sem * 144665) & 0xFFFFFFFF
                        h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF; h = (h ^ (h >> 16)) & 0xFFFF
                        v += (h / 32767.5 - 1) * (fx if a else 1 - fx) * (fy if b else 1 - fy) * (fz if c else 1 - fz)
            o[i] += v * amp; tot += amp; amp *= 0.5; f *= 2.03
        o[i] /= tot
    return o


def ruido(p, frec, sem=0, oct=3): return _ruido(np.asarray(p, float) * V(np.broadcast_to(frec, (3,))), int(sem), oct)      # -1..1


paso = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
raya = lambda x, w, s=0.0015: 1 - paso(w * 0.5, w * 0.5 + s, np.abs(x))                          # 1 a menos de w / 2 de x = 0


def codo_de(a, b, l1, l2, hacia):
    """la articulacion entre a y b con huesos l1, l2, doblada hacia `hacia`"""
    a, b = V(a), V(b); d = b - a; L = min(np.linalg.norm(d), (l1 + l2) * 0.999); u = unit(d)
    x = (l1 * l1 - l2 * l2 + L * L) / (2 * L); h = math.sqrt(max(0.0, l1 * l1 - x * x)); w = V(hacia); w = unit(w - u * (w @ u))
    return a + u * x + w * h
