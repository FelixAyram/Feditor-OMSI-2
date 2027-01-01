"""Ambulancia, patrulleros y taxi: un coche del pack (autos.py) con su equipo encima. Dentro de Blender, lo llama servicio.py"""
import copy, math, os
import numpy as np
from forma import *
from importa import Sopa, NADA, arbol, tiro, de_malla, paleta
import importa as I_, blender_coches as B, autos
import rects as X

V_ = lambda q: np.asarray(q, float)
def uvr(n, U=(.5, .5), T=1024, D=None):
    """de 0..1 dentro del rectangulo n a la textura"""
    x, y, w, h = (D or X.R)[n]; W, H = (T, T) if D is None else (512, 256); m = 1.5; U = np.asarray(U, float); return (np.array([x + m, y + m]) + U * [w - 2 * m, h - 2 * m]) / [W, H]


def pinta(P, T, n, mat=SERV, D=None):
    """cada cara con el dibujo n entero, segun hacia donde mira; -> Sopa de caras planas"""
    C = V_(P)[np.asarray(T, int)]; g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); ok = np.linalg.norm(g, axis=1) > 1e-9; C, g = C[ok], unit(g[ok]); a, b = C.min((0, 1)), C.max((0, 1)); q = (C - a) / np.maximum(b - a, 1e-6); U = np.zeros(C.shape[:2] + (2,)); e = np.abs(g).argmax(1)
    for i, (h, v) in enumerate(((1, 2), (0, 2), (0, 1))):
        m = e == i; u = q[m][..., h]; s = g[m][:, i]
        if i == 0: u = np.where(s[:, None] > 0, u, 1 - u)                                       # (lado derecho visto de afuera: hacia adelante a la derecha)
        elif i == 1: u = np.where(s[:, None] > 0, 1 - u, u)
        U[m] = np.stack([u, 1 - q[m][..., v]], -1)
    return Sopa(C, np.repeat(g[:, None], 3, 1), uvr(n, U, D=D), np.full(len(C), mat))


def bulto(c, h, n, bisel=0., incl=0., mat=SERV, D=None): return pinta(*caja(c, h, bisel, incl), n, mat, D)


def calco(b, l, y0, y1, z0, z1, n, k=(6, 2), sale=.006, eje=0):
    """un rotulo pegado a la chapa: tiros de costado (eje 0, lado l) o de atras (eje 1)"""
    G = np.zeros((k[0] + 1, k[1] + 1, 3)); ok = True
    for i, y in enumerate(np.linspace(y0, y1, k[0] + 1)):
        for j, z in enumerate(np.linspace(z0, z1, k[1] + 1)):
            o, d = ((l * 3, y, z), (-l, 0, 0)) if eje == 0 else ((y, l * 6, z), (0, -l, 0)); p = tiro(b, o, d, 9.); ok &= p is not None; G[i, j] = (p if p is not None else V(o) * 0) - V(d) * sale
    if not ok: return NADA()
    P, T = rejilla(G); C = P[T]; g = np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0]); m = g[:, eje] * l < 0; U = uvs(k[0] + 1, k[1] + 1); der = (l > 0) if eje == 0 else (l < 0); U = U if der else U * [-1, 1] + [1, 0]; C, U = C.copy(), U[T].copy(); C[m], U[m] = C[m][:, ::-1], U[m][:, ::-1]; n_ = unit(np.cross(C[:, 1] - C[:, 0], C[:, 2] - C[:, 0])); return Sopa(C, np.repeat(n_[:, None], 3, 1), uvr(n, U), np.full(len(C), SERV))


def techo(b, x, y): p = tiro(b, (x, y, 5), (0, 0, -1), 9.); return p[2]


def barra(b, y, ancho, colores, z=None):
    """la barra de luces de techo -> (fijo, {A, B}); colores (izquierda, derecha)"""
    z = (techo(b, 0, y) if z is None else z) + .055; f = bulto((0, y, z), (ancho / 2, .13, .018), "negro", .008).mas(bulto((0, y, z + .055), (.10, .12, .040), "gris_osc", .012)); [f := f.mas(bulto((s * ancho * .36, y, z - .035), (.03, .06, .030), "gris_osc")) for s in (-1, 1)]; o = {}
    for v, s, c in (("A", -1, colores[0]), ("B", 1, colores[1])): w = (ancho / 2 - .11) / 2; o[v] = bulto((s * (.105 + w), y, z + .058), (w, .125, .042), c, .018, mat=BALIZA, D=X.B)
    return f, o, z + .058


