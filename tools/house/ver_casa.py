"""Dibuja una casa de house_gen_test: la planta sin techo, el frente y cada cuarto. python ver_casa.py casa.txt <muebles> <texturas> hoja.png"""
import math, os, sys
import numpy as np
from numba import njit
from PIL import Image
AQUI = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.environ.get("FEDITOR_COCHES") or os.path.join(AQUI, "..", "own_cars"))
casa, mue, tex, hoja = sys.argv[1:5]; C = {}


def textura(n):
    if n not in C:
        for p in (os.path.join(tex, n), os.path.join(mue, "texture", n)):
            if os.path.exists(p): C[n] = np.asarray(Image.open(p).convert("RGB")); break
        else: print("FALTA", n); C[n] = np.full((4, 4, 3), 255, np.uint8)
    return C[n]


def o3d(ruta):
    b = open(ruta, "rb").read(); n = int.from_bytes(b[9:13], "little"); v = np.frombuffer(b, "<f4", n * 8, 13).reshape(-1, 8).astype(float); i = 13 + n * 32 + 1; m = int.from_bytes(b[i:i + 4], "little"); t = np.frombuffer(b, "<u2", m * 4, i + 4).reshape(-1, 4).astype(int); i += 4 + m * 8 + 1; k = int.from_bytes(b[i:i + 2], "little"); i += 2; x = []
    for _ in range(k): l = b[i + 44]; x.append(b[i + 45:i + 45 + l].decode()); i += 45 + l
    return v[:, [0, 2, 1]], v[:, [3, 5, 4]], v[:, 6:], t[:, [0, 2, 1]], t[:, 3], x


def lee():
    L = open(casa).read().split("\n"); i = 0; P = []; items = []; rooms = {}

    def malla(i):
        c = L[i].split(); nv, ni = int(c[5]), int(c[6]); v = np.array([l.split() for l in L[i + 1:i + 1 + nv]], float); return dict(s=int(c[1]), r=int(c[2]), t=c[3], k=[(int(c[4]) >> s & 255) / 255 for s in (16, 8, 0)], v=v, i=np.array(L[i + 1 + nv].split(), int).reshape(-1, 3)), i + 2 + nv
    while i < len(L):
        if L[i][:2] == "M ":
            m, i = malla(i)
            if len(m["i"]): P.append(m)
            continue
        if L[i][:2] == "D ":
            x, y, z, a, g = map(float, L[i].split()[1:]); m, i = malla(i + 1); a = math.radians(a + (g - a) * .9); R = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]); m["v"] = np.column_stack([m["v"][:, :3] @ R.T + [x, y, z], m["v"][:, 3:6] @ R.T, m["v"][:, 6:]]); m["s"] = 90; P.append(m); continue
        if L[i][:2] == "I ":
            c = L[i].split()
            if c[2] != "-":
                x, y, z, a, k = map(float, c[3:8]); a = math.radians(a); R = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]); v, n, u, t, m, xs = o3d(os.path.join(mue, "model", c[2] + ".o3d"))
                for j, nx in enumerate(xs): P.append(dict(s=91, r=int(c[8]), t=nx, k=[1, 1, 1], v=np.column_stack([v @ R.T * k + [x, y, z], n @ R.T, u]), i=t[m == j], n=c[1]))
        i += 1
    return P


@njit(cache=False)
def pinta(S, U, B, K, t, I, Z, al):
    h, w = Z.shape; th, tw = t.shape[:2]
    for q in range(len(S)):
        s = S[q]; D = (s[1, 0] - s[0, 0]) * (s[2, 1] - s[0, 1]) - (s[2, 0] - s[0, 0]) * (s[1, 1] - s[0, 1])
        if D >= -1e-9 and al >= 1: continue                                                # (la cara de atras no se ve: asi se nota la que esta al reves)
        if abs(D) < 1e-9: continue
        for j in range(max(0, int(s[:, 1].min())), min(h, int(s[:, 1].max()) + 2)):
            for i in range(max(0, int(s[:, 0].min())), min(w, int(s[:, 0].max()) + 2)):
                b = ((i - s[0, 0]) * (s[2, 1] - s[0, 1]) - (s[2, 0] - s[0, 0]) * (j - s[0, 1])) / D; g = ((s[1, 0] - s[0, 0]) * (j - s[0, 1]) - (i - s[0, 0]) * (s[1, 1] - s[0, 1])) / D; a = 1 - b - g
                if a < 0 or b < 0 or g < 0: continue
                z = a * s[0, 2] + b * s[1, 2] + g * s[2, 2]
                if z <= Z[j, i]: continue
                u = (a * U[q, 0] * s[0, 2] + b * U[q, 1] * s[1, 2] + g * U[q, 2] * s[2, 2]) / z; l = a * B[q, 0] + b * B[q, 1] + g * B[q, 2]
                if al >= 1: Z[j, i] = z
                for m in range(3): I[j, i, m] = I[j, i, m] * (1 - al) + al * t[int(math.floor(u[1] * th)) % th, int(math.floor(u[0] * tw)) % tw, m] * K[m] * l


