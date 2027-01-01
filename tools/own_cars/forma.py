"""Mallas para los coches propios: x a la derecha, y hacia adelante, z arriba, el piso en z = 0, metros."""
import math, struct
import numpy as np

V = lambda *a: np.array(a if len(a) > 1 else a[0], float)
PINTURA, PIEZAS, VIDRIO, GENTE = range(4)
LUCES = 4
INTERIOR, RELOJES, SERV, BALIZA, CAJA = 5, 6, 7, 8, 9                                                                       # (los dos primeros, solo en el auto del jugador; los otros, de servicio: rotulos y equipo, balizas, pintura de camion)
TEXTURA = ("coche_pintura.dds", "coche_piezas.dds", "coche_vidrio.dds", "coche_gente.dds", "coche_luces.dds", "coche_interior.dds", "coche_relojes.dds", "serv_piezas.dds", "serv_baliza.dds", "serv_camion.dds")
# las losas de coche_piezas.dds (4 x 4): por material del original; de la 8 en adelante, las ruedas dibujadas, 4 x 4 por losa
LOSA = dict(RB1c_Tire_1k=1, RO1a_Tire=2, UCB_BOTTOM_LT=3, UCB_BOTTOM_GT=4, UCB_Interior_Trim=4, UCB_BOTTOM=5, UCB_Interiors_1=6, UCB_Interiors_2=7)
# la paleta: 8 x 8 celdas; las de dibujo (faros...) se usan enteras, las lisas en su centro
CELDA = {n: i for i, n in enumerate("""negro goma plastico gris plata cromo blanco crema
faro faro_redondo cola cola_led ambar chapa rejilla malla
tapizado tapizado_claro cuero tela tablero pantalla volante techo
llanta llanta_negra disco piso madera vidrio_oscuro taxi reversa
marco espejo rojo luz_fina caucho alfombra beige azul faro_led faro_doble faro_viejo
cola_curva cola_vieja cola_c panal ll_cinco
ll_diez ll_doble ll_turbina ll_estrella ll_radial ll_seis ll_chapa ll_taza ll_disco grafito cola_tira""".split())}
# la de coche_gente.dds: 4 x 4; las caras se usan enteras
ROPA = {n: i for i, n in enumerate("piel pelo remera pantalon calzado cara piel2 remera2 cara2 pelo2 cinturon".split())}
# las llantas, en partes de su radio: por estilo (cuantos rayos, [(distancia al centro, corrida de costado, medio ancho)...] de cada barra)
LLANTAS = dict(cinco=(5, [[(.1, 0, .15), (.5, 0, .10), (.95, 0, .17)]]), diez=(10, [[(.1, 0, .05), (.95, 0, .075)]]), doble=(5, [[(.1, k * .06, .05), (.95, k * .17, .06)] for k in (-1, 1)]), turbina=(9, [[(.1, 0, .06), (.5, .07, .085), (.95, .24, .12)]]), estrella=(5, [[(.1, 0, .14), (.48, 0, .085)]] + [[(.42, k * .03, .055), (.95, k * .27, .07)] for k in (-1, 1)]), radial=(14, [[(.1, 0, .028), (.95, 0, .042)]]), seis=(6, [[(.1, 0, .17), (.6, 0, .15), (.95, 0, .24)]]))


def unit(a):
    a = np.asarray(a, float); return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)


