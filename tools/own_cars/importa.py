"""Un coche de fuera -> las piezas propias: limpia, corta las puertas, busca los asientos y reduce. (Dentro de Blender: usa su Decimate.)
Sopa: triangulos sueltos, C (n, 3, 3) esquinas, N normales, U uv (n, 3, 2), M material de cada uno (los de forma.py)."""
import math, re
import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import tessellate_polygon
from forma import *
import relojes
import fuente

TOPES = dict(rueda=470, volante=200, gente=2230, total=12900)
paleta = lambda n: (V([CELDA[n] % 8 + .5, CELDA[n] // 8 + .5])) / 8 * .25
OSCURO, CLARO = V([.25, .5]), V([.75, .5])                                                     # coche_vidrio.dds: ventanas y faros


class Sopa:
    def __init__(s, C, N, U, M): s.C, s.N, s.U, s.M = (np.asarray(C, float).reshape(-1, 3, 3), np.asarray(N, float).reshape(-1, 3, 3), np.asarray(U, float).reshape(-1, 3, 2), np.asarray(M, int).reshape(-1))
    def __len__(s): return len(s.C)
    def __getitem__(s, k): return Sopa(s.C[k], s.N[k], s.U[k], s.M[k])
    def mas(s, *o): o = (s, *o); return Sopa(*(np.concatenate([getattr(q, a) for q in o]) for a in "CNUM"))
    def corre(s, d): return Sopa(s.C + V(d), s.N, s.U, s.M)
    def espejo(s): e = V([-1, 1, 1]); return Sopa((s.C * e)[:, ::-1], (s.N * e)[:, ::-1], s.U[:, ::-1], s.M)
    def malla(s):
        m = Malla()
        for k in sorted(set(s.M.tolist())): q = s[s.M == k]; m.pon(q.C.reshape(-1, 3), np.arange(3 * len(q)).reshape(-1, 3), k, q.U.reshape(-1, 2), N=q.N.reshape(-1, 3), grupo=("s", id(s), k))
        return m
    @property
    def medio(s): return s.C.mean(1)


NADA = lambda: Sopa(np.zeros((0, 3, 3)), np.zeros((0, 3, 3)), np.zeros((0, 3, 2)), [])
def de_malla(P, T, uv, m): C = V(P)[np.asarray(T, int)]; n = unit(np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0])); return Sopa(C, np.repeat(n[:, None], 3, 1), np.broadcast_to(uv, (len(C), 3, 2)), np.full(len(C), m))
def suelda_(C, d=1e-4): q, k = np.unique(np.round(C.reshape(-1, 3) / d).astype(np.int64), axis=0, return_inverse=True); return q * d, k.reshape(-1, 3)


def normales(C, filo=40):
    _, T = suelda_(C); g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); n = unit(g); e = T.ravel(); cara = np.repeat(np.arange(len(T)), 3); o = np.argsort(e, kind="stable"); N = np.zeros((len(e), 3)); cf = math.cos(math.radians(filo))
    for c in np.split(o, np.flatnonzero(np.diff(e[o])) + 1): f = cara[c]; N[c] = ((n[f] @ n[f].T) > cf) @ g[f]
    return unit(N).reshape(-1, 3, 3)


def reduce(s, n, filo=40):
    """a lo sumo n triangulos (Decimate, colapsando)"""
    if len(s) <= n or not len(s): return s
    P, T = suelda_(s.C); ok = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 2] != T[:, 0]); g = np.cross(s.C[:, 1] - s.C[:, 0], s.C[:, 2] - s.C[:, 0]); o = np.argsort(-(g * (s.medio - s.medio.mean(0))).sum(1), kind="stable"); s, T, ok = s[o], T[o], ok[o]; _, un = np.unique(np.sort(T, 1), axis=0, return_index=True); q = np.zeros(len(T), bool); q[un] = True; ok &= q; s, T = s[ok], T[ok]
    me = bpy.data.meshes.new("r"); me.from_pydata([tuple(p) for p in P], [], [tuple(int(i) for i in t) for t in T]); me.uv_layers.new(name="u").data.foreach_set("uv", s.U.ravel()); [me.materials.append(bpy.data.materials.get(f"m{i}") or bpy.data.materials.new(f"m{i}")) for i in range(5)]; me.polygons.foreach_set("material_index", s.M.astype("i4")); me.update()
    ob = bpy.data.objects.new("r", me); bpy.context.scene.collection.objects.link(ob); d = ob.modifiers.new("d", "DECIMATE"); d.use_collapse_triangulate = True; r = n / len(s)
    for v in range(9):
        d.ratio = r; e = ob.evaluated_get(bpy.context.evaluated_depsgraph_get()); m = e.to_mesh(); m.calc_loop_triangles(); k = len(m.loop_triangles)
        if k <= n or v == 8: break
        e.to_mesh_clear(); r *= min(n / k * .985, .93)
    v = np.empty(len(m.vertices) * 3, "f4"); m.vertices.foreach_get("co", v); t = np.empty(k * 3, "i4"); m.loop_triangles.foreach_get("vertices", t); l = np.empty(k * 3, "i4"); m.loop_triangles.foreach_get("loops", l); w = np.empty(len(m.loops) * 2, "f4"); m.uv_layers[0].data.foreach_get("uv", w); x = np.empty(k, "i4"); m.loop_triangles.foreach_get("material_index", x)
    e.to_mesh_clear(); bpy.data.objects.remove(ob); bpy.data.meshes.remove(me); v = v.reshape(-1, 3).astype(float); b = BVHTree.FromPolygons([tuple(p) for p in P], [tuple(int(i) for i in q) for q in T])
    for i, p in enumerate(v):                                                                    # (las puntas que tira afuera vuelven a la malla de la que salio)
        q = b.find_nearest(Vector(p))
        if q[0] is not None and q[3] > .02: v[i] = q[0]
    C = v[t].reshape(-1, 3, 3); return Sopa(C, normales(C, filo), w.reshape(-1, 2)[l].reshape(-1, 3, 2), x)


