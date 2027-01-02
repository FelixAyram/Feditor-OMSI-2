"""Comprueba assets/own_cars y sale con error si algo no va:
  1. que ninguna malla propia comparta vertices con los coches de OMSI (asi como estan, y estirados a la misma caja);
  2. que no haya marcas en nombres ni textos, ni archivos que falten o sobren, ni pinturas de otro lado;
  3. que las puertas se abran para afuera, el volante gire en su eje y la gente entre bajo el techo;
  4. el presupuesto de triangulos y el peso.
    python comprueba.py "<OMSI 2>/Vehicles" cache.npz      (el cache de medir.py; sin argumentos: todo menos 1)"""
import math, os, re, struct, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from scipy.spatial import cKDTree

ACA = os.path.dirname(os.path.abspath(__file__)); D = os.environ.get("COCHES_D") or os.path.abspath(os.path.join(ACA, "..", "..", "assets", "own_cars"))
SERVICIO = "ambulancia_a patrullero_a patrullero_b recolector_a recolector_b grua_a taxi_b".split()
CERCA, PARTE = 0.0005, 0.004                                  # medio milimetro; mas de 4 vertices de cada mil iguales: copia
MARCAS = "alfa audi bmw chevrolet citroen dacia fiat ford honda hyundai jeep kia lada lancia mazda mercedes benz mitsubishi nissan opel peugeot porsche renault seat skoda subaru suzuki tesla toyota volkswagen volvo golf corsa clio palio hilux trabant wartburg ferrari lamborghini vw gm mb".split()


def lee(p):
    b = open(p, "rb").read(); n, = struct.unpack_from("<I", b, 9); v = np.frombuffer(b, "<f4", n * 8, 13).reshape(-1, 8); i = 13 + n * 32 + 1; m, = struct.unpack_from("<I", b, i); return v[:, [0, 2, 1]].astype(float), np.frombuffer(b, "<u2", m * 4, i + 4).reshape(-1, 4)


def caja(P): a, b = P.min(0), P.max(0); return (P - (a + b) / 2) / (b - a)


def comparte(P, Q):
    """la parte de los vertices de P que estan (casi) en uno de Q: como estan, y con las dos cajas iguales"""
    q = np.unique(np.round(P, 5), axis=0); d = cKDTree(Q).query(q, distance_upper_bound=CERCA)[0]; L = P.max(0) - P.min(0); e = cKDTree(caja(Q) * L).query(caja(q) * L, distance_upper_bound=CERCA)[0]
    # (los del plano del medio, x = 0, no cuentan: ahi cualquiera cae cerca de cualquiera)
    w = np.abs(q[:, 0]) > .02; return max(np.isfinite(d[w]).mean(), np.isfinite(e[w]).mean())


def propio(a):
    M = os.path.join(D, "model"); return np.concatenate([lee(os.path.join(M, f))[0] for f in sorted(os.listdir(M)) if re.match(re.escape(a) + r"_(cuerpo|p\d|r\d.|vidrio|m|l|lejos)\.o3d$", f)])


def grupo(arg):
    nombres, otros = arg; peor = []
    for a in nombres:
        P = propio(a); r = [(comparte(P, Q), i) for i, Q in otros]; peor.append((a, *max(r)))
    return peor


def rot(e, g): c, s = math.cos(math.radians(g)), math.sin(math.radians(g)); return np.array({"x": [[1, 0, 0], [0, c, -s], [0, s, c]], "y": [[c, 0, s], [0, 1, 0], [-s, 0, c]], "z": [[c, -s, 0], [s, c, 0], [0, 0, 1]]}[e])
def H(R=np.eye(3), t=(0, 0, 0)): m = np.eye(4); m[:3, :3] = R; m[:3, 3] = t; return m