class Malla:
    """trozos (puntos, triangulos, material, uv); cada grupo se suaviza junto hasta su angulo de filo"""
    def __init__(s): s.t = []

    def pon(s, P, T, mat, uv=None, celda=None, grupo=None, filo=38, afuera=None, N=None):
        """uv: (n, 2), o celda (nombre, y entonces uv es dentro de ella, o su centro). afuera: punto(s) de adentro: las caras
        miran para el otro lado. N: las normales ya sabidas (si no, se suavizan por grupo hasta el filo)"""
        P = np.asarray(P, float).reshape(-1, 3); T = np.asarray(T, int).reshape(-1, 3)
        a, b, c = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]; g = np.cross(b - a, c - a); ok = np.linalg.norm(g, axis=1) > 2e-8; T, g = T[ok], g[ok]
        if not len(T): return s
        if afuera is not None:
            m = P[T].mean(1); d = m - (afuera(m) if callable(afuera) else V(afuera)); mal = (g * d).sum(1) < 0; T = T.copy(); T[mal] = T[mal][:, [0, 2, 1]]
        if mat == PINTURA: uv = np.column_stack([P[:, 1] / 6.0 + 0.5, 1 - np.clip(P[:, 2] / 2.4, 0.004, 0.996)])
        elif celda is not None:
            n, m = (8, 8) if mat == PIEZAS else (4, 4); k = (CELDA if mat == PIEZAS else ROPA)[celda]
            q = np.full((len(P), 2), 0.5) if uv is None else np.clip(np.asarray(uv, float), 0.03, 0.97); uv = (q + [k % n, k // n]) / [n, m] * (.25 if mat == PIEZAS else 1)     # (la paleta es la primera de las 4 x 4 losas de coche_piezas.dds)
        elif uv is None: uv = np.full((len(P), 2), 0.5)
        s.t.append((P, T, mat, np.asarray(uv, float), grupo if grupo is not None else object(), filo, None if N is None else np.asarray(N, float))); return s

    def suma(s, *ms):
        for m in ms: s.t += m.t
        return s

    def mueve(s, f):
        """otra igual con los puntos pasados por f (sin espejar)"""
        o = Malla(); h = 1e-3; o.t = [(f(P), T, m, u, g, a, None if N is None else unit(f(P + N * h) - f(P))) for P, T, m, u, g, a, N in s.t]; return o

    def espejo(s):
        o = Malla(); o.t = [(P * [-1, 1, 1], T[:, [0, 2, 1]], m, u, ("e", g if not isinstance(g, tuple) else str(g)), a, None if N is None else N * [-1, 1, 1]) for P, T, m, u, g, a, N in s.t]; return o

    def tris(s): return sum(len(t[1]) for t in s.t)

    def arma(s):
        """-> P, N, uv, T, material de cada triangulo"""
        por = {}
        for t in s.t: por.setdefault(t[4], []).append(t)
        oP, oN, oU, oT, oM = [], [], [], [], []; base = 0
        for ts in por.values():
            if ts[0][6] is not None:
                for P, T, m, U, _, _, N in ts:
                    pp, nn, uu = P[T.ravel()], N[T.ravel()], U[T.ravel()]; _, i, inv = np.unique(np.column_stack([np.round(pp * 5000), np.round(nn * 100), np.round(uu * 4096)]).astype(np.int64), axis=0, return_index=True, return_inverse=True); oP.append(pp[i]); oN.append(nn[i]); oU.append(uu[i]); oT.append(inv.reshape(-1, 3) + base); oM.append(np.full(len(T), m)); base += len(i)
                continue
            P = np.concatenate([t[0] for t in ts]); U = np.concatenate([t[3] for t in ts]); k = 0; T, M = [], []
            for t in ts: T.append(t[1] + k); M.append(np.full(len(t[1]), t[2])); k += len(t[0])
            T, M = np.concatenate(T), np.concatenate(M); cf = math.cos(math.radians(ts[0][5]))
            g = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]); n = unit(g)
            _, q = np.unique(np.round(P * 5000).astype(np.int64), axis=0, return_inverse=True); q = q.ravel(); esq = q[T].ravel(); cara = np.repeat(np.arange(len(T)), 3)
            orden = np.argsort(esq, kind="stable"); cor = np.split(orden, np.flatnonzero(np.diff(esq[orden])) + 1); N = np.zeros((len(esq), 3))
            for c in cor:
                f = cara[c]; w = (n[f] @ n[f].T) > cf; N[c] = w @ g[f]
            N = unit(N); pp = P[T.ravel()]; uu = U[T.ravel()]
            _, i, inv = np.unique(np.column_stack([np.round(pp * 5000), np.round(N * 200), np.round(uu * 4096), np.repeat(M, 3)]).astype(np.int64), axis=0, return_index=True, return_inverse=True)
            oP.append(pp[i]); oN.append(N[i]); oU.append(uu[i]); oT.append(inv.reshape(-1, 3) + base); oM.append(M); base += len(i)
        return np.concatenate(oP), np.concatenate(oN), np.concatenate(oU), np.concatenate(oT), np.concatenate(oM)


