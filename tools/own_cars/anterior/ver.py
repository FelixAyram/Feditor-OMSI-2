"""Dibuja un coche propio sin el editor (para mirarlo mientras se hace, y para las muestras).
    python ver.py <carpeta de salida> [archivo ...]"""
import math, os, sys
import numpy as np, numba as nb
from PIL import Image
from forma import *
import coche as K, texturas as X
nb.set_num_threads(2); SOL = unit(V([.5, .45, .85]))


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
    cie = np.asarray(X.cielo(), float) / 255; return [np.asarray(pint, float) / 255, np.asarray(X.piezas(), float) / 255, np.full((4, 4, 3), .16), np.asarray(X.gente(g), float) / 255], cie


def foto(malla, tx, az, el, dist, fov=30, W=640, H=400, centro=(0, 0, .62), ss=2):
    P, N, U, T, M = malla.arma(); T = T.astype(np.int64); tt, cie = tx; a, e = math.radians(az), math.radians(el); c = V(centro); ojo = c + dist * V([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)]); f = unit(c - ojo); r = unit(np.cross(f, [0, 0, 1.])); u = np.cross(r, f); w, h = W * ss, H * ss; k = h / 2 / math.tan(math.radians(fov) / 2)
    q = P - ojo; z = q @ f; S = np.column_stack([w / 2 + q @ r * k / np.maximum(z, 1e-3), h / 2 - q @ u * k / np.maximum(z, 1e-3), z]); yy, xx = np.mgrid[0:h, 0:w] + .5; ray = f + ((xx - w / 2) / k)[..., None] * r - ((yy - h / 2) / k)[..., None] * u; img = np.empty((h, w, 3)); img[:] = V([.74, .79, .84]); t = np.where(ray[..., 2] < -1e-4, -ojo[2] / np.minimum(ray[..., 2], -1e-4), 1e9); su = t < 200; g = ojo + ray * np.minimum(t, 200)[..., None]; L = (np.abs(P[:, 1]).max(), np.abs(P[:, 0]).max() * .92); som = np.clip(1.25 - np.maximum(np.abs(g[..., 0]) / L[1], np.abs(g[..., 1]) / L[0]), 0, .3) / .3; img[su] = (V([.46, .46, .47]) * (1 - .62 * som[..., None]))[su]
    lim = np.zeros((h, w))
    for vidrio in (False, True):
        TT = T[(M == VIDRIO) == vidrio]; MM = M[(M == VIDRIO) == vidrio]; zb = np.zeros((h, w)); idx = np.full((h, w), -1, np.int64); bar = np.zeros((h, w, 3)); zbuf(S, TT, zb, idx, bar, lim); ok = idx >= 0
        if not ok.any(): continue
        tr = TT[idx[ok]]; b = bar[ok][..., None]; p, n, uv = (P[tr] * b).sum(1), unit((N[tr] * b).sum(1)), (U[tr] * b).sum(1); m = MM[idx[ok]]; col = np.zeros((len(p), 3))
        for i in range(4):
            s = m == i
            if s.any(): h0, w0 = tt[i].shape[:2]; col[s] = tt[i][np.clip((uv[s, 1] * h0).astype(int), 0, h0 - 1), np.clip((uv[s, 0] * w0).astype(int), 0, w0 - 1)]
        vi = unit(p - ojo); re = vi - 2 * (vi * n).sum(1, keepdims=True) * n; rv = np.stack([re @ r, re @ u, -(re @ f)], -1); mm = 2 * np.sqrt(rv[:, 0] ** 2 + rv[:, 1] ** 2 + (rv[:, 2] + 1) ** 2) + 1e-6; en = cie[np.clip((( -rv[:, 1] / mm + .5) * 128).astype(int), 0, 127), np.clip(((rv[:, 0] / mm + .5) * 128).astype(int), 0, 127)]; nv = np.abs((n * vi).sum(1)); fr = np.minimum(.05 + .95 * (1 - nv) ** 5, .5) * np.where(m == PINTURA, 1, np.where(m == VIDRIO, 1, 0)); lz = col * (.50 + .16 * n[:, 2] + .66 * np.clip(n @ SOL, 0, 1))[:, None]; lz += (np.clip((unit(SOL - vi) * n).sum(1), 0, 1) ** 90 * np.where(m == PINTURA, .5, np.where(m == VIDRIO, .6, .04)))[:, None]; lz = lz * (1 - fr[:, None]) + en * fr[:, None]
        if vidrio: al = np.clip(.30 + fr, 0, 1)[:, None]; img[ok] = img[ok] * (1 - al) + lz * al
        else: img[ok] = lz; lim = zb * (1 + 0)
    return Image.fromarray((np.clip(img, 0, 1).reshape(H, ss, W, ss, 3).mean((1, 3)) * 255).astype(np.uint8))