def sobretecho(b, y0, y1, alto, cara, hw):
    """el techo alto de la ambulancia: una caja redondeada apoyada en el techo, con la frente echada atras"""
    Y = [y0, y0 + .06, y0 + .25, .5 * (y0 + y1), y1 - cara, y1 - .12, y1]; H = [.72, .90, 1, 1, 1, .42, .06]; A = [.90, .96, 1, 1, .99, .94, .90]; G = []
    for y, h, a in zip(Y, H, A):
        w = hw * a; zb = [techo(b, x * w * .97, min(max(y, y0 + .10), y1 - .03)) - .035 for x in (-1, -.5, 0, .5, 1)]; t = max(zb) + alto * h; q = .10 * min(1, h * 1.5); G.append([(-w, y, min(zb) - .05), (-w * .975, y, t - q), (-w * .90, y, t - q * .25), (-w * .80, y, t), (0, y, t + .015 * h), (w * .80, y, t), (w * .90, y, t - q * .25), (w * .975, y, t - q), (w, y, min(zb) - .05)])
    G = V_(G); P, T = rejilla(G); k = G.shape[1]; n = len(G); tap = [(0, j, j + 1) for j in range(1, k - 1)] + [((n - 1) * k, (n - 1) * k + j, (n - 1) * k + j + 1) for j in range(1, k - 1)]; m = Malla(); m.pon(P, np.concatenate([T, tap]), PINTURA, afuera=lambda c: np.column_stack([c[:, 0] * .3, np.clip(c[:, 1], y0 + .3, y1 - .5), np.full(len(c), G[..., 2].mean() - .2)]), filo=35); P, N, U, T, M = m.arma(); return Sopa(P[T], N[T], U[T], M)


# archivo nuevo: (coche de base, clase, nombres, colores de barra, precio)
LISTA = dict(ambulancia_a=("furgo_a", "ambulancia", "Ambulancia", "Ambulance", 62000), patrullero_a=("sedan_c", "patrullero", "Patrullero sedán", "Police saloon", 26000), patrullero_b=("suv_a", "patrullero", "Patrullero todoterreno", "Police SUV", 31000), taxi_b=("sedan_a", "taxi", "Taxi mediano con reloj", "Mid-size metered taxi", 12500))
CARP = dict(ambulancia="serv_ambulancias", patrullero="serv_patrulleros", taxi="serv_taxis")
PROPIAS = "serv_baliza_A serv_baliza_B serv_frente_A serv_frente_B serv_cartel serv_libre serv_trabajo".split()


class Lista(list):
    """la de autos.py, con los de servicio: cada uno usa el numero (la rueda dibujada) de su coche de base"""
    def index(s, t): return next(i for i, a in enumerate(autos.TIPOS) if a.glb == t.glb)


