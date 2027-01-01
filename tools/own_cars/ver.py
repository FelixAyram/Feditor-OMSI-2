"""Dibuja los coches propios sin el editor, leyendo lo mismo que lee el juego: los .o3d y las animaciones de los .cfg.
    python ver.py <carpeta de own_cars> <carpeta de salida> [archivo ...] [--una]"""
import math, os, re, sys
import numpy as np, numba as nb
from PIL import Image
from forma import *
import relojes, texturas as X
nb.set_num_threads(1); SOL = unit(V([.5, .45, .85]))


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


def texs(pint, g=0):
    cie = np.asarray(X.cielo(), float) / 255; return [np.asarray(pint, float) / 255, np.asarray(X.piezas(), float) / 255, np.asarray(X.vidrio(), float) / 255, np.asarray(X.gente(g), float) / 255, np.asarray(X.luces(), float) / 255, np.asarray(X.interior(), float) / 255, np.asarray(relojes.dibuja(), float) / 255], cie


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


class Leida:
    """varias mallas .o3d puestas en su lugar"""
    def __init__(s): s.t = []
    def arma(s):
        o, k = [[] for _ in range(5)], 0
        for P, N, U, T, M in s.t: [a.append(b) for a, b in zip(o, (P, N, U, T + k, M))]; k += len(P)
        return tuple(np.concatenate(a) for a in o)


def armado(D, a, nivel, puertas=(0, 0, 0, 0), gente=(1, 0, 0, 0), sin=()):
    """el coche entero como se ve en ese nivel: puertas = apertura 0..1; gente = quien en cada asiento"""
    from comprueba import mueve
    cfg = os.path.join(D, "model", a + ".cfg"); L = [x.strip() for x in open(cfg, encoding="cp1252")]; v = {"coche_nivel": nivel, "coche_cuerpo": (2 if "--propio" in sys.argv else 0) if nivel == 0 else 3, "coche_kmh": 100, "coche_rpm": 3, "coche_puerta_3_sale": min(1, puertas[3] * 8), **{f"coche_puerta_{k}": q for k, q in enumerate(puertas)}, **{f"coche_ver_{k}": (q if k == 0 else min(q, 1)) if nivel == 0 else (11 if nivel == 1 and k < 2 and q else 0) for k, q in enumerate(gente)}}; o = Leida()
    for i, l in enumerate(L):
        if l != "[mesh]": continue
        j = i + L[i:].index("[visible]"); nom = L[i + 1]
        if v.get(L[j + 1], 0) != int(L[j + 2]) or any(re.search(x, nom) for x in sin): continue
        P, N, U, T, M = lee_o3d(os.path.join(D, "model", nom)); m = mueve(cfg, nom, v); o.t.append((P @ m[:3, :3].T + m[:3, 3], N @ m[:3, :3].T, U, T, M))
    return o


def mide(D, t):
    """las medidas de t, del catalogo (o de la prueba)"""
    f = os.path.join(D, f"_{t.archivo}.txt"); L = open(f if os.path.isfile(f) else os.path.join(D, "catalogo.txt"), encoding="utf-8").read().splitlines(); i = next(i for i, l in enumerate(L) if l.startswith(f"coche {t.archivo}.")); t.ancho, t.largo, t.alto = map(float, L[i].split()[3:6]); t.asiento0 = [float(q) for q in L[i + 3].split()[1:4]]


def vistas(D, t, W=640, H=400):
    """[(nombre, imagen)]"""
    import pinturas; mide(D, t); tx = texs(pinturas.pintura_de(t)); q = t.largo * 1.42; c = (0, 0, t.alto * .45); A = lambda *k, **w: armado(D, t.archivo, *k, **w); f = lambda m, *v, **k: foto(m, tx, *v, W=W, H=H, **{"centro": c, **k}); g = (1, 2, 1, 1); a = A(0, gente=g); b = A(0, (1, .18, .8, .5) if t.puertas == 4 else (1, .18, 0, .7), (1, 0, 0, 1)); c0 = t.asiento0
    return [("tres_cuartos", f(a, 38, 11, q)), ("costado", f(a, 90, 5, q * 1.03)), ("atras", f(a, 215, 13, q)), ("puertas", f(b, -48, 18, q)), ("interior", f(A(0, gente=(1, 0, 0, 0), sin=("_p1", "_v1", "_p3", "_v3")), 68, 16, 2.7, fov=38, centro=(0, c0[1] + .1, c0[2] + .28))), ("frente", f(a, 4, 7, q * .72))] + [(f"nivel_{n}", f(A(n, gente=g), 38, 11, q)) for n in (1, 2, 3)]


def hoja(v, cols=3):
    W, H = v[0][1].size; o = Image.new("RGB", (cols * W, math.ceil(len(v) / cols) * H)); [o.paste(im, (i % cols * W, i // cols * H)) for i, (_, im) in enumerate(v)]; return o


if __name__ == "__main__":
    from autos import TIPOS
    D, S = sys.argv[1:3]; cu = [a for a in sys.argv[3:] if a[0] != "-"]
    for t in TIPOS:
        if cu and t.archivo not in cu: continue
        hoja(vistas(D, t)).save(os.path.join(S, t.archivo + ".jpg"), quality=88)
