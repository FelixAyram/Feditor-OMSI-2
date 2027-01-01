"""Genera assets/two_wheels: motos, scooters, bicis y monopatines electricos con sus conductores. Todo propio: las mallas y las
texturas salen de formulas (forma.py, tintas.py, gente.py, maquinas.py, hornea.py); el script y los sonidos, de extras.py.
    python modelos.py ../../assets/two_wheels [modelo ...]  &&  python lejanos.py ../../assets/two_wheels  &&  python extras.py ../../assets/two_wheels
    python ver.py ../../assets/two_wheels moto foto.png        (lo dibuja, sin el editor)
Necesita numpy, scipy, numba, Pillow, scikit-image, fast-simplification y xatlas.

Cada vehiculo lleva una sola textura (1024, DXT1) por pintura y cuatro niveles de detalle dentro del mismo [LOD], que elige la
variable dosruedas_nivel (two_wheels.rs la pone por el alto en pantalla; sin nadie que la ponga queda 0, el de cerca):
    0  cuerpo, frente, torso, dos ruedas, piernas          1  medio_cuerpo, medio_frente y las piernas de cerca          2  lejos
    3  minimo (lejanos.py lo saca del lejos)"""
import math, os, sys, json, glob
import numpy as np
import maquinas as Q, hornea as Ho
from gente import *

GR = 57.29578
LADO = 1024


# ------------------------------------------------------------------ piezas del .cfg
def anim(pre, var, k):
    return "[newanim]\n" + "".join(f"{a}\n" + "".join(f"{x:.5g}\n" for x in (b if isinstance(b, (tuple, list, np.ndarray)) else [b])) for a, b in pre) + f"anim_rot\n{var}\n{k:.6g}\n\n"


def luz(pos, adelante, col, tam, var, f):
    return "[light_enh_2]\n" + "\n".join(f"{v:.5g}" for v in (*pos, 0, 1 if adelante else -1, 0, 0, 0, 1, 0, 0, *col, tam, 220, 250)) + f"\n{var}\n{f}\n0.1\n1\n1\n0.04\n\n"


ver = lambda var, v: f"[visible]\ndosruedas_{var}\n{v}\n\n"
INCL = anim([("origin_trans", (0, 0, 0)), ("origin_rot_z", 90)], "dosruedas_inclina", 1)
BLANCA, ROJA, AMBAR = (255, 246, 222), (255, 14, 8), (255, 150, 10)


# ------------------------------------------------------------------ los conductores
def arriba(H, K, sx, g, eje, ropa, mujer=False, capucha=False, guante=True, sem=1, largo_=(0.285, 0.29), codo=(0.85, -0.3, -0.85)):
    """torso y brazos: S hombro, E codo, la mano en el puno g. Devuelve lo que va con el torso y lo que va con el manubrio"""
    H, K, g = V(H), V(K), V(g); d, fw, _ = marco(H, K); S = K - d * 0.055 - fw * 0.025 + X * sx; E = codo_de(S, g, *largo_, codo)
    return Pieza().pon(torso(H, K, S, E, ropa, mujer, capucha, sem)), Pieza().par(*antebrazo(E, g, eje, ropa, guante, sem=sem + 1))


def testa(K, H, mira, que, corte="corto", fw=0.060, up=0.158):
    """cabeza con lo que lleve puesto: integral, jet, ciclista, urbano o nada"""
    K, H = V(K), V(H); d, f, _ = marco(H, K); c = K + V(0, 0, 1) * up + V(0, 1, 0) * fw; p = Pieza(); cu = (0, -fw * 1.10, -up)
    if que == "integral": return p.pon(cuello(K, c), integral(c, mira))
    p.pon(cabeza(c, mira, cuello=cu)) if NIVEL[0] < 2 else p.pon(cuerpo(lambda q: elip(c, (0.075, 0.095, 0.115))(q), c - 0.14, c + 0.14, 0.02, 700, piel))
    if que == "jet": p.pon(jet(c, mira), pelo(c, mira, corte, casco=True) if corte == "largo" and NIVEL[0] < 2 else None).par(correas(c, mira))
    elif que in ("ciclista", "urbano"): p.pon(ciclista(c, mira, urbano=que == "urbano"), pelo(c, mira, corte, casco=True) if corte in ("largo", "cola") and NIVEL[0] < 2 else None).par(correas(c, mira))
    else: p.pon(pelo(c, mira, corte))
    return p


def apoyado(x, y, z, incl):
    """un punto del mundo (parado, inclinado `incl` grados: negativo a la izquierda) en las medidas del modelo derecho"""
    a = math.radians(-incl); return V(x * math.cos(a) + z * math.sin(a), y, -x * math.sin(a) + z * math.cos(a))