def mueve(cfg, malla, var):
    """la matriz de una malla con esas variables, como openOMSI (omsi-sim anim.rs)"""
    L = [x.strip() for x in open(cfg, encoding="cp1252")]; i = L.index(malla); m = np.eye(4); o = np.eye(4)
    while i + 1 < len(L) and L[i + 1] != "[mesh]":
        i += 1; k = L[i]
        if k == "[newanim]": o = np.eye(4)
        elif k == "origin_trans": o = o @ H(t=[float(x) for x in L[i + 1:i + 4]])
        elif k.startswith("origin_rot_"): o = o @ H(rot(k[-1], -float(L[i + 1])))
        elif k in ("anim_rot", "anim_trans"): v = var.get(L[i + 1], 0) * float(L[i + 2]); m = o @ (H(rot("x", -v)) if k == "anim_rot" else H(t=(v, 0, 0))) @ np.linalg.inv(o) @ m
    return m


def movimientos(C):
    for c in C:
        a = c["a"]; cfg = os.path.join(D, "model", a + ".cfg"); P, _ = lee(os.path.join(D, "model", a + "_cuerpo.o3d")); alto = c["alto"]
        assert abs(P[:, 2].max() - alto) < .16, (a, "alto", P[:, 2].max()); assert abs(P[:, 1].max() - c["largo"] / 2) < .12 and abs(P[:, 1].min() + c["largo"] / 2) < .12, (a, "largo", P[:, 1].min(), P[:, 1].max())
        for q in c["puerta"]:
            k, h, la, z0, z1, lado, gr, corre = int(q[0]), q[1:4], q[4], q[5], q[6], q[7], q[8], q[9]; Q, _ = lee(os.path.join(D, "model", f"{a}_p{k}.o3d")); Q = Q[(Q[:, 2] > z0) & (Q[:, 2] < z0 + .86 * (z1 - z0))]; punta = Q[(Q[:, 1] - .3 * np.abs(Q[:, 0])).argmin()]; v = {f"coche_puerta_{k}": 1.0, "coche_puerta_3_sale": 1.0}; m = mueve(cfg, f"{a}_p{k}.o3d", v); n = m[:3, :3] @ punta + m[:3, 3]
            if corre: assert n[1] < punta[1] - .8 and abs(n[0] - punta[0]) < .1 and n[0] * lado > punta[0] * lado, (a, k, punta, n)
            else:
                ang = math.radians(gr); fin = np.array(h) + la * np.array([lado * math.sin(ang), -math.cos(ang), 0]); assert n[0] * lado > punta[0] * lado + .5 * la and np.linalg.norm((n - fin)[:2]) < .16, (a, k, "abre", punta, n, fin)
            g = mueve(cfg, f"{a}_p{k}.o3d", {}); assert np.allclose(g, np.eye(4)), (a, k)
        W, _ = lee(os.path.join(D, "model", a + "_volante.o3d")); m = mueve(cfg, a + "_volante.o3d", {"Axle_Steering_0_L": .06}); X = W @ m[:3, :3].T + m[:3, 3]; aro = np.linalg.norm(W - np.median(W, 0), axis=1); aro = W[aro > .8 * np.percentile(aro, 98)]; d = cKDTree(X).query(aro)[0]; assert np.percentile(d, 90) < .048 and np.linalg.norm(X - W, axis=1).max() > .1, (a, "volante", np.percentile(d, 90))
        for e in range(2):
            R, _ = lee(os.path.join(D, "model", f"{a}_r{e}R.o3d")); m = mueve(cfg, f"{a}_r{e}R.o3d", {f"Wheel_Rotation_{e}_R": 1.0}); X = R @ m[:3, :3].T + m[:3, 3]; assert abs(X[:, 2].min()) < .012 and np.allclose(X.mean(0), R.mean(0), atol=.03), (a, "rueda"); top = R[:, 2].argmax(); assert X[top, 1] > R[top, 1] + .1, (a, "la rueda gira al reves")
        G = [f for f in os.listdir(os.path.join(D, "model")) if re.match(a + r"_g\d_\d\.o3d", f)]; assert len(G) == len(c["asiento"]) + 1, (a, G)
        for f in G: Q, _ = lee(os.path.join(D, "model", f)); assert Q[:, 2].max() < alto - .02, (a, f, "la cabeza en el techo", Q[:, 2].max(), alto); assert np.abs(Q[:, 0]).max() < c["ancho"] / 2 - .04, (a, f, "el codo afuera")


