"""Mallas de los vehiculos de transporte: x a la derecha, y adelante, z arriba, el piso (o la cabeza del riel) en z = 0, metros. Todo dibujado aca, sin piezas ajenas."""
import math, struct
import numpy as np
PINTURA, PIEZAS, VIDRIO, LUCES, LUZINT, CARTEL = range(6)
TEXTURA = ("tr_pintura.dds", "tr_piezas.dds", "tr_vidrio.dds", "tr_luces.dds", "tr_luz_interior.dds", "tr_cartel.dds")
LARGO_T, ALTO_T = 26., 4.2                                                                       # lo que cubre tr_pintura.dds
# tr_piezas.dds: 8 x 8 celdas
CELDA = {n: i for i, n in enumerate("""negro goma gris gris_osc gris_claro acero blanco amarillo
piso piso_goma tela tela_b plastico techo rejilla fuelle
naranja rojo azul llanta disco tablero pantalla cartel
aluminio beige verde cobre ladrillo caucho aislador vidrio_osc""".split())}
FARO, COLA, GUINO, FARO2 = range(4)                                                              # tr_luces.dds: 4 x 1
V = lambda *a: np.array(a if len(a) > 1 else a[0], float)
def unit(a): a = np.asarray(a, float); return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)


class Malla:
    def __init__(s): s.t = []                                                                    # (C n33, U n32, M n, grupo, filo)
    def tri(s, C, U, m, grupo=None, filo=35, hacia=None):
        """hacia: para donde miran (un vector, o una funcion de los centros)"""
        C = np.asarray(C, float).reshape(-1, 3, 3); U = np.broadcast_to(np.asarray(U, float), C.shape[:2] + (2,)).copy(); g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); ok = np.linalg.norm(g, axis=1) > 1e-8; C, U, g = C[ok].copy(), U[ok], g[ok]
        if not len(C): return s
        if hacia is not None: h = hacia(C.mean(1)) if callable(hacia) else V(hacia); k = (g * h).sum(1) < 0; C[k] = C[k][:, ::-1]; U[k] = U[k][:, ::-1]
        if m == PINTURA: U = np.stack([C[..., 1] / LARGO_T + .5, 1 - np.clip(C[..., 2] / ALTO_T, .004, .996)], -1)
        s.t.append((C, U, np.full(len(C), m), grupo if grupo is not None else object(), filo)); return s
    def cara(s, a, b, c, d, n="gris", m=PIEZAS, hacia=None, doble=False, uv=None, grupo=None):
        """un cuadrilatero; n: la celda"""
        q = V([[0, 1], [1, 1], [1, 0], [0, 0]]) if uv is None else V(uv); U = celda(n, q) if m == PIEZAS else luz(n, q) if m == LUCES else q; C = V([[a, b, c], [a, c, d]]); W = [U[[0, 1, 2]], U[[0, 2, 3]]]; s.tri(C, W, m, grupo, hacia=hacia)
        if doble: C_, U_ = s.t[-1][0], s.t[-1][1]; s.t.append((C_[:, ::-1], U_[:, ::-1], np.full(len(C_), m), object(), 35))
        return s
    def caja(s, c, h, n="gris", bisel=0., sin="", m=PIEZAS):
        """medios lados h; sin: caras que no van (x X y Y z Z)"""
        c, h = V(c), V(h)
        for e in range(3):
            for l in (-1, 1):
                if ("xyz" if l < 0 else "XYZ")[e] in sin: continue
                i, j = [k for k in range(3) if k != e]; q = []
                for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1)): p = c.copy(); p[e] += l * h[e]; p[i] += u * (h[i] - bisel); p[j] += v * (h[j] - bisel); q.append(p)
                f = np.zeros(3); f[e] = l; s.cara(*q, n=n, m=m, hacia=f)
        if bisel > 0:
            P = lambda a, b, d, e: [c + V([x * h[0], y * h[1], z * h[2]]) for x, y, z in (a, b, d, e)]
            for e in range(3):
                i, j = [k for k in range(3) if k != e]
                for u in (-1, 1):
                    for v in (-1, 1):
                        q = []
                        for w, k in ((-1, 0), (1, 0), (1, 1), (-1, 1)): p = c.copy(); p[e] += w * (h[e] - bisel); p[i] += u * (h[i] - (bisel if k else 0)); p[j] += v * (h[j] - (0 if k else bisel)); q.append(p)
                        f = np.zeros(3); f[i], f[j] = u, v; s.cara(*q, n=n, m=m, hacia=f)
        return s
    def tubo(s, q, r, n="acero", k=6, tapas=True, m=PIEZAS):
        q = V(q); t = unit(np.gradient(q, axis=0)); a = np.arange(k + 1) * 2 * math.pi / k; l = np.cross(t[0], (0, 0, 1)); l = l if np.linalg.norm(l) > .05 else V(1, 0, 0); G = []
        for i in range(len(q)): l = unit(l - t[i] * (l @ t[i])); u = np.cross(l, t[i]); G.append(q[i] + r * (np.outer(np.cos(a), l) + np.outer(np.sin(a), u)))
        g = object()
        for i in range(len(q) - 1):
            e = .5 * (q[i] + q[i + 1])
            C = [x for j in range(k) for x in ((G[i][j], G[i][j + 1], G[i + 1][j + 1]), (G[i][j], G[i + 1][j + 1], G[i + 1][j]))]; s.tri(C, celda(n, V(.5, .5)), m, g, 50, lambda c, e=e, d=t[i]: (c - e) - ((c - e) @ d)[:, None] * d)
        if tapas:
            for i, d in ((0, -t[0]), (-1, t[-1])): s.tri([(q[i], G[i][j], G[i][j + 1]) for j in range(k)], celda(n, V(.5, .5)), m, hacia=d)
        return s
    def torno(s, c, perfil, k, n, m=PIEZAS):
        """alrededor de x: perfil (x, radio), hacia afuera a la izquierda del recorrido; n: la celda, o una por tramo"""
        c = V(c); a = np.arange(k + 1) * 2 * math.pi / k; R = [c + np.column_stack([np.full(k + 1, x), r * np.cos(a), r * np.sin(a)]) for x, r in perfil]; g = object()
        for i in range(len(R) - 1):
            w = n if isinstance(n, str) else n[i]; s.tri([x for j in range(k) for x in ((R[i][j], R[i][j + 1], R[i + 1][j + 1]), (R[i][j], R[i + 1][j + 1], R[i + 1][j]))], celda(w, V(.5, .5)), m, (id(g), w), 40, lambda C, dx=perfil[i + 1][0] - perfil[i][0], dr=perfil[i + 1][1] - perfil[i][1]: unit((C - c) * [0, 1, 1]) * dx + V(-dr, 0, 0))
        s.vivo = getattr(s, "vivo", []) + [g]; return s
    def suma(s, *o): [s.t.extend(x.t) for x in o]; return s
    def cambia(s, f): o = Malla(); o.t = [(f(C), U, M, g, a) for C, U, M, g, a in s.t]; return o
    def corre(s, *d): return s.cambia(lambda C: C + V(*d))
    def media_vuelta(s): return s.cambia(lambda C: C * [-1, -1, 1])
    def tris(s): return sum(len(t[0]) for t in s.t)
    def arma(s):
        por = {}
        for t in s.t: por.setdefault(id(t[3]) if not isinstance(t[3], (str, tuple)) else str(t[3]), []).append(t)
        o = [[] for _ in range(5)]; base = 0
        for ts in por.values():
            C = np.concatenate([t[0] for t in ts]); U = np.concatenate([t[1] for t in ts]); M = np.concatenate([t[2] for t in ts]); g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); n = unit(g); cf = math.cos(math.radians(ts[0][4])); P = C.reshape(-1, 3); _, q = np.unique(np.round(P * 4000).astype(np.int64), axis=0, return_inverse=True); q = q.ravel(); ca = np.repeat(np.arange(len(C)), 3); od = np.argsort(q, kind="stable"); N = np.zeros((len(P), 3))
            for c in np.split(od, np.flatnonzero(np.diff(q[od])) + 1): f = ca[c]; N[c] = ((n[f] @ n[f].T) > cf) @ g[f]
            N = unit(N); u = U.reshape(-1, 2); m = np.repeat(M, 3); _, i, inv = np.unique(np.column_stack([np.round(P * 4000), np.round(N * 200), np.round(u * 4096), m]).astype(np.int64), axis=0, return_index=True, return_inverse=True); [a.append(b) for a, b in zip(o, (P[i], N[i], u[i], inv.reshape(-1, 3) + base, M))]; base += len(i)
        return tuple(np.concatenate(a) for a in o)