# ------------------------------------------------------------------ los vehiculos: cada uno arma sus piezas en el nivel que toque
def arma_moto(mochila_):
    def f():
        P = {}; H, K = V(0, -0.215, 0.955), V(0, 0.035 if not mochila_ else 0.0, 1.440 if not mochila_ else 1.455); cu, fr = Q.moto_cuerpo(), Q.moto_frente(); P["rueda_d"], P["rueda_t"] = Q.moto_ruedas()
        ropa = "campera" if not mochila_ else "buzo"; t, man = arriba(H, K, 0.182, Q.M_GRIP, Q.M_GEJE, ropa, capucha=mochila_, sem=3 if mochila_ else 1); t.suma(testa(K, H, -4 if not mochila_ else 0, "integral" if not mochila_ else "jet"))
        if mochila_: d, fw, _ = marco(H, K); m = K - d * 0.235 - fw * 0.185; t.pon(mochila(m, (0.150, 0.085, 0.215), -math.degrees(math.atan2(d[1], d[2])))); t.par(tiradores([K - d * 0.05 - fw * 0.10 + X * 0.085, K - d * 0.015 - fw * 0.0 + X * 0.100, K - d * 0.10 + fw * 0.095 + X * 0.105, K - d * 0.24 + fw * 0.095 + X * 0.120, K - d * 0.34 + fw * 0.0 + X * 0.155, K - d * 0.36 - fw * 0.09 + X * 0.140]))
        C, T = V(0.088, -0.200, 0.925), V(0.178, -0.062, 0.424); R = codo_de(C, T, 0.42, 0.42, (0.30, 1, 0.25)); bota = not mochila_; der = Pieza().pon(pierna(C, R, T), zapato(T, 0, 10, bota))
        inc = -5.0; Ts = apoyado(-0.300, -0.020, 0.090, inc) * V(-1, 1, 1); Rs = codo_de(C, Ts, 0.43, 0.43, (0.25, 1, 0)); par_ = Pieza().izq(pierna(C, Rs, Ts, sem=5), zapato(Ts, 0, 16, bota, ladeo=inc))
        P.update(cuerpo=Pieza().suma(cu, der).pon(pelvis(C, H, K)), frente=Pieza().suma(fr, man), torso=t, pierna_marcha=der.espejo(), pierna_parado=par_); return P
    return f


def arma_scooter(con_caja):
    def f():
        P = {}; mu = not con_caja; H, K = V(0, -0.235, 0.905), V(0, -0.075 if mu else -0.055, 1.395 if mu else 1.425); cu, fr = Q.scooter_cuerpo(con_caja), Q.scooter_frente(); P["rueda_d"], P["rueda_t"] = Q.scooter_ruedas()
        t, man = arriba(H, K, 0.160 if mu else 0.182, Q.S_GRIP, Q.S_GEJE, "campera" if mu else "buzo", mu, con_caja, guante=not mu, sem=5 if mu else 7); t.suma(testa(K, H, 0, "jet", "largo" if mu else "corto", up=0.150 if mu else 0.158))
        C, T = V(0.086, -0.225, 0.878), V(0.105, 0.185, 0.424); R = codo_de(C, T, 0.41, 0.41, (0.10, 0.6, 1)); an = 0.88 if mu else 1.0; der = Pieza().pon(pierna(C, R, T, ancho=an, sem=2), zapato(T, 0, 6))
        inc = -5.0; Ts = apoyado(-0.300, 0.030, 0.090, inc) * V(-1, 1, 1); Rs = codo_de(C, Ts, 0.41, 0.41, (0.25, 1, 0)); par_ = Pieza().izq(pierna(C, Rs, Ts, ancho=an, sem=5), zapato(Ts, 0, 14, ladeo=inc))
        P.update(cuerpo=Pieza().suma(cu, der).pon(pelvis(C, H, K, mu)), frente=Pieza().suma(fr, man), torso=t, pierna_marcha=der.espejo(), pierna_parado=par_); return P
    return f


# --- la bici: la pierna es una cadena cadera - rodilla - bola del pie; el pie va fijo a la canilla y siempre encuentra el pedal
MUSLO, CANILLA, PUNTA = 0.425, 0.405, -14.0
CAD = V(0.082, -0.225, 0.990)
_pie = V(0, 0, -CANILLA) + rot(PUNTA, 0, 0) @ V(0, 0.105, -0.090 - 0.0185); L2 = float(np.hypot(_pie[1], _pie[2])); _off = math.degrees(math.atan2(_pie[1], -_pie[2]))
PEDX = 0.128


def pata(phi):
    """la pierna derecha con el plato en phi (0: pedal adelante; gira hacia adelante): cadera, rodilla y tobillo, en su plano"""
    a = math.radians(phi); p = Q.BB + V(0, math.cos(a), -math.sin(a)) * Q.MANI; c = V(0, CAD[1], CAD[2]); r = codo_de(c, p, MUSLO, L2, (0, 1, 0.3)); return _angulos(c, r, p)


def _angulos(c, r, p):
    ang = lambda d: math.degrees(math.atan2(d[1], -d[2])); m = ang(r - c); k = ang(p - r) - _off; t = r + rot(k, 0, 0) @ V(0, 0, -CANILLA); return m, k, r, t


vuelta = lambda a: (a + 180) % 360 - 180


def curvas():
    """muslo y canilla contra el plato, en grados desde la pose del modelo (plato en 0)"""
    m0, k0, _, _ = pata(0); M, K = [], []
    for phi in range(0, 361, 15): m, k, _, _ = pata(phi % 360); dm = vuelta(m - m0); M.append((phi, -dm)); K.append((phi, -vuelta(vuelta(k - k0) - dm)))
    return M, K


def pie_en_el_piso(incl):
    """muslo, canilla y cuanto se abre la pierna izquierda para que la punta toque el piso con la bici inclinada"""
    m0, k0, _, _ = pata(0); q = apoyado(-0.235, -0.115, 0.004, incl); c = CAD * V(-1, 1, 1); d = q - c; ab = math.degrees(math.atan2(-(d[0] + (PEDX - CAD[0])), -d[2])); L = math.hypot(d[0] + (PEDX - CAD[0]), d[2]); suela = V(0, d[1], -L)
    # (la punta de la suela, no el eje del pedal)
    s = V(0, 0, -CANILLA) + rot(PUNTA, 0, 0) @ V(0, 0.125, -0.090); l2, of = math.hypot(s[1], s[2]), math.degrees(math.atan2(s[1], -s[2])); r = codo_de((0, 0, 0), suela, MUSLO, l2, (0, 1, 0)); ang = lambda v: math.degrees(math.atan2(v[1], -v[2])); m = ang(r); k = ang(suela - r) - of
    dm = vuelta(m - m0); return -dm, -vuelta(vuelta(k - k0) - dm), ab


