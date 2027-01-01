"""Fotos de own_transit sin el editor, leyendo los .o3d y las animaciones de los .cfg.
python ver.py <salida.jpg> <vista ...>   vista: coche,nivel,az,el,dist,x,y,z[,fov][,var=valor ...][,sin=texto]; varios coches: a@y+b@y"""
import math, os, re, sys
import numpy as np, numba as nb
from PIL import Image
from malla import *
import dibuja as D
nb.set_num_threads(1); SOL = unit(V([.5, .45, .85])); SAL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "own_transit")


@nb.njit(cache=True, fastmath=True)
def zbuf(P, T, zb, idx, bar, lim):
    H, W = zb.shape
    for t in range(len(T)):
        a, b, c = P[T[t, 0]], P[T[t, 1]], P[T[t, 2]]
        if a[2] <= .05 or b[2] <= .05 or c[2] <= .05: continue
        d = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if d >= -1e-12: continue
        for y in range(max(0, int(min(a[1], b[1], c[1]))), min(H - 1, int(max(a[1], b[1], c[1])) + 1) + 1):
            for x in range(max(0, int(min(a[0], b[0], c[0]))), min(W - 1, int(max(a[0], b[0], c[0])) + 1) + 1):
                px, py = x + .5, y + .5; w1 = ((px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])) / d; w2 = ((b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1])) / d; w0 = 1 - w1 - w2
                if w0 < -1e-6 or w1 < -1e-6 or w2 < -1e-6: continue
                iz = w0 / a[2] + w1 / b[2] + w2 / c[2]
                if iz > zb[y, x] and iz > lim[y, x]: zb[y, x] = iz; idx[y, x] = t; bar[y, x, 0] = w0 / a[2] / iz; bar[y, x, 1] = w1 / b[2] / iz; bar[y, x, 2] = w2 / c[2] / iz


def rot(e, g): c, s = math.cos(math.radians(g)), math.sin(math.radians(g)); return np.array({"x": [[1, 0, 0], [0, c, -s], [0, s, c]], "y": [[c, 0, s], [0, 1, 0], [-s, 0, c]], "z": [[c, -s, 0], [s, c, 0], [0, 0, 1]]}[e])
def H(R=np.eye(3), t=(0, 0, 0)): m = np.eye(4); m[:3, :3] = R; m[:3, 3] = t; return m
def mueve(b, v):
    """como openOMSI (omsi-sim anim.rs)"""
    m, o = np.eye(4), np.eye(4); L = [x.strip() for x in b.split("\n")]; i = -1
    while i + 1 < len(L):
        i += 1; k = L[i]
        if k == "[newanim]": o = np.eye(4)
        elif k == "origin_trans": o = o @ H(t=[float(x) for x in L[i + 1:i + 4]])
        elif k.startswith("origin_rot_"): o = o @ H(rot(k[-1], -float(L[i + 1])))
        elif k in ("anim_rot", "anim_trans"): w = v.get(L[i + 1], 0) * float(L[i + 2]); m = o @ (H(rot("x", -w)) if k == "anim_rot" else H(t=(w, 0, 0))) @ np.linalg.inv(o) @ m
    return m


class Leida:
    def __init__(s): s.t = []
    def arma(s):
        o, k = [[] for _ in range(5)], 0
        for q in s.t: [a.append(b) for a, b in zip(o, (q[0], q[1], q[2], q[3] + k, q[4]))]; k += len(q[0])
        return tuple(np.concatenate(a) for a in o)
def armado(a, nivel, v, sin="", o=None, y=0, giro=0, x=0):
    o = o or Leida(); s = open(f"{SAL}/model/{a}.cfg", encoding="cp1252").read().replace("\r", "").split("[LOD]")[nivel + 1]; Q = H(rot("z", giro), (x, y, 0))
    for b in s.split("[mesh]\n")[1:]:
        n = b.split("\n")[0]
        if sin and re.search(sin, n): continue
        P, N, U, T, M = lee_o3d(f"{SAL}/model/{n}"); m = Q @ mueve(b, v); o.t.append((P @ m[:3, :3].T + m[:3, 3], N @ m[:3, :3].T, U, T, M))
    return o
def texs(p): g = lambda im: np.asarray(im, float) / 255; return [g(p), g(D.piezas()), g(D.vidrio()), g(D.luces()), np.ones((4, 4, 3)) * .97], g(Image.fromarray(np.broadcast_to(np.where(np.linspace(0, 1, 128)[:, None, None] < .5, np.array([214, 226, 238]), np.array([110, 112, 110])), (128, 128, 3)).astype("uint8")))


