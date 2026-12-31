"""Mide los coches instalados en el OMSI de quien lo corre (solo lectura) y saca NUMEROS: largo, ancho, alto, batalla,
trocha, radio de rueda y la linea de techo en 24 puntos. Nada de mallas, texturas, nombres ni logos pasa a Feditor: el
resultado (medidas.json) son medianas por clase, y la clase se decide por las medidas mismas, no por como se llama nadie.

    python medir.py "<OMSI 2>/Vehicles" [cache.npz]

cache.npz (fuera del repo) guarda los puntos leidos para comprueba.py, que mira que ninguna malla propia los repita."""
import json, os, re, struct, sys, time
from concurrent.futures import ThreadPoolExecutor
import numpy as np

ACA = os.path.dirname(os.path.abspath(__file__))
SEGUNDOS = 55                                   # (se corta ahi y mide lo que alcanzo; con el cache sigue la vez siguiente)


def lineas(p):
    return [x.strip() for x in open(p, "rb").read().decode("cp1252", "replace").splitlines()]


def numeros(L, clave, n):
    if clave not in L: return None
    try: return [float(x.replace(",", ".")) for x in L[L.index(clave) + 1:L.index(clave) + 1 + n]]
    except ValueError: return None


def puntos(p):
    """los vertices de un .o3d sin proteger (los protegidos no se abren): (n, 3) x, y adelante, z arriba"""
    b = open(p, "rb").read()
    if b[:2] != b"\x84\x19": return None
    v = b[2]; i = 3 + (v >= 3)
    if v >= 4:
        if b[i:i + 4] != b"\xff\xff\xff\xff": return None
        i += 4
    if b[i] != 0x17: return None
    n, = struct.unpack_from("<I" if v >= 3 else "<H", b, i + 1); i += 5 if v >= 3 else 3
    return np.frombuffer(b, "<f4", n * 8, i).reshape(-1, 8)[:, [0, 2, 1]].copy()


def coche(d):
    """(medidas, vertices) del primer .ovh de la carpeta que sea un coche"""
    for f in sorted(os.listdir(d)):
        if not f.lower().endswith(".ovh"): continue
        L = lineas(os.path.join(d, f)); bb = numeros(L, "[boundingbox]", 6)
        ejes = [i for i, x in enumerate(L) if x.lower() == "[newachse]"]
        if not bb or len(ejes) != 2 or not (2.3 < bb[1] < 7.6 and 1.3 < bb[0] < 2.6): continue
        eje = []
        for i in ejes:
            q = L[i:i + 24]; g = lambda k: float(q[q.index(k) + 1].replace(",", ".")) if k in q else 0.0
            eje.append((g("achse_long"), g("achse_maxwidth"), g("achse_raddurchmesser")))
        if "[model]" not in L: continue
        cfg = os.path.join(d, L[L.index("[model]") + 1].replace("\\", "/"))
        if not os.path.isfile(cfg): continue
        M = lineas(cfg); base = os.path.dirname(cfg); V = []; lods = [i for i, x in enumerate(M) if x == "[LOD]"]; fin = lods[1] if len(lods) > 1 else len(M)
        for i, x in enumerate(M[:fin]):
            if x != "[mesh]": continue
            p = os.path.join(base, M[i + 1].replace("\\", "/"))
            if os.path.isfile(p) and p.lower().endswith(".o3d") and os.path.getsize(p) < 6e6:
                q = puntos(p)
                if q is not None and len(q): V.append(q)
        if not V: continue
        V = np.concatenate(V); V = V[np.isfinite(V).all(1) & (np.abs(V[:, 0]) < 1.4) & (np.abs(V[:, 1]) < 4.5) & (V[:, 2] > -0.1) & (V[:, 2] < 3.2)]
        if len(V) < 300: continue
        return dict(ejes=sorted(eje, reverse=True), caja=bb), V
    return None


def mide(c, V):
    y0, y1 = np.percentile(V[:, 1], [0.05, 99.95]); largo = y1 - y0; e = c["ejes"]
    cuerpo = V[(V[:, 2] > 0.35) & (V[:, 2] < 0.85)]                                 # (sin espejos)
    ancho = 2 * np.percentile(np.abs(cuerpo[:, 0]), 99.5) if len(cuerpo) > 50 else c["caja"][0]
    medio = V[np.abs(V[:, 0]) < 0.5 * ancho]; k = np.clip(((medio[:, 1] - y0) / largo * 24).astype(int), 0, 23)
    techo = np.array([medio[k == i, 2].max() if (k == i).any() else np.nan for i in range(24)])
    if np.isnan(techo).any(): techo = np.interp(np.arange(24), np.flatnonzero(~np.isnan(techo)), techo[~np.isnan(techo)])
    return dict(largo=largo, ancho=ancho, alto=float(techo.max()), batalla=e[0][0] - e[1][0], trocha=e[0][1], rueda=e[0][2] / 2, voladizo=y1 - e[0][0], techo=techo[::-1] / techo.max())


def clase(m):
    """por la forma: el techo va de la trompa (0) a la cola (23), en partes del alto"""
    t, L, H = m["techo"], m["largo"], m["alto"]
    if H > 1.8 and L > 4.2: return "furgoneta"
    if np.min(t[16:21]) < 0.68 and H > 1.6: return "pickup"
    if H > 1.58: return "suv"
    if H < 1.33: return "deportivo"
    if t[21] < 0.80: return "sedan"
    return "familiar" if L > 4.3 else "hatch"


if __name__ == "__main__":
    raiz = sys.argv[1]; cache = sys.argv[2] if len(sys.argv) > 2 else None; t0 = time.time()
    hecho = dict(np.load(cache, allow_pickle=True)["d"].item()) if cache and os.path.isfile(cache) else {}
    dirs = [d for d in sorted(os.listdir(raiz)) if not d.startswith("Feditor_") and d not in hecho and os.path.isdir(os.path.join(raiz, d))]
    def uno(d):
        if time.time() - t0 > SEGUNDOS: return d, "falta"
        try: return d, coche(os.path.join(raiz, d))
        except (OSError, ValueError, IndexError, struct.error): return d, None
    falta = 0
    with ThreadPoolExecutor(3) as ex:
        for d, r in ex.map(uno, dirs):
            if r == "falta": falta += 1
            else: hecho[d] = r
    if cache: np.savez_compressed(cache, d=np.array(hecho, dtype=object))
    M = [mide(*r) for r in hecho.values() if r]; M = [m for m in M if 2.0 < m["batalla"] < 4.6 and 1.0 < m["alto"] < 3.0 and 0.2 < m["rueda"] < 0.45]
    out = {}
    for m in M: out.setdefault(clase(m), []).append(m)
    res = {}
    for k, ms in sorted(out.items()):
        q = lambda n, p: round(float(np.percentile([m[n] for m in ms], p)), 3)
        res[k] = dict(cuantos=len(ms), **{n: [q(n, 20), q(n, 50), q(n, 80)] for n in ("largo", "ancho", "alto", "batalla", "trocha", "rueda", "voladizo")}, techo=[round(float(x), 3) for x in np.median([m["techo"] for m in ms], 0)])
    if not falta: json.dump(res, open(os.path.join(ACA, "medidas.json"), "w"), indent=1)
    print(f"{len(M)} coches medidos, faltan {falta} carpetas, {time.time() - t0:.0f} s")
    for k, r in res.items(): print(k, {a: b for a, b in r.items() if a != "techo"}); print("   ", r["techo"])