def rejilla(G):
    """G (a, b, 3) -> puntos y triangulos"""
    G = np.asarray(G, float); a, b = G.shape[:2]; i = np.arange(a * b).reshape(a, b)
    q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
    return G.reshape(-1, 3), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])


def uvs(a, b):
    """uv de una rejilla (a, b): u por la primera, v por la segunda (arriba = 0)"""
    return np.stack(np.meshgrid(np.linspace(0, 1, a), np.linspace(1, 0, b), indexing="ij"), -1).reshape(-1, 2)


def esfera(c, r, n=10, m=7, z0=-1.0, z1=1.0):
    """elipsoide (o una tajada entre z0 y z1, en partes del radio)"""
    a = np.linspace(0, 2 * math.pi, n + 1); h = np.linspace(math.asin(z0), math.asin(z1), m)
    G = np.stack([np.outer(np.cos(h), np.cos(a)), np.outer(np.cos(h), np.sin(a)), np.outer(np.sin(h), np.ones(n + 1))], -1) * V(r) + V(c); return rejilla(G)


def tubo(q, r, n=6, tapas=True, chato=1.0, arriba=(0, 0, 1)):
    """un cano por los puntos q de radio r (uno o por punto); chato: alto / ancho"""
    q = V(q); r = np.broadcast_to(np.asarray(r, float), (len(q),)); t = unit(np.gradient(q, axis=0)); up = V(arriba); a = np.linspace(0, 2 * math.pi, n + 1); G = []
    l = np.cross(t[0], up); l = l if np.linalg.norm(l) > 0.05 else np.cross(t[0], (0, 1, 0)); f = 1 / math.cos(math.pi / n) if n < 7 else 1.0
    for i in range(len(q)):
        l = unit(l - t[i] * (l @ t[i])); u = np.cross(l, t[i]); G.append(q[i] + f * r[i] * (np.outer(np.cos(a), l) + chato * np.outer(np.sin(a), u)))
    P, T = rejilla(G)
    if tapas:
        for i, o in ((0, 0), (len(q) - 1, (len(q) - 1) * (n + 1))): T = np.concatenate([T, [(o, o + j, o + j + 1) for j in range(1, n - 1)]])
    return P, T


def caja(c, h, bisel=0.0, incl=0.0):
    """medios lados h, cantos matados, inclinada incl grados (hacia atras) alrededor de x"""
    c, h = V(c), V(h); b = min(bisel, 0.45 * h.min()); P, T = [], []
    if b <= 0:
        P = [(x, y, z) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)] * h; T = [(0, 1, 3), (0, 3, 2), (4, 6, 7), (4, 7, 5), (0, 4, 5), (0, 5, 1), (2, 3, 7), (2, 7, 6), (0, 2, 6), (0, 6, 4), (1, 5, 7), (1, 7, 3)]
    else:
        ix = {}
        for a in range(3):
            o = [i for i in range(3) if i != a]
            for s in (-1, 1):
                for q0 in (-1, 1):
                    for q1 in (-1, 1): p = np.zeros(3); p[a] = s * h[a]; p[o[0]] = q0 * (h[o[0]] - b); p[o[1]] = q1 * (h[o[1]] - b); k = [0, 0, 0]; k[a] = s; k[o[0]] = q0; k[o[1]] = q1; ix[a, tuple(k)] = len(P); P.append(p)
        for a in range(3):
            o = [i for i in range(3) if i != a]
            def K(s, q0, q1): k = [0, 0, 0]; k[a] = s; k[o[0]] = q0; k[o[1]] = q1; return tuple(k)
            for s in (-1, 1): f = [ix[a, K(s, *q)] for q in ((-1, -1), (1, -1), (1, 1), (-1, 1))]; T += [(f[0], f[1], f[2]), (f[0], f[2], f[3])]
            for q0 in (-1, 1):
                for q1 in (-1, 1): f = [ix[o[0], K(-1, q0, q1)], ix[o[0], K(1, q0, q1)], ix[o[1], K(1, q0, q1)], ix[o[1], K(-1, q0, q1)]]; T += [(f[0], f[1], f[2]), (f[0], f[2], f[3])]
        T += [tuple(ix[a, (x, y, z)] for a in range(3)) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
    P = np.array(P, float); T = np.array(T); g = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]); mal = (g * P[T].mean(1)).sum(1) < 0; T[mal] = T[mal][:, [0, 2, 1]]
    a = math.radians(incl); R = V([[1, 0, 0], [0, math.cos(a), -math.sin(a)], [0, math.sin(a), math.cos(a)]]); return P @ R.T + c, T


