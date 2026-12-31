"""Las superficies de un coche, con Blender: una malla base de pocos puntos (una caja de media carroceria) que el modificador
Subdivision vuelve lisa, y cartas planas sobre ella donde se cortan puertas, vidrios, faros y arcos con la triangulacion de Blender.
x a la derecha, y hacia adelante, z arriba; media carroceria (x >= 0)."""
import math
import numpy as np
import bpy, bmesh
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import delaunay_2d_cdt
from forma import unit, V

NIV = 3; K = 1 << NIV


def malla_de(ob):
    """(puntos, normales, caras) de un objeto con sus modificadores"""
    dg = bpy.context.evaluated_depsgraph_get(); e = ob.evaluated_get(dg); m = e.to_mesh(); n = len(m.vertices); P = np.empty(n * 3, "f4"); N = np.empty(n * 3, "f4"); m.vertices.foreach_get("co", P); m.vertices.foreach_get("normal", N); m.calc_loop_triangles()
    T = np.empty(len(m.loop_triangles) * 3, "i4"); m.loop_triangles.foreach_get("vertices", T); e.to_mesh_clear(); return P.reshape(-1, 3).astype(float), N.reshape(-1, 3).astype(float), T.reshape(-1, 3)


def objeto(P, caras, nombre="tmp"):
    me = bpy.data.meshes.new(nombre); me.from_pydata([tuple(p) for p in np.asarray(P, float)], [], [tuple(int(i) for i in c) for c in caras]); ob = bpy.data.objects.new(nombre, me); bpy.context.scene.collection.objects.link(ob); return ob


def borra(ob): d = ob.data; bpy.data.objects.remove(ob); bpy.data.meshes.remove(d)


