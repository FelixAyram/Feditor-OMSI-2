"""De las formas (forma.py) a los archivos: el atlas (xatlas), la sombra propia de cada punto, la textura (DDS, DXT1) y el .o3d."""
import math, struct
import numpy as np, numba as nb, xatlas
from scipy.ndimage import distance_transform_edt
from forma import unit, V

nb.set_num_threads(2)
DENS = (1.0, 0.30, 0.13)                       # la textura que se lleva cada nivel, contra el de cerca


# ------------------------------------------------------------------ atlas
def desplegar(gs, niveles, lado):
    """a cada G sus uv en un solo atlas de lado x lado (parte los vertices donde hace falta)"""
    q = xatlas.ChartOptions(); q.max_iterations = 2; q.max_cost = 3.0; q.normal_seam_weight = 2.0
    def arma(tpu, chart=True):
        at = xatlas.Atlas()
        for g, k in zip(gs, niveles):
            at.add_mesh((g.P * g.esc * DENS[k]).astype(np.float32), g.T.astype(np.uint32), g.N.astype(np.float32))
        o = xatlas.PackOptions(); o.padding = 3; o.bilinear = True; o.rotate_charts = True; o.texels_per_unit = tpu; o.resolution = 0; o.create_image = False
        at.generate(q, o); return at
    lo, hi, best = 60.0, 900.0, None
    for _ in range(9):
        m = math.sqrt(lo * hi); a = arma(m)
        if a.width <= lado and a.height <= lado: lo, best = m, a
        else: hi = m
    print(f"  atlas: {lo:.0f} puntos por metro, {len(gs)} formas")
    for i, g in enumerate(gs):
        v, t, uv = best[i]; g.uP, g.uN, g.uT = g.P[v], g.N[v], t.astype(np.int64)
        g.uv = uv * [best.width / lado, best.height / lado] if uv.max(initial=0) <= 1.001 else uv / lado
    return lo


@nb.njit(cache=True)
def _llena(uv, P, N, T, L, quien, k, OP, ON, area, margen):
    for t in range(len(T)):
        a, b, c = T[t]; x0, y0, x1, y1, x2, y2 = uv[a, 0] * L, uv[a, 1] * L, uv[b, 0] * L, uv[b, 1] * L, uv[c, 0] * L, uv[c, 1] * L
        d = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(d) < 1e-12: continue
        for y in range(max(0, int(min(y0, y1, y2) - margen)), min(L - 1, int(max(y0, y1, y2) + margen)) + 1):
            for x in range(max(0, int(min(x0, x1, x2) - margen)), min(L - 1, int(max(x0, x1, x2) + margen)) + 1):
                px, py = x + 0.5, y + 0.5
                w1 = ((px - x0) * (y2 - y0) - (x2 - x0) * (py - y0)) / d; w2 = ((x1 - x0) * (py - y0) - (px - x0) * (y1 - y0)) / d; w0 = 1 - w1 - w2
                m = min(w0, w1, w2)                     # (los de afuera, hasta un punto y medio, tambien: el borde no se despega)
                fuera = -m * math.sqrt(abs(d)) if m < 0 else 0.0
                if fuera > margen: continue
                if fuera >= area[y, x]: continue
                area[y, x] = fuera; quien[y, x] = k
                if m < 0:
                    w0, w1, w2 = max(w0, 0.0), max(w1, 0.0), max(w2, 0.0); s = w0 + w1 + w2; w0 /= s; w1 /= s; w2 /= s
                for i in range(3):
                    OP[y, x, i] = P[a, i] * w0 + P[b, i] * w1 + P[c, i] * w2; ON[y, x, i] = N[a, i] * w0 + N[b, i] * w1 + N[c, i] * w2