def islas(C):
    _, T = suelda_(C, 5e-4); p = np.arange(T.max() + 1)
    while True:
        m = p[T].min(1); q = p.copy()
        for k in range(3): np.minimum.at(q, T[:, k], m)
        q = q[q]
        if (q == p).all(): return p[T[:, 0]]
        p = q


def arbol(*ss): C = np.concatenate([s.C for s in ss]).reshape(-1, 3); return BVHTree.FromPolygons([tuple(p) for p in C], [(i, i + 1, i + 2) for i in range(0, len(C), 3)])
def tiro(b, o, d, m=50.): h = b.ray_cast(Vector(o), Vector(d), m); return None if h[0] is None else np.array(h[0])


def a_la_vista(s, b, ojos=(), rueda=False):
    """cuales se ven desde afuera (o desde los ojos de alguien sentado) sin que b los tape"""
    if not len(s): return np.zeros(0, bool)
    D = [V([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)]) for e, k in ((.03, 16), (.25, 12), (.7, 8), (1.35, 3)) for a in np.arange(k) * 2 * math.pi / k + .1]; D = V([d for d in D if not rueda or d[0] > .15]); n = unit(np.cross(s.C[:, 1] - s.C[:, 0], s.C[:, 2] - s.C[:, 0])); o = np.zeros(len(s), bool)
    for i in range(len(s)):
        c = s.C[i].mean(0); ds = D[D @ n[i] > .06]
        for p in (c, *(c * .25 + s.C[i] * .75)):
            p = p + n[i] * 2e-3
            if any(b.ray_cast(Vector(p), Vector(d), 9.)[0] is None for d in ds) or any((e - p) @ n[i] > 0 and b.ray_cast(Vector(p), Vector(unit(e - p)), float(np.linalg.norm(e - p)) - .02)[0] is None for e in ojos): o[i] = True; break
    return o


# ------------------------------------------------------------------ las puertas
def adentro(q, p):
    x, y = q[:, 0], q[:, 1]; o = np.zeros(len(q), bool); p = V(p)
    for a, b in zip(p, np.roll(p, -1, 0)): c = (a[1] > y) != (b[1] > y); o ^= c & (x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1] if b[1] != a[1] else 1e-12) + a[0])
    return o


def corta(s, p, lado, xm):
    """parte los triangulos de ese costado (mas afuera que xm) por el borde del poligono p (y, z)"""
    p = V(p)
    for a, b in zip(p, np.roll(p, -1, 0)):
        d = b - a; L = np.linalg.norm(d); d = d / L; q = s.C[:, :, 1:] - a; f = d[0] * q[..., 1] - d[1] * q[..., 0]; t = q @ d; c = np.flatnonzero((f.min(1) < -5e-4) & (f.max(1) > 5e-4) & (s.C[..., 0].mean(1) * lado > xm) & (t.max(1) > 0) & (t.min(1) < L)); nue = []; saca = []
        for i in c:
            fi = np.where(np.abs(f[i]) < 5e-4, 0, f[i]); cr = [(k, (k + 1) % 3) for k in range(3) if fi[k] * fi[(k + 1) % 3] < 0]; tc = [t[i][k] + (t[i][m] - t[i][k]) * fi[k] / (fi[k] - fi[m]) for k, m in cr] + [t[i][k] for k in range(3) if fi[k] == 0]
            if not cr or max(tc) < -.002 or min(tc) > L + .002: continue
            A = np.concatenate([s.C[i], s.N[i], s.U[i]], 1); saca.append(i)
            for sg in (1, -1):
                r = []
                for k in range(3):
                    m = (k + 1) % 3
                    if fi[k] * sg >= 0: r.append(A[k])
                    if fi[k] * fi[m] < 0: r.append(A[k] + (A[m] - A[k]) * fi[k] / (fi[k] - fi[m]))
                nue += [(np.stack([r[0], r[j], r[j + 1]]), s.M[i]) for j in range(1, len(r) - 1)]
        if nue: Q = np.stack([x for x, _ in nue]); k = np.ones(len(s), bool); k[saca] = False; s = s[k].mas(Sopa(Q[..., :3], unit(Q[..., 3:6]), Q[..., 6:], [m for _, m in nue]))
    return s


