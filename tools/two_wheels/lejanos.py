"""El cuarto nivel de detalle (3, menos de 12 puntos de alto en pantalla) de cada moto, bici y monopatin, con quien va encima:
sale de su nivel lejano (<nombre>_lejos.o3d), sin volver a hornear nada.
    python modelos.py ../../assets/two_wheels  &&  python lejanos.py ../../assets/two_wheels  &&  python extras.py ../../assets/two_wheels
Una sola malla de 200 a 360 triangulos (la cuarta parte; con menos se afina la silueta y se nota el cambio), cada uno del color que la textura tiene en su lugar (sus tres puntas en el mismo punto del
atlas: a ese tamano no se ve mas, y ninguno cruza de una pieza del atlas a otra). Se puede correr las veces que haga falta."""
import glob, os, struct, sys
import numpy as np, fast_simplification
from scipy.spatial import cKDTree
import hornea as Ho
from ver import o3d as lee

TRIANGULOS = dict(moto=360, scooter=320, bici=260, monopatin=200)


def textura(p):
    """la que nombra el .o3d"""
    b = open(p, "rb").read(); i = 9; n, = struct.unpack_from("<I", b, i); i += 4 + 32 * n + 1; n, = struct.unpack_from("<I", b, i); i += 4 + 8 * n
    assert b[i] == 0x26; i += 3 + 44; return b[i + 1:i + 1 + b[i]].decode("cp1252")


def minimo(P, N, uv, T, cuantos):
    # (soldadas las puntas repetidas de las costuras: si no, se abre por ahi)
    q, ix = np.unique(np.round(P, 4), axis=0, return_inverse=True); t = ix.reshape(-1)[T]
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
    v, t = fast_simplification.simplify(q.astype(np.float32), t.astype(np.int32), target_count=min(cuantos, len(t) - 1), agg=9)
    a, b, c = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]; n = np.cross(b - a, c - a); area = np.linalg.norm(n, axis=1); ok = area > 1e-7
    v3 = np.stack([a, b, c], 1)[ok].astype(float); n = (n[ok] / area[ok, None]).astype(float); cen = v3.mean(1)
    # el triangulo de antes que queda mas cerca y mira para el mismo lado: su centro en el atlas
    cv = P[T].mean(1); nv = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]); nv /= np.maximum(np.linalg.norm(nv, axis=1), 1e-12)[:, None]; cu = uv[T].mean(1)
    d, k = cKDTree(cv).query(cen, k=min(12, len(cv))); mal = d + 0.12 * (1 - np.einsum("ijk,ik->ij", nv[k], n)); k = k[np.arange(len(k)), mal.argmin(1)]
    return v3.reshape(-1, 3), np.repeat(n, 3, 0), np.repeat(cu[k], 3, 0), np.arange(len(v3) * 3).reshape(-1, 3)


def silueta(P, T, ejes, paso=0.03):
    """lo que tapa visto de costado o de frente (m2), en una grilla"""
    p = P[:, ejes]; g = set()
    for a, b, c in p[T]:
        n = max(2, int(max(np.ptp([a[0], b[0], c[0]]), np.ptp([a[1], b[1], c[1]])) / paso) + 1); u, v = np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, n)); m = u + v <= 1
        q = a + (b - a) * u[m][:, None] + (c - a) * v[m][:, None]; g.update(map(tuple, np.floor(q / paso).astype(int)))
    return len(g) * paso * paso


def bloques(s):
    """el .cfg partido en sus [mesh]"""
    k = s.split("[mesh]\n"); return k[0], k[1:]


def main(sal):
    for p in sorted(glob.glob(os.path.join(sal, "model", "*_lejos.o3d"))):
        nombre = os.path.basename(p)[:-len("_lejos.o3d")]; clase = next(c for c in ("monopatin", "scooter", "moto", "bici") if c in nombre)
        P, N, uv, T = lee(p); M = minimo(P, N, uv, T, TRIANGULOS[clase]); nv, nt = Ho.o3d(os.path.join(sal, "model", f"{nombre}_minimo.o3d"), M, textura(p))
        r = [silueta(M[0], M[3], e) / silueta(P, T, e) for e in ([1, 2], [0, 2])]
        c = os.path.join(sal, "model", nombre + ".cfg"); s = open(c, encoding="cp1252", newline="").read().replace("\r\n", "\n"); cab, mallas = bloques(s)
        mallas = [m for m in mallas if not m.startswith(f"{nombre}_minimo.o3d")]; lejos, = [m for m in mallas if m.startswith(f"{nombre}_lejos.o3d")]
        viejo = "[visible]\ndosruedas_nivel\n2\n"; assert lejos.count(viejo) == 1
        nueva = lejos.replace(f"{nombre}_lejos.o3d", f"{nombre}_minimo.o3d", 1).replace(viejo, "[visible]\ndosruedas_nivel\n3\n")
        mallas[-1] = mallas[-1].rstrip("\n") + "\n\n"; mallas.insert(mallas.index(lejos) + 1 if lejos in mallas else len(mallas), nueva.rstrip("\n") + "\n\n")
        open(c, "w", encoding="cp1252", newline="\r\n").write(cab + "".join("[mesh]\n" + m for m in mallas))
        print(f"{nombre}: {len(T)} -> {nt} triangulos, silueta de costado {r[0]:.0%}, de frente {r[1]:.0%}")


if __name__ == "__main__": main(sys.argv[1])