# ------------------------------------------------------------------ sombra propia: rayos contra los triangulos
def arbol(A):
    """A (m, 3, 3): un arbol de cajas"""
    c = A.mean(1); lo, hi = A.min(1), A.max(1); orden = np.arange(len(A)); nodos = []
    def parte(i, j):
        k = len(nodos); s = orden[i:j]; nodos.append(None); a, b = lo[s].min(0), hi[s].max(0)
        if j - i <= 4: nodos[k] = (*a, *b, i, j, 1); return k
        e = int(np.argmax(c[s].max(0) - c[s].min(0))); orden[i:j] = s[np.argsort(c[s, e], kind="stable")]; m = (i + j) // 2
        parte(i, m); r = parte(m, j); nodos[k] = (*a, *b, r, 0, 0); return k
    parte(0, len(A)); return np.array(nodos), A[orden]


@nb.njit(cache=True, fastmath=True)
def _tapa(o, d, N, A, lim):
    pila = np.empty(64, np.int64); n = 1; pila[0] = 0
    ix, iy, iz = 1 / (d[0] + 1e-12), 1 / (d[1] + 1e-12), 1 / (d[2] + 1e-12)
    while n:
        n -= 1; k = pila[n]; q = N[k]
        a, b = (q[0] - o[0]) * ix, (q[3] - o[0]) * ix; t0, t1 = min(a, b), max(a, b)
        a, b = (q[1] - o[1]) * iy, (q[4] - o[1]) * iy; t0, t1 = max(t0, min(a, b)), min(t1, max(a, b))
        a, b = (q[2] - o[2]) * iz, (q[5] - o[2]) * iz; t0, t1 = max(t0, min(a, b)), min(t1, max(a, b))
        if t1 < max(t0, 0.0) or t0 > lim: continue
        if q[8] == 0: pila[n] = k + 1; pila[n + 1] = int(q[6]); n += 2; continue
        for i in range(int(q[6]), int(q[7])):
            v = A[i]; e10, e11, e12 = v[1, 0] - v[0, 0], v[1, 1] - v[0, 1], v[1, 2] - v[0, 2]; e20, e21, e22 = v[2, 0] - v[0, 0], v[2, 1] - v[0, 1], v[2, 2] - v[0, 2]
            h0, h1, h2 = d[1] * e22 - d[2] * e21, d[2] * e20 - d[0] * e22, d[0] * e21 - d[1] * e20; det = e10 * h0 + e11 * h1 + e12 * h2
            if abs(det) < 1e-12: continue
            f = 1 / det; s0, s1, s2 = o[0] - v[0, 0], o[1] - v[0, 1], o[2] - v[0, 2]; u = f * (s0 * h0 + s1 * h1 + s2 * h2)
            if u < 0 or u > 1: continue
            c0, c1, c2 = s1 * e12 - s2 * e11, s2 * e10 - s0 * e12, s0 * e11 - s1 * e10; w = f * (d[0] * c0 + d[1] * c1 + d[2] * c2)
            if w < 0 or u + w > 1: continue
            t = f * (e20 * c0 + e21 * c1 + e22 * c2)
            if 1e-4 < t < lim: return t
    return -1.0


@nb.njit(cache=True, fastmath=True, parallel=True)
def _oclusion(P, N, D, nodos, A, lim, out):
    for i in nb.prange(len(P)):
        n = N[i]; s = 1.0 if n[2] >= 0 else -1.0; a = -1.0 / (s + n[2]); b = n[0] * n[1] * a
        t0, t1, t2 = 1 + s * n[0] * n[0] * a, s * b, -s * n[0]; b0, b1, b2 = b, s + n[1] * n[1] * a, -n[1]
        o = np.empty(3); d = np.empty(3); luz = 0.0; tot = 0.0
        for k in range(3): o[k] = P[i, k] + n[k] * 0.0025
        g = (i * 0.61803398875) % 1.0 * 6.2831853; cg, sg = math.cos(g), math.sin(g)
        for j in range(len(D)):
            x, y, z = D[j, 0] * cg - D[j, 1] * sg, D[j, 0] * sg + D[j, 1] * cg, D[j, 2]
            d[0] = t0 * x + b0 * y + n[0] * z; d[1] = t1 * x + b1 * y + n[1] * z; d[2] = t2 * x + b2 * y + n[2] * z
            t = _tapa(o, d, nodos, A, lim); tot += 1; luz += 1.0 if t < 0 else 0.75 * (t / lim)
        out[i] = luz / tot