def arma_bici(clase):
    def f():
        P = {}; pa, re = clase == "paseo", clase == "reparto"; cu, fr = Q.bici_cuerpo(pa), Q.bici_frente(pa); P["rueda_d"], P["rueda_t"] = Q.bici_ruedas(); P["plato"] = Q.bici_plato()
        H, K = V(0, -0.262, 1.040), V(0, *((-0.030, 1.545) if not pa else (-0.120, 1.545))); g, e = (Q.B_GRIP, Q.B_GEJE) if not pa else (Q.B_GRIP_P, Q.B_GEJE_P)
        t, man = arriba(H, K, 0.182 if not pa else 0.158, g, e, "remera" if not re else "buzo", pa, re, guante=re, sem=9 + 2 * pa + 4 * re, largo_=(0.29, 0.30) if not pa else (0.275, 0.285), codo=(0.8, -0.3, -0.6))
        t.suma(testa(K, H, 2, {"": "ciclista", "paseo": "nada", "reparto": "urbano"}[clase], "corto" if not pa else "largo", up=0.158 if not pa else 0.150))
        if re:
            d, fw, _ = marco(H, K); m = K - d * 0.195 - fw * 0.290; t.pon(mochila(m, (0.205, 0.165, 0.215), -math.degrees(math.atan2(d[1], d[2])), "caja", True)); t.par(tiradores([K - d * 0.05 - fw * 0.13 + X * 0.085, K - d * 0.012 - fw * 0.0 + X * 0.100, K - d * 0.10 + fw * 0.100 + X * 0.105, K - d * 0.24 + fw * 0.100 + X * 0.120, K - d * 0.34 + fw * 0.0 + X * 0.158, K - d * 0.36 - fw * 0.12 + X * 0.140], 0.014))
        _, k0, r, to = pata(0); an = 0.88 if pa else 1.0; Rr, Tt = r + X * (CAD[0] + 0.020), to + X * PEDX
        mus = Pieza().pon(hueso(CAD, Rr, 0.086 * an, 0.060 * an, 520, 1, False), cuerpo(elip(Rr, (0.058 * an,) * 3), Rr - 0.07, Rr + 0.07, 0.012, 120, tela_pantalon(CAD, Rr, 1)))
        can = Pieza().pon(hueso(Rr, Tt, 0.056 * an, 0.045 * an, 460, 2, True, True), zapato(Tt, k0 + PUNTA, 4))
        P.update(cuerpo=Pieza().suma(cu).pon(pelvis(CAD + V(0.004, 0, 0), H, K, pa)), frente=Pieza().suma(fr, man), torso=t, muslo_d=mus, canilla_d=can, muslo_i=mus.espejo(), canilla_i=can.espejo()); return P
    return f


def arma_mono(casco):
    def f():
        P = {}; z = Q.P_PISO + 0.090; H, K = V(0, -0.030, 1.105), V(0, 0.020, 1.640) if not casco else V(0, 0.015, 1.600); cu, fr = Q.mono_cuerpo(), Q.mono_frente(); P["rueda_d"], P["rueda_t"] = Q.mono_ruedas(); mu = casco
        t, man = arriba(H, K, 0.182 if not mu else 0.160, Q.P_GRIP, Q.P_GEJE, "buzo" if not mu else "campera", mu, not mu, guante=False, sem=17 + 2 * mu, largo_=(0.30, 0.31) if not mu else (0.29, 0.30), codo=(0.75, -0.8, -0.5)); t.suma(testa(K, H, -3, "nada" if not mu else "urbano", "rulos" if not mu else "cola", up=0.158 if not mu else 0.150))
        if mu: d, fw, _ = marco(H, K); m = K - d * 0.225 - fw * 0.175; t.pon(mochila(m, (0.130, 0.075, 0.190), -math.degrees(math.atan2(d[1], d[2])))); t.par(tiradores([K - d * 0.05 - fw * 0.10 + X * 0.075, K - d * 0.012 + X * 0.088, K - d * 0.10 + fw * 0.092 + X * 0.095, K - d * 0.24 + fw * 0.105 + X * 0.110, K - d * 0.33 + fw * 0.0 + X * 0.138, K - d * 0.35 - fw * 0.08 + X * 0.120]))
        an = 0.88 if mu else 1.0; C, T = V(0.088, -0.045, 1.030), V(0.048, -0.190, z); R = codo_de(C, T, 0.42, 0.42, (0.35, 1, 0)); der = Pieza().pon(pierna(C, R, T, ancho=an, sem=2), zapato(T, 0, 24))
        T2 = V(0.040, 0.120, z); R2 = codo_de(C, T2, 0.42, 0.42, (0.30, 1, 0)); izq = Pieza().izq(pierna(C, R2, T2, ancho=an, sem=4), zapato(T2, 0, 8))
        inc = -9.0; Ts = apoyado(-0.265, -0.060, 0.180, inc) * V(-1, 1, 1); Rs = codo_de(C, Ts, 0.43, 0.43, (0.2, 1, 0)); par_ = Pieza().izq(pierna(C, Rs, Ts, ancho=an, sem=6), zapato(Ts, -33, 8, ladeo=inc))
        P.update(cuerpo=Pieza().suma(cu, der).pon(pelvis(C, H, K, mu)), frente=Pieza().suma(fr, man), torso=t, pierna_marcha=izq, pierna_parado=par_); return P
    return f


