"""Rasterizador chico (numba): perspectiva, textura, sol con sombra, cielo y suelo. Solo para mirar los modelos."""
import math, numpy as np, numba as nb
from PIL import Image
nb.set_num_threads(2)

@nb.njit(cache=True, fastmath=True)
def zbuf(P, T, W, H, zb, idx, bar, cull):
    for t in range(len(T)):
        a, b, c = P[T[t, 0]], P[T[t, 1]], P[T[t, 2]]
        if a[2] <= 0.05 or b[2] <= 0.05 or c[2] <= 0.05: continue
        d = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if cull and d >= 0: continue
        if abs(d) < 1e-12: continue
        x0 = max(0, int(math.floor(min(a[0], b[0], c[0])))); x1 = min(W - 1, int(math.ceil(max(a[0], b[0], c[0]))))
        y0 = max(0, int(math.floor(min(a[1], b[1], c[1])))); y1 = min(H - 1, int(math.ceil(max(a[1], b[1], c[1]))))
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                px, py = x + 0.5, y + 0.5
                w1 = ((px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])) / d
                w2 = ((b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1])) / d
                w0 = 1 - w1 - w2
                if w0 < -1e-6 or w1 < -1e-6 or w2 < -1e-6: continue
                iz = w0 / a[2] + w1 / b[2] + w2 / c[2]
                if iz > zb[y, x]:
                    zb[y, x] = iz; idx[y, x] = t
                    bar[y, x, 0] = w0 / a[2] / iz; bar[y, x, 1] = w1 / b[2] / iz; bar[y, x, 2] = w2 / c[2] / iz

def junta(partes):
    """partes: (P, N, UV, T, M) -> una sola lista de triangulos"""
    A = [[], [], [], []]; b = 0
    for P, N, UV, T, M in partes:
        if M is not None: P = P @ M[:3, :3].T + M[:3, 3]; N = N @ M[:3, :3].T
        A[0].append(P); A[1].append(N); A[2].append(UV); A[3].append(np.asarray(T) + b); b += len(P)
    return [np.concatenate(x) for x in A]

def unit(a): return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-9)
SOL = unit(np.array([0.55, 0.35, 0.95]))

def foto(partes, tex, az, el, dist, fov=45, W=640, H=640, centro=(0, 0, 0.88), ss=3, sombra=True, fondo=True, cull=True, sin_textura=False):
    P, N, UV, T = junta(partes); T = T.astype(np.int64)
    a, e = math.radians(az), math.radians(el); c = np.array(centro, float)
    ojo = c + dist * np.array([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)])
    f = unit(c - ojo); r = unit(np.cross(f, [0, 0, 1.0])) if abs(f[2]) < 0.999 else np.array([1.0, 0, 0]); u = np.cross(r, f)
    w, h = W * ss, H * ss; k = h / 2 / math.tan(math.radians(fov) / 2)
    def proy(Q): q = Q - ojo; z = q @ f; return np.column_stack([w / 2 + q @ r * k / np.maximum(z, 1e-3), h / 2 - q @ u * k / np.maximum(z, 1e-3), z])
    zb = np.zeros((h, w)); idx = np.full((h, w), -1, np.int64); bar = np.zeros((h, w, 3))
    # (la pantalla tiene la y para abajo: de frente queda d < 0)
    zbuf(proy(P), T, w, h, zb, idx, bar, cull)
    yy, xx = np.mgrid[0:h, 0:w] + 0.5
    ray = f[None, None] + ((xx - w / 2) / k)[..., None] * r + (-(yy - h / 2) / k)[..., None] * u
    img = np.empty((h, w, 3)); cielo = np.clip(0.5 + ray[..., 2] * 0.9, 0, 1)[..., None]
    img[:] = np.array([0.80, 0.84, 0.88]) * (1 - cielo) + np.array([0.62, 0.74, 0.88]) * cielo
    t = np.where(ray[..., 2] < -1e-4, -ojo[2] / np.minimum(ray[..., 2], -1e-4), 1e9)
    suelo = (t < 60) & fondo & (idx < 0)
    ok = idx >= 0; tri = T[idx[ok]]; b = bar[ok]
    p = (P[tri] * b[..., None]).sum(1); n = unit((N[tri] * b[..., None]).sum(1)); uv = (UV[tri] * b[..., None]).sum(1)
    if sin_textura or tex is None: col = np.full((len(p), 3), 0.72)
    else:
        th, tw = tex.shape[:2]; q = uv * [tw, th] - 0.5; i = np.floor(q).astype(int); g = q - i
        s = lambda x, y: tex[np.clip(y, 0, th - 1), np.clip(x, 0, tw - 1)]
        col = (s(i[:, 0], i[:, 1]) * ((1 - g[:, :1]) * (1 - g[:, 1:])) + s(i[:, 0] + 1, i[:, 1]) * (g[:, :1] * (1 - g[:, 1:])) + s(i[:, 0], i[:, 1] + 1) * ((1 - g[:, :1]) * g[:, 1:]) + s(i[:, 0] + 1, i[:, 1] + 1) * (g[:, :1] * g[:, 1:]))
    # sombra del sol
    def luz_de(q, nn):
        if not sombra: return np.ones(len(q))
        sr = unit(np.cross(SOL, [0, 0, 1.0])); su = np.cross(sr, SOL); S = 1400; ks = S / 3.2
        sp = lambda X: np.column_stack([S / 2 + (X - c) @ sr * ks, S / 2 - (X - c) @ su * ks, 1 / np.maximum(1e-6, (5.0 + (X - c) @ SOL) / 50.0)])
        if not hasattr(luz_de, "z"):
            z = np.zeros((S, S)); zbuf(sp(P), T, S, S, z, np.full((S, S), -1, np.int64), np.zeros((S, S, 3)), False); luz_de.z = z
        v = sp(q + nn * 0.012 + SOL * 0.006); o = np.zeros(len(q))
        for dx in (-1.2, 0, 1.2):
            for dy in (-1.2, 0, 1.2):
                x = np.clip((v[:, 0] + dx).astype(int), 0, S - 1); y = np.clip((v[:, 1] + dy).astype(int), 0, S - 1); o += (luz_de.z[y, x] <= 1 / v[:, 2] + 1e-5)
        return o / 9
    difuso = np.clip(n @ SOL, 0, 1) * luz_de(p, n); amb = 0.50 + 0.18 * n[:, 2]
    img[ok] = np.clip(col * (amb + 0.72 * difuso)[:, None], 0, 1)
    if suelo.any():
        g = ojo + ray[suelo] * t[suelo][:, None]; l = np.ones(len(g)); m = (np.abs(g - c)[:, :2] < 2.2).all(1)
        if m.any(): l[m] = luz_de(g[m], np.tile([0, 0, 1.0], (m.sum(), 1)))
        gr = 0.40 + 0.02 * np.sin(np.floor(g[:, 0] * 90) * 12.9898 + np.floor(g[:, 1] * 90) * 78.233)
        niebla = np.clip(t[suelo] / 60, 0, 1)[:, None]
        img[suelo] = (gr * (0.62 + 0.38 * l))[:, None] * np.array([1, 1, 1.02]) * (1 - niebla) + np.array([0.80, 0.84, 0.88]) * niebla
    img = img.reshape(H, ss, W, ss, 3).mean((1, 3))
    return (np.clip(img, 0, 1) * 255).astype(np.uint8)
