"""Mallas chicas de motos, bicis y sus conductores: x a la derecha, y hacia adelante, z arriba, el piso en z = 0."""
import math, struct
import numpy as np

CELL = 8                                  # el atlas: 8 x 8 celdas
C = dict(pintura=0, pintura2=1, plastico=2, goma=3, metal=4, cromo=5, asiento=6, motor=7, campera=8, pantalon=9, piel=10, casco=11, visor=12,
         zapato=13, faro=14, rojo=15, ambar=16, guante=17, caja=18, reflejo=19, patente=20, mochila=21, zapatilla=22, llanta=23, marco=24, remera=25)
V = np.array


def unit(a):
    a = V(a, float); n = np.linalg.norm(a, axis=-1, keepdims=True)
    return a / np.maximum(n, 1e-9)


class Malla:
    def __init__(s): s.p, s.n, s.uv, s.t = [], [], [], []

    def add(s, p, n, uv, t, cell):
        """p, n (k,3), uv 0..1 dentro de la celda, t (m,3) mirando para afuera contra las agujas"""
        b = len(s.p); cx, cy = C[cell] % CELL, C[cell] // CELL
        for a, m, w in zip(p, n, uv):
            s.p.append(V(a, float)); s.n.append(V(m, float))
            s.uv.append(((cx + 0.08 + 0.84 * min(1, max(0, w[0]))) / CELL, (cy + 0.08 + 0.84 * min(1, max(0, w[1]))) / CELL))
        s.t += [(b + i, b + j, b + k) for i, j, k in t]

    def suma(s, o, mueve=None):
        b = len(s.p); s.p += [mueve(p) if mueve else p for p in o.p]; s.n += o.n; s.uv += o.uv; s.t += [(b + i, b + j, b + k) for i, j, k in o.t]

    # ------------------------------------------------------------ formas
    def tubo(s, aros, cell, n=8, tapas=(True, True), e=2.0, arriba=(0, 0, 1)):
        """aros: (centro, medio ancho a los costados, medio alto) a lo largo de una linea; e: 2 elipse, mas = mas cuadrado"""
        c = V([a[0] for a in aros], float); k = len(c)
        t = unit(np.gradient(c, axis=0)); up = V(arriba, float)
        rings, norms = [], []
        L = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))]); L /= max(L[-1], 1e-6)
        r = V([[a[1], a[2]] for a in aros], float)
        for i in range(k):
            if i == 0:
                lado = np.cross(t[i], up)
                if np.linalg.norm(lado) < 0.05: lado = np.cross(t[i], (0, 1, 0))
            else: lado = lado - t[i] * (lado @ t[i])      # (el mismo costado de aro en aro)
            lado = unit(lado); alto = np.cross(lado, t[i])
            a = np.linspace(0, 2 * np.pi, n + 1)
            cs, sn = np.cos(a), np.sin(a)
            x = np.sign(cs) * np.abs(cs) ** (2 / e); y = np.sign(sn) * np.abs(sn) ** (2 / e)
            rings.append(c[i] + np.outer(x * r[i, 0], lado) + np.outer(y * r[i, 1], alto))
        R = V(rings)
        # normales: del producto de las tangentes
        du = np.zeros_like(R); du[:, 1:-1] = R[:, 2:] - R[:, :-2]; du[:, 0] = du[:, -1] = R[:, 1] - R[:, -2]
        dv = np.gradient(R, axis=0)
        N = unit(np.cross(du, dv)); afuera = R - c[:, None]
        if (N * afuera).sum() < 0: N = -N
        P, Nn, UV, T = [], [], [], []
        for i in range(k):
            for j in range(n + 1):
                P.append(R[i, j]); Nn.append(N[i, j]); UV.append((j / n, L[i]))
        for i in range(k - 1):
            for j in range(n):
                a, b, d, f = i * (n + 1) + j, i * (n + 1) + j + 1, (i + 1) * (n + 1) + j, (i + 1) * (n + 1) + j + 1
                T += [(a, b, f), (a, f, d)]
        T = orienta(P, Nn, T); s.add(P, Nn, UV, T, cell)
        for i, si, on in ((0, -1, tapas[0]), (k - 1, 1, tapas[1])):
            if not on or max(r[i]) < 0.004: continue
            P = [c[i]] + list(R[i, :-1]); m = t[i] * si
            s.add(P, [m] * len(P), [(0.5, 0.5)] + [(0.5, 0.5)] * n, orienta(P, [m] * len(P), [(0, 1 + j, 1 + (j + 1) % n) for j in range(n)]), cell)

    def cano(s, puntos, r, cell, n=6, tapas=(True, True)):
        s.tubo([(p, r, r) for p in puntos], cell, n, tapas)

    def huso(s, a, b, r0, r1, cell, n=8, puntas=True):
        """un miembro: de a hasta b, con las puntas redondas"""
        a, b = V(a, float), V(b, float); d = b - a; l = np.linalg.norm(d); d = d / l
        q = [(a - d * r0 * 0.75, r0 * 0.55, r0 * 0.55)] if puntas else []
        q += [(a, r0, r0), (a + d * l * 0.45, (r0 * 0.55 + r1 * 0.45) * 1.05, (r0 * 0.55 + r1 * 0.45) * 1.05), (b, r1, r1)]
        if puntas: q.append((b + d * r1 * 0.75, r1 * 0.55, r1 * 0.55))
        s.tubo(q, cell, n)

    def bola(s, c, r, cell, n=10, m=7, corte=None):
        P, N, UV, T = [], [], [], []
        r = V(r, float)
        for i in range(m + 1):
            f = math.pi * i / m
            for j in range(n + 1):
                g = 2 * math.pi * j / n
                d = V([math.sin(f) * math.cos(g), math.sin(f) * math.sin(g), math.cos(f)])
                P.append(V(c) + d * r); N.append(unit(d / r)); UV.append((j / n, i / m))
        for i in range(m):
            for j in range(n):
                a, b = i * (n + 1) + j, (i + 1) * (n + 1) + j
                if corte and not corte(unit((P[a] + P[b + 1]) * 0.5 - V(c))): continue
                if i > 0: T.append((a, b, a + 1))
                if i < m - 1: T.append((a + 1, b, b + 1))
        s.add(P, N, UV, orienta(P, N, T), cell)

    def caja(s, c, h, cell, gira=(0, 0, 0), punta=1.0, caras=None):
        """c centro, h medios lados; punta: cuanto se achica arriba; gira en grados sobre x, y, z"""
        M = rot(*gira)
        q = [V([x * h[0] * (punta if z > 0 else 1), y * h[1] * (punta if z > 0 else 1), z * h[2]]) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]
        q = [V(c) + M @ v for v in q]
        for k, f in enumerate([(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]):
            P = [q[i] for i in f]; n = unit(np.cross(P[1] - P[0], P[2] - P[0]))
            if n @ (sum(P) / 4 - V(c)) < 0: n = -n
            s.add(P, [n] * 4, [(0, 1), (1, 1), (1, 0), (0, 0)], orienta(P, [n] * 4, [(0, 1, 2), (0, 2, 3)]), (caras or {}).get(k, cell))

    def aro(s, c, R, r, cell, n=20, m=6, ancho=None):
        """un toro alrededor del eje x"""
        P, N, UV, T = [], [], [], []
        w = ancho or r
        for i in range(n + 1):
            a = 2 * math.pi * i / n; d = V([0, math.cos(a), math.sin(a)])
            for j in range(m + 1):
                b = 2 * math.pi * j / m
                P.append(V(c) + d * (R + r * math.cos(b)) + V([w * math.sin(b), 0, 0])); N.append(unit(d * math.cos(b) / r + V([math.sin(b) / w, 0, 0]))); UV.append((j / m, (i % 2) * 1.0))
        for i in range(n):
            for j in range(m):
                a, b = i * (m + 1) + j, (i + 1) * (m + 1) + j
                T += [(a, b, b + 1), (a, b + 1, a + 1)]
        s.add(P, N, UV, orienta(P, N, T), cell)

    def disco(s, c, R, w, cell, n=14, r0=0.0):
        """un cilindro corto alrededor del eje x"""
        s.tubo([(V(c) + V([x, 0, 0]), R, R) for x in (-w, w)], cell, n)

    def espejo(s):
        o = Malla(); o.p = [p * V([-1, 1, 1]) for p in s.p]; o.n = [n * V([-1, 1, 1]) for n in s.n]; o.uv = list(s.uv); o.t = [(i, k, j) for i, j, k in s.t]
        return o

    # ------------------------------------------------------------ archivo
    def guarda(s, path, textura, brillo=0.25):
        P, N = V(s.p, float), unit(V(s.n, float)); uv = V(s.uv, float)
        assert len(P) < 65535
        v = np.column_stack([P[:, 0], P[:, 2], P[:, 1], N[:, 0], N[:, 2], N[:, 1], uv]).astype("<f4")
        t = np.array([(i, k, j, 0) for i, j, k in s.t], "<u2")
        a = P[t[:, 0]], P[t[:, 2]], P[t[:, 1]]
        q = (np.cross(a[1] - a[0], a[2] - a[0]) * N[t[:, 0]]).sum(1)
        assert (q > -1e-9).mean() > 0.985, (path, (q > 0).mean())
        name = textura.encode("cp1252")
        with open(path, "wb") as f:
            f.write(struct.pack("<HBBI", 0x1984, 4, 0, 0xFFFFFFFF))
            f.write(b"\x17" + struct.pack("<I", len(v)) + v.tobytes())
            f.write(b"\x49" + struct.pack("<I", len(t)) + t.tobytes())
            f.write(b"\x26" + struct.pack("<H", 1) + struct.pack("<11f", 1, 1, 1, 1, brillo, brillo, brillo, 0, 0, 0, 24.0) + bytes([len(name)]) + name)
            f.write(b"\x79" + struct.pack("<16f", 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1))
        return len(v), len(t)


def rot(ax, ay, az):
    ax, ay, az = map(math.radians, (ax, ay, az))
    X = V([[1, 0, 0], [0, math.cos(ax), -math.sin(ax)], [0, math.sin(ax), math.cos(ax)]])
    Y = V([[math.cos(ay), 0, math.sin(ay)], [0, 1, 0], [-math.sin(ay), 0, math.cos(ay)]])
    Z = V([[math.cos(az), -math.sin(az), 0], [math.sin(az), math.cos(az), 0], [0, 0, 1]])
    return Z @ Y @ X


def orienta(P, N, T):
    """cada triangulo mirando para el lado de sus normales"""
    out = []
    for i, j, k in T:
        a, b, c = V(P[i]), V(P[j]), V(P[k]); g = np.cross(b - a, c - a)
        if np.linalg.norm(g) < 1e-10: continue
        out.append((i, j, k) if g @ (V(N[i]) + V(N[j]) + V(N[k])) >= 0 else (i, k, j))
    return out


def dibuja(partes, atlas, archivo, vistas=((55, 12), (180, 8), (90, 4), (0, 4)), lado=620, centro=(0, 0, 0.8), alto=1.95):
    """partes: (malla, matriz 4x4 o None); un z-buffer simple, varias vistas en una fila"""
    from PIL import Image
    A = np.asarray(atlas.convert("RGB"), float) / 255; H, W = A.shape[:2]
    filas = []
    for az, el in vistas:
        a, e = math.radians(az), math.radians(el)
        ojo = V([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)]); der = unit(np.cross(-ojo, (0, 0, 1))); up = np.cross(der, -ojo)
        img = np.ones((lado, lado, 3)) * V([0.78, 0.82, 0.86]); zb = np.full((lado, lado), -1e9); k = lado / alto
        for m, M in partes:
            P, N = V(m.p), V(m.n)
            if M is not None: P = P @ M[:3, :3].T + M[:3, 3]; N = N @ M[:3, :3].T
            q = P - V(centro); X = lado / 2 + q @ der * k; Y = lado / 2 - q @ up * k; Z = q @ ojo
            luz = 0.42 + 0.58 * np.clip(N @ unit(V([0.45, 0.3, 0.85])), 0, 1) + 0.12 * np.clip(N @ ojo, 0, 1)
            uv = V(m.uv)
            for i, j, l in m.t:
                x, y = X[[i, j, l]], Y[[i, j, l]]
                d = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0])
                if d >= -1e-9: continue            # (de espaldas: en pantalla y va para abajo)
                x0, x1, y0, y1 = int(max(0, x.min())), int(min(lado - 1, x.max() + 1)), int(max(0, y.min())), int(min(lado - 1, y.max() + 1))
                if x0 > x1 or y0 > y1: continue
                gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
                w1 = ((gx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (gy - y[0])) / d; w2 = ((x[1] - x[0]) * (gy - y[0]) - (gx - x[0]) * (y[1] - y[0])) / d; w0 = 1 - w1 - w2
                ok = (w0 >= -1e-3) & (w1 >= -1e-3) & (w2 >= -1e-3)
                if not ok.any(): continue
                z = w0 * Z[i] + w1 * Z[j] + w2 * Z[l]; ok &= z > zb[y0:y1 + 1, x0:x1 + 1]
                yy, xx = gy[ok], gx[ok]; zb[yy, xx] = z[ok]
                u = (w0 * uv[i, 0] + w1 * uv[j, 0] + w2 * uv[l, 0])[ok]; v = (w0 * uv[i, 1] + w1 * uv[j, 1] + w2 * uv[l, 1])[ok]
                g = (w0 * luz[i] + w1 * luz[j] + w2 * luz[l])[ok]
                img[yy, xx] = A[np.clip((v * H).astype(int), 0, H - 1), np.clip((u * W).astype(int), 0, W - 1)] * np.clip(g, 0, 1.1)[:, None]
        filas.append(img)
    Image.fromarray((np.clip(np.hstack(filas), 0, 1) * 255).astype(np.uint8)).save(archivo)