def foto(P, ojo, mira, f, W, H):
    ojo, mira = np.array(ojo, float), np.array(mira, float); d = mira - ojo; d /= np.linalg.norm(d); x = np.cross(d, [0, 0, 1] if abs(d[2]) < .999 else [0, 1, 0]); x /= np.linalg.norm(x); y = np.cross(x, d); I = np.full((H, W, 3), (150., 185., 215.)); Z = np.zeros((H, W)); k = W / 2 / math.tan(math.radians(f) / 2); luz = np.array([-.35, .5, .8])
    for m in sorted(P, key=lambda m: m["s"] == 6 and "vidrio" in m["t"]):
        V = m["v"]; c = V[:, :3] - ojo; c = np.column_stack([c @ x, c @ y, c @ d]); T = m["i"]; q, u = c[T], V[:, 6:8][T]; n = V[:, 3:6][T]; l = .62 + .38 * np.clip(n @ luz, -.6, 1); cerca = .05; den = q[..., 2] > cerca; ok = den.all(1); Q, UU, LL = [q[ok]], [u[ok]], [l[ok]]
        for a, ua, la, e in zip(q[den.any(1) & ~ok], u[den.any(1) & ~ok], l[den.any(1) & ~ok], den[den.any(1) & ~ok]):     # lo que cruza el plano de la camara
            o = []
            for i in range(3):
                j = (i + 1) % 3
                if e[i]: o.append((a[i], ua[i], la[i]))
                if e[i] != e[j]: t = (cerca - a[i, 2]) / (a[j, 2] - a[i, 2]); o.append((a[i] + t * (a[j] - a[i]), ua[i] + t * (ua[j] - ua[i]), la[i] + t * (la[j] - la[i])))
            for i in range(1, len(o) - 1): r = (o[0], o[i], o[i + 1]); Q.append(np.array([[v[0] for v in r]])); UU.append(np.array([[v[1] for v in r]])); LL.append(np.array([[v[2] for v in r]]))
        q, u, l = np.concatenate(Q), np.concatenate(UU), np.concatenate(LL)
        if len(q): S = np.stack([W / 2 + q[..., 0] / q[..., 2] * k, H / 2 - q[..., 1] / q[..., 2] * k, 1 / q[..., 2]], -1); pinta(S, u, l, np.array(m["k"], float), textura(m["t"]), I, Z, .25 if "vidrio" in m["t"] else 1.)
    return Image.fromarray(np.clip(I, 0, 255).astype(np.uint8))


if __name__ == "__main__":
    P = lee(); A = np.concatenate([m["v"][:, :3] for m in P if m["r"] >= 0 and m["s"] == 0]); lo, hi = A.min(0), A.max(0); w, h = hi[0] - lo[0], hi[1] - lo[1]; W, H = 620, 420; F = []
    F.append(foto([m for m in P if m["s"] not in (2, 4) and not (m["r"] < 0 and m["s"] == 3) and m.get("n") != "lampara" and "ventana" not in m["t"]], (0, h * .35, max(w * .75, h) * 1.5 + 2.6), (0, 0, 0), 55, W, H)); F.append(foto(P, (w * .9, h * 1.5, 4.5), (0, 0, 2), 50, W, H)); F.append(foto(P, (-w * 1.1, -h * 1.3, 6), (0, 0, 2), 50, W, H))
    for r in sorted({m["r"] for m in P if m["r"] >= 0}):
        q = next(m for m in P if m["r"] == r and m["s"] == 0)["v"]; a, b = q[:, :2].min(0), q[:, :2].max(0); e = .35
        F.append(foto(P, (a[0] + e, a[1] + e, 2.45), (b[0], b[1], .7), 84, W, H)); F.append(foto(P, (b[0] - e, b[1] - e, 2.45), (a[0], a[1], .7), 84, W, H))
    n = 3; S = Image.new("RGB", (n * W, math.ceil(len(F) / n) * H)); [S.paste(f, (i % n * W, i // n * H)) for i, f in enumerate(F)]; S.save(hoja)