def equipa(t, I):
    """le suma lo suyo a las piezas de importa(); deja en t.luces las mallas con lampara propia y en t.flash sus destellos"""
    PU = I["PU"]; todo = I["fijo"].mas(*PU.values()); b = arbol(todo); ap = {k: arbol(p) for k, p in PU.items()}; fijo = arbol(I["fijo"]); F, L0, t.luces, t.lejos, t.flash = NADA(), NADA(), {}, {}, []; largo = t.largo / 2; h = t.alto
    def pone(q):                                                                                 # (en los niveles 0 y 1, y la silueta en el 2)
        nonlocal F; F = F.mas(q)
    def puerta(j, *a, **w):
        q = calco(ap[j], -1 if j % 2 == 0 else 1, *a, **w); PU[j] = PU[j].mas(q); nonlocal L0; L0 = L0.mas(q); return len(q)
    def luz(v, s, n=None):
        t.luces[v] = t.luces.get(v, NADA()).mas(s); a, z_ = s.C.min((0, 1)), s.C.max((0, 1)); k = s.U.reshape(-1, 2); q = pinta(*caja((a + z_) / 2, (z_ - a) / 2), 'taxi' if v == 'serv_cartel' else 'libre' if v == 'serv_libre' else next(m for m, (x, y, w, h) in X.B.items() if x <= k[:, 0].mean() * 512 < x + w and y <= k[:, 1].mean() * 256 < y + h), BALIZA, X.B); t.lejos[v] = t.lejos.get(v, NADA()).mas(q)
    def flash(v, p, col, tam=.45): t.flash += [(v, V(p), d, col, tam) for d in (1, -1)]
    AZ, RJ, AM = (50, 100, 255), (255, 30, 24), (255, 160, 30)
    if t.clase == "patrullero":
        y = t.hip[0][1] + .02; f, o, z = barra(b, y, 1.12, ("b_azul", "b_azul") if t.archivo.endswith("a") else ("b_azul", "b_rojo")); pone(f); [luz("serv_baliza_" + k, q) for k, q in o.items()]; flash("serv_baliza_A", (-.33, y, z), AZ); flash("serv_baliza_B", (.33, y, z), AZ if t.archivo.endswith("a") else RJ)
        A, C = t.A, t.B; ym = .5 * (max(v[0] for v in A) + min(v[0] for v in C)) - .02; zc = .5 * t.A[-1][1] + .15; an = .37
        for k in (0, 1): n = puerta(k, ym - an, ym + an, zc - .02, zc - .02 + an / 2, "policia"); n or t.avisos.append(f"rotulo {k}")
        if t.puertas == 4:
            ym = .5 * (min(v[0] for v in C) + min(v[0] for v in t.C if v[1] < .6)) + .01
            for k in (2, 3): puerta(k, ym - .20, ym + .20, zc - .0, zc + .19, "movil", k=(4, 2), sale=.014) or t.avisos.append(f"rotulo {k}")
        # (dos lamparas en la parrilla, y el rotulo en la tapa de atras)
        for v, s in (("A", -1), ("B", 1)): p = tiro(b, (s * .30, 6, .56 * t.A[-1][1]), (0, -1, 0), 9.); luz("serv_frente_" + v, bulto(p + [0, .012, 0], (.055, .012, .02), "b_azul", mat=BALIZA, D=X.B)); t.flash.append(("serv_frente_" + v, p + [0, .03, 0], 1, AZ, .16))
    elif t.clase == "ambulancia":
        y1 = t.B[-1][0] + .52; y0 = -largo + .42; hw = max(.5, min(abs(tiro(b, (3, y, h - .12), (-1, 0, 0), 9.)[0]) for y in np.linspace(y0 + .1, y1 - .1, 7)) - .05); ST = sobretecho(b, y0, y1, .40, .42, hw); t.techo = ST; bt = arbol(todo, ST); PINT = ST; F = F.mas(PINT); t.alto = float(ST.C[..., 2].max())
        f, o, z = barra(bt, y1 - .62, 1.30, ("b_azul", "b_rojo")); pone(f); [luz("serv_baliza_" + k, q) for k, q in o.items()]; flash("serv_baliza_A", (-.40, y1 - .62, z), AZ, .5); flash("serv_baliza_B", (.40, y1 - .62, z), RJ, .5)
        zt = t.alto - .20
        for v, s, c, col in (("A", -1, "b_azul", AZ), ("B", 1, "b_rojo", RJ)):
            p = tiro(bt, (s * hw * .72, -6, zt), (0, 1, 0), 9.); luz("serv_baliza_" + ("B" if v == "A" else "A"), bulto(p + [0, -.015, 0], (.10, .02, .045), c, .008, mat=BALIZA, D=X.B)); t.flash.append(("serv_baliza_" + ("B" if v == "A" else "A"), p + [0, -.05, 0], -1, col, .35))
            for y in (y0 + .35, y0 + 1.6): p = tiro(bt, (s * 3, y, zt), (-s, 0, 0), 9.); luz("serv_trabajo", bulto(p + [s * .012, 0, 0], (.016, .10, .035), "b_blanco", mat=BALIZA, D=X.B))
        for l in (-1, 1): pone(calco(bt, l, -2.02, -.68, 1.12, 1.455, "ambulancia", (8, 3), .016)); pone(calco(bt, l, y0 + .35 + .16, y0 + 1.6 - .16, zt - .09, zt + .09, "pulso", (4, 2), .006))
        p = calco(bt, -1, -.36, .36, zt - .12, zt + .06, "ambulancia", (4, 2), .012, eje=1); pone(p)
        # (de adelante va al reves, para leerla en el espejo)
        q = calco(b, 1, -.50, .50, .985 if False else .93, 1.05, "ambulancia", (6, 2), .010, eje=1); q.U[..., 0] = uvr("ambulancia", (1, 0))[0] + uvr("ambulancia", (0, 0))[0] - q.U[..., 0]; pone(q)
    else:
        y = t.hip[0][1] - .05; z = techo(b, 0, y); q = bulto((0, y, z + .085), (.235, .075, .075), "taxi", .012, mat=BALIZA, D=X.B); pone(bulto((0, y, z + .008), (.25, .09, .012), "negro")); luz("serv_cartel", q); t.flash += [("serv_cartel", V([0, y + d * .09, z + .09]), d, (255, 226, 160), .16) for d in (1, -1)]
        ym = .5 * (max(v[0] for v in t.A) + min(v[0] for v in t.B)) - .02; zc = .5 * t.A[-1][1] + .13
        for k in (0, 1): puerta(k, ym - .21, ym + .21, zc, zc + .21, "taxi_puerta", k=(4, 2)) or t.avisos.append(f"rotulo {k}")
        bv = arbol(I["vidrio"]); p = tiro(bv, (.42, t.volante[1] - .0, t.volante[2] + .10), (0, 1, 0), 3.); p = V([.42, t.volante[1] + .33, t.volante[2] + .10]) if p is None else p; q = bulto(p - [0, .07, 0], (.085, .008, .042), "libre", mat=BALIZA, D=X.B); luz("serv_libre", q); pone(bulto((0.10, t.volante[1] + .02, t.volante[2] - .03), (.07, .03, .035), "negro", .006))
    lam = sum(map(len, t.lejos.values())); s0 = len(I["fijo"]) - 0; I["fijo"] = I["fijo"].mas(F); I["propio"] = I["propio"].mas(F); I["m1"] = I_.reduce(I["m1"], len(I["m1"]) - lam - len(F) - len(L0) - 10).mas(F, L0); gr = F[np.linalg.norm(np.cross(F.C[:, 1] - F.C[:, 0], F.C[:, 2] - F.C[:, 0]), axis=1) > .012]
    gr = I_.reduce(gr, 110); I["m2"] = I_.reduce(I["m2"], len(I["m2"]) - lam - len(gr), 50).mas(gr); I["m3"] = I["m3"].mas(I_.reduce(t.techo, 56) if t.clase == "ambulancia" else NADA())
    return I