def catalogo():
    C = []
    for l in [l for f in ("catalogo.txt", "catalogo_servicio.txt") for l in open(os.path.join(D, f), encoding="utf-8").read().splitlines()[1:]]:
        p = l.split()
        if p[0] == "coche": q = [float(x) for x in p[3:]]; C.append(dict(a=p[1][:-4], ancho=q[0], largo=q[1], clase=p[2], alto=q[2], tris=q[-4:], asiento=[], puerta=[]))
        elif p[0] in ("asiento", "puerta"): C[-1][p[0]].append([float(x) for x in p[1:]])
    return C


if __name__ == "__main__":
    C = catalogo(); hay = {os.path.relpath(os.path.join(d, f), D).replace(os.sep, "/") for d, _, fs in os.walk(D) for f in fs}; peso = sum(os.path.getsize(os.path.join(D, f)) for f in hay); lista = {l.split(" ", 3)[3]: int(l.split()[2]) for l in open(os.path.join(D, "version.txt")) if l.startswith("+")}; lista = {k.strip(): v for k, v in lista.items()}
    assert set(lista) == hay - {"version.txt"} and all(os.path.getsize(os.path.join(D, k)) == v for k, v in lista.items()), "version.txt no coincide: volver a correr genera.py"
    for f in sorted(hay):
        if f.endswith((".cfg", ".ovh", ".sco", ".cti", "catalogo.txt", "catalogo_servicio.txt", "creditos.txt")):
            t = open(os.path.join(D, f), encoding="cp1252").read(); mal = set(re.findall(r"[a-z]+", (t + " " + f).lower())) & set(MARCAS); assert not mal, (f, mal)
            for m in re.findall(r"^(\w+\.(?:o3d|wav))\s*$", t, re.M): assert any(m == h.split("/")[-1] for h in hay), (f, "falta", m)
            if f.startswith("model/"): var = set(re.findall(r"^(coche_\w+|serv_[a-zA-Z_]+)\s*$", t, re.M)) - {"coche_pintura", "coche_gente", "serv_camion", "serv_recolectores", "serv_ambulancias", "serv_patrulleros", "serv_taxis"}; decl = {v for q in ("coche", "serv") for v in open(os.path.join(D, f"script/{q}_varlist.txt")).read().split()}; assert var <= decl, (f, var - decl)
    for c in C:
        assert all(x <= y for x, y in zip(c["tris"], (13000, 3250, 1960, 340) if c["a"] in SERVICIO else (13000, 3200, 1000, 300))), c
    # (al peso, 2 MB mas: los rotulos, las balizas, las sirenas y los cuatro tachos)
    # (los camiones son de otra hechura: los controla arma_servicio.py --control)
    movimientos([c for c in C if c["clase"] != "recolector"]); assert peso < 1.45e6 * len(C) + 3e6, peso; print(f"{len(C)} coches, {len(hay)} archivos, {peso / 1e6:.1f} MB: nombres, archivos, puertas, volante, ruedas y gente bien")
    if len(sys.argv) > 2:
        import medir
        if not os.path.isfile(sys.argv[2]): sys.exit("primero: python medir.py <Vehicles> " + sys.argv[2])
        O = [(k, r[1].astype(float)) for k, r in np.load(sys.argv[2], allow_pickle=True)["d"].item().items() if r]; print(len(O), "coches de OMSI con que comparar")
        # la prueba de la prueba: uno ajeno, corrido y estirado, tiene que saltar
        Q = O[len(O) // 2][1]; assert comparte(Q * [1.03, .97, 1.05] + [0, .1, .02], Q) > .5 and comparte(np.vstack([propio(C[0]["a"]), Q[:400]]), Q) > PARTE, "la comprobacion no ve una copia"
        n = [c["a"] for c in C]
        with ProcessPoolExecutor(4) as ex: R = [x for g in ex.map(grupo, [(n[i::8], O) for i in range(8)]) for x in g]
        for a, f, k in sorted(R): print(f"  {a}: a lo sumo {100 * f:.2f} % de vertices cerca de uno ajeno")
        assert max(r[1] for r in R) <= PARTE, "MALLA COPIADA: " + str(max(R, key=lambda r: r[1]))
        print("ninguna malla propia comparte vertices con las de OMSI")