def torno(c, eje, perfil, n):
    """el perfil (a lo largo del eje, radio) dado vuelta alrededor de el"""
    e = unit(V(eje)); u = unit(np.cross(e, (0, 0, 1) if abs(e[2]) < 0.9 else (0, 1, 0))); w = np.cross(e, u); a = np.linspace(0, 2 * math.pi, n + 1)
    return rejilla([V(c) + e * d + r * (np.outer(np.cos(a), u) + np.outer(np.sin(a), w)) for d, r in perfil])


def disco(c, eje, r, n):
    P, T = torno(c, eje, [(0, r), (0, 0)], n); return P, T


def o3d(ruta, malla, trasparente=False):
    """-> (vertices, triangulos). El formato de OMSI: y y z cambiadas, un material por textura usada"""
    P, N, uv, T, M = malla.arma(); assert len(P) < 65535, ruta
    usados = sorted(set(M.tolist())); a = {m: i for i, m in enumerate(usados)}; o = np.argsort(M, kind="stable"); T, M = T[o], M[o]
    v = np.column_stack([P[:, 0], P[:, 2], P[:, 1], N[:, 0], N[:, 2], N[:, 1], uv]).astype("<f4"); t = np.column_stack([T[:, 0], T[:, 2], T[:, 1], [a[m] for m in M.tolist()]]).astype("<u2")
    with open(ruta, "wb") as f:
        f.write(struct.pack("<HBBI", 0x1984, 4, 0, 0xFFFFFFFF) + b"\x17" + struct.pack("<I", len(v)) + v.tobytes() + b"\x49" + struct.pack("<I", len(t)) + t.tobytes() + b"\x26" + struct.pack("<H", len(usados)))
        for m in usados:
            b = {PINTURA: 0.35, PIEZAS: 0.12, VIDRIO: 0.5, GENTE: 0.04, LUCES: 0.4, INTERIOR: 0.12, RELOJES: 0.3, SERV: 0.12, BALIZA: 0.4, CAJA: 0.3}[m]; n = TEXTURA[m].encode(); f.write(struct.pack("<11f", 1, 1, 1, 1, b, b, b, 0, 0, 0, 40.0 if m != GENTE else 8.0) + bytes([len(n)]) + n)
        f.write(b"\x79" + struct.pack("<16f", 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1))
    return len(v), len(t), [TEXTURA[m] for m in usados]


def lee_o3d(ruta):
    """-> puntos, normales, uv, triangulos (con su textura) de un .o3d nuestro"""
    b = open(ruta, "rb").read(); n, = struct.unpack_from("<I", b, 9); v = np.frombuffer(b, "<f4", n * 8, 13).reshape(-1, 8).astype(float); i = 13 + n * 32 + 1; m, = struct.unpack_from("<I", b, i); t = np.frombuffer(b, "<u2", m * 4, i + 4).reshape(-1, 4).astype(int); i += 4 + m * 8 + 1; k, = struct.unpack_from("<H", b, i); i += 2; x = []
    for _ in range(k): l = b[i + 44]; x.append(b[i + 45:i + 45 + l].decode()); i += 45 + l
    return v[:, [0, 2, 1]], v[:, [3, 5, 4]], v[:, 6:], t[:, [0, 2, 1]], np.array([TEXTURA.index(q) for q in x])[t[:, 3]]