class Caja:
    """B[c, r]: los puntos de control del costado, de la mitad del frente (c = 0) por la esquina (c = e) y el costado hasta la mitad de
    atras, de abajo (r = 0) hacia arriba. D[i, j]: los de la tapa, i de la mitad al borde, j de adelante hacia atras. filos: [(r, c0, c1, peso)]"""
    def __init__(s, B, D, e, filos=()):
        C, R = B.shape[:2]; m = C - 1 - 2 * e; s.e, s.C, s.R, s.m = e, C, R, m; bm = bmesh.new(); vb = [[bm.verts.new(B[c, r]) for r in range(R)] for c in range(C)]; uvl = bm.loops.layers.uv.new("uv"); vd = {}
        for i in range(e + 1):
            for j in range(m + 1): vd[i, j] = vb[i][R - 1] if j == 0 else vb[e + j][R - 1] if i == e else vb[C - 1 - i][R - 1] if j == m else bm.verts.new(D[i, j])
        def cara(vs, uv):
            f = bm.faces.new(vs); f.smooth = True
            for l, q in zip(f.loops, uv): l[uvl].uv = q
        for c in range(C - 1):
            for r in range(R - 1): cara([vb[c][r], vb[c][r + 1], vb[c + 1][r + 1], vb[c + 1][r]], [(c, r), (c, r + 1), (c + 1, r + 1), (c + 1, r)])
        for i in range(e):
            for j in range(m): cara([vd[i, j], vd[i, j + 1], vd[i + 1, j + 1], vd[i + 1, j]], [(100 + i, j), (100 + i, j + 1), (101 + i, j + 1), (101 + i, j)])
        cr = bm.edges.layers.crease.verify()
        for r, c0, c1, w in filos:
            for c in range(c0, c1): bm.edges.get((vb[c][r % R], vb[c + 1][r % R]))[cr] = w
        me = bpy.data.meshes.new("caja"); bm.to_mesh(me); bm.free(); ob = bpy.data.objects.new("caja", me); bpy.context.scene.collection.objects.link(ob)
        x = ob.modifiers.new("m", "MIRROR"); x.use_axis = (True, False, False); x.merge_threshold = 1e-4; x = ob.modifiers.new("s", "SUBSURF"); x.levels = x.render_levels = NIV; x.uv_smooth = "NONE"; x.use_limit_surface = True
        ev = ob.evaluated_get(bpy.context.evaluated_depsgraph_get()); q = ev.to_mesh(); nv, nl = len(q.vertices), len(q.loops); P = np.empty(nv * 3, "f4"); N = np.empty(nv * 3, "f4"); vi = np.empty(nl, "i4"); uv = np.empty(nl * 2, "f4")
        q.vertices.foreach_get("co", P); q.vertices.foreach_get("normal", N); q.loops.foreach_get("vertex_index", vi); q.uv_layers[0].data.foreach_get("uv", uv); ev.to_mesh_clear(); borra(ob)
        P, N, uv = P.reshape(-1, 3).astype(float), N.reshape(-1, 3).astype(float), uv.reshape(-1, 2); der = np.repeat(P[vi].reshape(-1, 4, 3)[:, :, 0].mean(1) > 0, 4); vi, uv = vi[der], uv[der]; k = np.rint(uv * K).astype(int); t = k[:, 0] >= 100 * K
        s.P = np.zeros(((C - 1) * K + 1, (R - 1) * K + 1, 3)); s.N = s.P.copy(); s.P[k[~t, 0], k[~t, 1]] = P[vi[~t]]; s.N[k[~t, 0], k[~t, 1]] = N[vi[~t]]
        s.TP = np.zeros((e * K + 1, m * K + 1, 3)); s.TN = s.TP.copy(); s.TP[k[t, 0] - 100 * K, k[t, 1]] = P[vi[t]]; s.TN[k[t, 0] - 100 * K, k[t, 1]] = N[vi[t]]
        a = s.N[(e + m // 2) * K, (R // 2) * K]
        if a[0] < 0: s.N *= -1; s.TN *= -1

    def ajusta(s, f):
        """pasa los puntos por f (estirones suaves por eje: las normales se corrigen aparte)"""
        h = 1e-4
        for P, N in ((s.P, s.N), (s.TP, s.TN)):
            q = P.reshape(-1, 3); J = np.stack([(f(q + np.eye(3)[k] * h) - f(q - np.eye(3)[k] * h)) / (2 * h) for k in range(3)], -1); N[:] = unit(np.linalg.solve(np.swapaxes(J, 1, 2), N.reshape(-1, 3)[..., None])[..., 0]).reshape(N.shape); P[:] = f(q).reshape(P.shape)
        return s

    def listo(s, fila):
        """s: metros a lo largo de la vuelta, medidos en esa fila"""
        L = s.P[:, int(fila * K)]; s.s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(L, axis=0), axis=1))]); s.S = s.s[-1]; n = s.N[:, int(fila * K)]; s.giro = np.concatenate([[0], np.cumsum(np.arccos(np.clip((n[1:] * n[:-1]).sum(1), -1, 1)))])
        a = np.degrees(np.arctan2(n[:, 0], n[:, 1])); s.E1 = float(np.interp(45, a, s.s)); s.E2 = float(np.interp(135, a, s.s)); nr = s.N[(s.e + s.m // 2) * K]; pr = s.P[(s.e + s.m // 2) * K]
        s.gr = np.concatenate([[0], np.cumsum(np.arccos(np.clip((nr[1:] * nr[:-1]).sum(1), -1, 1)))]); s.lr = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(pr, axis=0), axis=1))])
        i = np.arange(s.TP.shape[0] * s.TP.shape[1]).reshape(s.TP.shape[:2]); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4); s.Tq = q; s.bvh = BVHTree.FromPolygons([tuple(p) for p in s.TP.reshape(-1, 3)], [tuple(int(v) for v in c) for c in q]); s.bulto = []; return s

    # ---- la carta del costado: (s, z)
    def _col(s, S):
        c = np.interp(S, s.s, np.arange(len(s.s))); a = np.clip(np.floor(c).astype(int), 0, len(s.s) - 2); f = (c - a)[:, None, None]; return s.P[a] * (1 - f) + s.P[a + 1] * f, s.N[a] * (1 - f) + s.N[a + 1] * f
    def base(s, S): return s._col(np.atleast_1d(np.asarray(S, float)))[0][:, 0, 2]
    def tope(s, S): return s._col(np.atleast_1d(np.asarray(S, float)))[0][:, -1, 2]
    def _alza(s, S, Z):
        S, Z = np.broadcast_arrays(np.atleast_1d(np.asarray(S, float)), np.atleast_1d(np.asarray(Z, float))); P, N = s._col(S); z = np.maximum.accumulate(P[..., 2], axis=1); k = np.clip((z <= Z[:, None]).sum(1) - 1, 0, z.shape[1] - 2); i = np.arange(len(S)); f = np.clip((Z - z[i, k]) / np.maximum(z[i, k + 1] - z[i, k], 1e-9), 0, 1)[:, None]
        return P[i, k] * (1 - f) + P[i, k + 1] * f, unit(N[i, k] * (1 - f) + N[i, k + 1] * f)
    def _bulto(s, P):
        d = np.zeros(len(P))
        for f in s.bulto: d = d + f(P)
        return d
    def en(s, S, Z):
        """(s, z) -> puntos y normales, con los bultos (los arcos ensanchados...)"""
        P, N = s._alza(S, Z)
        if not s.bulto: return P, N
        d = s._bulto(P); h = .004; S, Z = np.broadcast_arrays(np.atleast_1d(np.asarray(S, float)), np.atleast_1d(np.asarray(Z, float))); q = np.abs(d) > 1e-5
        for a, b in ((h, 0), (-h, 0), (0, h), (0, -h)): q |= np.abs(s._bulto(s._alza(S + a, Z + b)[0])) > 1e-5
        q &= (Z < s.tope(S) - .02) & (Z > s.base(S) + .006) & (S > .02) & (S < s.S - .02)
        def f(a, b): p, n = s._alza(a, b); return p + n * s._bulto(p)[:, None]
        if q.any(): a, b = S[q], Z[q]; n = np.cross(f(a, b + h) - f(a, b - h), f(a + h, b) - f(a - h, b)); n = unit(n); n *= np.sign((n * N[q]).sum(1))[:, None]; P = P + N * d[:, None]; N = N.copy(); N[q] = n; return P, N
        return P + N * d[:, None], N
    def s_y(s, y, z=None):
        """la s del costado que queda en y (a la altura z)"""
        y = np.atleast_1d(np.asarray(y, float)); z = np.broadcast_to(.5 if z is None else z, y.shape); a, b = np.searchsorted(s.s, [s.E1, s.E2]); a, b = max(a - K, 0), min(b + K, len(s.s) - 1); o = []
        for u, w in zip(y, z): p = s._alza(s.s[a:b + 1], np.clip(w, 0, 9))[0][:, 1]; o.append(np.interp(-u, np.maximum.accumulate(-p), s.s[a:b + 1]))
        return np.array(o)
    def s_x(s, x, z, atras=False):
        k = np.searchsorted(s.s, s.E1 if not atras else s.E2); r = slice(0, k + 1) if not atras else slice(k, None); q = s.s[r]; p = s._alza(q, z)[0][:, 0]; return float(np.interp(x, p, q) if not atras else np.interp(-x, -p, q))

    def pasos(s, ang, paso, fijas=(), a=0.0, b=None):
        """las s de una vuelta: mas juntas donde dobla; pasan por las fijas"""
        b = s.S if b is None else b; return _reparte(s.s, s.giro, math.radians(ang), paso, [a, *fijas, b])
    def filas(s, ang, paso):
        r = _reparte(s.lr, s.gr, math.radians(ang), paso, [0, s.lr[-1]]); return np.interp(r, s.lr, np.linspace(0, 1, len(s.lr)))
    def nudos(s, S, f): c = s._col(np.asarray(S, float))[0][..., 2]; k = np.asarray(f) * (c.shape[1] - 1); a = np.clip(k.astype(int), 0, c.shape[1] - 2); g = k - a; Z = c[:, a] * (1 - g) + c[:, a + 1] * g; return np.stack([np.broadcast_to(np.asarray(S)[:, None], Z.shape), Z], -1).reshape(-1, 2)

    # ---- la carta de la tapa: (x, y)
    def arriba(s, x, y):
        """-> puntos y normales de la tapa en (x, y)"""
        P, N = [], []; tp, tn = s.TP.reshape(-1, 3), s.TN.reshape(-1, 3)
        for a, b in zip(np.atleast_1d(np.asarray(x, float)), np.atleast_1d(np.asarray(y, float))):
            h = s.bvh.ray_cast(Vector((a, b, 9)), Vector((0, 0, -1)))
            if h[0] is None: h = s.bvh.find_nearest(Vector((a, b, float(np.interp(-b, -s.TP[-1, :, 1], s.TP[-1, :, 2])))))
            c = s.Tq[h[2]]; w = 1 / np.maximum(np.linalg.norm(tp[c] - np.array(h[0]), axis=1), 1e-6) ** 2; P.append((a, b, h[0][2])); N.append((tn[c] * w[:, None]).sum(0))
        return np.array(P), unit(np.array(N))