def foto(malla, tx, az, el, dist, fov=30, W=640, H=400, centro=(0, 0, .62), ss=2):
    P, N, U, T, M = malla.arma(); T = T.astype(np.int64); tt, cie = tx; a, e = math.radians(az), math.radians(el); c = V(centro); ojo = c + dist * V([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)]); f = unit(c - ojo); r = unit(np.cross(f, [0, 0, 1.])); u = np.cross(r, f); w, h = W * ss, H * ss; k = h / 2 / math.tan(math.radians(fov) / 2)
    q = P - ojo; z = q @ f; S = np.column_stack([w / 2 + q @ r * k / np.maximum(z, 1e-3), h / 2 - q @ u * k / np.maximum(z, 1e-3), z]); yy, xx = np.mgrid[0:h, 0:w] + .5; ray = f + ((xx - w / 2) / k)[..., None] * r - ((yy - h / 2) / k)[..., None] * u; img = np.empty((h, w, 3)); img[:] = V([.74, .79, .84]); t = np.where(ray[..., 2] < -1e-4, -ojo[2] / np.minimum(ray[..., 2], -1e-4), 1e9); su = t < 200; g = ojo + ray * np.minimum(t, 200)[..., None]; L = (np.abs(P[:, 1]).max(), np.abs(P[:, 0]).max() * .92); som = np.clip(1.25 - np.maximum(np.abs(g[..., 0]) / L[1], np.abs(g[..., 1]) / L[0]), 0, .3) / .3; img[su] = (V([.46, .46, .47]) * (1 - .62 * som[..., None]))[su]
    lim = np.zeros((h, w))
    for vidrio in (False, True):
        TT = T[(M == VIDRIO) == vidrio]; MM = M[(M == VIDRIO) == vidrio]; zb = np.zeros((h, w)); idx = np.full((h, w), -1, np.int64); bar = np.zeros((h, w, 3)); zbuf(S, TT, zb, idx, bar, lim); ok = idx >= 0
        if not ok.any(): continue
        tr = TT[idx[ok]]; b = bar[ok][..., None]; p, n, uv = (P[tr] * b).sum(1), unit((N[tr] * b).sum(1)), (U[tr] * b).sum(1); m = MM[idx[ok]]; col = np.zeros((len(p), 3))
        for i in range(len(tt)):
            s = m == i
            if s.any(): h0, w0 = tt[i].shape[:2]; col[s] = tt[i][np.clip((uv[s, 1] * h0).astype(int), 0, h0 - 1), np.clip((uv[s, 0] * w0).astype(int), 0, w0 - 1)]
        vi = unit(p - ojo); re = vi - 2 * (vi * n).sum(1, keepdims=True) * n; rv = np.stack([re @ r, re @ u, -(re @ f)], -1); mm = 2 * np.sqrt(rv[:, 0] ** 2 + rv[:, 1] ** 2 + (rv[:, 2] + 1) ** 2) + 1e-6; en = cie[np.clip((( -rv[:, 1] / mm + .5) * 128).astype(int), 0, 127), np.clip(((rv[:, 0] / mm + .5) * 128).astype(int), 0, 127)]; nv = np.abs((n * vi).sum(1)); fr = np.minimum(.05 + .95 * (1 - nv) ** 5, .5) * np.where(m == PINTURA, 1, np.where(m == VIDRIO, 1, 0)); lz = col * (.50 + .16 * n[:, 2] + .66 * np.clip(n @ SOL, 0, 1))[:, None]; lz += (np.clip((unit(SOL - vi) * n).sum(1), 0, 1) ** 90 * np.where(m == PINTURA, .5, np.where(m == VIDRIO, .6, .04)))[:, None]; lz = lz * (1 - fr[:, None]) + en * fr[:, None]
        if vidrio: al = np.clip(.30 + fr, 0, 1)[:, None]; img[ok] = img[ok] * (1 - al) + lz * al
        else: img[ok] = lz; lim = zb * (1 + 0)
    return Image.fromarray((np.clip(img, 0, 1).reshape(H, ss, W, ss, 3).mean((1, 3)) * 255).astype(np.uint8))


if __name__ == "__main__":
    o = []; W, HH = 640, 400
    for q in sys.argv[2:]:
        q = q.split(","); num = [x for x in q[1:] if re.fullmatch(r"-?[\d.]+", x)]; r = dict(x.split("=") for x in q[1:] if "=" in x); sin = r.pop("sin", ""); esq = r.pop("esq", None); v = {k: float(x) for k, x in r.items()}; n, az, el, dist, x, y, z = map(float, num[:7]); L = None; riel = "sub" in q[0] or "tren" in q[0]
        for c in q[0].split("+"): c, *p = c.split("@"); p = [float(k) for k in p] + [0, 0, 0]; L = armado(c, int(n), v, sin, L, p[0], p[1], p[2])
        o.append(foto(L, texs(D.pintura(esq or ("blanco_azul" if riel else "amarillo_gris"), 0, (1.62, 1.80) if riel else (1.0, 1.14), 1.02 if riel else .42)), az, el, dist, fov=float(num[7]) if len(num) > 7 else 30, W=W, H=HH, centro=(x, y, z)))
    c = 3 if len(o) > 4 else 2; k = Image.new("RGB", (c * W, math.ceil(len(o) / c) * HH)); [k.paste(im, (i % c * W, i // c * HH)) for i, im in enumerate(o)]; k.save(sys.argv[1], quality=88)