def oclusion(P, N, A, lim=0.32, rayos=40):
    """cuanto cielo ve cada punto (0..1), con los triangulos A alrededor"""
    i = np.arange(rayos) + 0.5; r = np.sqrt(i / rayos); f = i * 2.39996323; D = np.column_stack([r * np.cos(f), r * np.sin(f), np.sqrt(1 - i / rayos)])
    nodos, A = arbol(A); out = np.empty(len(P)); _oclusion(P, unit(N), D, nodos, A, lim, out); return out


# ------------------------------------------------------------------ la textura
class Tela:
    """el atlas listo para pintar: de cada punto, su lugar en el modelo, su normal, su sombra y de que forma es"""
    def __init__(s, gs, L, margen=1.6, fina=True):
        s.L, s.gs = L, gs; s.fina = Tela(gs, 2 * L, 2.6, False) if fina else None; s.quien = np.full((L, L), -1, np.int64); s.P = np.zeros((L, L, 3)); s.N = np.zeros((L, L, 3)); area = np.full((L, L), 1e9)
        for k, g in enumerate(gs): _llena(g.uv, g.uP, g.uN, g.uT, L, s.quien, k, s.P, s.N, area, margen)
        s.ok = s.quien >= 0; s.N = unit(s.N); s.ao = np.ones((L, L))
        if fina: s.cerca = distance_transform_edt(~s.ok, return_distances=False, return_indices=True); print(f"  textura usada: {s.ok.mean():.0%}")

    def sombra(s, grupos, rayos=40):
        """grupos: (indices de formas, triangulos que les hacen sombra)"""
        for quienes, A in grupos:
            m = np.isin(s.quien, list(quienes)); y, x = np.nonzero(m); par = ((x + y) % 2 == 0)
            s.ao[y[par], x[par]] = oclusion(s.P[y[par], x[par]], s.N[y[par], x[par]], A, rayos=rayos)
            # (la mitad de los puntos; el resto, de sus vecinos de la misma forma)
            a = np.zeros((s.L + 2, s.L + 2)); w = np.zeros_like(a); a[1 + y[par], 1 + x[par]] = s.ao[y[par], x[par]]; w[1 + y[par], 1 + x[par]] = 1
            f = lambda q: q[:-2, 1:-1] + q[2:, 1:-1] + q[1:-1, :-2] + q[1:-1, 2:]
            sa, sw = f(a), f(w); r = m & (w[1:-1, 1:-1] == 0) & (sw > 0); s.ao[r] = sa[r] / sw[r]

    def pinta(s, c):
        """los colores de la paleta c -> imagen (L, L, 3) 0..1: al doble, y cada punto el promedio de cuatro"""
        if s.fina is not None:
            f = s.fina; f.ao = np.repeat(np.repeat(s.ao, 2, 0), 2, 1); im = f.pinta(c); w = f.ok[..., None].astype(float); q = lambda a: a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]; w4 = q(w)
            o = q(im * w) / np.maximum(w4, 1); ok = w4[..., 0] > 0; ce = distance_transform_edt(~ok, return_distances=False, return_indices=True); return o[ce[0], ce[1]]
        im = np.zeros((s.L, s.L, 3)); orden = np.argsort(s.quien[s.ok], kind="stable"); y, x = (q[orden] for q in np.nonzero(s.ok)); k = s.quien[y, x]
        cortes = np.searchsorted(k, np.arange(len(s.gs) + 1))
        for i, g in enumerate(s.gs):
            a, b = cortes[i], cortes[i + 1]
            if a == b: continue
            yy, xx = y[a:b], x[a:b]; p, n = s.P[yy, xx], s.N[yy, xx]; ao = s.ao[yy, xx]
            col = np.clip(g.tinta(p, n, c), 0, 1)
            # (la sombra, tenida hacia el azul del cielo; lo que da luz propia no la lleva: tintas con `brilla`)
            k0 = getattr(g.tinta, "brilla", 0.0); f = (0.30 + 0.70 * ao ** 0.9) * (1 - k0) + k0
            im[yy, xx] = col * np.column_stack([f, f ** 0.98, f ** 0.94])
        return im