def _reparte(L, g, ang, paso, fijas):
    w = g / ang + (L - L[0]) / paso; w = np.maximum.accumulate(w) + np.arange(len(L)) * 1e-9; fijas = sorted(set(round(float(np.clip(f, L[0], L[-1])), 6) for f in fijas)); q = [fijas[0]]
    for a, b in zip(fijas[:-1], fijas[1:]):
        if b - a < 1e-4: continue
        wa, wb = np.interp([a, b], L, w); n = max(1, int(round(wb - wa))); q += list(np.interp(np.linspace(wa, wb, n + 1)[1:-1], w, L)) + [b]
    return np.array(q)


# ------------------------------------------------------------------ dibujo plano
def densa(p, h, cerrada=False):
    p = np.asarray(p, float); q = [p[0]]
    for a, b in zip(p, np.vstack([p[1:], p[:1]]) if cerrada else p[1:]):
        n = max(1, math.ceil(np.linalg.norm(b - a) / h - 1e-6)); q += [a + (b - a) * i / n for i in range(1, n + 1)]
    return np.array(q[:-1] if cerrada else q)


def redondea(p, r, n=3):
    """un poligono con las esquinas redondeadas (r: uno o por punto)"""
    p = np.asarray(p, float); r = np.broadcast_to(np.asarray(r, float), (len(p),)); o = []
    if n < 1: return p
    for i in range(len(p)):
        a, b, c = p[i - 1], p[i], p[(i + 1) % len(p)]; u, v = a - b, c - b; lu, lv = np.linalg.norm(u), np.linalg.norm(v); k = min(r[i], .45 * lu, .45 * lv)
        if k < 1e-4: o.append(b); continue
        A, C = b + u / lu * k, b + v / lv * k
        for t in np.linspace(0, 1, n + 1): o.append((1 - t) ** 2 * A + 2 * t * (1 - t) * b + t * t * C)
    return np.array(o)


