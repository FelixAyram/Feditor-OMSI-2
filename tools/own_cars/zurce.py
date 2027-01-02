"""Zurce el nivel 2 (de 72 a 244 m), comparado con el nivel 1 desde 20 lados:  python zurce.py <own_cars> [modelo...]
Donde el 1 tiene chapa y el 2 un agujero, le pone las caras del 1, las que mas tapan primero, hasta el tope; y las caras claras que
quedaron cruzadas sobre una ventanilla pasan a ser vidrio oscuro. Se puede repetir. Al final rehace la cuenta del catalogo."""
import glob, math, os, re, sys
import numpy as np, numba as nb
from types import SimpleNamespace as NS
from PIL import Image
from forma import *
from ver_serv import mueve_

TOPE, HONDO, N = 1000, .22, 260
VISTAS = [(a, e) for e in (8, 35) for a in range(20, 380, 45)] + [(0, 75), (180, 60), (90, 60), (270, 60)]


@nb.njit(cache=True)
def traza(S, frente, z, k):
    """lo primero que se ve de frente en cada punto: su fondo y su triangulo"""
    n = len(z)
    for t in range(len(S)):
        if not frente[t]: continue
        a, b, c = S[t]; d = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if abs(d) < 1e-12: continue
        for y in range(max(0, int(min(a[1], b[1], c[1]))), min(n - 1, int(max(a[1], b[1], c[1])) + 1) + 1):
            for x in range(max(0, int(min(a[0], b[0], c[0]))), min(n - 1, int(max(a[0], b[0], c[0])) + 1) + 1):
                px, py = x + .5, y + .5; v = ((px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])) / d; w = ((b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1])) / d
                if v < -1e-6 or w < -1e-6 or v + w > 1 + 1e-6: continue
                f = a[2] + v * (b[2] - a[2]) + w * (c[2] - a[2])
                if f < z[y, x]: z[y, x] = f; k[y, x] = t


def ve(C, d, c, r):
    x = unit(np.cross(d, [0, 0, 1.])); y = np.cross(x, d); q = C - c; S = np.stack([(q @ x / r + 1) * N / 2, (1 - q @ y / r) * N / 2, q @ d], -1)
    z = np.full((N, N), np.inf); k = np.full((N, N), -1); traza(S, (np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]) @ d) < 0, z, k); return z, k


def nivel1(D, a):
    """lo que se dibuja en el nivel 1, sin gente: caras, normales, uv y material"""
    o = [[], [], [], []]
    for b in open(f"{D}/model/{a}.cfg", encoding="cp1252").read().replace("\r", "").split("[mesh]\n")[1:]:
        n = b.split("\n")[0]; m = re.search(r"\[visible\]\n(\S+)\n(\d+)", b)
        if not m or (m[1], m[2]) != ("coche_nivel", "1"): continue
        P, Q, U, T, M = lee_o3d(f"{D}/model/{n}"); q = mueve_(b, {})
        for l, x in zip(o, ((P @ q[:3, :3].T + q[:3, 3])[T], (Q @ q[:3, :3].T)[T], U[T], M)): l.append(x)
    return [np.concatenate(x) for x in o]


def claro(D, U, M, cache={}):
    """de cada cara, cuan clara es su textura en el medio (0..255); la pintura cuenta como clara"""
    o = np.full(len(U), 255.)
    for m in set(M.tolist()) - {PINTURA}:
        im = cache.setdefault(m, np.asarray(Image.open(f"{D}/texture/{TEXTURA[m]}").convert("RGB"), float)); h, w = im.shape[:2]; c = U[M == m].mean(1) % 1; o[M == m] = im[(c[:, 1] * h).astype(int).clip(0, h - 1), (c[:, 0] * w).astype(int).clip(0, w - 1)].mean(1)
    return o