_importa = B.importa
def importa_serv(t, i, chapa=None):
    clase = t.clase; t.clase = t.clase0; I_.TOPES["total"] = {"ambulancia": 12250, "taxi": 12700}.get(clase, 12500); I_.TOPES["nivel2"] = 1650; I_.TOPES["forro"] = 1950; I = _importa(t, i, chapa); t.clase = clase; t.avisos = []; I = equipa(t, I); I["aviso"] = I["aviso"] + t.avisos; return I


def lista():
    o = Lista()
    for a, (base, clase, es, en, precio) in LISTA.items(): t = copy.copy(next(q for q in autos.TIPOS if q.archivo == base)); t.archivo, t.clase0, t.clase, t.es, t.en, t.precio, t.chapa = a, t.clase, clase, es, en, precio, t.chapa - (1500 if clase == "ambulancia" else 900); o.append(t)
    return o


def uno(t):
    """el coche como los del pack, y al final del .cfg las lamparas, cada una con su variable"""
    B.importa = importa_serv; B.TIPOS = Lista(); B.carpeta = lambda q: CARP[q.clase]; B.sonido = lambda q: {"ambulancia": "serv_ambulancia", "patrullero": "serv_patrulla"}.get(q.clase, "nafta"); s, cu, a, I = B.uno(t); return s, cu, a, I, agrega(t, cu, t.luces, t.flash, t.lejos)


def lampara(var): return f"\n[matl_lightmap]\nserv_baliza_n.dds\n{var}\n"
def agrega(t, cu, luces, flash, lejos={}, anims={}):
    f = os.path.join(B.SAL, "model", t.archivo + ".cfg"); s = open(f, encoding="cp1252").read(); n = 0
    for v, q in luces.items():
        for niv in (0, 1, 2, 3):
            if niv == 3 and "baliza" not in v and "cartel" not in v or niv == 2 and v in ("serv_libre", "serv_trabajo"): continue
            m = q if niv == 0 else lejos.get(v, q); m = m.malla() if isinstance(m, Sopa) else m; nom = f"{t.archivo}_{'m' if niv else ''}{v[5:]}.o3d"; _, tr, tx = o3d(os.path.join(B.SAL, "model", nom), m); cu[niv] += tr; s += f"\n[mesh]\n{nom}\n" + "".join(f"\n[matl]\n{x}\n0\n" + (lampara(v) if x == TEXTURA[BALIZA] else "") for x in tx) + f"\n[visible]\ncoche_nivel\n{niv}\n" + anims.get(v, "")
            if niv < 3: s += "".join(B.luz(p, d, col, tam, w, 1) for w, p, d, col, tam in flash if w == v)
    open(f, "w", encoding="cp1252", newline="\r\n").write(s.replace("\r\n", "\n")); return cu