@nb.njit(cache=True, parallel=True)
def _dxt1(im, out):
    H, W = im.shape[:2]
    for by in nb.prange(H // 4):
        px = np.empty((16, 3)); q = np.empty(3); idx = np.empty(16, np.int64)
        for bx in range(W // 4):
            for i in range(16):
                for k in range(3): px[i, k] = im[by * 4 + i // 4, bx * 4 + i % 4, k]
            m = np.zeros(3)
            for i in range(16): m += px[i]
            m /= 16; C = np.zeros((3, 3))
            for i in range(16):
                d = px[i] - m
                for a in range(3):
                    for b in range(3): C[a, b] += d[a] * d[b]
            v = np.array([1.0, 1.1, 0.9])
            for _ in range(8):
                w = np.array([C[0, 0] * v[0] + C[0, 1] * v[1] + C[0, 2] * v[2], C[1, 0] * v[0] + C[1, 1] * v[1] + C[1, 2] * v[2], C[2, 0] * v[0] + C[2, 1] * v[1] + C[2, 2] * v[2]])
                s = math.sqrt((w * w).sum())
                if s < 1e-9: break
                v = w / s
            v = v / max(math.sqrt((v * v).sum()), 1e-9); lo, hi = 1e9, -1e9
            for i in range(16):
                t = ((px[i] - m) * v).sum(); lo = min(lo, t); hi = max(hi, t)
            e0, e1 = m + v * (hi - (hi - lo) / 32), m + v * (lo + (hi - lo) / 32); mejor = 1e18; best = (0, 0, 0)
            for vuelta in range(3):
                c0 = (int(min(31, max(0, e0[0] * 31 + 0.5))) << 11) | (int(min(63, max(0, e0[1] * 63 + 0.5))) << 5) | int(min(31, max(0, e0[2] * 31 + 0.5)))
                c1 = (int(min(31, max(0, e1[0] * 31 + 0.5))) << 11) | (int(min(63, max(0, e1[1] * 63 + 0.5))) << 5) | int(min(31, max(0, e1[2] * 31 + 0.5)))
                if c0 < c1: c0, c1 = c1, c0
                a = np.array([(c0 >> 11) / 31.0, ((c0 >> 5) & 63) / 63.0, (c0 & 31) / 31.0]); b = np.array([(c1 >> 11) / 31.0, ((c1 >> 5) & 63) / 63.0, (c1 & 31) / 31.0])
                err = 0.0; bits = 0; A00 = A01 = A11 = 0.0; X0 = np.zeros(3); X1 = np.zeros(3)
                for i in range(16):
                    bd = 1e18; bj = 0
                    for j in range(4 if c0 != c1 else 1):
                        w1 = 0.0 if j == 0 else (1.0 if j == 1 else (1 / 3 if j == 2 else 2 / 3)); e = 0.0
                        for k in range(3): z = a[k] * (1 - w1) + b[k] * w1 - px[i, k]; e += z * z
                        if e < bd: bd = e; bj = j
                    err += bd; bits |= bj << (2 * i); w1 = 0.0 if bj == 0 else (1.0 if bj == 1 else (1 / 3 if bj == 2 else 2 / 3)); w0 = 1 - w1
                    A00 += w0 * w0; A01 += w0 * w1; A11 += w1 * w1; X0 += px[i] * w0; X1 += px[i] * w1
                if err < mejor: mejor = err; best = (c0, c1, bits)
                det = A00 * A11 - A01 * A01
                if abs(det) < 1e-6: break
                e0 = (X0 * A11 - X1 * A01) / det; e1 = (X1 * A00 - X0 * A01) / det
            o = (by * (W // 4) + bx) * 8
            out[o] = best[0] & 255; out[o + 1] = best[0] >> 8; out[o + 2] = best[1] & 255; out[o + 3] = best[1] >> 8
            for k in range(4): out[o + 4 + k] = (best[2] >> (8 * k)) & 255


def dds(path, im):
    """im (L, L, 3) 0..1 -> DXT1 con todos sus mips"""
    L = im.shape[0]; niveles = int(math.log2(L)) + 1; datos = []; a = im.astype(float)
    for k in range(niveles):
        n = a.shape[0]; b = a if n >= 4 else np.tile(a, (4 // n, 4 // n, 1)); o = np.zeros((b.shape[0] // 4) ** 2 * 8, np.uint8); _dxt1(b, o); datos.append(o.tobytes())
        if n > 1: a = (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) / 4
    cab = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, L, L, len(datos[0]), 0, niveles) + struct.pack("<2I4s5I", 32, 4, b"DXT1", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    with open(path, "wb") as f: f.write(cab + b"".join(datos))


def dds_alfa(path, a):
    """la sombra del piso: negro con alfa a (H, W) 0..1 -> DXT5 con todos sus mips"""
    H, W = a.shape; niveles = int(math.log2(max(H, W))) + 1; datos = []; b = a.astype(float) * 255
    for _ in range(niveles):
        c = np.pad(b, ((0, -b.shape[0] % 4), (0, -b.shape[1] % 4)), "edge"); o = b""
        for y in range(0, c.shape[0], 4):
            for x in range(0, c.shape[1], 4):
                q = c[y:y + 4, x:x + 4].ravel(); hi, lo = int(round(q.max())), int(round(q.min())); pal = np.array([hi, lo] + [((7 - i) * hi + i * lo) / 7 for i in range(1, 7)])
                k = np.abs(q[:, None] - pal[None]).argmin(1) if hi > lo else np.zeros(16, int); o += bytes([hi, lo]) + sum(int(v) << (3 * i) for i, v in enumerate(k)).to_bytes(6, "little") + bytes(8)
        datos.append(o)
        if b.shape[0] > 1: b = (b[0::2] + b[1::2]) / 2
        if b.shape[1] > 1: b = (b[:, 0::2] + b[:, 1::2]) / 2
    cab = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, H, W, len(datos[0]), 0, niveles) + struct.pack("<2I4s5I", 32, 4, b"DXT5", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    with open(path, "wb") as f: f.write(cab + b"".join(datos))


# ------------------------------------------------------------------ la malla
def junta(pieza):
    """una Pieza -> posiciones, normales, uv, triangulos (contra las agujas mirando de afuera)"""
    A = ([], [], [], []); b = 0; E = V([-1, 1, 1])
    for g, esp in pieza.g:
        A[0].append(g.uP * E if esp else g.uP); A[1].append(g.uN * E if esp else g.uN); A[2].append(g.uv); A[3].append((g.uT[:, [0, 2, 1]] if esp else g.uT) + b); b += len(g.uP)
    return [np.concatenate(x) for x in A]


def o3d(path, M, textura, brillo=0.10):
    P, N, uv, T = M; N = unit(N); assert len(P) < 65535, (path, len(P))
    v = np.column_stack([P[:, 0], P[:, 2], P[:, 1], N[:, 0], N[:, 2], N[:, 1], uv]).astype("<f4")
    t = np.column_stack([T[:, 0], T[:, 2], T[:, 1], np.zeros(len(T), int)]).astype("<u2")
    g = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]); q = (g * N[T].sum(1)).sum(1); assert (q > -1e-9).mean() > 0.985, (path, (q > -1e-9).mean())
    name = textura.encode("cp1252")
    with open(path, "wb") as f:
        f.write(struct.pack("<HBBI", 0x1984, 4, 0, 0xFFFFFFFF) + b"\x17" + struct.pack("<I", len(v)) + v.tobytes() + b"\x49" + struct.pack("<I", len(t)) + t.tobytes())
        f.write(b"\x26" + struct.pack("<H", 1) + struct.pack("<11f", 1, 1, 1, 1, brillo, brillo, brillo, 0, 0, 0, 24.0) + bytes([len(name)]) + name)
        f.write(b"\x79" + struct.pack("<16f", 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1))
    return len(v), len(t)