# ------------------------------------------------------------------ colores
BLANCO, NEGRO_, GRISC, GRISO = (.90, .90, .88), (.075, .075, .085), (.55, .56, .58), (.24, .25, .27)
P1, P2, P3, P4, P5 = (.88, .69, .58), (.80, .60, .48), (.69, .48, .35), (.50, .33, .23), (.33, .21, .15)
RUBIO, CASTANO, OSCURO, NEGRA, CANA = (.62, .47, .27), (.27, .17, .10), (.13, .085, .06), (.06, .05, .05), (.55, .54, .52)
JEAN, JEAN2, CARGO, CHUPIN = (.13, .19, .31), (.24, .32, .44), (.33, .30, .22), (.085, .085, .095)
BASE = dict(pintura2=(.10, .10, .11), franja=BLANCO, dibujo_m=1, patente=("ARGENTINA", "A 184 KZT"), caja=(.95, .62, .05), logo=(.98, .98, .96), botella=(.15, .45, .80), ropa2=(.70, .10, .10), estampa=0, pantalon=JEAN, jean=1, zapato=(.80, .80, .78), zapato2=(.15, .30, .60),
            suela=(.85, .84, .80), piel=P2, pelo=OSCURO, barba=0, ojo=(.25, .15, .08), mujer=False, anteojos=0, pelo_corto=1, guante=(.10, .10, .11), casco=NEGRO_, casco2=(.80, .10, .10), dibujo=0, mochila=(.13, .15, .19))
