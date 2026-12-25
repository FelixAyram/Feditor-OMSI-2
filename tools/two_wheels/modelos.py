"""Genera assets/two_wheels: moto, scooter (con y sin caja) y bici (con y sin mochila), con conductor.
Todo propio: mallas, texturas y (extras.py) script y sonidos sintetizados. Necesita numpy y Pillow.
    python modelos.py ../../assets/two_wheels && python extras.py ../../assets/two_wheels
    python ver.py moto moto_rojo "incl=20,man=8"     (dibuja v_moto.png)"""
import math, os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from malla import *

SAL = sys.argv[1] if len(sys.argv) > 1 else "."

# ------------------------------------------------------------------ texturas
GRIS = dict(plastico=(38, 39, 42), goma=(24, 24, 25), metal=(150, 153, 158), cromo=(205, 208, 212), asiento=(30, 30, 33), motor=(92, 95, 100),
            piel=(203, 158, 128), visor=(22, 26, 34), zapato=(34, 30, 28), faro=(238, 240, 232), rojo=(176, 22, 20), ambar=(232, 132, 22), guante=(36, 36, 38),
            reflejo=(226, 226, 214), patente=(224, 226, 224), zapatilla=(196, 198, 202), llanta=(66, 68, 72))


def atlas(col, semilla=1):
    rng = np.random.default_rng(semilla); N = 256; k = N // CELL
    a = np.zeros((N, N, 3), float)
    for name, i in C.items():
        c = np.array(col.get(name, GRIS.get(name, (128, 128, 128))), float); x, y = (i % CELL) * k, (i // CELL) * k
        # (un poco mas oscuro abajo y en los bordes: la sombra de cada pieza sobre si misma)
        v = np.linspace(1.06, 0.86, k)[:, None] * (1 - 0.05 * np.abs(np.linspace(-1, 1, k)) ** 3)[None, :]
        tela = name in ("campera", "pantalon", "remera", "mochila", "asiento", "caja")
        r = rng.normal(0, 0.035 if tela else 0.012, (k, k))
        a[y:y + k, x:x + k] = c * (v + r)[..., None]
        if name == "goma": a[y:y + k:4, x:x + k] *= 0.8
        if name == "patente":
            a[y + 10:y + 22, x + 5:x + 27] = (50, 52, 60); a[y + 12:y + 20:3, x + 7:x + 25] = (224, 226, 224)
        if name == "faro": a[y:y + k, x:x + k:6] *= 0.93
        if name == "motor": a[y:y + k:5, x:x + k] *= 0.62     # aletas
        if name == "pintura": a[y + 13:y + 17, x:x + k] = np.array(col["franja"], float)
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


ropa = [dict(campera=(42, 46, 56), pantalon=(44, 56, 84)), dict(campera=(120, 30, 32), pantalon=(38, 40, 46)), dict(campera=(70, 84, 60), pantalon=(92, 82, 66)), dict(campera=(30, 58, 98), pantalon=(36, 38, 44)),
        dict(campera=(96, 98, 102), pantalon=(40, 52, 80)), dict(campera=(196, 188, 40), pantalon=(36, 38, 42)), dict(campera=(58, 40, 34), pantalon=(52, 62, 88)), dict(campera=(28, 28, 30), pantalon=(74, 76, 82))]
PINT = [("Rojo", (178, 24, 28), (232, 232, 232)), ("Negro", (26, 27, 30), (170, 28, 30)), ("Azul", (22, 58, 138), (226, 230, 236)), ("Blanco", (226, 228, 230), (30, 60, 130)),
        ("Gris", (112, 116, 122), (24, 24, 26)), ("Verde", (30, 92, 58), (220, 214, 170)), ("Naranja", (214, 98, 22), (28, 28, 30)), ("Bordo", (92, 20, 34), (196, 170, 96))]
BICI = [("Verde", (44, 110, 74), (232, 232, 224)), ("Celeste", (92, 158, 188), (240, 240, 240)), ("Negra", (32, 33, 36), (150, 152, 156)), ("Roja", (166, 34, 34), (236, 232, 220)), ("Crema", (214, 200, 166), (96, 70, 46)), ("Azul", (30, 62, 128), (220, 224, 230))]
CAJAS = [(196, 40, 34), (238, 238, 236), (226, 120, 24), (34, 36, 40), (24, 108, 72), (214, 178, 32), (40, 84, 160), (180, 182, 186)]
cascos = [(28, 29, 32), (226, 228, 230), (170, 26, 28), (40, 70, 140), (96, 98, 104), (214, 176, 30), (28, 29, 32), (226, 228, 230)]
pieles = [(203, 158, 128), (168, 120, 88), (222, 180, 150), (124, 84, 60), (203, 158, 128), (188, 140, 108), (222, 180, 150), (168, 120, 88)]


def esquemas(pref, lista):
    out = []
    for i, (n, c, f) in enumerate(lista):
        r = ropa[(i * 3 + len(pref)) % 8]
        col = dict(pintura=c, pintura2=tuple(int(q * 0.72) for q in c), franja=f, casco=cascos[(i * 5 + len(pref)) % 8], piel=pieles[(i + len(pref)) % 8], caja=CAJAS[(i * 3 + 1) % 8], mochila=CAJAS[(i * 5 + 2) % 8],
                   marco=c, remera=tuple(min(255, int(q * 1.2) + 40) for q in r["campera"]), **r)
        fn = f"{pref}_{n.lower()}.png"; os.makedirs(os.path.join(SAL, "texture", pref), exist_ok=True); a = atlas(col, i + 1)
        for q in ([os.path.join(SAL, "texture", fn)] if i == 0 else []) + [os.path.join(SAL, "texture", pref, fn)]: a.save(q, optimize=True)  # (el primero es tambien el de fabrica)
        out.append((n, fn))
    return out


# ------------------------------------------------------------------ piezas comunes
def lados(m, f):
    a = Malla(); f(a); m.suma(a); m.suma(a.espejo())


def rueda(c, R, r, ancho, rayos, finos=False, freno=False, n=22):
    m = Malla(); c = V(c, float)
    m.aro(c, R - r, r, "goma", n, 6, ancho)
    m.aro(c, R - 2 * r - (0.006 if finos else 0.012), 0.007 if finos else 0.016, "cromo" if finos else "llanta", n, 4, ancho * (0.9 if finos else 0.75))
    m.disco(c, 0.022 if finos else 0.05, 0.035 if finos else 0.045, "metal", 8)
    lr = R - 2 * r - 0.004
    for i in range(rayos):
        a = 2 * math.pi * i / rayos
        d = V([0, math.cos(a), math.sin(a)])
        if finos:
            for q in (-1, 1): m.cano([c + V([0.03 * q, 0, 0]) + d * 0.02, c + d * lr], 0.0022, "cromo", 3, (False, False))
        else: m.tubo([(c + d * 0.03, 0.012, 0.022), (c + d * lr, 0.010, 0.014)], "llanta", 6, (False, False), 3.0, (1, 0, 0))
    if freno: m.disco(c + V([-0.055, 0, 0]), 0.115, 0.002, "cromo", 16)
    return m


def cabeza(m, c, casco_abierto=False, bici=False, mira=0.0):
    c = V(c, float)
    if bici:
        m.bola(c, (0.076, 0.092, 0.112), "piel", 10, 8)
        m.bola(c + V([0, -0.012, 0.035]), (0.092, 0.118, 0.098), "casco", 12, 8, lambda d: d[2] > 0.06 + 0.30 * d[1])
        m.bola(c + V([0, 0.092, -0.012]), (0.013, 0.018, 0.02), "piel", 6, 4)
        return
    m.bola(c, (0.122, 0.150, 0.138), "casco", 14, 10, None if not casco_abierto else (lambda d: not (d[1] > 0.42 and d[2] < 0.32)))
    if casco_abierto:
        m.bola(c + V([0, 0.018, -0.01]), (0.092, 0.108, 0.112), "piel", 10, 8)
        m.bola(c + V([0, 0.022, 0.012]), (0.118, 0.143, 0.10), "visor", 12, 8, lambda d: d[1] > 0.5 and -0.05 < d[2] < 0.55)
    else:
        m.bola(c + V([0, 0.006, 0.008]), (0.1235, 0.1525, 0.112), "visor", 16, 12, lambda d: d[1] > 0.45 and -0.28 < d[2] < 0.42)


def torso(m, cad, hom, ancho=0.18, cell="campera", bajo="pantalon"):
    """de la cadera al cuello"""
    a, b = V(cad, float), V(hom, float); d = b - a; atras = V([0, -0.035, 0])
    m.tubo([(a + V([0, 0, -0.07]), 0.135, 0.12), (a, 0.165, 0.135), (a + d * 0.16, 0.158, 0.122)], bajo, 12, arriba=(0, -1, 0))
    m.tubo([(a + d * 0.08, 0.160, 0.126), (a + d * 0.3 + atras, 0.160, 0.120), (a + d * 0.62 + atras, ancho, 0.132), (a + d * 0.88, ancho * 1.02, 0.112), (b, ancho * 0.72, 0.082), (b + unit(d) * 0.045, 0.062, 0.058)], cell, 12, arriba=(0, -1, 0))
    m.huso(b + unit(d) * 0.01, b + unit(d) * 0.075 + V([0, 0.012, 0]), 0.056, 0.053, "piel", 8, False)


def brazo(m, hom, codo, mano, cell="campera", manga=True):
    m.huso(hom, codo, 0.056, 0.044, cell, 8)
    m.huso(codo, mano, 0.044, 0.032, cell if manga else "piel", 8)
    d = unit(V(mano, float) - V(codo, float))
    m.bola(V(mano) + d * 0.03, (0.040, 0.045, 0.036), "guante", 8, 6)


def pie(m, tob, inclina=0.0, cell="zapato", largo=0.19):
    t = V(tob, float); M = rot(inclina, 0, 0)
    q = lambda y, z: t + M @ V([0, y, z])
    m.tubo([(q(-0.075, -0.035), 0.030, 0.028), (q(-0.03, -0.030), 0.040, 0.042), (q(0.06, -0.044), 0.043, 0.030), (q(largo - 0.06, -0.052), 0.040, 0.020), (q(largo - 0.03, -0.054), 0.022, 0.012)], cell, 8, e=2.6)


def pierna(m, cad, rod, tob, cell="pantalon", r=(0.082, 0.056, 0.044), zapato="zapato", inclina=0.0):
    m.huso(cad, rod, r[0], r[1], cell, 9); m.huso(rod, tob, r[1], r[2], cell, 8)
    if zapato == "zapato": m.huso(V(tob) + (V(rod) - V(tob)) * 0.02, V(tob) + (V(rod) - V(tob)) * 0.24, 0.050, 0.054, "zapato", 8, False)
    pie(m, tob, inclina, zapato)


def codo_de(a, b, l1, l2, hacia):
    """la articulacion entre a y b con huesos l1, l2, doblada hacia `hacia`"""
    a, b = V(a, float), V(b, float); d = b - a; L = min(np.linalg.norm(d), (l1 + l2) * 0.999); u = unit(d)
    x = (l1 * l1 - l2 * l2 + L * L) / (2 * L); h = math.sqrt(max(0.0, l1 * l1 - x * x)); w = V(hacia, float); w = unit(w - u * (w @ u))
    return a + u * x + w * h


# ------------------------------------------------------------------ la moto
def moto():
    P = {}
    R = 0.30; fr, tr = V([0, 0.66, R]), V([0, -0.64, R]); eje = V([0, 0.405, 0.94])  # (un punto del eje de direccion)
    P["rueda_d"], P["rueda_t"] = rueda(fr, R, 0.046, 0.045, 5, freno=True), rueda(tr, R, 0.052, 0.055, 5)
    m = Malla()
    m.tubo([((0, 0.335, 0.80), 0.055, 0.060), ((0, 0.27, 0.835), 0.118, 0.098), ((0, 0.12, 0.850), 0.138, 0.108), ((0, -0.04, 0.825), 0.112, 0.082), ((0, -0.115, 0.80), 0.070, 0.050)], "pintura", 14, e=2.5)
    m.tubo([((0, 0.12, 0.945), 0.036, 0.010), ((0, 0.19, 0.945), 0.036, 0.010)], "cromo", 10)
    m.tubo([((0, -0.06, 0.835), 0.085, 0.030), ((0, -0.20, 0.822), 0.135, 0.042), ((0, -0.38, 0.838), 0.140, 0.042), ((0, -0.58, 0.868), 0.120, 0.038), ((0, -0.68, 0.872), 0.075, 0.022)], "asiento", 12, e=2.8)
    m.tubo([((0, -0.10, 0.70), 0.105, 0.080), ((0, -0.30, 0.735), 0.118, 0.080), ((0, -0.55, 0.790), 0.100, 0.055), ((0, -0.78, 0.835), 0.055, 0.032)], "pintura", 12, e=2.6)
    m.tubo([((0, 0.02, 0.62), 0.085, 0.10), ((0, -0.22, 0.63), 0.108, 0.085)], "plastico", 10, e=3.0)
    m.caja((0, 0.06, 0.385), (0.105, 0.165, 0.105), "motor", (4, 0, 0), 0.86)
    lados(m, lambda a: a.tubo([((0.095, 0.03, 0.39), 0.085, 0.085), ((0.135, 0.03, 0.39), 0.070, 0.070)], "metal", 12, (False, True)))
    m.tubo([((0, 0.12, 0.47), 0.080, 0.085), ((0, 0.185, 0.66), 0.078, 0.082), ((0, 0.195, 0.70), 0.055, 0.055)], "motor", 8, e=5.0)
    m.cano([(0, 0.405, 0.90), (0, 0.36, 0.66), (0, 0.27, 0.36), (0, 0.10, 0.262), (0, -0.16, 0.262)], 0.019, "plastico", 6)
    m.cano([(0.045, 0.245, 0.62), (0.07, 0.335, 0.52), (0.09, 0.30, 0.34), (0.115, 0.14, 0.255), (0.135, -0.16, 0.262)], 0.019, "cromo", 7, (False, False))
    m.tubo([((0.137, -0.15, 0.262), 0.022, 0.022), ((0.145, -0.24, 0.275), 0.044, 0.044), ((0.155, -0.66, 0.345), 0.050, 0.050), ((0.156, -0.70, 0.352), 0.034, 0.034)], "cromo", 10)
    lados(m, lambda a: (a.cano([(0.078, -0.10, 0.33), (0.082, -0.68, R)], 0.017, "metal", 6), a.cano([(0.100, -0.50, 0.325), (0.100, -0.36, 0.70)], 0.014, "cromo", 6), a.cano([(0.100, -0.475, 0.40), (0.100, -0.395, 0.61)], 0.027, "plastico", 8),
                        a.cano([(0.09, 0.02, 0.325), (0.20, 0.02, 0.325)], 0.013, "goma", 6), a.cano([(0.11, -0.18, 0.80), (0.10, -0.80, 0.86)], 0.010, "metal", 5),
                        a.cano([(0.05, -0.80, 0.755), (0.135, -0.815, 0.75)], 0.008, "plastico", 5), a.bola((0.155, -0.815, 0.75), (0.026, 0.024, 0.024), "ambar", 8, 6)))
    # guardabarros de atras, patente y luz
    arco = [tr + V([0, math.cos(a), math.sin(a)]) * (R + 0.045) for a in np.radians([68, 95, 122, 148])]
    m.tubo([(q, 0.062, 0.008) for q in arco], "plastico", 8, e=4.0, arriba=(0, 0, 1))
    m.cano([(0, -0.62, 0.80), (0, -0.80, 0.70), (0, -0.885, 0.60)], 0.014, "plastico", 6)
    m.caja((0, -0.895, 0.600), (0.085, 0.004, 0.058), "plastico", (-14, 0, 0), caras={2: "patente"})
    m.tubo([((0, -0.775, 0.795), 0.056, 0.026), ((0, -0.842, 0.795), 0.050, 0.022)], "rojo", 8, e=3.5)
    P["cuerpo"] = m
    f = Malla()
    def horq(a):
        a.cano([fr + V([0.082, 0, 0]), fr + V([0.082, -0.10, 0.26])], 0.026, "metal", 8); a.cano([fr + V([0.082, -0.09, 0.24]), (0.082, 0.395, 0.965)], 0.017, "cromo", 7)
        a.cano([(0.0, 0.385, 1.0), (0.10, 0.375, 1.035), (0.19, 0.315, 1.075), (0.375, 0.225, 1.055)], 0.011, "cromo", 6); a.cano([(0.265, 0.279, 1.068), (0.385, 0.220, 1.054)], 0.018, "goma", 8)
        a.cano([(0.245, 0.289, 1.070), (0.300, 0.330, 1.225)], 0.005, "plastico", 5); a.bola((0.315, 0.335, 1.250), (0.062, 0.016, 0.038), "plastico", 10, 6); a.caja((0.315, 0.318, 1.250), (0.048, 0.002, 0.027), "cromo")
        a.cano([(0.09, 0.455, 0.90), (0.165, 0.455, 0.90)], 0.008, "plastico", 5); a.bola((0.185, 0.455, 0.90), (0.026, 0.024, 0.024), "ambar", 8, 6)
        a.cano([(0.275, 0.320, 1.055), (0.365, 0.290, 1.045)], 0.005, "metal", 4)
    lados(f, horq)
    f.caja((0, 0.39, 0.955), (0.10, 0.040, 0.014), "metal", (22, 0, 0)); f.caja((0, 0.43, 0.80), (0.10, 0.035, 0.014), "metal", (22, 0, 0))
    f.tubo([((0, 0.405, 0.895), 0.055, 0.055), ((0, 0.47, 0.895), 0.088, 0.088), ((0, 0.525, 0.893), 0.090, 0.090)], "plastico", 14, (True, False))
    f.tubo([((0, 0.522, 0.893), 0.084, 0.084), ((0, 0.548, 0.892), 0.055, 0.055)], "faro", 14, (False, True))
    f.tubo([((0, 0.40, 1.01), 0.075, 0.045), ((0, 0.455, 1.015), 0.068, 0.038)], "plastico", 10, e=3)
    arco = [fr + V([0, math.cos(a), math.sin(a)]) * (R + 0.022) for a in np.radians([28, 55, 85, 115, 142])]
    f.tubo([(q, 0.050, 0.007) for q in arco], "pintura", 8, e=4.0)
    P["frente"] = f
    # el conductor
    c = Malla(); cad, hom = (0, -0.20, 0.945), (0, 0.045, 1.435)
    torso(c, cad, hom); cabeza(c, (0, 0.100, 1.603))
    def br(a): h, g = (0.185, 0.02, 1.385), (0.325, 0.215, 1.075); a_ = codo_de(h, g, 0.28, 0.26, (0.8, -0.5, -0.5)); brazo(a, h, a_, g)
    lados(c, br)
    cd, td = (0.085, -0.185, 0.925), (0.158, -0.02, 0.415)
    pierna(c, cd, codo_de(cd, td, 0.42, 0.42, (0.1, 1, 0.2)), td)
    P["conductor"] = c
    i = Malla(); ci, ti = (-0.085, -0.185, 0.925), (-0.158, -0.02, 0.415); pierna(i, ci, codo_de(ci, ti, 0.42, 0.42, (-0.1, 1, 0.2)), ti); P["pierna_marcha"] = i
    q = Malla(); ti = (-0.335, -0.03, 0.128); pierna(q, ci, codo_de(ci, ti, 0.42, 0.42, (-0.3, 1, 0)), ti); P["pierna_parado"] = q
    return dict(piezas=P, eje=eje, cabeceo=-22.0, ruedas=(fr, tr), R=R, caja=(0.76, 2.08, 1.78, 0.0, -0.03, 0.89), masa=0.24, apoyo=-5.0, vaiven=(0.5, 1.3),
                luces=dict(faro=(0, 0.56, 0.893), cola=(0, -0.86, 0.795), gd=(0.185, 0.48, 0.90), gt=(0.155, -0.84, 0.75)))


# ------------------------------------------------------------------ el scooter
def scooter(con_caja):
    P = {}
    R = 0.232; fr, tr = V([0, 0.64, R]), V([0, -0.60, R]); eje = V([0, 0.445, 0.86])
    P["rueda_d"], P["rueda_t"] = rueda(fr, R, 0.050, 0.050, 5, freno=True, n=20), rueda(tr, R, 0.052, 0.058, 5, n=20)
    m = Malla()
    m.tubo([((0, 0.455, 0.36), 0.120, 0.045), ((0, 0.475, 0.52), 0.185, 0.050), ((0, 0.455, 0.70), 0.200, 0.045), ((0, 0.415, 0.90), 0.150, 0.045), ((0, 0.40, 0.955), 0.100, 0.035)], "pintura", 14, e=2.8, arriba=(0, -1, 0))
    m.tubo([((0, 0.42, 0.42), 0.13, 0.03), ((0, 0.40, 0.72), 0.165, 0.030), ((0, 0.375, 0.90), 0.120, 0.025)], "plastico", 10, e=3, arriba=(0, -1, 0))
    m.tubo([((0, 0.46, 0.335), 0.125, 0.050), ((0, 0.32, 0.300), 0.165, 0.045), ((0, 0.05, 0.295), 0.170, 0.045), ((0, -0.08, 0.315), 0.150, 0.055)], "plastico", 10, e=4.5)
    m.tubo([((0, -0.02, 0.44), 0.115, 0.150), ((0, -0.10, 0.52), 0.160, 0.205), ((0, -0.36, 0.60), 0.180, 0.150), ((0, -0.66, 0.68), 0.135, 0.090), ((0, -0.86, 0.72), 0.060, 0.045)], "pintura", 14, e=2.7)
    m.tubo([((0, -0.01, 0.765), 0.090, 0.030), ((0, -0.13, 0.780), 0.150, 0.050), ((0, -0.38, 0.790), 0.155, 0.052), ((0, -0.62, 0.815), 0.125, 0.045), ((0, -0.72, 0.815), 0.075, 0.025)], "asiento", 12, e=2.8)
    m.caja((-0.075, -0.42, 0.275), (0.055, 0.26, 0.070), "motor", (0, 0, 0), 0.8)
    m.tubo([((0.115, -0.30, 0.262), 0.035, 0.035), ((0.140, -0.40, 0.275), 0.055, 0.055), ((0.150, -0.74, 0.320), 0.058, 0.058), ((0.150, -0.78, 0.326), 0.036, 0.036)], "plastico", 10)
    arco = [tr + V([0, math.cos(a), math.sin(a)]) * (R + 0.05) for a in np.radians([110, 135, 160])]
    m.tubo([(q, 0.070, 0.008) for q in arco], "plastico", 8, e=4.0)
    m.caja((0, -0.875, 0.50), (0.085, 0.004, 0.058), "plastico", (-8, 0, 0), caras={2: "patente"})
    m.tubo([((0, -0.82, 0.705), 0.085, 0.032), ((0, -0.885, 0.700), 0.075, 0.026)], "rojo", 10, e=3.2)
    lados(m, lambda a: (a.bola((0.105, -0.845, 0.690), (0.030, 0.034, 0.022), "ambar", 8, 6), a.bola((0.150, 0.495, 0.60), (0.028, 0.022, 0.036), "ambar", 8, 6), a.cano([(0.10, -0.60, 0.835), (0.09, -0.92, 0.865)], 0.010, "metal", 5)))
    m.caja((0, -0.80, 0.868), (0.105, 0.115, 0.008), "metal")
    if con_caja:
        c = V([0, -0.80, 1.085]); h = (0.215, 0.205, 0.205)
        m.caja(c, h, "caja", (0, 0, 0), 0.97); m.caja(c + V([0, 0, 0.215]), (0.213, 0.204, 0.014), "pintura2", (0, 0, 0), 0.94)
        m.caja(c + V([0, 0, -0.10]), (0.2175, 0.2075, 0.022), "reflejo")
    P["cuerpo"] = m
    f = Malla()
    def hor(a):
        a.cano([fr + V([0.080, 0, 0]), fr + V([0.080, -0.07, 0.22])], 0.024, "metal", 8)
        a.cano([(0.09, 0.400, 1.000), (0.20, 0.345, 1.025), (0.350, 0.265, 1.010)], 0.013, "plastico", 6); a.cano([(0.250, 0.318, 1.020), (0.365, 0.258, 1.008)], 0.019, "goma", 8)
        a.cano([(0.205, 0.345, 1.030), (0.265, 0.375, 1.200)], 0.005, "plastico", 5); a.bola((0.285, 0.380, 1.225), (0.060, 0.016, 0.040), "plastico", 10, 6); a.caja((0.285, 0.363, 1.225), (0.046, 0.002, 0.028), "cromo")
    lados(f, hor)
    f.cano([fr + V([-0.08, -0.07, 0.22]), fr + V([0.08, -0.07, 0.22])], 0.026, "metal", 6); f.cano([fr + V([0, -0.075, 0.23]), (0, 0.42, 0.98)], 0.022, "metal", 7)
    f.tubo([((0, 0.345, 0.985), 0.105, 0.045), ((0, 0.40, 1.005), 0.150, 0.068), ((0, 0.475, 0.985), 0.120, 0.060), ((0, 0.505, 0.975), 0.080, 0.045)], "pintura", 12, e=2.6)
    f.tubo([((0, 0.500, 0.975), 0.076, 0.042), ((0, 0.522, 0.972), 0.052, 0.028)], "faro", 12, (False, True), 2.6)
    arco = [fr + V([0, math.cos(a), math.sin(a)]) * (R + 0.030) for a in np.radians([18, 45, 75, 105, 130])]
    f.tubo([(q, w, 0.012) for q, w in zip(arco, (0.045, 0.066, 0.074, 0.070, 0.055))], "pintura", 10, e=3.5)
    P["frente"] = f
    c = Malla(); cad, hom = (0, -0.265, 0.910), (0, -0.125, 1.440)
    torso(c, cad, hom); cabeza(c, (0, -0.080, 1.606), True)
    def br(a): h, g = (0.185, -0.135, 1.385), (0.315, 0.235, 1.040); brazo(a, h, codo_de(h, g, 0.285, 0.265, (0.7, -0.3, -0.8)), g)
    lados(c, br)
    cd, td = (0.085, -0.245, 0.890), (0.110, 0.215, 0.405)
    pierna(c, cd, codo_de(cd, td, 0.42, 0.42, (0.15, 0.6, 1)), td)
    P["conductor"] = c
    i = Malla(); ci, ti = (-0.085, -0.245, 0.890), (-0.110, 0.215, 0.405); pierna(i, ci, codo_de(ci, ti, 0.42, 0.42, (-0.15, 0.6, 1)), ti); P["pierna_marcha"] = i
    q = Malla(); ti = (-0.325, 0.03, 0.128); pierna(q, ci, codo_de(ci, ti, 0.42, 0.42, (-0.3, 1, 0)), ti); P["pierna_parado"] = q
    return dict(piezas=P, eje=eje, cabeceo=-22.0, ruedas=(fr, tr), R=R, caja=(0.72, 1.90 if not con_caja else 1.95, 1.78, 0.0, -0.06, 0.89), masa=0.22, apoyo=-5.0, vaiven=(0.6, 1.3),
                luces=dict(faro=(0, 0.53, 0.972), cola=(0, -0.90, 0.70), gd=(0.150, 0.52, 0.60), gt=(0.105, -0.88, 0.69)))


# ------------------------------------------------------------------ la bici
BB, MANI, MUSLO, CANILLA = V([0, -0.05, 0.29]), 0.17, 0.44, 0.44
CAD = V([0.082, -0.225, 0.985])


def tobillo(phi):
    """el tobillo derecho con el plato en phi (0: pedal adelante, girando hacia adelante)"""
    a = math.radians(phi); p = BB + V([0.0, math.cos(a), -math.sin(a)]) * MANI
    return p + V([0, -0.075, 0.082 + 0.012 * math.sin(a)])


def pata(phi):
    t = tobillo(phi); c = V([0, CAD[1], CAD[2]]); r = codo_de(c, t, MUSLO, CANILLA, (0, 1, 0.3))
    ang = lambda d: math.degrees(math.atan2(d[1], d[2]))
    return ang(r - c), ang(t - r), r, t


def curvas():
    m0, c0, _, _ = pata(0); M, K = [], []
    vuelta = lambda a: (a + 180) % 360 - 180
    for phi in range(0, 361, 15):
        m, c, _, _ = pata(phi % 360); dm = vuelta(m - m0); M.append((phi, dm)); K.append((phi, vuelta(vuelta(c - c0) - dm)))
    # el pie: casi derecho, la punta un poco abajo cuando sube por atras
    F = [(phi, vuelta(-m - c + 14 * max(0.0, math.sin(math.radians(phi - 200))))) for (phi, m), (_, c) in zip(M, K)]
    return M, K, F


def bici(mochila):
    P = {}
    R = 0.34; fr, tr = V([0, 0.60, R]), V([0, -0.50, R]); eje = V([0, 0.375, 0.86])
    P["rueda_d"], P["rueda_t"] = rueda(fr, R, 0.019, 0.019, 12, True, n=26), rueda(tr, R, 0.019, 0.019, 12, True, n=26)
    m = Malla(); cu = V([0, 0.368, 0.88]); cd = V([0, 0.408, 0.765]); s0 = V([0, -0.215, 0.80])
    m.cano([cu, cd], 0.021, "marco", 8); m.cano([(0, 0.372, 0.855), s0 + V([0, 0, -0.03])], 0.0155, "marco", 8); m.cano([(0, 0.400, 0.785), BB], 0.0175, "marco", 8); m.cano([BB, s0], 0.0155, "marco", 8)
    m.cano([s0, (0, -0.248, 0.925)], 0.013, "cromo", 6)
    m.tubo([((0, -0.115, 0.940), 0.020, 0.012), ((0, -0.20, 0.944), 0.034, 0.018), ((0, -0.30, 0.950), 0.082, 0.026), ((0, -0.365, 0.955), 0.070, 0.020)], "asiento", 10, e=2.4)
    lados(m, lambda a: (a.cano([BB + V([0.02, 0, 0]), tr + V([0.052, 0, 0])], 0.0095, "marco", 5), a.cano([s0 + V([0.012, 0, -0.03]), tr + V([0.052, 0, 0])], 0.0085, "marco", 5),
                        a.cano([(0.055, -0.27, 0.735), (0.055, -0.66, 0.725)], 0.006, "metal", 4), a.cano([(0.055, -0.60, 0.725), tr + V([0.055, -0.01, 0.01])], 0.005, "metal", 4)))
    for y in (-0.36, -0.46, -0.56, -0.66): m.cano([(-0.055, y, 0.73), (0.055, y, 0.73)], 0.005, "metal", 4)
    arco = [tr + V([0, math.cos(a), math.sin(a)]) * (R + 0.022) for a in np.radians([40, 65, 90, 115, 140, 165])]
    m.tubo([(q, 0.026, 0.004) for q in arco], "marco", 6, e=3.5)
    m.caja((0, -0.690, 0.665), (0.030, 0.010, 0.020), "rojo"); m.cano([BB - V([0.045, 0, 0]), BB + V([0.045, 0, 0])], 0.022, "metal", 8)
    m.disco(tr + V([0.040, 0, 0]), 0.042, 0.004, "metal", 12)
    # cadena
    lados_c = [BB + V([0.055, 0, 0.092]), tr + V([0.044, 0, 0.042])], [BB + V([0.055, 0, -0.092]), tr + V([0.044, 0, -0.042])]
    for a, b in lados_c: m.cano([a, b], 0.004, "plastico", 4)
    P["cuerpo"] = m
    f = Malla()
    def hor(a):
        a.cano([cd + V([0.012, 0.005, -0.03]), cd + V([0.050, 0.030, -0.09]), fr + V([0.052, 0, 0])], 0.0105, "marco", 6)
        a.cano([(0, 0.350, 1.035), (0.09, 0.350, 1.050), (0.20, 0.300, 1.070), (0.290, 0.195, 1.060)], 0.010, "cromo", 6); a.cano([(0.235, 0.259, 1.066), (0.297, 0.187, 1.059)], 0.016, "goma", 8)
        a.cano([(0.215, 0.300, 1.055), (0.275, 0.235, 1.040)], 0.004, "metal", 4)
    lados(f, hor); f.cano([cu, (0, 0.352, 0.985), (0, 0.350, 1.040)], 0.013, "cromo", 6)
    arco = [fr + V([0, math.cos(a), math.sin(a)]) * (R + 0.022) for a in np.radians([25, 50, 75, 100, 125, 150])]
    f.tubo([(q, 0.026, 0.004) for q in arco], "marco", 6, e=3.5)
    f.tubo([((0, 0.40, 0.955), 0.028, 0.028), ((0, 0.455, 0.955), 0.036, 0.036)], "cromo", 10)
    f.tubo([((0, 0.454, 0.955), 0.032, 0.032), ((0, 0.466, 0.955), 0.020, 0.020)], "faro", 10, (False, True))
    P["frente"] = f
    k = Malla()
    k.disco(BB + V([0.055, 0, 0]), 0.094, 0.003, "metal", 20)
    k.cano([BB + V([0.070, 0, 0]), BB + V([0.082, MANI, 0])], 0.011, "cromo", 6); k.cano([BB - V([0.070, 0, 0]), BB - V([0.082, MANI, 0])], 0.011, "cromo", 6)
    k.caja(BB + V([0.128, MANI, 0]), (0.042, 0.045, 0.011), "plastico"); k.caja(BB - V([0.128, MANI, 0]), (0.042, 0.045, 0.011), "plastico")
    P["plato"] = k
    c = Malla(); cad, hom = (0, -0.235, 1.005), (0, 0.035, 1.470)
    torso(c, cad, hom, 0.172, "remera" if not mochila else "campera"); cabeza(c, (0, 0.095, 1.632), bici=True)
    def br(a): h, g = (0.178, 0.01, 1.420), (0.275, 0.215, 1.080); brazo(a, h, codo_de(h, g, 0.27, 0.25, (0.8, -0.5, -0.4)), g, "remera" if not mochila else "campera", bool(mochila))
    lados(c, br)
    if mochila:
        M = rot(-26, 0, 0); q = V([0, -0.345, 1.335])
        c.caja(q, (0.20, 0.165, 0.215), "mochila", (-26, 0, 0), 0.98); c.caja(q + M @ V([0, 0, -0.10]), (0.2025, 0.1675, 0.018), "reflejo", (-26, 0, 0)); c.caja(q + M @ V([0, 0, 0.219]), (0.197, 0.162, 0.010), "plastico", (-26, 0, 0), 0.95)
        lados(c, lambda a: a.cano([(0.10, -0.12, 1.475), (0.115, 0.055, 1.445), (0.12, 0.075, 1.30), (0.13, -0.05, 1.12)], 0.016, "plastico", 5))
    P["conductor"] = c
    _, _, r, t = pata(0); x = V([1, 0, 0])
    ca, ro, to = CAD, r + x * 0.105, t + x * 0.118
    a = Malla(); a.huso(ca, ro, 0.078, 0.054, "pantalon", 9); P["muslo_d"], P["muslo_i"] = a, a.espejo()
    b = Malla(); b.huso(ro, to, 0.053, 0.036, "pantalon", 8); P["canilla_d"], P["canilla_i"] = b, b.espejo()
    z = Malla(); pie(z, to, 0, "zapatilla"); P["pie_d"], P["pie_i"] = z, z.espejo()
    q = Malla(); ci, ti = (-0.082, -0.225, 0.985), (-0.27, -0.10, 0.165)
    pierna(q, ci, codo_de(ci, ti, MUSLO, CANILLA, (-0.3, 1, 0)), ti, "pantalon", (0.078, 0.054, 0.036), "zapatilla"); P["pierna_parado"] = q
    return dict(piezas=P, eje=eje, cabeceo=-19.0, ruedas=(fr, tr), R=R, caja=(0.64, 1.80, 1.80, 0.0, 0.05, 0.90), masa=0.095, apoyo=-7.0, vaiven=(1.7, 2.6), rodilla=r, tobillo=t,
                luces=dict(faro=(0, 0.47, 0.955), cola=(0, -0.70, 0.665)))


# ------------------------------------------------------------------ archivos
def anim(pre, clase, var, k):
    return "[newanim]\n" + "".join(f"{a}\n" + "".join(f"{x:.5g}\n" for x in (b if isinstance(b, (tuple, list, np.ndarray)) else [b])) for a, b in pre) + f"{clase}\n{var}\n{k:.6g}\n\n"


INCL = anim([("origin_trans", (0, 0, 0)), ("origin_rot_z", 90)], "anim_rot", "dosruedas_inclina", 1)
GR = 57.29578


def luz(pos, adelante, col, tam, var, f):
    return "[light_enh_2]\n" + "\n".join(f"{v:.5g}" for v in (*pos, 0, 1 if adelante else -1, 0, 0, 0, 1, 0, 0, *col, tam, 220, 250)) + f"\n{var}\n{f}\n0.1\n1\n1\n0.04\n\n"


def escribe(nombre, d, pref, esq, pref_piezas, bici_):
    base = esq[0][1]; tot = [0, 0]; g = d["ruedas"]; L = d["luces"]; cfg = []
    cfg.append(f"Modelo propio del editor (Feditor), generado: {nombre}\n\n[VFDmaxmin]\n-1\n-1.4\n-0.1\n1\n1.4\n2.1\n\n[CTC]\nColorscheme\nTexture\\{pref}\n0\n\n[CTCTexture]\nfarbschema_{pref}\n{base}\n\n[LOD]\n0.01\n\n")
    direc = anim([("origin_trans", d["eje"]), ("origin_rot_x", d["cabeceo"]), ("origin_rot_y", 90)], "anim_rot", "dosruedas_manubrio", 1)
    giro = lambda c, eje: anim([("origin_trans", c)], "anim_rot", f"Wheel_Rotation_{eje}_L", GR)
    A = dict(cuerpo="", conductor="", frente=direc, rueda_d=giro(g[0], 0) + direc, rueda_t=giro(g[1], 1))
    if bici_:
        A["plato"] = anim([("origin_trans", BB)], "anim_rot", "dosruedas_pedal", 1)
        for s, x in (("d", 1), ("i", -1)):
            cad = V([0, CAD[1], CAD[2]]); mu = anim([("origin_trans", cad)], "anim_rot", f"dosruedas_muslo_{s}", 1)
            A["muslo_" + s] = mu; A["canilla_" + s] = ca = anim([("origin_trans", d["rodilla"])], "anim_rot", f"dosruedas_canilla_{s}", 1) + mu
            A["pie_" + s] = anim([("origin_trans", d["tobillo"])], "anim_rot", f"dosruedas_pie_{s}", 1) + ca
        A["pierna_parado"] = ""
    else: A["pierna_marcha"] = A["pierna_parado"] = ""
    vis = dict(pierna_parado=1, pierna_marcha=0, muslo_i=0, canilla_i=0, pie_i=0)
    for k, m in d["piezas"].items():
        fn = f"{pref_piezas.get(k, pref)}_{k}.o3d"
        a, b = m.guarda(os.path.join(SAL, "model", fn), base); tot[0] += a; tot[1] += b
        cfg.append(f"[mesh]\n{fn}\n\n[matl]\n{base}\n0\n\n" + (f"[visible]\ndosruedas_parado\n{vis[k]}\n\n" if k in vis else "") + A[k] + INCL)
        if k == "frente":
            cfg.append(luz(L["faro"], True, (255, 246, 222), 0.16 if not bici_ else 0.07, "AI_Light", 1))
            if "gd" in L and pref == "moto":
                for q, s in ((1, "R"), (-1, "L")): cfg.append(luz((q * L["gd"][0], *L["gd"][1:]), True, (255, 150, 10), 0.07, f"dosruedas_guino_{s}", 0.8))
        if k == "cuerpo":
            cfg.append(luz(L["cola"], False, (255, 14, 8), 0.10 if not bici_ else 0.05, "AI_Light", 0.6))
            if not bici_: cfg.append(luz(L["cola"], False, (255, 14, 8), 0.16, "AI_Brakelight", 1))
            if "gt" in L:
                for q, s in ((1, "R"), (-1, "L")): cfg.append(luz((q * L["gt"][0], *L["gt"][1:]), False, (255, 150, 10), 0.07, f"dosruedas_guino_{s}", 0.8))
                if pref != "moto":
                    for q, s in ((1, "R"), (-1, "L")): cfg.append(luz((q * L["gd"][0], *L["gd"][1:]), True, (255, 150, 10), 0.07, f"dosruedas_guino_{s}", 0.8))
    txt = lambda p, s: open(os.path.join(SAL, p), "w", encoding="cp1252", newline="\r\n").write(s)
    txt(f"model/{nombre}.cfg", "".join(cfg))
    sonido = "bici" if bici_ else pref; largo = {"moto": "Moto", "scooter": "Scooter", "scooter_reparto": "Scooter de reparto", "bici": "Bicicleta", "bici_reparto": "Bicicleta de reparto"}[nombre]
    ejes = "".join(f"[newachse]\nachse_long\n{q[1]:.3f}\nachse_maxwidth\n0.3\nachse_minwidth\n0.1\nachse_raddurchmesser\n{2 * d['R']:.3f}\nachse_feder\n30\nachse_maxforce\n12\nachse_daempfer\n3\nachse_antrieb\n{k}\nachse_inertia_inv\n0.03\n\n" for k, q in enumerate(g))
    txt(f"{nombre}.ovh", f"Modelo propio del editor (Feditor)\n\n[registration_free]\n\n[friendlyname]\nFeditor\n{largo}\n{esq[0][0]}\n\n[ai_veh_type]\n0\n\n[model]\nmodel\\{nombre}.cfg\n\n[sound]\nsound\\{sonido}.cfg\n\n"
        "[varnamelist]\n1\nscript\\dosruedas_varlist.txt\n\n[script]\n1\nscript\\dosruedas.osc\n\n[constfile]\n1\n" + f"script\\{sonido}_constfile.txt\n\n[mass]\n{d['masa']}\n\n[momentofintertia]\n0.1\n0.05\n0.1\n\n"
        "[boundingbox]\n" + "\n".join(f"{v:.3f}" for v in d["caja"]) + f"\n\n[schwerpunkt]\n0.6\n\n[rollwiderstand]\n60\n\n[rot_pnt_long]\n{g[1][1]:.3f}\n\n[inv_min_turnradius]\n0.45\n\n[ai_deltaheight]\n0\n\n" + ejes +
        "[add_camera_driver]\n0\n0.1\n1.62\n0\n50\n0\n0\n\n[set_camera_std]\n0\n\n[set_camera_outside_center]\n0\n0\n0.9\n")
    print(nombre, "vertices", tot[0], "triangulos", tot[1])
    return tot


def cti(pref, esq):
    open(os.path.join(SAL, "texture", pref, f"{pref}.cti"), "w", encoding="cp1252", newline="\r\n").write("".join(f"[item]\n{n}\nfarbschema_{pref}\n{f}\n\n" for n, f in esq))


if __name__ == "__main__":
    for d in ("model", "texture", "script", "sound"): os.makedirs(os.path.join(SAL, d), exist_ok=True)
    em, es, eb = esquemas("moto", PINT), esquemas("scooter", PINT[::-1][:6]), esquemas("bici", BICI)
    for p, e in (("moto", em), ("scooter", es), ("bici", eb)): cti(p, e)
    D = dict(moto=moto(), scooter=scooter(False), scooter_reparto=scooter(True), bici=bici(False), bici_reparto=bici(True))
    escribe("moto", D["moto"], "moto", em, {}, False)
    escribe("scooter", D["scooter"], "scooter", es, {}, False)
    escribe("scooter_reparto", D["scooter_reparto"], "scooter", es, {"cuerpo": "reparto"}, False)
    escribe("bici", D["bici"], "bici", eb, {}, True)
    escribe("bici_reparto", D["bici_reparto"], "bici", eb, {"conductor": "reparto"}, True)
    M, K, F = curvas()
    curva = lambda n, q: f"[newcurve]\n{n}\n" + "".join(f"[pnt]\n{a}\n{b:.3f}\n" for a, b in q) + "\n"
    for p in ("moto", "scooter", "bici"):
        d = D[p]; b = p == "bici"
        s = "".join(f"[const]\n{n}\n{v}\n\n" for n, v in (("dosruedas_bici", int(b)), ("dosruedas_apoyo", d["apoyo"]), ("dosruedas_vaiven", d["vaiven"][0]), ("dosruedas_ritmo", d["vaiven"][1])))
        marchas = [(0, .32), (6, .42), (17, .95), (18, .58), (31, .98), (32, .66), (47, 1.0), (48, .74), (66, 1.0), (67, .80), (110, 1.12)] if p == "moto" else [(0, .34), (6, .62), (18, .80), (50, .92), (90, 1.12)]
        open(os.path.join(SAL, "script", f"{p}_constfile.txt"), "w", encoding="cp1252", newline="\r\n").write(s + curva("dosruedas_giros", marchas) + curva("dosruedas_muslo", M) + curva("dosruedas_canilla", K) + curva("dosruedas_pie", F))
    import pickle, tempfile; pickle.dump(dict(D=D, M=M, K=K, F=F), open(os.path.join(tempfile.gettempdir(), "dosruedas.pkl"), "wb"))  # (para ver.py)