def zurce(D, a, tope):
    C1, N1, U1, M1 = nivel1(D, a); P, Q, U, T, M = lee_o3d(f"{D}/model/{a}_l.o3d"); C, NN, UU = P[T], Q[T], U[T].copy(); pts = C1.reshape(-1, 3); c = (pts.min(0) + pts.max(0)) / 2; r = np.linalg.norm(np.ptp(pts, 0)) / 2
    dirs = [-V([math.sin(math.radians(z)) * math.cos(math.radians(e)), math.cos(math.radians(z)) * math.cos(math.radians(e)), math.sin(math.radians(e))]) for z, e in VISTAS]; antes = mal = puestas = 0; L = claro(D, UU, M); visto, sobre, fondo = np.zeros(len(C)), np.zeros(len(C)), np.zeros(len(C)); uno = [ve(C1, d, c, r) for d in dirs]
    # 1. sobre una ventanilla
    for d, (z1, k1) in zip(dirs, uno):
        z, k = ve(C, d, c, r); ok = (k >= 0) & (k1 >= 0); v = ok & (M1[k1] == VIDRIO) & (np.abs(z - z1) < .12); np.add.at(visto, k[ok], 1); np.add.at(sobre, k[v], 1)
    nom = (M == PIEZAS) & (L < 70) & (sobre > .7 * visto) & (sobre > 40)
    if nom.any():
        uv = UU[np.flatnonzero(nom)[np.argmax(sobre[nom])]].mean(0); m = (M != VIDRIO) & (L > 90) & (sobre > .6 * visto) & (sobre > 15); M = M.copy(); M[m] = PIEZAS; UU[m] = uv; mal = int(m.sum())
    # 2. los agujeros
    def agujeros(C):
        s = np.zeros(len(C1)); peor = 0
        for d, (z1, k1) in zip(dirs, uno):
            z, k = ve(C, d, c, r); h = (k1 >= 0) & (M1[k1] != VIDRIO) & (z > z1 + HONDO); np.add.at(s, k1[h], 1); peor = max(peor, 100 * h.sum() / max(1, (k1 >= 0).sum()))
        return s, peor
    s, antes = agujeros(C); peor = antes
    for _ in range(6):
        m = np.flatnonzero(s > 6); m = m[np.argsort(-s[m])][:min(40, max(0, tope - len(C)))]
        if not len(m): break
        C, NN, UU, M = np.concatenate([C, C1[m]]), np.concatenate([NN, N1[m]]), np.concatenate([UU, U1[m]]), np.concatenate([M, M1[m]]); puestas += len(m); s, peor = agujeros(C)
    if mal or puestas:
        X3 = np.round(np.column_stack([C.reshape(-1, 3), NN.reshape(-1, 3), UU.reshape(-1, 2)]), 6); X3, inv = np.unique(X3, axis=0, return_inverse=True); o3d(f"{D}/model/{a}_l.o3d", NS(arma=lambda: (X3[:, :3], X3[:, 3:6], X3[:, 6:], inv.reshape(-1, 3), M)))
    print(f"ZURCE {a:14s} agujeros {antes:4.1f} -> {peor:4.1f} %  caras {len(T)} -> {len(C)}  ventanillas {mal}", flush=True); return len(C)


if __name__ == "__main__":
    D = sys.argv[1]; cu = {}
    for f in ("catalogo.txt", "catalogo_servicio.txt"):
        p = f"{D}/{f}"; t = open(p, encoding="utf-8", newline="").read()
        for a in re.findall(r"^coche (\S+)\.ovh", t, re.M):
            if len(sys.argv) > 2 and a not in sys.argv[2:]: continue
            n = zurce(D, a, TOPE if f == "catalogo.txt" else 1960); t = re.sub(rf"(?m)^(coche {a}\.ovh .* )\d+( \d+\r?)$", lambda m: f"{m[1]}{n}{m[2]}", t)
        open(p, "w", encoding="utf-8", newline="").write(t)
