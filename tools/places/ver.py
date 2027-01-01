"""Dibuja un lugar armado sin abrir el editor: lee los .o3d de un .sco, de un solo lado como el juego.
    python ver.py <carpeta con los .sco> <salida.jpg> <nombre> [nivel,azimut,altura,distancia[,x,y,z][,noche] ...]"""
import math, os, struct, sys
import numpy as np, numba as nb
from PIL import Image
sys.dont_write_bytecode = True
import texturas as X
nb.set_num_threads(1); V = lambda a: np.array(a, float); unit = lambda a: a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-9); SOL = unit(V([-.5, -.6, .8]))


def lee(ruta):
    b = open(ruta, "rb").read(); v = b[2]; i = 3; largo = False
    if v > 3: largo = b[3] & 1; i = 8
    assert b[i] == 0x17; n = struct.unpack_from("<I" if v > 3 else "<H", b, i + 1)[0]; i += 5 if v > 3 else 3; A = np.frombuffer(b, "<f4", n * 8, i).reshape(-1, 8).astype(float); i += n * 32
    assert b[i] == 0x49; n = struct.unpack_from("<I" if v > 3 else "<H", b, i + 1)[0]; i += 5 if v > 3 else 3; t = np.frombuffer(b, [("i", "<u4" if largo else "<u2", 3), ("m", "<u2")], n, i)
    return A[:, [0, 2, 1]], A[:, [3, 5, 4]], A[:, 6:], t["i"].astype(np.int64)[:, ::-1], t["m"]    # (el archivo va con y hacia arriba)


@nb.njit(cache=False, fastmath=True)
def zbuf(P, T, zb, idx, bar, lim):
    H, W = zb.shape
    for t in range(len(T)):
        a, b, c = P[T[t, 0]], P[T[t, 1]], P[T[t, 2]]
        if a[2] <= .3 or b[2] <= .3 or c[2] <= .3: continue
        d = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])
        if d >= -1e-12: continue
        for y in range(max(0, int(min(a[1], b[1], c[1]))), min(H - 1, int(max(a[1], b[1], c[1])) + 1) + 1):
            for x in range(max(0, int(min(a[0], b[0], c[0]))), min(W - 1, int(max(a[0], b[0], c[0])) + 1) + 1):
                px, py = x + .5, y + .5; w1 = ((px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])) / d; w2 = ((b[0] - a[0]) * (py - a[1]) - (px - a[0]) * (b[1] - a[1])) / d; w0 = 1 - w1 - w2
                if w0 < -1e-6 or w1 < -1e-6 or w2 < -1e-6: continue
                iz = w0 / a[2] + w1 / b[2] + w2 / c[2]
                if iz > zb[y, x] and iz > lim[y, x]: zb[y, x] = iz; idx[y, x] = t; bar[y, x, 0] = w0 / a[2] / iz; bar[y, x, 1] = w1 / b[2] / iz; bar[y, x, 2] = w2 / c[2] / iz


def foto(malla, tex, az, el, dist, centro=(0, 0, 4), noche=False, W=800, H=500, ss=2, fov=40):
    P, N, U, T, M = malla; dia, noc, vid = tex; a, e = math.radians(az), math.radians(el); c = V(centro); ojo = c + dist * V([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)]); f = unit(c - ojo); r = unit(np.cross(f, [0, 0, 1.])); u = np.cross(r, f); w, h = W * ss, H * ss; k = h / 2 / math.tan(math.radians(fov) / 2)
    q = P - ojo; z = q @ f; S = np.column_stack([w / 2 + q @ r * k / np.maximum(z, 1e-3), h / 2 - q @ u * k / np.maximum(z, 1e-3), z]); yy, xx = np.mgrid[0:h, 0:w] + .5; ray = f + ((xx - w / 2) / k)[..., None] * r - ((yy - h / 2) / k)[..., None] * u; su = ray[..., 2] < -1e-4; g = 0.10 if noche else 1
    img = np.empty((h, w, 3)); img[:] = V([.62, .74, .88]) * g; img[su] = V([.44, .45, .44]) * g; t = np.where(su, -ojo[2] / np.minimum(ray[..., 2], -1e-4), 1e9); piso = np.where(su, 1 / np.maximum(t, 1e-6), 0); lim = piso * 1.0
    for v in (0, 1):
        s = M == v
        if not s.any(): continue
        TT = T[s]; zb = np.zeros((h, w)); idx = np.full((h, w), -1, np.int64); bar = np.zeros((h, w, 3)); zbuf(S, TT, zb, idx, bar, lim); ok = idx >= 0
        if not ok.any(): continue
        tr = TT[idx[ok]]; b = bar[ok][..., None]; n, uv = unit((N[tr] * b).sum(1)), (U[tr] * b).sum(1); te = vid if v else dia; h0, w0 = te.shape[:2]; at = lambda t: t[(uv[:, 1] % 1 * t.shape[0]).astype(int) % t.shape[0], (uv[:, 0] % 1 * t.shape[1]).astype(int) % t.shape[1]] / 255.
        col = at(te); lz = col[:, :3] * (.52 + .14 * n[:, 2] + .55 * np.clip(n @ SOL, 0, 1))[:, None] * g
        if v: al = col[:, 3:]; img[ok] = img[ok] * (1 - al) + lz * al
        else: img[ok] = lz + (at(noc) if noche else 0); lim = np.maximum(lim, zb)
    return Image.fromarray((np.clip(img, 0, 1).reshape(H, ss, W, ss, 3).mean((1, 3)) * 255).astype(np.uint8))


def texs(): return np.asarray(X.atlas().resize((1024, 1024))), np.asarray(X.atlas(True).resize((1024, 1024))), np.asarray(X.vidrio())


def hoja(D, S, nom, vistas, T):
    F = []
    for v in vistas:
        v = v.split(","); no = v[-1] == "noche"; v = [float(x) for x in (v[:-1] if no else v)]; n = int(v[0]); F.append(foto(lee(os.path.join(D, "model", nom + (f"_{n}" if n else "") + ".o3d")), T, *v[1:4], centro=v[4:7] or (0, 0, 4), noche=no))
    c = 1 if len(F) == 1 else 2; o = Image.new("RGB", (800 * c, 500 * math.ceil(len(F) / c))); [o.paste(im, (i % c * 800, i // c * 500)) for i, im in enumerate(F)]; o.save(S, quality=88)


if __name__ == "__main__":
    T = texs()
    for l in ([sys.argv[2:]] if len(sys.argv) > 2 else [x.split() for x in open(sys.argv[1] + "/vistas.txt")]): hoja(sys.argv[1], l[0], l[1], l[2:], T)   # vistas.txt: varias hojas de una vez