def achica(p, d):
    """el poligono corrido d hacia adentro (los puntos sobre s = 0 no se corren de ahi)"""
    p = np.asarray(p, float); a = np.roll(p, 1, 0); b = np.roll(p, -1, 0); ar = np.sign((p[:, 0] * b[:, 1] - b[:, 0] * p[:, 1]).sum()); n = lambda u: np.stack([-u[:, 1], u[:, 0]], 1) / np.maximum(np.linalg.norm(u, axis=1, keepdims=True), 1e-9) * ar; n1, n2 = n(p - a), n(b - p); m = n1 + n2; m = m / np.maximum((m * n1).sum(1, keepdims=True), .5); return p + m * d


def dentro(q, p):
    """que puntos q caen en el poligono p"""
    q, p = np.asarray(q, float), np.asarray(p, float); a, b = p, np.roll(p, -1, 0); x, y = q[:, 0, None], q[:, 1, None]; c = (a[:, 1] > y) != (b[:, 1] > y); xx = (b[:, 0] - a[:, 0]) * (y - a[:, 1]) / np.where(b[:, 1] == a[:, 1], 1e-12, b[:, 1] - a[:, 1]) + a[:, 0]; return ((c & (x < xx)).sum(1) % 2) == 1


def cerca(q, segs, d):
    q = np.asarray(q, float); m = np.zeros(len(q), bool)
    for a, b in segs: u = b - a; t = np.clip(((q - a) @ u) / max(u @ u, 1e-12), 0, 1); m |= np.linalg.norm(q - a - t[:, None] * u, axis=1) < d
    return m