MOTO = dict(zapato=(.12, .09, .07), zapato2=(.12, .09, .07), suela=(.05, .05, .05))
E = lambda clave, nombre, **k: (clave, nombre, k)
PINTAS = {
    "moto": [E("roja", "Roja", pintura=(.72, .05, .04), ropa=(.075, .075, .085), ropa2=(.62, .08, .07), estampa=2, casco=BLANCO, casco2=(.70, .06, .05), dibujo=2, patente=("ARGENTINA", "A 184 KZT"), **MOTO),
             E("negra", "Negra", pintura=(.055, .055, .065), franja=(.80, .62, .20), pintura2=(.055, .055, .065), dibujo_m=0, ropa=(.20, .12, .075), ropa2=(.14, .08, .05), estampa=0, pantalon=CHUPIN, jean=0, casco=(.06, .06, .07), casco2=(.80, .62, .20), dibujo=1, patente=("ARGENTINA", "A 067 QDB"), **MOTO),
             E("azul", "Azul", pintura=(.04, .16, .50), ropa=(.16, .20, .28), ropa2=(.86, .86, .84), estampa=1, casco=(.05, .20, .62), casco2=BLANCO, dibujo=1, patente=("ARGENTINA", "A 131 XRV"), **MOTO),
             E("gris", "Gris", pintura=(.36, .38, .41), franja=(.90, .40, .05), ropa=(.28, .29, .31), ropa2=(.90, .38, .05), estampa=3, pantalon=CHUPIN, jean=0, casco=(.32, .34, .37), casco2=(.90, .38, .05), dibujo=2, patente=("ARGENTINA", "A 098 LFW"), **MOTO)],
    "moto_mochila": [E("blanca", "Blanca", pintura=(.86, .86, .84), franja=(.75, .07, .06), pintura2=(.75, .07, .06), ropa=(.22, .30, .22), ropa2=(.80, .78, .66), estampa=0, casco=(.80, .10, .08), casco2=BLANCO, dibujo=1, piel=P3, pelo=NEGRA, barba=.8, mochila=(.10, .10, .115), patente=("ARGENTINA", "A 152 DHM")),
                     E("verde", "Verde", pintura=(.05, .30, .16), franja=(.90, .86, .62), pintura2=(.05, .30, .16), ropa=(.52, .53, .56), ropa2=(.12, .13, .15), estampa=2, pantalon=CARGO, jean=0, casco=(.08, .08, .09), casco2=BLANCO, dibujo=2, piel=P1, pelo=CASTANO, anteojos=2, mochila=(.42, .28, .12), patente=("ARGENTINA", "A 143 PSU")),
                     E("naranja", "Naranja", pintura=(.88, .33, .03), franja=(.08, .08, .09), ropa=(.10, .12, .20), ropa2=(.88, .33, .03), estampa=0, casco=BLANCO, casco2=(.10, .20, .55), dibujo=1, piel=P4, pelo=NEGRA, barba=.4, mochila=(.55, .10, .10), patente=("ARGENTINA", "A 176 BEO"))],
    "scooter": [E("crema", "Crema", pintura=(.88, .82, .66), franja=(.35, .17, .10), pintura2=(.88, .82, .66), dibujo_m=0, ropa=(.52, .12, .16), ropa2=(.30, .06, .09), estampa=0, casco=(.88, .82, .66), casco2=(.35, .17, .10), dibujo=1, piel=P1, pelo=CASTANO, mujer=True, zapato=BLANCO, zapato2=BLANCO, patente=("ARGENTINA", "A 119 JCN")),
                E("celeste", "Celeste", pintura=(.38, .66, .72), franja=BLANCO, pintura2=BLANCO, dibujo_m=1, ropa=(.86, .85, .80), ropa2=(.38, .66, .72), estampa=1, casco=BLANCO, casco2=(.38, .66, .72), dibujo=2, pantalon=JEAN2, piel=P3, pelo=NEGRA, mujer=True, anteojos=2, zapato=(.85, .55, .55), patente=("ARGENTINA", "A 160 GTA")),
                E("bordo", "Bordo", pintura=(.38, .04, .07), franja=(.84, .80, .70), pintura2=(.38, .04, .07), dibujo_m=2, ropa=(.075, .075, .085), ropa2=(.55, .56, .58), estampa=2, casco=(.38, .04, .07), casco2=BLANCO, dibujo=0, pantalon=CHUPIN, jean=0, piel=P2, pelo=(.42, .16, .08), mujer=True, zapato=NEGRO_, zapato2=BLANCO, patente=("ARGENTINA", "A 105 VKI")),
                E("gris", "Gris", pintura=(.47, .49, .52), franja=(.80, .10, .08), pintura2=(.20, .21, .23), dibujo_m=1, ropa=(.18, .32, .52), ropa2=(.90, .90, .88), estampa=3, casco=(.12, .12, .14), casco2=(.80, .10, .08), dibujo=2, piel=P4, pelo=NEGRA, mujer=True, zapato2=(.70, .20, .35), patente=("ARGENTINA", "A 188 OWL"))],
    "scooter_reparto": [E("blanco", "Blanco", pintura=(.90, .90, .88), franja=(.88, .40, .03), pintura2=(.20, .21, .23), ropa=(.88, .40, .03), ropa2=(.10, .10, .11), estampa=2, caja=(.90, .42, .03), casco=(.10, .10, .11), casco2=(.88, .40, .03), dibujo=1, piel=P3, pelo=NEGRA, barba=.6, pantalon=CHUPIN, jean=0, zapato=NEGRO_, patente=("ARGENTINA", "A 171 RDS")),
                        E("rojo", "Rojo", pintura=(.70, .05, .05), franja=BLANCO, pintura2=(.10, .10, .11), ropa=(.68, .06, .06), ropa2=BLANCO, estampa=1, caja=(.72, .05, .05), casco=(.72, .05, .05), casco2=BLANCO, dibujo=2, piel=P2, pelo=CASTANO, anteojos=1, patente=("ARGENTINA", "A 126 MYH")),
                        E("verde", "Verde", pintura=(.10, .11, .12), franja=(.25, .75, .30), pintura2=(.10, .11, .12), ropa=(.10, .42, .20), ropa2=(.90, .90, .88), estampa=1, caja=(.10, .45, .22), casco=BLANCO, casco2=(.10, .45, .22), dibujo=1, piel=P4, pelo=NEGRA, barba=.3, pantalon=CARGO, jean=0, patente=("ARGENTINA", "A 114 FQZ"))],
    "bici": [E("verde", "Verde", pintura=(.05, .30, .17), ropa=(.86, .86, .83), ropa2=(.12, .22, .45), estampa=1, casco=BLANCO, casco2=(.05, .35, .20), dibujo=1, piel=P2, pelo=OSCURO, barba=.7),
             E("azul", "Azul", pintura=(.04, .20, .55), ropa=(.75, .14, .10), ropa2=BLANCO, estampa=2, pantalon=CARGO, jean=0, casco=(.10, .10, .12), casco2=(.10, .40, .85), dibujo=2, piel=P4, pelo=NEGRA, botella=(.90, .90, .92)),
             E("negra", "Negra", pintura=(.06, .06, .07), franja=(.75, .08, .06), ropa=(.30, .38, .28), ropa2=(.85, .82, .70), estampa=3, casco=(.75, .10, .08), casco2=(.08, .08, .09), dibujo=3, piel=P1, pelo=CANA, barba=.9, anteojos=1, botella=(.80, .15, .12)),
             E("naranja", "Naranja", pintura=(.85, .33, .04), franja=(.08, .08, .09), ropa=(.10, .13, .20), ropa2=(.90, .70, .15), estampa=2, pantalon=JEAN2, casco=(.90, .78, .10), casco2=(.08, .08, .09), dibujo=1, piel=P3, pelo=OSCURO, anteojos=2, botella=(.20, .65, .35))],
    "bici_paseo": [E("menta", "Menta", pintura=(.42, .70, .62), ropa=(.88, .86, .80), ropa2=(.72, .16, .22), estampa=1, pantalon=JEAN2, piel=P1, pelo=CASTANO, mujer=True, zapato=(.75, .20, .22)),
                   E("crema", "Crema", pintura=(.86, .80, .64), franja=(.45, .22, .12), ropa=(.16, .34, .42), ropa2=(.90, .88, .80), estampa=0, pantalon=(.70, .62, .48), jean=0, piel=P4, pelo=NEGRA, mujer=True, anteojos=1),
                   E("roja", "Roja", pintura=(.66, .07, .08), ropa=(.90, .72, .20), ropa2=(.92, .92, .90), estampa=2, pantalon=JEAN, piel=P2, pelo=RUBIO, mujer=True, anteojos=2, zapato=BLANCO)],
    "bici_reparto": [E("naranja", "Naranja", pintura=(.10, .10, .11), franja=(.88, .40, .03), ropa=(.13, .14, .17), ropa2=(.88, .40, .03), estampa=2, caja=(.90, .42, .03), pantalon=CHUPIN, jean=0, casco=(.10, .10, .11), casco2=(.88, .40, .03), dibujo=1, piel=P3, pelo=NEGRA, barba=.4, zapato=NEGRO_, zapato2=BLANCO),
                     E("roja", "Roja", pintura=(.50, .52, .55), franja=(.72, .05, .05), ropa=(.68, .06, .06), ropa2=BLANCO, estampa=3, caja=(.72, .05, .05), casco=BLANCO, casco2=(.72, .05, .05), dibujo=3, piel=P2, pelo=CASTANO),
                     E("verde", "Verde", pintura=(.10, .32, .20), ropa=(.10, .42, .20), ropa2=(.92, .92, .90), estampa=1, caja=(.10, .45, .22), pantalon=CARGO, jean=0, casco=(.10, .45, .22), casco2=BLANCO, dibujo=1, piel=P5, pelo=NEGRA, barba=.6)],
    "bici_monopatin": [E("verde", "Verde", pintura=(.20, .78, .42), ropa=(.50, .51, .54), ropa2=(.12, .13, .16), estampa=3, pantalon=CHUPIN, jean=0, piel=P2, pelo=CASTANO, barba=.35),
                       E("naranja", "Naranja", pintura=(.95, .42, .05), ropa=(.78, .60, .16), ropa2=(.10, .10, .12), estampa=1, piel=P5, pelo=NEGRA, zapato=(.75, .12, .10), zapato2=BLANCO),
                       E("azul", "Azul", pintura=(.15, .50, .92), ropa=(.09, .10, .13), ropa2=(.92, .92, .90), estampa=3, pantalon=CARGO, jean=0, piel=P3, pelo=OSCURO, anteojos=1, zapato2=(.10, .10, .12))],
    "bici_monopatin_casco": [E("blanco", "Blanco", pintura=(.90, .90, .92), ropa=(.20, .26, .36), ropa2=(.86, .84, .78), estampa=0, casco=BLANCO, casco2=(.20, .26, .36), dibujo=1, piel=P1, pelo=RUBIO, mujer=True, mochila=(.62, .40, .20)),
                             E("rosa", "Rosa", pintura=(.90, .30, .48), ropa=(.70, .68, .64), ropa2=(.90, .30, .48), estampa=2, casco=(.12, .12, .14), casco2=(.90, .30, .48), dibujo=1, pantalon=CHUPIN, jean=0, piel=P3, pelo=NEGRA, mujer=True, anteojos=1, mochila=(.12, .12, .14)),
                             E("verde", "Verde", pintura=(.20, .78, .42), ropa=(.12, .34, .30), ropa2=(.90, .88, .80), estampa=1, casco=(.12, .34, .30), casco2=BLANCO, dibujo=1, pantalon=JEAN2, piel=P4, pelo=NEGRA, mujer=True, zapato=BLANCO, mochila=(.70, .58, .20))]}