def aro(p, X, lado, hondo, celda, afuera=True, cual=None):
    """el canto de la puerta (o del hueco): una banda por el borde, de la chapa hacia adentro"""
    p = V(p); n = len(p); c = p.mean(0); o = V([[X[i], *p[i]] for i in range(n)]); i_ = o - [lado * hondo, 0, 0]; P = np.concatenate([o, i_]); T = []
    for i in range(n):
        j = (i + 1) % n
        if cual is not None and not cual[i]: continue
        for t in ((i, j, n + j), (i, n + j, n + i)):
            g = np.cross(P[t[1]] - P[t[0]], P[t[2]] - P[t[0]]); d = p[j] - p[i]; w = V([d[1], -d[0]]); w = w if adentro((.5 * (p[i] + p[j]) + 1e-3 * unit(w))[None], p)[0] ^ True else -w; T.append(t if ((g[1:] @ w) > 0) == afuera else (t[0], t[2], t[1]))
    return de_malla(P, T, paleta(celda), PIEZAS) if T else NADA()


def importa(t, i, chapa=None):
    chapa = chapa or t.chapa
    """-> dict con las sopas del coche t (i: su numero, para la rueda dibujada); mide t y le pone los asientos"""
    if not hasattr(t, "A0"): t.A0, t.B0, t.C0 = t.A, t.B, t.C
    R = fuente.carga(t.glb); ys, r, xs, ru = fuente.ruedas(R); t.batalla = ys[0] - ys[1]; t.rueda = r; t.trocha = 2 * xs[0]; k = dict(ch=[], ot=[], lu=[], vi=[], inte=[], vol=[], ba=[], pl=[]); g_luz = dict(faro=[], cola=[], freno=[], guino=[])
    for nom, mt, C, N, U in R:
        l = nom.lower(); n = len(C)
        if fuente.es_rueda(nom) or mt.startswith("Carbadges") or re.search("caliper|enginebay", l) or (re.search("bullbar", l) and n > 500): continue
        if l.endswith("stuff_inner"): C = C + N * [.014, .014, 0]                               # (ventanas pegadas a la chapa: que la reduccion no las tape)
        if mt.startswith("Numberplates"):
            b = U[..., 1].min(1) > .74; b = b if b.any() else np.zeros(n, bool); k["pl"].append(Sopa(C[b], N[b], np.broadcast_to(paleta("blanco"), (b.sum(), 3, 2)), np.full(b.sum(), PIEZAS))); continue
        if mt.startswith("UCB_Lights"):
            luz = re.search("light|blink|reverse|brake", l); vid = (U[..., 0].max(1) < .5) & (U[..., 1].max(1) < .52)
            if luz: [g_luz[a].append(C) for a, e in (("faro", "headl"), ("cola", "tail|backl|rearl"), ("freno", "brake|stopl"), ("guino", "blink")) if re.search(e, l)]
            for q, cual in ((vid, "v"), (~vid, "l")):
                if not q.any(): continue
                k["vi" if cual == "v" else "lu"].append(Sopa(C[q], N[q], np.broadcast_to(CLARO if luz else OSCURO, (q.sum(), 3, 2)) if cual == "v" else np.clip(U[q], .002, .998), np.full(q.sum(), VIDRIO if cual == "v" else LUCES)))
            continue
        if mt in LOSA: L = LOSA[mt]; u = U - np.floor(U.mean(1, keepdims=True)); s = Sopa(C, N, (np.clip(u, .003, .997) + [L % 4, L // 4]) / 4, np.full(n, PIEZAS))
        elif mt == "UCB_GenMaskTrim": s = Sopa(C, N, np.broadcast_to(paleta("plastico"), (n, 3, 2)), np.full(n, PIEZAS))
        else: s = Sopa(C, N, U, np.full(n, PINTURA))
        if re.search("bottom|suspension", l) and s.M[0] == PIEZAS: b = C[..., 2].max(1) < 2 * r + .02; k["ba"].append(s[b]); s = s[~b]
        if not len(s): continue
        k["vol" if "steer" in l or l.endswith("_sw") else "ch" if s.M[0] == PINTURA else "inte" if mt.startswith("UCB_Interior") else "ot"].append(s)
    J = lambda q: NADA().mas(*k[q]); ch, ot, lu, vi, inte, vol, ba, pl = (J(q) for q in ("ch", "ot", "lu", "vi", "inte", "vol", "ba", "pl")); pl = reduce(pl, 24)
    a = np.concatenate([ch.C, ot.C, lu.C]).reshape(-1, 3); cuerpo = np.abs(ch.C.reshape(-1, 3)); t.largo = a[:, 1].max() - a[:, 1].min(); t.alto = a[:, 2].max(); belt = t.A[-1][1]
    zz = cuerpo[(cuerpo[:, 2] < .8 * belt)]; t.ancho = 2 * zz[:, 0].max()
    # ---- el volante: su plano y su centro
    P = np.unique(vol.C.reshape(-1, 3).round(4), axis=0); q = P; cen = P.mean(0)
    for _ in range(4):
        n = np.linalg.svd(q - q.mean(0), full_matrices=False)[2][2]; n = n if n[1] < 0 else -n; u = V([1, 0, 0]); w = np.cross(n, u); a, b, h = (P - cen) @ u, (P - cen) @ w, (P - cen) @ n; cen = cen + u * .5 * (a.min() + a.max()) + w * .5 * (b.min() + b.max()); d = np.hypot((P - cen) @ u, (P - cen) @ w); m = d > .8 * d.max(); cen = cen + n * np.median((P[m] - cen) @ n); q = P[m & (np.abs((P - cen) @ n) < .05)]
    inc = math.degrees(math.atan2(n[2], -n[1])); vol_ = vol; vol = reduce(vol, TOPES["volante"], 50)
    # ---- los asientos: tiros contra el interior
    bi = arbol(inte); bc = arbol(ch, inte); x = cen[0]; f = lambda o, d, m=9.: tiro(bi, o, d, m); z = [p[2] for y in (.50, .56, .62) for h in (.45, .3, .2) if (p := f((x, cen[1] - y, cen[2] + h), (0, 0, -1))) is not None and p[2] < cen[2] - .12]; zc = float(np.median(z)) if z else cen[2] - .33
    e = [p[1] + .2 * (h - .4) for dx in (0, .09, -.09) for h in (.28, .34, .40, .46) if (p := f((x + dx, cen[1] - .28, zc + h), (0, -1, 0), .95)) is not None]; e = max(e) if e else None; yb = e if e is not None else cen[1] - .75; hip = [V([x, min(yb + .205, cen[1] - .36), zc + .105])]; aviso = [] if e is not None and z else ["conductor a ojo"]
    if t.asientos > 2:
        hz = zc + .42; e = None
        for sal in (.22, .32, .42, .55):
            e = f((x * .95, yb - sal, hz), (0, -1, 0), 2.2)
            if e is not None and yb - e[1] > .55: break
        yr = e[1] if e is not None else yb - .85; p = f((x * .95, yr + .33, zc + .45), (0, 0, -1)); zr = p[2] if p is not None and abs(p[2] - zc) < .3 else zc; hip.append(V([x * .95, yr + .205, zr + .105])); aviso += [] if e is not None else ["atras a ojo"]
    for j, (dy, dz) in (t.ajuste or {}).items(): hip[j // 2] = hip[j // 2] + [0, dy, dz]
    if t.atras: hip[1] = V([hip[1][0], *t.atras])
    s_ = V([-1, 1, 1]); t.hip = [hip[0], hip[0] * s_] + ([hip[1], hip[1] * s_] if len(hip) > 1 else []); t.hip = [V([abs(h[0]) * (-1 if m % 2 == 0 else 1), h[1], h[2]]) for m, h in enumerate(t.hip)]; t.volante = cen; t.incl = inc; p = f((x, hip[0][1] + .5, hip[0][2] + .1), (0, 0, -1)); t.piso = float(np.clip(p[2] if p is not None else .3, .15, hip[0][2] - .2)); t.talla = 1.
    for h in t.hip:
        p = tiro(bc, h + [0, -.12, .45], (0, 0, 1), 2.); te = p[2] if p is not None else t.alto - .04; t.talla = min(t.talla, (te - .015 - h[2]) / .815)
    if t.talla < .92: b = min(.11, (.92 - t.talla) * .815); t.hip = [h - [0, 0, b] for h in t.hip]; t.talla += b / .815; aviso.append(f"baja {b:.2f}")
    t.talla = max(.80, t.talla)
    ojos = [h + V([0, .02, .70]) for h in t.hip]
    if (p := f(ojos[0], (0, -.1, 1), 2.)) is None: s = ch[(ch.medio[:, 2] > t.alto * .80) & (unit(ch.N.mean(1))[:, 2] > .45)]; s = reduce(s, 90); fo = Sopa(s.C[:, ::-1] - [0, 0, .018], -s.N[:, ::-1], np.broadcast_to(paleta("techo"), (len(s), 3, 2)), np.full(len(s), PIEZAS))
    else: fo = NADA()
    # ---- presupuesto del nivel 0, antes de cortar
    bch = arbol(ch, ot, lu, vi); zb = np.percentile(ch.C[..., 2], .5) + .02; ba = ba[ba.C[..., 2].max(1) > zb]; b = arbol(ch, ot, ba); ba = reduce(ba[a_la_vista(ba, b)], 520 if t.clase == "suv" or t.archivo == "furgo_b" else 240); ot = reduce(ot[a_la_vista(ot, b)], 2100); ch = reduce(ch, chapa); vid0 = reduce(vi, 420); lu = lu[a_la_vista(lu, arbol(ch, ot, lu))]
    # ---- las puertas
    if not alto_(t): sube = lambda q: tuple(q[:-1]) + ((q[-1][0], q[-1][1] + .022),); t.A, t.B, t.C = sube(t.A0), sube(t.B0), sube(t.C0) if t.C0 else ()
    pol = [(0, -1, t.A, t.B), (1, 1, t.A, t.B)]
    if t.puertas == 4: pol += [(2, -1, t.B, t.C), (3, 1, t.B, t.C)]
    elif "corrediza" in t.extra: pol += [(3, 1, t.B, t.C)]
    PU, VP, t.bisagras = {}, {}, []; cu = ch.mas(ot, lu, ba); hueco = []
    for j, l, A, B in pol:
        p = np.array(list(A) + list(B)[::-1]); q = [];
        for a_, b_ in zip(p, np.roll(p, -1, 0)): m = max(1, int(math.ceil(np.linalg.norm(b_ - a_) / .30))); q += [a_ + (b_ - a_) * h / m for h in range(m)]
        q = V(q); c = q.mean(0); X = [tiro(bch, (l * 3, *(c + (v - c) * .985)), (-l, 0, 0)) for v in q]; X = np.array([np.nan if v is None else abs(v[0]) for v in X]); X[X < np.nanmax(X) - .32] = np.nan; ok = ~np.isnan(X); X = np.interp(np.arange(len(q)), np.flatnonzero(ok), X[ok]) - .003; w = float(np.median(X)); xm = w - .24
        isl = islas(cu.C); ce = np.zeros(len(cu), bool); chica = np.zeros(len(cu), bool)
        for v in np.unique(isl):
            m = isl == v; Q = cu.C[m].reshape(-1, 3); d = Q.max(0) - Q.min(0); c_ = (Q.max(0) + Q.min(0)) / 2
            if d[1] < .36 and d[2] < .36 and c_[0] * l > xm:
                chica[m] = True; esp = j < 2 and c_[0] * l > w - .14 and A[-1][0] - .42 < c_[1] < A[-1][0] + .16 and belt - .10 < c_[2] < belt + .38 and d[2] > .07 and "corrediza" not in t.extra; ce[m] = adentro(c_[None, 1:], p)[0] or esp
        g = cu[~chica]; g = corta(g, p, l, xm); m = adentro(g.medio[:, 1:], p) & (g.medio[:, 0] * l > xm); pu = g[m].mas(cu[ce]); cu = g[~m].mas(cu[chica & ~ce])
        if "sin_junta" in t.extra: pu = corta(pu, junta(p, .004), l, xm); pu = pu[adentro(pu.medio[:, 1:], junta(p, .004)) | (np.abs(pu.medio[:, 0]) > w + .0) & ~adentro(pu.medio[:, 1:], p) | (pu.medio[:, 0] * l < xm)]
        g = corta(inte, p, l, w - .17); n = unit(np.cross(g.C[:, 1] - g.C[:, 0], g.C[:, 2] - g.C[:, 0])); m = adentro(g.medio[:, 1:], p) & (g.medio[:, 0] * l > w - .17) & (n[:, 0] * l < .5); pan = g[m]; inte = g[~m]
        o = [bch.ray_cast(Vector((l * 3, *(.5 * (q[h] + q[(h + 1) % len(q)]) + .03 * unit(V([(q[(h + 1) % len(q)] - q[h])[1], -(q[(h + 1) % len(q)] - q[h])[0]]) * s2)))), Vector((-l, 0, 0)), 3 - w + .3)[0] is not None for h in range(len(q)) for s2 in [1 if not adentro((.5 * (q[h] + q[(h + 1) % len(q)]) + .01 * unit(V([(q[(h + 1) % len(q)] - q[h])[1], -(q[(h + 1) % len(q)] - q[h])[0]])))[None], q)[0] else -1]]
        pu = pu.mas(aro(q, X * l, l, .055, "negro")); hueco.append(aro(q, (X - .004) * l, l, .10, "negro", False, o))
        # la tapa de atras: hasta donde empieza el vidrio
        zt = belt if not alto_(t) else vidrio_abajo(vi, p, l); q2 = V([(a_, min(b_, zt)) for a_, b_ in q]); q2 = q2[np.r_[True, np.linalg.norm(np.diff(q2, axis=0), axis=1) > 1e-3]]; T = np.array(tessellate_polygon([[Vector((*v, 0)) for v in q2]])); Q = V([[l * (w - .045), *v] for v in q2]); tapa = de_malla(Q, T, paleta("tablero"), PIEZAS); m = tapa.N[:, 0, 0] * l > 0; tapa.C[m] = tapa.C[m][:, ::-1]; tapa.N[m] *= -1; pu = pu.mas(tapa, pan)
        m = (vid0.medio[:, 0] * l > .25) & (np.abs(unit(vid0.N.mean(1))[:, 0]) > .5) & (vid0.U[:, 0, 0] < .5); iv = islas(vid0.C); v_ = np.zeros(len(vid0), bool); y0, y1 = B[-1][0], A[-1][0] + .5 if j < 2 else A[-1][0]
        for h in np.unique(iv[m]): e = m & (iv == h); y = vid0.C[e][..., 1]; v_ |= e & (y0 - .03 < .5 * (y.min() + y.max()) < y1) & (vid0.C[e][..., 2].max() < t.alto)
        VP[j] = vid0[v_]; vid0 = vid0[~v_]; PU[j] = pu; yh = max(A[1 if len(A) > 2 else 0][0], A[0][0]) if j < 2 and not alto_(t) else max(v[0] for v in A) if j < 2 else B_(A); la = yh - min(v[0] for v in B if v[1] < p[:, 1].min() + .86 * np.ptp(p[:, 1]) or len(B) < 3); t.bisagras.append((j, V([l * (w - .03), yh, 0]), la, l, abs(A[0][0] - B[0][0]) - .05 if j == 3 and "corrediza" in t.extra else 0, float(p[:, 1].min()), float(p[:, 1].max())))
    # ---- lo que no se ve se tira; el resto, a su cupo
    bs = arbol(cu, inte); pint = cu[(cu.M == PINTURA) | (cu.M == LUCES)]; ot = cu[cu.M == PIEZAS]; ot = ot[a_la_vista(ot, bs)]; inte = inte[a_la_vista(inte, bs, ojos)]; ne = len(pl) + sum(map(len, PU.values())) + sum(map(len, VP.values())) + len(vid0) + len(pint) + sum(map(len, hueco)) + len(fo)
    rd = {}
    for e in (0, 1): C, N, U, m = ru[e]; L = LOSA[m]; s = Sopa(C, N, (np.clip(U, .003, .997) + [L % 4, L // 4]) / 4, np.full(len(C), PIEZAS)); s = s[a_la_vista(s, arbol(s), rueda=True)]; rd[e] = reduce(s, TOPES["rueda"], 45)
    libre = TOPES["total"] - TOPES["gente"] * len(t.hip) // 4 - ne - 2 * len(rd[0]) - 2 * len(rd[1]) - len(vol); ni = min(len(inte), max(560, int(libre * .38))); no = max(300, libre - ni); sobra = ne + 2 * len(rd[0]) + 2 * len(rd[1]) + len(vol) + TOPES["gente"] * len(t.hip) // 4 + min(len(inte), ni) + min(len(ot), no) - TOPES["total"]
    if sobra > 40 and chapa > 2500: return importa(t, i, min(chapa, len(ch)) - sobra - 60)
    ni_, no_ = len(inte), len(ot); entero = nitido(inte); inte, ot = reduce(inte, ni), reduce(ot, no); info = f"int {len(inte)}/{ni_} otros {len(ot)}/{no_} chapa {len(ch)} luces {len(lu)} puertas {sum(map(len, PU.values()))} fijo {ne}"
    fijo = pint.mas(ot, inte, fo, pl, *hueco); propio = pint.mas(ot, entero, fo, pl, *hueco)        # (propio: el que maneja el jugador, con todo su interior)
    arbol_e = arbol(propio)
    # ---- los niveles de lejos, del coche entero
    n1 = 3150 - 4 * 88 - 470 - len(pl); lej = lambda s: s[s.M != GENTE]; todo = lej(cu.mas(*[PU[j] for j in PU], *hueco)); v1 = vid0.mas(*VP.values()); tv = todo[a_la_vista(todo, arbol(todo, inte))]; c1 = tv[tv.M == PINTURA]; l1 = tv[tv.M == LUCES]; o1 = tv[tv.M == PIEZAS]; i1 = reduce(inte, 300, 60); v1r = reduce(v1, 170); l1 = reduce(l1, 230); o1 = reduce(o1, 640); c1 = reduce(c1, n1 - len(i1) - len(v1r) - len(l1) - len(o1)); m1 = c1.mas(o1, l1, i1, pl); vo = Sopa(v1.C, v1.N, np.broadcast_to(paleta("vidrio_oscuro"), (len(v1), 3, 2)), np.full(len(v1), PIEZAS)); vo = vo[v1.U[:, 0, 0] < .5]
    k2 = TOPES.get("nivel2", 885) / 885; vo2, l2, o2 = reduce(vo, int(84 * k2)), reduce(l1, int(64 * k2 ** 1.6)), reduce(grandes(o1, w_=.07), int(200 * k2)); m2 = reduce(grandes(c1), int(885 * k2) - 4 * 28 - len(vo2) - len(l2) - len(o2), 50).mas(vo2, l2, o2, ); m3 = cascara(t, tv.mas(vo), belt)
    def ctr(ls, ad):                                                                             # el centro de la luz de la derecha, adelante o atras
        if not ls: return None
        q = np.concatenate(ls).reshape(-1, 3); q = q[(q[:, 0] > .25) & ((q[:, 1] > 0) == ad)]
        if not len(q): return None
        y = q[:, 1].max() if ad else q[:, 1].min(); q = q[np.abs(q[:, 1] - y) < .22]; return V([(q[:, 0].min() + q[:, 0].max()) / 2, y + (.015 if ad else -.015), (q[:, 2].min() + q[:, 2].max()) / 2])
    fa, co, fr = ctr(g_luz["faro"], True), ctr(g_luz["cola"] or g_luz["freno"], False), ctr(g_luz["freno"] or g_luz["cola"], False); gd, gt = ctr(g_luz["guino"], True), ctr(g_luz["guino"], False); lz = dict(faro=fa, cola=co, freno=fr if fr is not None else co, gd=gd if gd is not None else fa + [.05, -.03, 0], gt=gt if gt is not None else co)
    return dict(fijo=fijo, propio=propio, volante_=nitido(vol_).corre(-cen), relojes=relojes.lugar(entero, cen, lambda o, d: tiro(arbol_e, o, unit(d), 3.)), vidrio=vid0, PU=PU, VP=VP, volante=vol.corre(-cen), rd=rd, ys=ys, xs=xs, m1=m1, v1=v1r, m2=m2, m3=m3, luz=lz, aviso=aviso, info=info)


def nitido(s):
    """las fotos de interiores, de su media losa de coche_piezas.dds a la entera de coche_interior.dds"""
    q = s.U * 4; m = q.mean(1); k = (s.M == PIEZAS) & (np.floor(m[:, 1]) == 1) & (m[:, 0] >= 2) & (m[:, 0] < 4); U = s.U.copy(); U[k] = (q[k] - [2, 1]) / [2, 1]; M = s.M.copy(); M[k] = INTERIOR; return Sopa(s.C, s.N, U, M)


def junta(p, d):
    """el poligono achicado d metros"""
    p = V(p); o = []
    for i in range(len(p)): a, b, c = p[i - 1], p[i], p[(i + 1) % len(p)]; n1 = unit(V([(b - a)[1], -(b - a)[0]])); n2 = unit(V([(c - b)[1], -(c - b)[0]])); n = unit(n1 + n2); k = d / max(.4, n @ n1); o.append(b + n * k if adentro((b + n * 1e-3)[None], p)[0] else b - n * k)
    return V(o)


def alto_(t): return t.A[-1][1] > .78 * t.alto                                                   # la puerta lleva marco hasta el techo
def vidrio_abajo(vi, p, l): m = adentro(vi.medio[:, 1:], p) & (vi.medio[:, 0] * l > .25); return float(vi.C[m][..., 2].min()) - .02 if m.any() else p[:, 1].max()
def B_(A): return max(v[0] for v in A)


def grandes(s, d=.28, w_=.045):
    """sin las islas chicas (manijas, molduras, escobillas)"""
    k = islas(s.C); o = np.ones(len(s), bool)
    for v in np.unique(k): m = k == v; q = s.C[m].reshape(-1, 3); w = np.sort(q.max(0) - q.min(0)); o[m] = w[2] > d and w[1] > w_
    return s[o]


def cascara(t, s, belt, K=11):
    """el coche entero en menos de 260 triangulos: secciones de costado a costado, donde la silueta dobla; cada cara con el material que tiene ahi"""
    b = arbol(s); h2 = t.largo / 2; W = t.ancho / 2; ys = np.linspace(-h2 + .025, h2 - .025, 90); zt = []
    for y in ys: q = [tiro(b, (x * W, y, 4), (0, 0, -1)) for x in (0, .3, .55, .72, .86)]; q = [v[2] for v in q if v is not None]; zt.append(max(q) if q else .5)
    zt = np.array(zt); zt[:3] = np.maximum(zt[:3], .9 * zt[5]); zt[-3:] = np.maximum(zt[-3:], .9 * zt[-6]); el = [0, len(ys) - 1]
    while len(el) < K: f = np.abs(np.interp(ys, ys[el], zt[el]) - zt); f[[j for e in el for j in range(max(0, e - 3), min(len(ys), e + 4))]] = 0; el = sorted(el + [int(f.argmax())])
    def ancho(y, z): q = tiro(b, (3, y, z), (-1, 0, 0)); return q[0] if q is not None and q[0] > .3 else np.nan
    G = []
    for i in el:
        y, a = ys[i], zt[i]; z = [.24 + .1 * (abs(y) > h2 - .1), .62 * belt, min(belt, a - .10), a - .045]; x = np.array([np.nanmax([ancho(y + d, q) for d in (-.04, 0, .04)] + [np.nan if False else .3]) for q in z]); x[0] = max(x[0], x[1] - .06); x = np.where(x < .55 * W, max(.55 * W, np.median(x)), x); x[1] = max(x[1], x[2] * (.985 if abs(y) < .72 * h2 else .9)); x[0] = max(x[0], x[1] - .06); x[3] = min(x[3], x[2]); G.append([(x[k], y, z[k]) for k in range(4)] + [(0, y, a)])
    G = np.array(G); G = np.concatenate([G * [-1, 1, 1], G[:, ::-1][:, 1:]], 1)                   # (de izquierda a derecha por arriba)
    P, T = rejilla(G); C = P[T]; e = []
    for r in (0, len(G) - 1): p = G[r]; m = len(p); e += [(p[j], p[j + 1], p[m - 2 - j]) for j in range(m // 2 - 1)] + [(p[j], p[m - 2 - j], p[m - 1 - j]) for j in range(m // 2)]
    q_ = len(C) // 2; C = np.concatenate([C, np.array(e)]); g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); c = C.mean(1); mal = (g * (c - [0, 0, .5] - [0, 1, 0] * c * .85)).sum(1) < 0; C[mal] = C[mal][:, ::-1]; n = unit(np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0])); M = np.zeros(len(C), int); U = np.zeros((len(C), 3, 2)); vid = paleta("vidrio_oscuro")
    for h in range(q_):                                                                          # (cada pano entero de un solo material; las puntas, de pintura)
        v = {}
        for i in (h, h + q_):
            if np.linalg.norm(g[i]) < 1e-6: continue
            for p in (c[i], *(c[i] * .4 + C[i] * .6)):
                k = b.ray_cast(Vector(p + n[i] * .4), Vector(-n[i]), .8)[2]
                if k is not None: u = s.U[k].mean(0); m = s.M[k] == PIEZAS and (np.allclose(u, vid, atol=1e-3) or n[i][2] > .8); v.setdefault(tuple(np.round(u, 2)) if m else 0, []).append(u)
        q = max(v, key=lambda a: len(v[a]) * (1 if a == 0 else 2)) if v else 0
        if q != 0: M[[h, h + q_]] = PIEZAS; U[[h, h + q_]] = v[q][0]
    ok = np.linalg.norm(g, axis=1) > 1e-6; C, U, M = C[ok], U[ok], M[ok]
    return Sopa(C, normales(C, 42), U, M)


def rueda_lejos(t, n, i, w=.095):
    """una rueda de pocos triangulos, con la foto de la suya (losas 8 y 9 de coche_piezas.dds)"""
    R = t.rueda; k = (0, 22, 10, 10)[n]; a = np.arange(k) * 2 * math.pi / k; L = 8 + i // 16; c = V([L % 4 + (i % 16 % 4) / 4, L // 4 + (i % 16 // 4) / 4]) / 4; q = np.column_stack([np.cos(a), np.sin(a)]); D = np.column_stack([0 * a + w, R * q]); uv = c + np.column_stack([.5 + .485 * q[:, 0], .5 - .485 * q[:, 1]]) / 16; T = V([(0, j, j + 1) for j in range(1, k - 1)]).astype(int); s = Sopa(D[T], np.broadcast_to(V([1., 0, 0]), (len(T), 3, 3)), uv[T], np.full(len(T), PIEZAS))
    if n < 3: E = D - [2 * w, 0, 0]; j = np.arange(k); m = (j + 1) % k; C = np.concatenate([np.stack([D[j], E[j], E[m]], 1), np.stack([D[j], E[m], D[m]], 1)]); N = np.concatenate([np.stack([q[j], q[j], q[m]], 1), np.stack([q[j], q[m], q[m]], 1)]); N = np.concatenate([0 * N[..., :1], N], -1); s = s.mas(Sopa(C, N, np.broadcast_to(paleta("caucho"), (len(C), 3, 2)), np.full(len(C), PIEZAS)))
    return s