def armado(t, nivel, puertas=(0, 0, 0, 0), gente=(1, 0, 0, 0), sin_vidrio=False):
    """el coche entero como se ve: puertas = apertura 0..1; gente = quien en cada asiento"""
    s = K.Coche(t, nivel)
    if nivel > 1: return K.lejos(s)
    C, PU, VI, VP = K.carroceria(s); C = Malla().suma(C); A = K.asientos(s)
    for p in PU:
        for k, lado in ((p, 1), (p - 1, -1)):
            m = Malla().suma(PU[p], VP[p]); m = m if lado > 0 else m.espejo(); ap = puertas[k]
            if ap: h, corre = bisagra(s, p, lado); a = math.radians(ap * MAX) * lado; m = m.mueve(lambda P, h=h: P + [lado * .07 * min(1, ap * 8), -ap * corre, 0] if corre else (P - h) @ V([[math.cos(a), math.sin(a), 0], [-math.sin(a), math.cos(a), 0], [0, 0, 1]]) + h)
            C.suma(m)
    for e in (s.eje_d, s.eje_t): r = K.rueda(s, True).mueve(lambda P, e=e: P + [.5 * t.ancho - .125, e, t.rueda]); C.suma(par_(r))
    C.suma(K.interior(s)); C.suma(K.volante(s).mueve(lambda P: P + K.volante_centro(s)))
    for k, q in enumerate(gente):
        if q and k < len(A): C.suma(K.persona(s, k, q))
    return C.suma(VI)


MAX = 62.0
par_ = K.par
def bisagra(s, p, lado):
    y = s.pA if p == 1 else s.pB; x = float(s.piel(s.q_de(y), 0.5)[0]); return V([lado * (x - .03), y, 0]), (abs(s.pB - s.pC) - .05 if p == 3 and "corrediza" in s.t.extra and lado > 0 else 0)


def hoja(t, pint, W=560, H=360):
    tx = texs(pint); D = t.largo * 1.95; c = (0, 0, t.alto * .45); a = armado(t, 0, gente=(1, 2, 2, 1)); b = armado(t, 0, (1, .18, .8, .5) if t.puertas == 4 else (1, .18, 0, 0.6), (1, 0, 0, 2)); f = lambda m, *v, **k: foto(m, tx, *v, W=W, H=H, centro=c, **k); filas = [[f(a, 38, 13, D), f(a, 90, 6, D), f(a, 215, 14, D)], [f(b, -40, 20, D), f(a, -62, 16, D * .55), f(a, 2, 8, D * .8)], [f(armado(t, n), 40, 14, D) for n in (1, 2, 3)]]
    o = Image.new("RGB", (3 * W, 3 * H)); [o.paste(im, (i * W, j * H)) for j, fl in enumerate(filas) for i, im in enumerate(fl)]; return o


if __name__ == "__main__":
    import tipos
    for t in tipos.TIPOS:
        if len(sys.argv) > 2 and t.archivo not in sys.argv[2:]: continue
        hoja(t, tipos.pintura_de(t)).save(os.path.join(sys.argv[1], t.archivo + ".jpg"), quality=88)