for k in ("bici", "bici_paseo", "bici_reparto", "bici_monopatin", "bici_monopatin_casco"):
    for e in PINTAS[k]: e[2].setdefault("franja", BLANCO)

# clase: que script y sonido lleva; fila: que largo y ancho ocupa; torsion: cuanto y desde donde sigue el torso al manubrio
MOTO_ = dict(clase="moto", eje=Q.M_EJE, cabeceo=Q.M_CAB, ruedas=(Q.M_FR, Q.M_TR), R=Q.M_R, caja=(0.76, 2.08, 1.78, 0.0, -0.03, 0.89), masa=0.24, cintura=(0, -0.215, 0.97), pivote=0.06, tapa=(0.30, 1.02, -0.02),
             luces=dict(faro=(0, 0.555, 0.893), cola=(0, -0.876, 0.815), gd=(0.178, 0.475, 0.895), gt=(0.158, -0.838, 0.760)), camara=1.62)
SCOO_ = dict(clase="scooter", eje=Q.S_EJE, cabeceo=Q.S_CAB, ruedas=(Q.S_FR, Q.S_TR), R=Q.S_R, caja=(0.72, 1.90, 1.78, 0.0, -0.06, 0.89), masa=0.22, cintura=(0, -0.235, 0.92), pivote=0.02, tapa=(0.30, 0.95, -0.05),
             luces=dict(faro=(0, 0.555, 0.985), cola=(0, -0.890, 0.672), gd=(0.142, 0.505, 0.640), gt=(0.128, -0.860, 0.672), gd_cuerpo=True), camara=1.55)
BICI_ = dict(clase="bici", eje=Q.B_EJE, cabeceo=Q.B_CAB, ruedas=(Q.B_FR, Q.B_TR), R=Q.B_R, caja=(0.64, 1.80, 1.80, 0.0, 0.05, 0.90), masa=0.095, cintura=(0, -0.262, 1.055), pivote=0.02, tapa=(0.22, 0.90, 0.05), luces=dict(faro=(0, 0.475, 0.905), cola=(0, -0.728, 0.722)), camara=1.68)
MONO_ = dict(clase="monopatin", eje=Q.P_EJE, cabeceo=Q.P_CAB, ruedas=(Q.P_FR, Q.P_TR), R=Q.P_R, caja=(0.60, 1.25, 1.95, 0.0, 0.02, 0.97), masa=0.095, cintura=(0, -0.030, 1.12), pivote=0.06, tapa=(0.22, 0.66, 0.01), luces=dict(faro=(0, 0.325, 1.030), cola=(0, -0.630, 0.176)), camara=1.80)
MODELOS = {"moto": (arma_moto(False), MOTO_, "Moto"), "moto_mochila": (arma_moto(True), MOTO_, "Moto, con mochila"), "scooter": (arma_scooter(False), SCOO_, "Scooter"), "scooter_reparto": (arma_scooter(True), dict(SCOO_, caja=(0.72, 1.95, 1.78, 0.0, -0.08, 0.89)), "Scooter de reparto"),
           "bici": (arma_bici(""), BICI_, "Bicicleta"), "bici_paseo": (arma_bici("paseo"), BICI_, "Bicicleta de paseo"), "bici_reparto": (arma_bici("reparto"), BICI_, "Bicicleta de reparto"),
           "bici_monopatin": (arma_mono(False), MONO_, "Monopatin electrico"), "bici_monopatin_casco": (arma_mono(True), MONO_, "Monopatin electrico, con casco")}
APOYO = dict(moto=-5.0, scooter=-5.0, bici=-7.0, monopatin=-9.0); VAIVEN = dict(moto=(0.5, 1.3), scooter=(0.6, 1.3), bici=(1.7, 2.6), monopatin=(1.1, 1.9))


def niveles(nombre):
    """las piezas de los tres niveles, armadas: {nombre de malla: Pieza}, y que nivel es cada una"""
    f, d, _ = MODELOS[nombre]; Q._memo.clear(); P = {}; nv = {}
    NIVEL[0] = 0
    for k, p in f().items(): P[k] = p; nv[k] = 0
    NIVEL[0] = 1; m = f(); g = Pieza().suma(m["cuerpo"], m["rueda_t"], m["torso"])
    if "plato" in m: g.pon(*[q for q, _ in m["plato"].g if q.tam() > 0.17][:1])
    P["medio_cuerpo"], P["medio_frente"] = g, Pieza().suma(m["frente"], m["rueda_d"]); nv["medio_cuerpo"] = nv["medio_frente"] = 1
    NIVEL[0] = 2; m = f(); P["lejos"] = Pieza().suma(*[p for k, p in m.items() if k not in ("pierna_parado", "plato")]); nv["lejos"] = 2; NIVEL[0] = 0
    return P, nv


