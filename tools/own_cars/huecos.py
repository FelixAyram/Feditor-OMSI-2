"""Partes que se ven transparentes: desde 14 direcciones, cuantos puntos de la silueta muestran primero la espalda de una cara (el juego no las dibuja).
python huecos.py <own_cars> [archivo ...]   -> % por nivel, y la peor vista. Los tachos, cerrados y abiertos"""
import glob, math, os, re, sys
import numpy as np
from forma import *
from ver_serv import mallas, mueve_
import ver as W

def cuadro(S, T, cara, n=150):
    """zbuf propio, sin descartar espaldas: por punto, el triangulo mas cercano"""
    zb = np.full((n, n), np.inf); idx = np.full((n, n), -1); A = S[T]
    for t, (a, b, c) in enumerate(A):
        x0, y0 = np.floor(np.minimum(np.minimum(a, b), c)[:2]).astype(int); x1, y1 = np.ceil(np.maximum(np.maximum(a, b), c)[:2]).astype(int); x0, y0 = max(x0, 0), max(y0, 0); x1, y1 = min(x1, n - 1), min(y1, n - 1)
        if x1 < x0 or y1 < y0: continue
        d = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(d) < 1e-9: continue
        yy, xx = np.mgrid[y0:y1 + 1, x0:x1 + 1]; u = ((xx - a[0]) * (c[1] - a[1]) - (yy - a[1]) * (c[0] - a[0])) / d; v = ((b[0] - a[0]) * (yy - a[1]) - (b[1] - a[1]) * (xx - a[0])) / d; m = (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6)
        if not m.any(): continue
        z = a[2] + u * (b[2] - a[2]) + v * (c[2] - a[2]); q = zb[y0:y1 + 1, x0:x1 + 1]; k = idx[y0:y1 + 1, x0:x1 + 1]; w = m & ((z < q - 1e-4) | cara[t] & (z < q + 1e-4) & (k >= 0) & ~cara[k]); q[w] = z[w]; k[w] = t
    return idx

def mira(P, T, C=None):
    """(% de espaldas, vista, centro de lo que falta)"""
    peor = (0, "", None); c = (P.min(0) + P.max(0)) / 2; r = np.linalg.norm(P.max(0) - P.min(0)) / 2; K = P[T]; g = np.cross(K[:, 1] - K[:, 0], K[:, 2] - K[:, 0])
    for az, el in [(a, e) for e in (8, 40) for a in range(20, 380, 60)] + [(0, 80), (180, 60)]:
        a, e = map(math.radians, (az, el)); d = -np.array([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)]); x = unit(np.cross(d, [0, 0, 1.])); y = np.cross(x, d); q = P - c; S = np.column_stack([(q @ x / r + 1) * 75, (1 - q @ y / r) * 75, q @ d]); i = cuadro(S, T, (g @ d) < 0); ok = i >= 0; esp = np.zeros_like(ok); esp[ok] = (g[i[ok]] @ d) > 1e-9; v = 100 * esp.sum() / ok.sum()
        if v > peor[0]: t = i[esp]; peor = (v, f"{az},{el}", K[t].mean((0, 1)).round(2))
    return peor

def tacho(D, a, d, tapa):
    s = open(f"{D}/{a}.sco", encoding="cp1252").read().replace("\r", ""); o = W.Leida()
    for b in s.split("[LOD]")[d + 1].split("[collision_mesh]")[0].split("[mesh]\n")[1:]: P, N, U, T, M = lee_o3d(f"{D}/model/{b.split(chr(10))[0]}"); q = mueve_(b, {"serv_tapa": tapa}); o.t.append((P @ q[:3, :3].T + q[:3, 3], N, U, T, M))
    return o.arma()

if __name__ == "__main__":
    D = sys.argv[1]; quiero = sys.argv[2:]; mal = 0
    for f in sorted(glob.glob(D + "/*.ovh")):
        a = os.path.basename(f)[:-4]
        if quiero and a not in quiero: continue
        for n in range(4): P, N, U, T, M = mallas(D, a, n, {}).arma(); r = mira(P, T.astype(int)); mal += r[0] > 1; print(f"{a:16s} nivel {n}  {r[0]:5.1f} %  {r[1]:7s} {r[2]}", flush=True)
    for a in ("cesto_vereda", "tacho_240", "contenedor_1100", "contenedor_3200"):
        if (quiero and a not in quiero) or not os.path.isfile(f"{D}/{a}.sco"): continue
        for n in range(3):
            for t in ((0, 1) if a != "cesto_vereda" else (0,)): P, N, U, T, M = tacho(D, a, n, t); r = mira(P, T.astype(int)); mal += r[0] > 1; print(f"{a:16s} nivel {n} {'abierto' if t else 'cerrado'}  {r[0]:5.1f} %  {r[1]:7s} {r[2]}", flush=True)
    print("con mas de 1 %:", mal)