class Carta:
    """un dibujo plano: borde, agujeros, lineas y zonas; tri() lo triangula. zona(nombre, poligono): la ultima que cae encima gana"""
    def __init__(s, borde, fina=1e-5): s.borde = np.asarray(borde, float); s.hoyos = []; s.lineas = []; s.zonas = []; s.panos = []; s.pts = []
    def hoyo(s, p): s.hoyos.append(np.asarray(p, float)); return s
    def linea(s, p): s.lineas.append(np.asarray(p, float)); return s
    def zona(s, n, p): s.zonas.append((n, np.asarray(p, float))); return s
    def pano(s, n, p): s.panos.append((n, np.asarray(p, float))); return s
    def puntos(s, q): s.pts.append(np.asarray(q, float)); return s
    def tri(s, lejos=.05):
        """-> puntos 2D, triangulos, pano de cada uno, zona de cada uno"""
        VV, EE = [], []
        for p, c in [(s.borde, 1)] + [(p, 1) for p in s.hoyos] + [(p, 1) for _, p in s.zonas + s.panos] + [(p, 0) for p in s.lineas]: n = len(VV); VV += list(p); EE += [(n + i, n + i + 1) for i in range(len(p) - 1)] + ([(n + len(p) - 1, n)] if c else [])
        segs = [(VV[a], VV[b]) for a, b in EE]
        if s.pts: q = np.concatenate(s.pts); q = q[dentro(q, s.borde)]; q = q[~cerca(q, segs, lejos)]; VV += list(q)
        r = delaunay_2d_cdt([Vector((float(a), float(b))) for a, b in VV], EE, [], 0, 2e-5); P = np.array([tuple(v) for v in r[0]]); T = np.array([tuple(t) for t in r[2]]); m = P[T].mean(1); ok = dentro(m, s.borde)
        for h in s.hoyos: ok &= ~dentro(m, h)
        T, m = T[ok], m[ok]; a = P[T]; ar = np.abs((a[:, 1, 0] - a[:, 0, 0]) * (a[:, 2, 1] - a[:, 0, 1]) - (a[:, 2, 0] - a[:, 0, 0]) * (a[:, 1, 1] - a[:, 0, 1])); T, m = T[ar > 1e-9], m[ar > 1e-9]; z = np.full(len(T), "", object); w = np.full(len(T), "c", object)
        for n, p in s.zonas: z[dentro(m, p)] = n
        for n, p in s.panos: w[dentro(m, p)] = n
        return P, T, w, z


def bordes(T):
    """las aristas de un solo triangulo, en su sentido"""
    e = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]); k = np.sort(e, 1); _, i, n = np.unique(k, axis=0, return_inverse=True, return_counts=True); return e[n[i.ravel()] == 1]


def suelda(P, T, d=1e-4): q, i = np.unique(np.round(P / d).astype(np.int64), axis=0, return_inverse=True)[:2]; i = i.ravel(); Q = np.zeros((len(q), 3)); Q[i] = P; T = i[T]; return Q, T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0])]


def achata(P, T, n):
    """el modificador Decimate hasta n triangulos"""
    if len(T) <= n: return P, T
    ob = objeto(P, T); m = ob.modifiers.new("d", "DECIMATE"); m.ratio = n / len(T); a, _, t = malla_de(ob); borra(ob); return a, t


_blandos = {}
def blando(c, h, incl=0.0, lleno=5.0, giro=0.0, fino=3):
    """un bulto blando (butacas, espejos...). medios lados h; lleno: 2 elipsoide .. 8 caja; fino: panos por lado; incl grados hacia atras"""
    k = (lleno, fino)
    if k not in _blandos:
        u = {2: (-1, 0, 1), 3: (-1, -.45, .45, 1), 4: (-1, -.6, 0, .6, 1)}[fino]; P, ix, F = [], {}, []
        def v(p):
            if p not in ix: ix[p] = len(P); P.append(p)
            return ix[p]
        for a in range(3):
            o = [i for i in range(3) if i != a]
            for s in (-1, 1):
                for i in range(fino):
                    for j in range(fino):
                        q = []
                        for d, e in ((0, 0), (1, 0), (1, 1), (0, 1)): p = [0, 0, 0]; p[a] = s; p[o[0]] = u[i + d]; p[o[1]] = u[j + e]; q.append(v(tuple(p)))
                        F += [(q[0], q[1], q[2]), (q[0], q[2], q[3])]
        Q = np.array(P, float); T = np.array(F); Q /= (np.abs(Q) ** lleno).sum(1, keepdims=True) ** (1 / lleno); g = np.cross(Q[T[:, 1]] - Q[T[:, 0]], Q[T[:, 2]] - Q[T[:, 0]]); mal = (g * Q[T].mean(1)).sum(1) < 0; T[mal] = T[mal][:, [0, 2, 1]]; _blandos[k] = Q, T
    Q, T = _blandos[k]; a, b = math.radians(incl), math.radians(giro); R = V([[1, 0, 0], [0, math.cos(a), -math.sin(a)], [0, math.sin(a), math.cos(a)]]); G = V([[math.cos(b), -math.sin(b), 0], [math.sin(b), math.cos(b), 0], [0, 0, 1]]); return (Q * V(h)) @ (G @ R).T + V(c), T