def celda(n, q): i = CELDA[n]; q = np.clip(np.asarray(q, float), .04, .96); return (q + [i % 8, i // 8]) / 8
def luz(n, q): q = np.clip(np.asarray(q, float), .02, .98); return (q + [n, 0]) / [4, 1]


def o3d(ruta, malla):
    P, N, uv, T, M = malla.arma(); assert len(P) < 65535, (ruta, len(P)); us = sorted(set(M.tolist())); a = {m: i for i, m in enumerate(us)}; o = np.argsort(M, kind="stable"); T, M = T[o], M[o]
    v = np.column_stack([P[:, 0], P[:, 2], P[:, 1], N[:, 0], N[:, 2], N[:, 1], uv]).astype("<f4"); t = np.column_stack([T[:, 0], T[:, 2], T[:, 1], [a[m] for m in M.tolist()]]).astype("<u2")
    with open(ruta, "wb") as f:
        f.write(struct.pack("<HBBI", 0x1984, 4, 0, 0xFFFFFFFF) + b"\x17" + struct.pack("<I", len(v)) + v.tobytes() + b"\x49" + struct.pack("<I", len(t)) + t.tobytes() + b"\x26" + struct.pack("<H", len(us)))
        for m in us: b = (.3, .10, .5, .4, .0, .0)[m]; w = float(m == CARTEL); n = TEXTURA[m].encode(); f.write(struct.pack("<11f", 1, 1, 1, 1, b, b, b, w, w, w, 40.) + bytes([len(n)]) + n)
        f.write(b"\x79" + struct.pack("<16f", 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1))
    return [TEXTURA[m] for m in us]


def lee_o3d(ruta):
    b = open(ruta, "rb").read(); n, = struct.unpack_from("<I", b, 9); v = np.frombuffer(b, "<f4", n * 8, 13).reshape(-1, 8).astype(float); i = 13 + n * 32 + 1; m, = struct.unpack_from("<I", b, i); t = np.frombuffer(b, "<u2", m * 4, i + 4).reshape(-1, 4).astype(int); i += 4 + m * 8 + 1; k, = struct.unpack_from("<H", b, i); i += 2; x = []
    for _ in range(k): l = b[i + 44]; x.append(b[i + 45:i + 45 + l].decode()); i += 45 + l
    return v[:, [0, 2, 1]], v[:, [3, 5, 4]], v[:, 6:], t[:, [0, 2, 1]], np.array([TEXTURA.index(q) for q in x])[t[:, 3]]
