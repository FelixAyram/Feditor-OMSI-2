"""El forro de las cabinas: python forra.py <own_cars> <modelo...>   Lo que el conductor o su acompanante ven por el reves de la chapa
(el marco del parabrisas, un parante) se forra por dentro, oscuro, 1 mm hacia ellos. Se puede repetir: lo ya forrado no se toca."""
import os, re, sys
import numpy as np
from types import SimpleNamespace as NS
from PIL import Image
from forma import *
from ver_serv import mueve_
import rects as X

SHVAN = ("furgo_a", "furgo_d", "ambulancia_a")
CERCA, ADENTRO = .006, .001


def piezas(D, a):
    """lo que ve el que maneja (nivel 0 y su propio cuerpo, sin gente) donde estan con todo cerrado: (archivo, matriz, P, N, U, T, M)"""
    o = []
    for b in open(f"{D}/model/{a}.cfg", encoding="cp1252").read().replace("\r", "").split("[mesh]\n")[1:]:
        n = b.split("\n")[0]; m = re.search(r"\[visible\]\n(\S+)\n(\d+)", b)
        if (m and (m[1], m[2]) not in (("coche_nivel", "0"), ("coche_cuerpo", "2"))) or re.search(r"_m?g\d", n): continue
        o.append((n, mueve_(b, {}), *lee_o3d(f"{D}/model/{n}")))
    return o


def ojos(D, a):
    L = [x.strip() for x in open(f"{D}/{a}.ovh", encoding="cp1252")]; o = []
    for k in ("[add_camera_driver]", "[add_camera_pax]"):
        if k in L: c = V([float(x) for x in L[L.index(k) + 1:L.index(k) + 4]]); o += [c, c + [0, .10, -.10]]
    return o


def reves(C, M, e, paso=.5):
    """cuantas veces se ve cada triangulo de espaldas desde e, sin una cara de frente pegada: rumbo por rumbo, lo primero que hay de frente y de espaldas"""
    az, el = np.radians(np.arange(-150, 150, paso)), np.radians(np.arange(-60, 62, paso)); X_, Y = np.meshgrid(az, el); R = np.stack([np.sin(X_) * np.cos(Y), np.cos(X_) * np.cos(Y), np.sin(Y)], -1); F, B = np.full(X_.shape, np.inf), np.full(X_.shape, np.inf); I = np.full(X_.shape, -1)
    e1, e2, t, d = C[:, 1] - C[:, 0], C[:, 2] - C[:, 0], e - C[:, 0], C - e; q = np.cross(t, e1); qe = (q * e2).sum(1); A = np.arctan2(d[:, :, 0], d[:, :, 1]); E = np.arctan2(d[:, :, 2], np.hypot(d[:, :, 0], d[:, :, 1])); atras = (np.ptp(A, 1) > 3.2) & (np.abs(A).min(1) > 2.6); g = ((np.ptp(A, 1) > 2) | (np.ptp(E, 1) > .8)) & ~atras; ma = .01 + np.ptp(E, 1) * np.ptp(A, 1)
    ja, jb = np.searchsorted(az, np.where(g, -9, A.min(1) - .01)), np.searchsorted(az, np.where(g, 9, A.max(1) + .01)); ia, ib = np.searchsorted(el, np.where(g, -9, E.min(1) - ma)), np.searchsorted(el, np.where(g, 9, E.max(1) + ma))
    for n in np.flatnonzero((ja < jb) & (ia < ib) & ~atras & (M != VIDRIO) & (np.linalg.norm(d, axis=2).min(1) < 6)):
        c = np.s_[ia[n]:ib[n], ja[n]:jb[n]]; r = R[c]; p = np.cross(r, e2[n]); det = p @ e1[n]; ok = np.abs(det) > 1e-9; inv = 1 / np.where(ok, det, 1); u = (p @ t[n]) * inv; w = (r @ q[n]) * inv; k = qe[n] * inv; h = ok & (u >= 0) & (w >= 0) & (u + w <= 1) & (k > .03) & (k < 6)
        f = h & (det > 0) & (k < F[c]); F[c][f] = k[f]; f = h & (det < 0) & (k < B[c]); B[c][f] = k[f]; I[c][f] = n
    return np.bincount(I[(B < F - CERCA) & np.isfinite(B)], minlength=len(C))


def oscuro(D, U, T, M):
    """para el reves de la pintura: un punto oscuro de las texturas que la malla ya tiene"""
    if (M == SERV).any(): x, y, w, h = X.R["tapizado"]; return SERV, V([x + w / 2, y + h / 2]) / 1024
    im = np.asarray(Image.open(f"{D}/texture/{TEXTURA[PIEZAS]}").convert("RGBA"), float); c = U[T[M == PIEZAS]].mean(1)
    if not len(c): return None
    h, w = im.shape[:2]; x = im[(c[:, 1] * h).astype(int).clip(0, h - 1), (c[:, 0] * w).astype(int).clip(0, w - 1)]; return PIEZAS, c[np.argmin(np.abs(x[:, :3].mean(1) - 30) + (x[:, 3] < 250) * 999 + np.ptp(x[:, :3], 1))]


def forra(D, a):
    n = 1
    for _ in range(3): n = n and una(D, a)                                                       # (detras de una cara del reves puede haber otra)