def hornea(nombre, sal, rayos=40):
    """de punta a punta: el atlas, la sombra propia, una textura por pintura y las mallas"""
    print(nombre); f, d, titulo = MODELOS[nombre]; P, nv = niveles(nombre); gs, cual = {}, {}
    for k, p in P.items():
        for g, _ in p.g: gs.setdefault(id(g), g); cual.setdefault(id(g), k)
    l = list(gs.values()); ix = {id(g): i for i, g in enumerate(l)}; Ho.desplegar(l, [nv[cual[id(g)]] for g in l], LADO); T = Ho.Tela(l, LADO); M = {k: Ho.junta(p) for k, p in P.items()}; tri = lambda *ks: np.concatenate([M[k][0][M[k][3]] for k in ks])
    de = lambda *ks: {ix[id(g)] for g in l if cual[id(g)] in ks}; cerca = [k for k in P if nv[k] == 0]
    gr = [(de(k), tri(k)) for k in cerca if not k.startswith("pierna")]            # (cada pieza que se mueve solo se hace sombra a si misma: al doblar no asoma lo que estaba tapado)
    gr += [(de(k), tri("cuerpo", k)) for k in cerca if k.startswith("pierna")]
    gr += [(de(k), tri(k)) for k in P if nv[k] > 0]; T.sombra([g for g in gr if g[0]], rayos)
    os.makedirs(os.path.join(sal, "texture", nombre), exist_ok=True); base = f"{nombre}_{PINTAS[nombre][0][0]}.dds"
    for i, (cl, _, c) in enumerate(PINTAS[nombre]):
        im = T.pinta({**BASE, **c}); n = f"{nombre}_{cl}.dds"; Ho.dds(os.path.join(sal, "texture", nombre, n), im)
        if i == 0: Ho.dds(os.path.join(sal, "texture", n), (im[0::2, 0::2] + im[1::2, 0::2] + im[0::2, 1::2] + im[1::2, 1::2]) / 4)      # (la que nombra el .cfg: solo se ve si no se eligio pintura)
    tot = {0: [0, 0], 1: [0, 0], 2: [0, 0]}
    for k, m in M.items():
        a, b = Ho.o3d(os.path.join(sal, "model", f"{nombre}_{k}.o3d"), m, base); tot[nv[k]][0] += a; tot[nv[k]][1] += b
    pier = sum(len(M[k][3]) for k in M if k.startswith(("pierna_marcha", "muslo", "canilla"))); print("  triangulos: cerca", tot[0][1] - (len(M["pierna_parado"][3]) if "pierna_parado" in M else 0), "medio", tot[1][1] + pier, "lejos", tot[2][1], "| mallas", len(M) + 1)
    escribe(nombre, sal, d, titulo, base, list(P), nv); return P, M, T


