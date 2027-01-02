"""El cartel de techo de taxi_a, con luz:  python cartel_taxi.py <own_cars>
Dibuja TAXI en el hueco libre de coche_luces (se prende con los faros del auto) y cambia el cartel de piezas por una caja con esa
textura, en los cuatro modelos que lo llevan. Se puede repetir. Despues: genera.py --cierra y comprueba.py."""
import os, sys
import numpy as np
from types import SimpleNamespace as NS
from PIL import Image
from forma import *
import texturas as X

D = sys.argv[1]; R = X.TAXI
for n, k in (("coche_luces", False), ("coche_luces_n", True)):
    p = f"{D}/texture/{n}.dds"; X.dds(p, X.cartel(Image.open(p).convert("RGB"), k))

x, y0, y1, z0, z1 = .205, -.415, -.305, 1.405, 1.54; ym = (y0 + y1) / 2; u = lambda a, b: (a / 1024, b / 1024)
A = [(-x, y1, z0), (x, y1, z0), (x - .02, ym + .018, z1), (-x + .02, ym + .018, z1)]; B = [(a, 2 * ym - b, c) for a, b, c in A]; liso = [u(R[0] - 4, R[1] - 4)] * 4
frente = [u(R[2], R[3]), u(R[0], R[3]), u(R[0], R[1]), u(R[2], R[1])]; atras = [u(R[0], R[3]), u(R[2], R[3]), u(R[2], R[1]), u(R[0], R[1])]
CARAS = [(A, frente), (B, atras), ([A[3], A[2], B[2], B[3]], liso), ([A[1], B[1], B[2], A[2]], liso), ([A[0], B[0], B[3], A[3]], liso)]
for f in ("cuerpo", "propio", "m", "l"):
    p = f"{D}/model/taxi_a_{f}.o3d"; P, N, U, T, M = lee_o3d(p); C = P[T]
    fuera = ((M == PIEZAS) | (M == LUCES)) & (C[:, :, 2].min(1) > 1.4) & (C[:, :, 1].max(1) < -.3) & (C[:, :, 1].min(1) > -.43) & (np.abs(C[:, :, 0]).max(1) < .24); assert fuera.any(), f
    T, M = T[~fuera], M[~fuera]; c = np.array([0, ym, 1.46]); mira = np.median([np.sign(np.cross(a[1] - a[0], a[2] - a[0]) @ N[t].mean(0)) for a, t in zip(P[T], T)])
    for q, uv in CARAS:
        q = np.array(q, float); n = unit(np.cross(q[1] - q[0], q[2] - q[0])); n = n if n @ (q.mean(0) - c) > 0 else -n; k = len(P); P, N, U = np.vstack([P, q]), np.vstack([N, [n] * 4]), np.vstack([U, uv])
        for t in ((0, 1, 2), (0, 2, 3)):
            t = t if np.sign(np.cross(q[t[1]] - q[t[0]], q[t[2]] - q[t[0]]) @ n) == mira else (t[0], t[2], t[1]); T = np.vstack([T, [k + i for i in t]]); M = np.append(M, LUCES)
    if f == "l" and len(T) > 1000: # (su tope: se van las caras mas chicas)
        q = P[T]; s = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1); s[M == LUCES] = 9; k = np.sort(np.argsort(s)[len(T) - 1000:]); T, M = T[k], M[k]
    V, inv = np.unique(np.round(np.column_stack([P, N, U])[T].reshape(-1, 8), 6), axis=0, return_inverse=True)
    o3d(p, NS(arma=lambda: (V[:, :3], V[:, 3:6], V[:, 6:], inv.reshape(-1, 3), M))); print(f, int(fuera.sum()), "caras fuera,", len(T), "ahora")
