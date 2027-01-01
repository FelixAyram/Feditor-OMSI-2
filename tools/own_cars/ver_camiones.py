"""Los camiones trabajando, con el tacho llevado por las mismas animaciones.  python ver_camiones.py <own_cars> <carpeta>"""
import os, sys
import numpy as np
from PIL import Image
import ver as W, comprueba as K
from ver_serv import *

D, S_ = sys.argv[1:3]; txs = {}
def tx(p): txs[p] = txs.get(p) or texs(("serv_recolectores", *S.ESQ["serv_recolectores"][:2]), p); return txs[p]
def tacho(o, a, M, tapa=0., n=0):
    t = open(f"{D}/{a}.sco", encoding="cp1252").read().replace("\r", "").split("[LOD]\n")[1 + n]
    for b in t.split("[mesh]\n")[1:]: P, N, U, T, m = lee_o3d(f"{D}/model/" + b.split("\n")[0]); q = M @ mueve_(b, {"serv_tapa": tapa}); o.t.append((P @ q[:3, :3].T + q[:3, 3], N @ q[:3, :3].T, U, T, m))
def pieza(a, n, v): t = open(f"{D}/model/{a}.cfg", encoding="cp1252").read().replace("\r", "").split("[mesh]\n"); return mueve_(next(x for x in t if x.startswith(f"{a}_{n}.o3d")), v)
def foto(a, var, vista, bins=(), nivel=0, p="blanco_verde", w=800, h=500):
    o = mallas(D, a, nivel, var)
    for b, M, tapa in bins: tacho(o, b, M, tapa)
    az, el, d, *c = vista; return W.foto(o, tx(p), az, el, d, W=w, H=h, centro=c, fov=34)
def hoja(n, f, k=2): w, h = f[0].size; o = Image.new("RGB", (w * k, h * -(-len(f) // k))); [o.paste(i, (j % k * w, j // k * h)) for j, i in enumerate(f)]; o.save(os.path.join(S_, n), quality=88)

T0 = K.H; A = "recolector_a"
def a240(x, v, dz=0): v0 = {"serv_peine": 0}; return pieza(A, "peine", v) @ T0(t=(x, -4.66 - .365, 0))
def a1100(v): return pieza(A, "peine", v) @ np.linalg.inv(pieza(A, "peine", {"serv_peine": .667})) @ T0(t=(0, -4.66 - .535, 0))
q = (0, 0, 1.5); atras = (0, -4.3, 1.5)
v1 = {"serv_brazo": .0, "serv_carga": .5}; v2 = {"serv_brazo": .45, "serv_carga": .5, "serv_baliza_A": 1}; v3 = {"serv_brazo": 1, "serv_carga": .5, "serv_baliza_B": 1}; v4 = {"serv_peine": .667, "serv_brazo": .95, "serv_carga": .6}
hoja("recolector_a.jpg", [foto(A, {"serv_baliza_A": 1}, (38, 11, 13.5, *q)), foto(A, {"coche_puerta_1": .7}, (62, 14, 13.5, *q)), foto(A, v1, (212, 14, 8, *atras), [("tacho_240", a240(-.42, v1), 0), ("tacho_240", a240(.42, v1), 0)]), foto(A, v2, (235, 14, 8, *atras), [("tacho_240", a240(-.42, v2), .5), ("tacho_240", a240(.42, v2), .5)]), foto(A, v3, (235, 18, 8, *atras), [("tacho_240", a240(-.42, v3), 1), ("tacho_240", a240(.42, v3), 1)]), foto(A, v4, (215, 12, 8, *atras), [("contenedor_1100", a1100(v4), .9)]), foto(A, {"serv_placa": 1, "serv_pala": .3, "serv_carga": .4}, (200, 12, 6.5, *atras)), foto(A, {"serv_porton": 1}, (235, 10, 15, 0, -1, 2.4)), foto(A, {}, (38, 11, 13.5, *q), nivel=1), foto(A, {}, (38, 11, 13.5, *q), nivel=2), foto(A, {}, (38, 11, 13.5, *q), nivel=3), foto(A, {}, (4, 6, 9, 0, 3, 1.4), p="verde")])
C = "recolector_b"; R90 = T0(K.rot("z", 90)); brazo = lambda v: pieza(C, "viga", v)
def a3200(v, s0): return brazo(v) @ np.linalg.inv(brazo({"serv_brazo_sale": s0})) @ T0(t=(1.10 + 2 * s0, 1.80, 0)) @ R90
s0 = .65; l = (1.0, 1.4, 1.7); w1 = {"serv_brazo_sale": s0, "serv_pinza": 1}; w2 = {"serv_brazo_sale": .45, "serv_brazo_sube": .6, "serv_pinza": 1, "serv_baliza_A": 1}; w3 = {"serv_brazo_sale": 0, "serv_brazo_sube": 1, "serv_brazo_vuelca": 1, "serv_pinza": 1, "serv_baliza_B": 1}
hoja("recolector_b.jpg", [foto(C, {}, (38, 11, 14.5, *q)), foto(C, {"serv_carga": .6}, (75, 38, 12, *l)), foto(C, w1, (60, 16, 12, *l), [("contenedor_3200", a3200(w1, s0), 0)]), foto(C, w2, (60, 16, 12, 1, 1.4, 2.2), [("contenedor_3200", a3200(w2, s0), 0)]), foto(C, w3, (55, 16, 14, .5, 1.4, 2.6), [("contenedor_3200", a3200(w3, s0), 1)]), foto(C, {"serv_porton": 1}, (225, 12, 16, 0, -1, 2.4)), foto(C, {}, (38, 11, 14.5, *q), nivel=1), foto(C, {}, (38, 11, 14.5, *q), nivel=2), foto(C, {}, (38, 11, 14.5, *q), nivel=3), foto(C, {}, (270, 8, 14.5, *q), p="blanco_naranja")])
def fila(n, tapa): o = W.Leida(); [tacho(o, b, T0(t=(x, 0, 0)), tapa, n) for b, x in (("cesto_vereda", 2.4), ("tacho_240", 1.75), ("contenedor_1100", .5), ("contenedor_3200", -1.4))]; return o
hoja("tachos.jpg", [W.foto(fila(n, t), tx("blanco_verde"), az, el, 6.2, W=800, H=400, centro=(.2, 0, .75), fov=34) for n, t, az, el in ((0, 0, 20, 14), (0, .9, 20, 32), (0, 0, 200, 14), (2, 0, 20, 14))])