def escribe(nombre, sal, d, titulo, base, mallas, nv):
    """el .cfg, el .ovh y las pinturas (.cti)"""
    g, L, cl = d["ruedas"], d["luces"], d["clase"]; txt = lambda p, s: open(os.path.join(sal, p), "w", encoding="cp1252", newline="\r\n").write(s); esq = PINTAS[nombre]; motor = cl in ("moto", "scooter")
    cfg = [f"Modelo propio del editor (Feditor), generado por tools/two_wheels: {nombre}\n\n[VFDmaxmin]\n-1\n-1.4\n-0.1\n1\n1.4\n2.1\n\n[CTC]\nColorscheme\nTexture\\{nombre}\n0\n\n[CTCTexture]\nfarbschema_{nombre}\n{base}\n\n[LOD]\n0.01\n\n",
           f"[mesh]\ndosruedas_sombra_{cl}.o3d\n\n[isshadow]\n\n[matl]\ndosruedas_sombra.dds\n0\n\n[matl_alpha]\n2\n\n"]
    direc = anim([("origin_trans", d["eje"]), ("origin_rot_x", d["cabeceo"]), ("origin_rot_y", 90)], "dosruedas_manubrio", 1); giro = lambda c, e: anim([("origin_trans", c)], f"Wheel_Rotation_{e}_L", GR)
    # el torso acompana al manubrio (los codos quedan en su lugar) y en la curva se queda mas derecho que la maquina
    tor = anim([("origin_trans", (0, d["pivote"], 1.0)), ("origin_rot_y", 90)], "dosruedas_manubrio", 0.85) + anim([("origin_trans", d["cintura"]), ("origin_rot_z", 90)], "dosruedas_contra", 1)
    A = dict(frente=direc, medio_frente=direc, rueda_d=giro(g[0], 0) + direc, rueda_t=giro(g[1], 1), torso=tor)
    if cl == "bici":
        A["plato"] = anim([("origin_trans", Q.BB)], "dosruedas_pedal", 1); _, _, r, _ = pata(0)
        for s, x in (("d", 1), ("i", -1)):
            c = CAD * V(x, 1, 1); mu = anim([("origin_trans", c)], f"dosruedas_muslo_{s}", 1) + (anim([("origin_trans", c), ("origin_rot_z", 90)], "dosruedas_abre", 1) if s == "i" else ""); A["muslo_" + s] = mu; A["canilla_" + s] = anim([("origin_trans", (c[0], *r[1:]))], f"dosruedas_canilla_{s}", 1) + mu
    vis = {**{k: ver("nivel", nv[k]) for k in mallas}, **{k: ver("ver_piernas", 1) for k in mallas if k.startswith(("muslo", "canilla"))}, "pierna_marcha": ver("ver_marcha", 1), "pierna_parado": ver("ver_pie", 1)}
    frenos = motor or cl == "monopatin"
    def adelante(): return luz(L["faro"], True, BLANCA, 0.16 if motor else 0.07, "AI_Light", 1)
    def atras(): return luz(L["cola"], False, ROJA, 0.10 if motor else 0.05, "AI_Light", 0.6) + (luz(L["cola"], False, ROJA, 0.16 if motor else 0.07, "AI_Brakelight", 1) if frenos else "")
    def guinos(q, ad): return "".join(luz((s * L[q][0], *L[q][1:]), ad, AMBAR, 0.07, f"dosruedas_guino_{l}", 0.8) for s, l in ((1, "R"), (-1, "L"))) if q in L else ""
    for k in mallas:
        cfg.append(f"[mesh]\n{nombre}_{k}.o3d\n\n[matl]\n{base}\n0\n\n" + vis[k] + A.get(k, "") + INCL)
        ec = L.get("gd_cuerpo", False)
        if k in ("frente", "medio_frente"): cfg.append(adelante() + ("" if ec else guinos("gd", True)))
        if k in ("cuerpo", "medio_cuerpo"): cfg.append(atras() + guinos("gt", False) + (guinos("gd", True) if ec else ""))
        if k == "lejos": cfg.append(adelante() + atras())
    txt(f"model/{nombre}.cfg", "".join(cfg))
    ejes = "".join(f"[newachse]\nachse_long\n{q[1]:.3f}\nachse_maxwidth\n0.3\nachse_minwidth\n0.1\nachse_raddurchmesser\n{2 * d['R']:.3f}\nachse_feder\n30\nachse_maxforce\n12\nachse_daempfer\n3\nachse_antrieb\n{k}\nachse_inertia_inv\n0.03\n\n" for k, q in enumerate(g))
    txt(f"{nombre}.ovh", f"Modelo propio del editor (Feditor)\n\n[registration_free]\n\n[friendlyname]\nFeditor\n{titulo}\n{esq[0][1]}\n\n[ai_veh_type]\n0\n\n[model]\nmodel\\{nombre}.cfg\n\n[sound]\nsound\\{cl}.cfg\n\n"
        "[varnamelist]\n1\nscript\\dosruedas_varlist.txt\n\n[script]\n1\nscript\\dosruedas.osc\n\n[constfile]\n1\n" + f"script\\{cl}_constfile.txt\n\n[mass]\n{d['masa']}\n\n[momentofintertia]\n0.1\n0.05\n0.1\n\n"
        "[boundingbox]\n" + "\n".join(f"{v:.3f}" for v in d["caja"]) + f"\n\n[schwerpunkt]\n0.6\n\n[rollwiderstand]\n60\n\n[rot_pnt_long]\n{g[1][1]:.3f}\n\n[inv_min_turnradius]\n0.45\n\n[ai_deltaheight]\n0\n\n" + ejes +
        f"[add_camera_driver]\n0\n0.1\n{d['camara']}\n0\n50\n0\n0\n\n[set_camera_std]\n0\n\n[set_camera_outside_center]\n0\n0\n0.9\n")
    txt(f"texture/{nombre}/{nombre}.cti", "".join(f"[item]\n{n}\nfarbschema_{nombre}\n{nombre}_{c}.dds\n\n" for c, n, _ in esq))


def comunes(sal):
    """la mancha de sombra de abajo, los constfile de cada clase"""
    txt = lambda p, s: open(os.path.join(sal, p), "w", encoding="cp1252", newline="\r\n").write(s); y, x = np.mgrid[0:64, 0:32]; u, v = (x + 0.5) / 32 * 2 - 1, (y + 0.5) / 64 * 2 - 1
    r = np.sqrt(np.abs(u) ** 2.2 + np.abs(v) ** 3.0); Ho.dds_alfa(os.path.join(sal, "texture", "dosruedas_sombra.dds"), 0.62 * np.clip(1 - r, 0, 1) ** 1.25)
    for k, d in dict(moto=MOTO_, scooter=SCOO_, bici=BICI_, monopatin=MONO_).items():
        a, b, y0 = d["tapa"]; P = V([(-a, y0 - b, 0.004), (a, y0 - b, 0.004), (a, y0 + b, 0.004), (-a, y0 + b, 0.004)]); Ho.o3d(os.path.join(sal, "model", f"dosruedas_sombra_{k}.o3d"), [P, np.tile(V(0, 0, 1), (4, 1)), V([(0, 0), (1, 0), (1, 1), (0, 1)]), np.array([(0, 1, 2), (0, 2, 3)])], "dosruedas_sombra.dds", 0.0)
        cu = lambda n, q: f"[newcurve]\n{n}\n" + "".join(f"[pnt]\n{x}\n{y:.3f}\n" for x, y in q) + "\n"; M, K = curvas(); m, c, ab = pie_en_el_piso(APOYO["bici"])
        s = "".join(f"[const]\ndosruedas_{n}\n{v:.6g}\n\n" for n, v in (("bici", int(k == "bici")), ("motor", int(k in ("moto", "scooter"))), ("apoyo", APOYO[k]), ("vaiven", VAIVEN[k][0]), ("ritmo", VAIVEN[k][1]), ("piso_muslo", m), ("piso_canilla", c), ("piso_abre", ab)))
        marchas = [(0, .32), (6, .42), (17, .95), (18, .58), (31, .98), (32, .66), (47, 1.0), (48, .74), (66, 1.0), (67, .80), (110, 1.12)] if k == "moto" else [(0, .34), (6, .62), (18, .80), (50, .92), (90, 1.12)]
        txt(f"script/{k}_constfile.txt", s + cu("dosruedas_giros", marchas) + cu("dosruedas_muslo", M) + cu("dosruedas_canilla", K))


if __name__ == "__main__":
    sal = sys.argv[1]
    for q in ("model", "texture", "script", "sound"): os.makedirs(os.path.join(sal, q), exist_ok=True)
    comunes(sal)
    for n in sys.argv[2:] or MODELOS: hornea(n, sal)