def una(D, a):
    p = piezas(D, a); C = [(P @ q[:3, :3].T + q[:3, 3])[T] for n, q, P, N, U, T, M in p]; k = np.repeat(np.arange(len(p)), [len(c) for c in C]); CC = np.concatenate(C); MM = np.concatenate([x[6] for x in p]); s = np.zeros(len(CC), int)
    for e in ojos(D, a): s += reves(CC, MM, e)
    todo = 0
    for i, (n, q, P, N, U, T, M) in enumerate(p):
        m = np.flatnonzero(s[k == i] > 0); osc = oscuro(D, U, T, M); c = P[T].mean(1); g = unit(np.cross(P[T[m, 1]] - P[T[m, 0]], P[T[m, 2]] - P[T[m, 0]]))
        m = m[[np.abs(c - (c[x] - ADENTRO * y)).max(1).min() > 2e-4 for x, y in zip(m, g)]] if len(m) else m      # (el que ya tiene su forro: queda el canto)
        if not len(m) or osc is None: continue
        g = unit(np.cross(P[T[m, 1]] - P[T[m, 0]], P[T[m, 2]] - P[T[m, 0]])); j = T[m][:, ::-1]; P2 = (P[j] - ADENTRO * g[:, None]).reshape(-1, 3); N2 = np.repeat(-g, 3, 0); U2 = U[j].copy(); M2 = M[m].copy(); pin = (M2 == PINTURA) | (M2 == CAJA); U2[pin] = osc[1]; M2[pin] = osc[0]
        o3d(f"{D}/model/{n}", NS(arma=lambda: (np.concatenate([P, P2]), np.concatenate([N, N2]), np.concatenate([U, U2.reshape(-1, 2)]), np.concatenate([T, np.arange(len(P2)).reshape(-1, 3) + len(P)]), np.concatenate([M, M2])))); todo += len(m)
    print("FORRO", a, todo, "caras", flush=True); return todo


def liso(D, a):
    """los de la Shvan (furgo_a, furgo_d, ambulancia_a): su interior no coincide con la foto que trae (ni en otra losa ni dado vuelta) y quedaba manchado: plastico liso, y tela en los asientos"""
    plas, tela, todo = V([1200, 870]) / [2048, 1024], V([1210, 710]) / [2048, 1024], 0; L = [x.strip() for x in open(f"{D}/{a}.ovh", encoding="cp1252")]; y0 = float(L[L.index("[add_camera_driver]") + 2]) + .25
    for n, q, P, N, U, T, M in piezas(D, a):
        C = (P @ q[:3, :3].T + q[:3, 3])[T].mean(1); u = U[T].mean(1); w = np.where((M == INTERIOR)[:, None], u, (u * 4 - [2, 1]) / [2, 1]); k = ((M == INTERIOR) | (M == PIEZAS)) & (w[:, 0] > .25) & (w[:, 0] < .5) & (w[:, 1] > .5) & (w[:, 1] < 1)
        if not k.any(): continue
        c = np.where((k & (C[:, 1] < y0) & (np.abs(C[:, 0]) < .72) & (not n.startswith(a + "_p0") and not n.startswith(a + "_p1")))[:, None], tela, plas); c = np.where((M == INTERIOR)[:, None], c, (c * [2, 1] + [2, 1]) / 4)
        P2, N2, U2, T2 = P[T].reshape(-1, 3), N[T].reshape(-1, 3), U[T].copy(), np.arange(3 * len(T)).reshape(-1, 3); U2[k] = c[k][:, None]; X3 = np.round(np.column_stack([P2, N2, U2.reshape(-1, 2)]), 6); X3, inv = np.unique(X3, axis=0, return_inverse=True)
        o3d(f"{D}/model/{n}", NS(arma=lambda: (X3[:, :3], X3[:, 3:6], X3[:, 6:], inv.reshape(-1)[T2], M))); todo += k.sum()
    print("LISO", a, todo, "caras", flush=True)


def camara(D, a):
    """el conductor mira un poco mas abajo si, de frente, los relojes le quedan cortados (campo de 55 grados)"""
    r = [x for x in piezas(D, a) if x[0] == a + "_relojes.o3d"]
    if not r: return
    _, q, P, _, _, T, M = r[0]; d = (P @ q[:3, :3].T + q[:3, 3])[T][M == RELOJES].reshape(-1, 3) - ojos(D, a)[0]; el = np.degrees(np.arctan2(d[:, 2], np.hypot(d[:, 0], d[:, 1]))).min(); g = round(float(np.clip(el + 25, -12, -4)))
    f = f"{D}/{a}.ovh"; t = open(f, encoding="cp1252", newline="").read(); n = re.sub(r"(\[add_camera_driver\](?:\r?\n[^\r\n]*){6}\r?\n)[^\r\n]*", lambda m: m[1] + str(g), t, count=1)
    if n != t: open(f, "w", encoding="cp1252", newline="").write(n)
    print("CAMARA", a, g, flush=True)


if __name__ == "__main__": [(a in SHVAN and liso(sys.argv[1], a), forra(sys.argv[1], a), camara(sys.argv[1], a)) for a in sys.argv[2:]]
