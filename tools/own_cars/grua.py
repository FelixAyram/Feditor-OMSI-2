"""La grúa de auxilio: la malla de lightbody_90 (autos.py cuenta de quien son) con su barra ambar. Dentro de Blender, la llama servicio.py
    blender -b --factory-startup -P grua.py -- <own_cars>        (sola)"""
import os, sys
ACA = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, ACA); sys.dont_write_bytecode = True
import numpy as np
from forma import *
from importa import NADA, arbol, tiro
import importa as I_, blender_coches as B, autos, livianos as L

AMBAR = (255, 160, 30)
GRUA = autos.Auto("grua_a", "lightbody_90", "grua", "Grúa de auxilio", "Breakdown truck", ((1.215, .70), (1.215, 1.165)), ((.275, .70), (.275, 1.165)), masa=2700, kw=120, tope=140, precio=38000, color="amarillo_limpio", asientos=2, chapa=4300)


def equipa(t, I):
    """la barra del techo, dos balizas en los postes de la caja y las franjas de atras"""
    b = arbol(I["fijo"].mas(*I["PU"].values())); y = t.hip[0][1] + .10; f, o, z = L.barra(b, y, 1.10, ("b_ambar", "b_ambar")); t.luces, t.lejos, t.flash = {}, {}, []; F = f
    for v, s in (("serv_baliza_A", -1), ("serv_baliza_B", 1)):
        t.luces[v] = o[v[-1]]; t.flash.append((v, V([s * .33, y, z]), 1, AMBAR, .45)); t.flash.append((v, V([s * .33, y, z]), -1, AMBAR, .45)); q = o[v[-1]].C; a, c = q.min((0, 1)), q.max((0, 1)); t.lejos[v] = L.pinta(*caja((a + c) / 2, (c - a) / 2), "b_ambar", BALIZA, L.X.B)
    r = L.calco(b, -1, -.62, .62, .74, .86, "reflect", (6, 1), .012, eje=1); t.avisos = [] if len(r) else ["sin franja atras"]; F = F.mas(r)
    lam = sum(map(len, t.lejos.values())); I["fijo"] = I["fijo"].mas(F); I["propio"] = I["propio"].mas(F); I["m1"] = I_.reduce(I["m1"], len(I["m1"]) - lam - len(F) - 10).mas(F); g = I_.reduce(F, 60); I["m2"] = I_.reduce(I["m2"], len(I["m2"]) - lam - len(g), 50).mas(g)
    return I


# (importada como un todoterreno: con mas triangulos para los bajos, que aca llevan los estribos)
def importa_grua(t, i, chapa=None): I_.TOPES["total"], I_.TOPES["nivel2"] = 12500, 1650; t.clase = "suv"; I = B_importa(t, i, chapa); t.clase = "grua"; I = equipa(t, I); I["aviso"] = I["aviso"] + t.avisos; return I
B_importa = L._importa


class Rueda(list):
    """(de lejos lleva la rueda dibujada de la camioneta)"""
    def index(s, t): return next(i for i, a in enumerate(autos.TIPOS) if a.archivo == "pickup_a")


def todo(ARG):
    if len(ARG) > 1 and "grua_a" not in ARG[1:]: return
    B.importa, B.TIPOS, B.carpeta, B.sonido = importa_grua, Rueda(), lambda q: "serv_gruas", lambda q: "diesel"; s, cu, a, I = B.uno(GRUA); cu = L.agrega(GRUA, cu, GRUA.luces, GRUA.flash, GRUA.lejos); c = s.split("\n"); q = c[0].split(); q[-4:] = [str(cu[n]) for n in range(4)]; c[0] = " ".join(q); open(os.path.join(ARG[0], f"_{a}.txt"), "w", encoding="utf-8").write("servicio\n" + "\n".join(c)); print("COCHE", a, *q[-4:], I["info"], *I["aviso"], f"talla {GRUA.talla:.2f} cadera {np.round(GRUA.hip[0], 2)} volante {np.round(GRUA.volante, 2)}", flush=True)
