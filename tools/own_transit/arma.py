"""Subte, tren base, trolebus y trambus: python arma.py [carpeta]   -> own_transit (mallas, .cfg, .ovh, .zug, guiones, texturas). Sin marcas ni material ajeno."""
import json, os, shutil, sys
from types import SimpleNamespace as NS
from malla import *
from caja import Caja
import dibuja as D
ACA = os.path.dirname(os.path.abspath(__file__)); SAL = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(ACA, "..", "..", "assets", "own_transit"); CARP = "Feditor_Transporte"
F = lambda x: x if isinstance(x, str) else f"{float(x):.4f}".rstrip("0").rstrip(".") if abs(x) > 5e-5 else "0"
bl = lambda k, *v: f"[{k}]\n" + "".join(F(q) + "\n" for q in v) + "\n"
def txt(p, s): p = os.path.join(SAL, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "w", encoding="cp1252", newline="\r\n").write(s)
def anim(o, tipo, var, k, *giros): return "\n[newanim]\norigin_trans\n" + "".join(F(v) + "\n" for v in o) + "".join(f"origin_rot_{e}\n{F(g)}\n" for e, g in giros) + f"{tipo}\n{var}\n{F(k)}\n"
def luz2(p, d, col, tam, var, k): return "\n[light_enh_2]\n" + "".join(F(q) + "\n" for q in (*p, 0, d, 0, 0, 0, 1, 0, 0, *col, tam, 220, 250, var, k, .1, 1, 1, .04))
MAT = {"tr_pintura.dds": "\n[matl_envmap]\ntr_cielo.dds\n0.12\n", "tr_vidrio.dds": "\n[matl_envmap]\ntr_cielo.dds\n0.25\n\n[matl_alpha]\n2\n", "tr_luces.dds": "\n[matl_lightmap]\ntr_luces_n.dds\nAI_Light\n", "tr_cartel.dds": "\n[useTextTexture]\n0\n\n[matl_alpha]\n2\n", "tr_luz_interior.dds": "\n[matl_lightmap]\ntr_luz_interior_n.dds\nAI_Interiorlight\n"}

RIEL = dict(riel=True, rueda=.42, cierra=.03, ejes=())
def subte(cab): return NS(**RIEL, nombre="subte", y0=-8.7, y1=7.9 if cab else 8.7, W=2.70, z0=.72, zp=1.08, zb=1.86, zv=2.92, zs=3.02, zt=3.55, zi=3.16, der=[(-5.6, 1.30), (0, 1.30), (4.7 if cab else 5.6, 1.30)], izq=[(-5.6, 1.30), (0, 1.30), (4.7 if cab else 5.6, 1.30)], ventana=1.55, parante=.16, cinta=False, asientos="largo", doble=False, cabina=6.45 if cab else None, conductor=.42, bogie=5.9, batalla=2.1, trocha=1.435)
def tren(cab): return NS(**RIEL, nombre="tren", y0=-10.9, y1=9.6 if cab else 10.9, W=2.95, z0=.74, zp=1.18, zb=2.00, zv=3.06, zs=3.16, zt=3.85, zi=3.36, der=[(-6.6, 1.30), (0, 1.30), (5.8 if cab else 6.6, 1.30)], izq=[(-6.6, 1.30), (0, 1.30), (5.8 if cab else 6.6, 1.30)], ventana=1.70, parante=.14, cinta=True, asientos="filas", doble=True, cabina=7.9 if cab else None, conductor=-.45, bogie=7.6, batalla=2.4, trocha=1.435)
CALLE = dict(riel=False, rueda=.48, cierra=.035, z0=.24, zp=.36, zb=1.18, zv=2.42, zs=2.52, zt=2.98, zi=2.58, parante=.10, cinta=True, asientos="filas", doble=True, conductor=-.62, trocha=2.05, izq=[])
def trole(): return NS(**CALLE, nombre="trolebus", y0=-5.75, y1=5.55, W=2.55, der=[(-4.55, 1.10), (.45, 1.20), (4.85, 1.20)], ventana=1.45, cabina=4.0, ejes=(3.15, -2.75))
def bus_a(): return NS(**CALLE, nombre="trambus_a", y0=-5.05, y1=4.55, W=2.55, der=[(-1.05, 1.30), (3.65, 1.20)], ventana=1.50, cabina=2.95, ejes=(1.95, -3.45))
def bus_b(): return NS(**CALLE, nombre="trambus_b", y0=-3.95, y1=3.05, W=2.55, der=[(-2.75, 1.10), (1.55, 1.30)], ventana=1.50, cabina=None, ejes=(-.85,))
TROMPA = dict(subte=NS(n=.62, p=5, cae=.20, quiebre=1.9, mete=.10, vz=(1.98, 2.92), vx=.86, luz=(3, 1.30, 1.62, .56, .86), cartel=True, atras=False),
              tren=NS(n=1.35, p=3.0, cae=1.05, quiebre=1.55, mete=.35, vz=(2.06, 3.02), vx=.88, luz=(3, 1.42, 1.76, .50, .84), cartel=False, atras=False),
              trolebus=NS(n=.42, p=6, cae=.16, quiebre=1.1, mete=.10, vz=(1.02, 2.20), vx=.93, luz=(FARO, .52, .78, .60, .92), cartel=True, atras=False),
              trambus_a=NS(n=1.05, p=3.4, cae=.72, quiebre=.95, mete=.30, vz=(1.10, 2.26), vx=.92, luz=(FARO, .60, .86, .52, .88), cartel=True, atras=False))
def izq(v): v.der, v.izq, v.izquierda = v.izq, v.der, True; return v                       # mano izquierda: puertas a la izquierda y volante a la derecha
COLA_ = NS(n=.22, p=8, cae=.08, quiebre=1.2, mete=.04, vz=(1.50, 2.40), vx=.86, luz=(COLA, .62, .98, .72, .95), cartel=False, atras=True)


def rueda_calle(l, d, doble=False):
    R, w = .48, .14; m = Malla(); k = (24, 14, 8)[d]; g = [(-w, .29), (-w, .44), (-w * .8, R), (w * .8, R), (w, .44), (w, .29)]; m.torno((0, 0, 0), g, k, "caucho")
    m.torno((0, 0, 0), [(w, .29), (w * .75, .275), (.02 if doble else w * .9, .22), (.02 if doble else w * .9, .12), (w * .7, .11), (w * .7, 0)], k, "llanta")
    if doble and d < 2: m.torno((-2 * w - .03, 0, 0), g, k, "caucho")
    if d == 0: [m.caja((.03 if doble else w * .92, .17 * math.cos(a), .17 * math.sin(a)), (.014, .014, .014), "gris_osc") for a in np.arange(10) * math.pi / 5]
    return m if l > 0 else m.cambia(lambda C: C * [-1, 1, 1]).cambia(lambda C: C) if False else espejo(m, l)
def espejo(m, l):
    if l > 0: return m
    o = Malla(); o.t = [((C * [-1, 1, 1])[:, ::-1], U[:, ::-1], M, g, a) for C, U, M, g, a in m.t]; return o
def bogie(v, d):
    """el cuadro, en su centro; las ruedas aparte"""
    m = Malla(); a = v.batalla / 2; x = v.trocha / 2 + .20
    for l in (-1, 1):
        m.caja((l * x, 0, .52), (.08, a * .62, .13), "gris_osc", .03); m.caja((l * x, 0, .72), (.11, .20, .15), "goma", .03)
        for h in (-1, 1): m.caja((l * x, h * a * .78, .44), (.07, a * .34, .10), "gris_osc"); m.caja((l * (x + .05), h * a, .42), (.09, .17, .16), "gris_osc", .03); m.caja((l * x, h * a * .62, .62), (.045, .05, .10), "gris")
    if d == 0: m.caja((0, 0, .50), (x, .14, .10), "gris_osc"); [m.caja((0, h * .62, .40), (.36, .24, .18), "negro", .05) for h in (-1, 1)]
    return m
def eje_riel(v, d):
    R = v.rueda; g = v.trocha / 2; m = Malla(); k = (24, 12, 6)[d]; p = Malla().torno((0, 0, 0), [(-.03, 0), (-.03, R + .03), (0, R + .03), (.012, R), (.10, R - .006), (.10, R - .06), (.05, R - .09), (.05, .12), (.12, .10), (.12, 0)], k, ["disco", "disco", "acero", "acero", "disco", "disco", "gris_osc", "disco", "disco"])
    m.suma(p.corre(g, 0, 0), espejo(p, -1).corre(-g, 0, 0)); return m.tubo([(-g, 0, 0), (g, 0, 0)], .075, "gris_osc", 8, False) if d == 0 else m


def techado(v, f, d):
    """lo de arriba y lo de abajo"""
    if d == 2 and v.riel: f.caja((0, 0, .62), (1.05, (v.y1 - v.y0) * .22, .20), "gris_osc"); return
    zt = v.zt
    if v.riel:
        for y in (-(v.y1 - v.y0) * .26, (v.y1 - v.y0) * .20): f.caja((0, y, zt + .07), (.78, 1.35, .13), "gris_claro", .05 if d == 0 else 0); f.cara((-.6, y - 1.1, zt + .202), (.6, y - 1.1, zt + .202), (.6, y + 1.1, zt + .202), (-.6, y + 1.1, zt + .202), "rejilla", hacia=(0, 0, 1))
        r = np.random.default_rng(3); y = -v.bogie + v.batalla / 2 + 1.0
        while y < v.bogie - v.batalla / 2 - 1.2:
            w = float(r.uniform(.5, .95)); [f.caja((l * .82, y + w, .58), (.38, w - .06, .24), "gris_osc" if r.random() < .6 else "gris", .03 if d == 0 else 0) for l in (-1, 1)]; y += 2 * w
    else:
        L = [(-(v.y1 - v.y0) * .20, 1.5, .16, "blanco"), ((v.y1 - v.y0) * .20, 1.15, .13, "gris_claro")] if v.nombre != "trambus_b" else [(-.6, 1.7, .16, "blanco")]
        for y, h, a, n in L: f.caja((0, y, zt + a - .05), (.86, h, a), n, .06 if d == 0 else 0); f.cara((-.6, y - h * .7, zt + 2 * a - .048), (.6, y - h * .7, zt + 2 * a - .048), (.6, y + h * .1, zt + 2 * a - .048), (-.6, y + h * .1, zt + 2 * a - .048), "rejilla", hacia=(0, 0, 1)) if d < 2 else 0
        f.cara((-.9, v.y0, .25), (.9, v.y0, .25), (.9, v.y1, .25), (-.9, v.y1, .25), "negro", hacia=(0, 0, -1))
def pertiga(L):
    """acostada hacia atras desde su bisagra (0, 0, 0): tubo que se afina, y la cabeza con su patin"""
    m = Malla(); m.tubo([(0, .25, 0), (0, -L * .5, 0)], .036, "gris_osc", 7); m.tubo([(0, -L * .5, 0), (0, -L + .12, 0)], .025, "gris_osc", 6); m.tubo([(0, -L + .12, 0), (0, -L, .05)], .022, "aislador", 6); m.caja((0, -L, .07), (.022, .075, .028), "cobre", .008); m.caja((0, -.05, 0), (.06, .16, .05), "gris"); return m


class Coche:
    def __init__(s, arch, v, delante=None, detras=None, extra=()): s.a, s.v, s.del_, s.det, s.ex = arch, v, delante, detras, extra; s.cfg = []; s.cu = [0, 0, 0]; os.makedirs(os.path.join(SAL, "model"), exist_ok=True)
    def malla(s, nom, m, d, *ex):
        if not m.t: return
        us = o3d(os.path.join(SAL, "model", f"{s.a}_{nom}.o3d"), m); s.cu[d] += m.tris(); s.cfg.append(f"\n[mesh]\n{s.a}_{nom}.o3d\n" + "".join(f"\n[matl]\n{x}\n0\n" + MAT.get(x, "") for x in us) + "".join(ex))
    def hace(s):
        v = s.v; c = Caja(v); fx = c.fx; W2 = v.W / 2
        s.cfg.append(f"Vehiculo del editor (Feditor), tools/own_transit: {s.a}\n\n[CTC]\nColorscheme\nTexture\\{'riel' if v.riel else 'calle'}\n0\n\n[CTCTexture]\ntr_pintura\ntr_pintura.dds\n" + ("" if not isinstance(s.del_, NS) or not s.del_.cartel else "\n[texttexture]\ntr_cartel\nFeditor_Cartel\n512\n64\n0\n255\n176\n40\n"))
        for d, lod in enumerate((.09, .025, .004)):
            s.cfg.append(f"\n[LOD]\n{F(lod)}\n"); f, g = Malla(), Malla(); hojas = []; T = "" if d == 0 else f"{'ml'[d - 1]}_"
            for l in (1, -1):
                a, b, pu = c.costado(l, d); f.suma(a); g.suma(b); hojas += [(l, i, h) for i, (_, h) in enumerate(pu)]
            f.suma(c.techo(v.y0, v.y1, d)); L = ""
            for k, h in ((s.del_, 1), (s.det, -1)):
                if k is None: continue
                if isinstance(k, NS):
                    if h < 0: q = NS(**{**vars(v), "y1": -v.y0}); a, b = Caja(q).punta(d, k); a, b = a.media_vuelta(), b.media_vuelta(); pt = Caja(q); pt.punta(2, k); f_ = pt.pt; P_ = lambda x, z: f_(x, z) * [-1, -1, 1]
                    else: a, b = c.punta(d, k); P_ = c.pt
                    f.suma(a); g.suma(b); lu = k.luz; z = .5 * (lu[1] + lu[2]); x = .5 * (lu[3] + lu[4])
                    for l in (1, -1):
                        p = P_(l * x, z) + V(0, .03 * h, 0)
                        if h > 0: L += luz2(p, 1, (255, 244, 224), .22, "tr_faros" if v.riel else "AI_Light", 1) + (luz2(P_(l * x, lu[1] + .06) + V(0, .03, 0), 1, (255, 20, 10), .10, "tr_colas", 1) if v.riel else luz2(P_(l * .95, z) + V(0, .03, 0), 1, (255, 150, 10), .10, f"tr_guino_{'R' if l > 0 else 'L'}", 1))
                        else: r = -l; L += luz2(p, -1, (255, 16, 8), .12, "AI_Light", .6) + luz2(p + V(0, 0, .05), -1, (255, 16, 8), .20, "AI_Brakelight", 1) + luz2(p - V(0, 0, .12), -1, (255, 150, 10), .13, f"tr_guino_{'R' if r > 0 else 'L'}", 1)
                elif k == "paso": f.suma(c.tapa(d, v.y1 if h > 0 else v.y0, h, (.62, v.zp, v.zp + 1.98)))
                else: f.suma(c.tapa(d, v.y1 if h > 0 else v.y0, h, (v.W / 2 - .22, v.zp, v.zi - .10), False))                 # (el lado del fuelle: abierto de cerca)
            i, li, as_ = c.interior(d) if d < 2 else (Malla(), Malla(), []); vo = None
            if v.cabina and d == 0: a, vo = c.puesto(0, s.del_); i.suma(a); s.ojo = c.ojo
            if d == 0: s.as_ = as_
            if d < 2:                                                                            # espejos
                if not v.riel and isinstance(s.del_, NS):
                    for l in (-1, 1): y = v.y1 + s.del_.n * .55; f.tubo([(l * W2 * .97, y - .05, 2.35), (l * (W2 + .16), y + .16, 2.32)], .014, "negro", 4); f.caja((l * (W2 + .18), y + .17, 2.12), (.085, .045, .19), "negro", .03 if d == 0 else 0); f.cara((l * (W2 + .18) - .07, y + .123, 1.95), (l * (W2 + .18) + .07, y + .123, 1.95), (l * (W2 + .18) + .07, y + .123, 2.29), (l * (W2 + .18) - .07, y + .123, 2.29), "acero", hacia=(0, -1, 0))
            if d < 2 and hasattr(c, 'cartel'): y, z, w, h = c.cartel; q = Malla(); q.cara((w, y, z - h), (-w, y, z - h), (-w, y, z + h), (w, y, z + h), m=CARTEL, hacia=(0, 1, 0)); s.malla(T + 'cartel', q, d)
            t = Malla(); techado(v, t, d); f = f.cambia(fx); f.suma(t); IL = "".join("\n[interiorlight]\nAI_Interiorlight\n2.6\n255\n250\n236\n" + "".join(F(q) + "\n" for q in (0, y, v.zi - .15)) for y in np.linspace(v.y0 + 1.5, (v.cabina or v.y1) - 1.2, 4)) if d == 0 else ""
            s.malla(T + "caja", f, d, L, IL)
            if d < 2: s.malla(T + "interior", i.cambia(fx), d); s.malla(T + "luz", li, d)
            if vo: m, ce, inc = vo; s.malla("volante", m.corre(*ce), 0, anim(ce, "anim_rot", "Axle_Steering_0_L", 860, ("x", inc - 90), ("y", 90)))
            if v.riel and v.cabina and d == 0: (m, o), (ag, oa) = c.mandos; s.malla("mando", m.corre(*o), 0, anim(o, "anim_rot", "tr_mando", -28)); s.malla("aguja", ag.corre(*oa), 0, anim(oa, "anim_rot", "tr_aguja", 1, ("z", 90)))
            if v.riel:
                for b, h in enumerate((1, -1)):
                    y = h * v.bogie; gi = anim((0, y, 0), "anim_rot", f"boogie_{b}_rot", 1, ("y", 90)); s.malla(f"{T}bogie{b}", bogie(v, d).corre(0, y, 0) if d < 2 else Malla(), d, gi)
                    for e, q in enumerate((1, -1)): yy = y + q * v.batalla / 2; s.malla(f"{T}eje{2 * b + e}", eje_riel(v, d).corre(0, yy, v.rueda), d, anim((0, yy, v.rueda), "anim_rot", f"Wheel_Rotation_{2 * b + e}_L", 57.2958), gi)
            else:
                for e, y in enumerate(v.ejes):
                    n = e + s.v.__dict__.get("eje0", 0)
                    for l, q in ((1, "R"), (-1, "L")): o = (l * (W2 - .16), y, v.rueda); gi = anim(o, "anim_rot", f"Wheel_Rotation_{n}_{q}", 57.2958); gi += anim(o, "anim_rot", f"Axle_Steering_{n}_{q}", 57.2958, ("y", 90)) if n == 0 else ""; s.malla(f"{T}rueda{e}{q}", rueda_calle(l, d, n > 0).corre(*o), d, gi)
            for x in s.ex: x(s, d, T)
            for l, i_, hs in hojas:                                                              # las puertas; el vidrio, al final
                w = sorted(c.dy(l))[i_][1]; va = f"tr_puerta_{'d' if l > 0 else 'i'}"
                for m, vi, h in hs:
                    n = f"{T}p{'d' if l > 0 else 'i'}{i_}{'a' if h < 0 else 'b'}"; an = anim((0, 0, 0), "anim_trans", va, h * (w / 2 - .05), ("z", -90)) + ("" if v.riel else anim((0, 0, 0), "anim_trans", va + "_sale", l * .075)); s.malla(n, m.cambia(fx), d, an); g_ = vi.cambia(fx); s.malla(n + "v", g_, d, an)
            s.malla(T + "vidrio", g.cambia(fx), d)
        txt(f"model/{s.a}.cfg", "".join(s.cfg)); s.gente(); return s

    def gente(s):
        """por donde se camina, entradas y lugares"""
        v = s.v; A = v.zp; pt, lk, en, sa = [], [], [], []; y1 = (v.cabina or v.y1) - .3; y0 = v.y0 + .2; ys = sorted({y0, y1, *[c for c, _ in v.der + v.izq if y0 < c < y1], *[.5 * (a[0] + b[0]) for a, b in zip(sorted(v.der), sorted(v.der)[1:])]}, reverse=True); ix = {}
        for y in ys: ix[y] = len(pt); pt.append((0, y, A))
        lk += list(zip(range(len(ys)), range(1, len(ys)))); pu = sorted([(-c, 1) for c, _ in v.der] + [(-c, -1) for c, _ in v.izq], key=lambda q: (q[0], -q[1]))
        for c, l in pu:
            c = -c; k = ix.get(c, ix[ys[0]])
            for dy, o in ((.28, en), (-.28, sa)): a = len(pt); pt += [(l * (v.W / 2 - .45), c + dy, A), (l * (v.W / 2 + .12), c + dy, A)]; lk += [(k, a), (a, a + 1)]; o.append(a + 1)
        txt(f"model/{s.a}_pasos.cfg", "Por donde camina la gente\n\n" + "".join(f"{i}\n" + bl("pathpnt", *p) for i, p in enumerate(pt)) + "".join(bl("next_stepsound", 0) + bl("next_roomheight", 2.0) + bl("pathlink", a, b) for a, b in lk))
        q = "Asientos y lugares de pie\n\n" + (bl("linkToPrevVeh", 0) if s.del_ in ("paso", "fuelle") else "") + (bl("linkToNextVeh", len(ys) - 1) if s.det in ("paso", "fuelle") else "") + "".join(bl("entry", i) for i in en) + "".join(bl("exit", i) for i in sa)
        if v.cabina: o = s.ojo; q += bl("drivpos", o[0], o[1], o[2] - .72, .5, 0)
        q += "".join(bl("passpos", *a[:3], .45, a[3]) for a in s.as_); r = np.random.default_rng(len(pt)); s.pie = 0
        for c, _ in v.der or v.izq:
            for _ in range(6): y = c + r.uniform(-.5, .5); q += bl("passpos", round(r.uniform(-.7, .7), 2), round(min(y, y1), 2), A, 0, int(r.integers(0, 4)) * 90); s.pie += 1
        txt(f"model/{s.a}_gente.cfg", q); s.puertas = pu


def fuelle(y0, y1, atras):
    """el de la articulacion, medio en cada parte: anillos que giran cada uno un poco mas (como el de los articulados de OMSI)"""
    N = 7
    def f(s, d, T):
        v = s.v; W = v.W / 2 - .10; yj = .5 * (y0 + y1); z0, z1 = v.z0 + .12, v.zt - .12; piv = (0, yj, .32); sec = [(-W, z0), (-W, z1 - .25), (-W + .25, z1), (W - .25, z1), (W, z1 - .25), (W, z0)]
        if d == 2: m = Malla(); m.caja((0, .5 * (y0 + yj if atras else y1 + yj), .5 * (z0 + z1)), (W - .05, .5 * abs(y1 - y0) * .5, .5 * (z1 - z0)), "fuelle", sin="yY"); s.malla(T + "fuelle", m, d); return
        for k in range(N):
            t = (k + .5) / N * .5; h = abs(y1 - y0) / 2 / N; ya = y1 - (k + .5) * h if not atras else y0 + (k + .5) * h; m = Malla()   # (y1: la pared del de adelante; y0: la del de atras)
            for (a, b), (c, e) in zip(sec, sec[1:]):
                q = lambda r, y: [(a * r, y, b if b == z0 else z0 + (b - z0) * r), (c * r, y, e if e == z0 else z0 + (e - z0) * r)]; o, i, o2 = q(.95, ya + h / 2 + .012), q(1, ya), q(.95, ya - h / 2 - .012); H = lambda C: C * [1, 0, 1] - V(0, 0, 1.5)
                for A, B in ((o, i), (i, o2)): m.cara(A[0], A[1], B[1], B[0], "goma" if A is o else "gris_osc", hacia=H, doble=True)
            if d == 0: m.caja((0, ya, v.zp - .03), (W - .25, h / 2 + .02, .02), "piso_goma")
            g = (1 if not atras else -1) * t; s.malla(f"{T}fuelle{k}", m, d, anim(piv, "anim_rot", "articulation_0_beta", g), anim(piv, "anim_rot", "articulation_0_alpha", g, ("y", -90)))
    return f
def pertigas(L, y, z):
    def f(s, d, T):
        if d < 2: b = Malla(); b.caja((0, y, z - .12), (.62, .36, .05), "gris"); [b.caja((x, y, z - .05), (.10, .16, .06), "gris_osc") for x in (-.32, .32)]; [b.caja((x, s.v.y0 + .25, z - .16), (.03, .03, .27), "amarillo") for x in (-.32, .32)]; s.malla(T + "base_troles", b, d)
        for k, x in ((1, -.32), (2, .32)): o = (x, y, z); s.malla(f"{T}trole{k}", pertiga(L).corre(*o), d, anim(o, "anim_rot", f"Trolley_Pole{k}_Elev", 1), anim(o, "anim_rot", f"Trolley_Pole{k}_Azim", 1, ("y", -90)))
    return f
def pantografo(y):
    """de un brazo: abajo plegado, a 1 arriba 1,55 m"""
    A, B = 1.55, 1.75; a0, a1 = math.radians(4), math.radians(38); b0, b1 = math.radians(4), math.radians(27)
    def f(s, d, T):
        z = s.v.zt + .22; o = (0, y, z); g = 34.; m = Malla(); m.caja((0, y - .5, z - .12), (.55, .75, .04), "gris"); [m.caja((x, y - .5 + q, z - .19), (.05, .05, .06), "aislador") for x in (-.45, .45) for q in (-.6, .6)]; s.malla(T + "panto_base", m, d) if d < 2 else 0
        va = "tr_panto"; q1 = V(0, y - A, z); sube = anim(o, "anim_rot", va, g); m = Malla(); m.tubo([o, q1], .045, "gris_osc", 6); s.malla(T + "panto_a", m, d, sube)
        g2 = -2 * g; q2 = q1 + V(0, A, .05); m = Malla(); [m.tubo([q1 + V(x * .3, 0, 0), q2 + V(x, 0, 0)], .022, "gris_osc", 5) for x in (-.38, .38)]; codo = anim(q1, "anim_rot", va, g2); s.malla(T + "panto_b", m, d, codo, sube)
        m = Malla(); [m.tubo([q2 + V(-.80, q, -.06), q2 + V(-.62, q, .06), q2 + V(.62, q, .06), q2 + V(.80, q, -.06)], .020, "cobre", 5) for q in (-.14, .14)]; [m.tubo([q2 + V(x, -.14, .03), q2 + V(x, .14, .03)], .014, "gris_osc", 4) for x in (-.38, .38)]; s.malla(T + "panto_c", m, d, anim(q2, "anim_rot", va, g), codo, sube)
    return f


# Lo que hace quien maneja un vehiculo de calle: traccion, freno, motor en marcha y D/N/R (sin esto el trambus no se mueve)
# Luces, guinos y bocina de quien maneja (en el trafico los escribe el motor)
LUCES = """
{trigger:kw_scheinwerfer_toggle}
	(L.L.AI_Light) 0.5 < (S.L.AI_Light)
	(L.L.AI_Light) (S.L.AI_Interiorlight)
{end}

{trigger:kw_standlicht_toggle}
	(L.L.AI_Light) 0.5 < (S.L.AI_Light)
{end}

{trigger:cp_licht_unterdeck_toggle}
	(L.L.AI_Interiorlight) 0.5 < (S.L.AI_Interiorlight)
{end}

{trigger:horn}
	(T.L.ev_AI_Horn)
{end}
"""
GUINOS = """
{trigger:kw_blinker_links}
	(L.L.tr_bl) 1 = ! (S.L.tr_bl)
{end}

{trigger:kw_blinker_rechts}
	(L.L.tr_bl) 2 = ! 2 * (S.L.tr_bl)
{end}

{trigger:kw_blinker_warn}
	(L.L.tr_bl) 3 = ! 3 * (S.L.tr_bl)
{end}

{trigger:kw_blinker_aus}
	0 (S.L.tr_bl)
{end}
"""
MANEJO = """{frame}
	(M.L.tr_todo)
'	Traccion para quien maneja (el trolebus usa la suya y de aca solo el sentido)
	1 (S.L.engine_on)
	(L.L.tr_fase) (L.S.Timegap) + (S.L.tr_fase)
	(L.L.tr_fase) 0.7 >
	{if}
		0 (S.L.tr_fase)
	{endif}
	(L.L.tr_bl) 0.5 >
	{if}
		(L.L.tr_bl) 2 = ! (L.L.tr_fase) 0.35 < && (S.L.tr_guino_L)
		(L.L.tr_bl) 1.5 > (L.L.tr_fase) 0.35 < && (S.L.tr_guino_R)
	{endif}
	1 (L.L.tr_marcha) - (S.L.Trolley_Direction)
	(L.L.tr_marcha) 0 <
	{if}
		-1 (S.L.Trolley_Direction)
	{endif}
	(L.L.tr_vel) 60 * 800 + (S.L.engine_n)
	(L.L.Velocity) abs 3.6 / (S.L.tr_vel)
	(L.L.Throttle) 115200 * (L.L.tr_vel) 1 max / 11500 (L.L.Throttle) * min (S.L.M_Wheel)
	(L.L.tr_marcha) 0 <
	{if}
		(L.L.tr_vel) 5 <
		{if}
			(L.L.M_Wheel) -0.5 * (S.L.M_Wheel)
		{else}
			0 (S.L.M_Wheel)
		{endif}
	{endif}
	(L.L.tr_marcha) 0.5 > (L.L.tr_vel) 20 > ||
	{if}
		0 (S.L.M_Wheel)
	{endif}
	(L.L.Brake) 90000 * (S.L.Brakeforce)
	(L.L.Throttle) 0.02 < (L.L.tr_vel) 0.4 < &&
	{if}
		(L.L.Brakeforce) 25000 max (S.L.Brakeforce)
	{endif}
{end}

{trigger:automatic_D}
	0 (S.L.tr_marcha)
{end}

{trigger:automatic_N}
	1 (S.L.tr_marcha)
{end}

{trigger:automatic_R}
	(L.L.tr_vel) 1 <
	{if}
		-1 (S.L.tr_marcha)
	{endif}
{end}
"""


def guion(nombre, riel, panto, izq=False):
    v = "tr_puerta_d tr_puerta_i tr_puerta_d_sale tr_puerta_i_sale tr_td tr_ti tr_od tr_oi tr_x tr_y tr_colas tr_faros tr_guino_L tr_guino_R tr_panto tr_t tr_sd tr_si tr_cd tr_ci tr_vd tr_vi tr_bl tr_fase".split() + ["PAX_%s%d_%s" % (a, i, b) for a in ("Entry", "Exit") for i in range(8) for b in ("Open", "Req")] + ["boogie_0_rot", "boogie_1_rot", "articulation_0_alpha", "articulation_0_beta"] + ["Trolley_Pole%d_%s" % (k, q) for k in (1, 2) for q in ("Elev", "Azim")] + ["AI_Scheduled_AtStation", "AI_Scheduled_AtStation_Side", "train_me_reverse", "AI_Light", "AI_Interiorlight", "AI_Brakelight"] + ["AI_target_index"] + (["tr_mando", "tr_aguja"] if riel else ["tr_marcha", "tr_vel", "engine_on", "engine_n", "Trolley_Direction"])
    txt(f"script/tr_{nombre}_str.txt", "tr_cartel\nSetLineTo\n")
    txt(f"script/tr_{nombre}_var.txt", "\n".join(v) + "\n"); L = lambda x: f"(L.L.{x})"; S = lambda x: f"(S.L.{x})"; V_ = 1 / (1.8 if riel else 1.5); o = f"'\tPuertas, luces de cola y pantografo de los vehiculos de transporte de Feditor\n\n{{macro:tr_todo}}\n"
    for l in "di": o += f"\t{L('tr_c' + l)} {L('tr_v' + l)} = !\n\t{{if}}\n\t\t{L('tr_o' + l)} 0.5 < {S('tr_o' + l)}\n\t\t{L('tr_c' + l)} {S('tr_v' + l)}\n\t{{endif}}\n"
    o += f"\t{L('AI_Scheduled_AtStation')} 0.5 > {L('Velocity')} abs 0.8 < &&\n\t{{if}}\n\t\t{L('AI_Scheduled_AtStation_Side')} 1.5 > {S('tr_x')}\n\t\t{L('AI_Scheduled_AtStation_Side')} 0.5 < {L('tr_x')} max {S('tr_td')}\n\t\t{L('AI_Scheduled_AtStation_Side')} 0.5 > {S('tr_ti')}\n" + (f"\t\t{L('train_me_reverse')} 0.5 >\n\t\t{{if}}\n\t\t\t{L('tr_td')} {S('tr_y')}\n\t\t\t{L('tr_ti')} {S('tr_td')}\n\t\t\t{L('tr_y')} {S('tr_ti')}\n\t\t{{endif}}\n" if riel else f"\t\t1 {S('tr_ti' if izq else 'tr_td')}\n\t\t0 {S('tr_td' if izq else 'tr_ti')}\n") + f"\t{{else}}\n\t\t{L('tr_od')} {S('tr_td')}\n\t\t{L('tr_oi')} {S('tr_ti')}\n" + (f"\t\t{L('train_me_reverse')} 0.5 >\n\t\t{{if}}\n\t\t\t{L('tr_oi')} {S('tr_td')}\n\t\t\t{L('tr_od')} {S('tr_ti')}\n\t\t{{endif}}\n" if riel else "") + f"\t{{endif}}\n"
    o += f"\t{L('Velocity')} abs 3 >\n\t{{if}}\n\t\t0 {S('tr_od')}\n\t\t0 {S('tr_oi')}\n\t\t0 {S('tr_td')}\n\t\t0 {S('tr_ti')}\n\t{{endif}}\n\t(L.S.Timegap) {V_:.4f} * {S('tr_t')}\n"
    for l in "di":
        p = f"tr_puerta_{l}"; o += f"\t{L('tr_t' + l)} {L(p)} - {L('tr_t')} min 0 {L('tr_t')} - max {L(p)} + {S(p)}\n\t{L(p)} 8 * 1 min {S(p + '_sale')}\n"
    for l in "di": o += f"\t{L('tr_t' + l)} {L('tr_s' + l)} >\n\t{{if}}\n\t\t(T.L.ev_tr_abre)\n\t{{endif}}\n\t{L('tr_t' + l)} {L('tr_s' + l)} <\n\t{{if}}\n\t\t(T.L.ev_tr_cierra)\n\t{{endif}}\n\t{L('tr_t' + l)} {S('tr_s' + l)}\n"
    if panto: o += f"\t{L('tr_panto')} (L.S.Timegap) 0.12 * + 1 min {S('tr_panto')}\n"
    for i in range(8): o += f"\t{L('tr_puerta_' + ('i' if riel and i % 2 or izq else 'd'))} 0.75 > (S.L.PAX_Entry{i}_Open)\n\t{L('tr_puerta_' + ('i' if riel and i % 2 or izq else 'd'))} 0.75 > (S.L.PAX_Exit{i}_Open)\n"
    o += f"\t{L('AI_Blinker_L')} {S('tr_guino_L')}\n\t{L('AI_Blinker_R')} {S('tr_guino_R')}\n" if not riel else f"\t{L('train_me_reverse')} 0.5 < {L('AI_Light')} * {S('tr_faros')}\n\t{L('train_me_reverse')} 0.5 > {L('AI_Light')} * {S('tr_colas')}\n"
    o += "{end}\n\n{trigger:bus_doorfront0}\n\t(L.L.@) 1 + (S.L.@)\n{end}\n\n{trigger:bus_dooraft}\n\t(L.L.tr_ci) 1 + (S.L.tr_ci)\n{end}\n\n{frame}\n\t(M.L.tr_todo)\n{end}\n\n{frame_ai}\n\t(M.L.tr_todo)\n{end}\n"
    o = o.replace("@", "tr_ci" if izq else "tr_cd")
    if not riel: o = o.replace("{frame}\n\t(M.L.tr_todo)\n{end}\n", MANEJO).replace("{frame_ai}\n", "{frame_ai}\n\t1 (S.L.Trolley_Direction)\n")
    o += '\n{trigger:ai_scheduled_settarget}\n\t(L.$.SetLineTo) $RemoveSpaces " " $+ (L.L.AI_target_index) 0 (M.V.GetTerminusString) $RemoveSpaces $+ (S.$.tr_cartel)\n{end}\n'
    o = o.replace("{frame}\n\t(M.L.tr_todo)\n", "{frame}\n\t(M.L.tr_todo)\n\t(L.L.Brake) 0.05 > (S.L.AI_Brakelight)\n") .replace("(S.L.AI_Brakelight)\n", "(S.L.AI_Brakelight)\n" + ("\t(L.L.Throttle) (L.L.Brake) - (S.L.tr_mando)\n\t(L.L.Velocity) abs 120 min 2.25 * 135 - (S.L.tr_aguja)\n" if riel else "")) + LUCES + ("" if riel else GUINOS)
    txt(f"script/tr_{nombre}.osc", o)


def ficha(c, en, masa, kw, fam, lead=True, sig=None, rev=False, extra="", frena=1.):
    """el .ovh"""
    v = c.v; pl = v.y1 + (c.del_.n if isinstance(c.del_, NS) else 0); pa = v.y0 - (c.det.n if isinstance(c.det, NS) else 0); L = pl - pa; ej = [v.bogie + v.batalla / 2, v.bogie - v.batalla / 2, -v.bogie + v.batalla / 2, -v.bogie - v.batalla / 2] if v.riel else list(v.ejes); s = f"Vehiculo del editor (Feditor), tools/own_transit\n\n"
    if en: s += bl("friendlyname", "Feditor", en)
    s += bl("type", 2) if v.riel else ""
    s += bl("sound", f"sound\\tr_{'riel' if v.riel else 'calle'}.cfg") if lead else bl("scriptshare")
    s += bl("model", f"model\\{c.a}.cfg") + bl("paths", f"model\\{c.a}_pasos.cfg") + bl("passengercabin", f"model\\{c.a}_gente.cfg") + bl("varnamelist", 1, f"script\\tr_{fam}_var.txt") + bl("stringvarnamelist", 1, f"script\\tr_{fam}_str.txt") + (bl("script", 1, f"script\\tr_{fam}.osc") if lead else "")
    s += bl("mass", masa) + bl("momentofintertia", masa * L * L / 12, masa * L * L / 12, masa * 1.6) + bl("boundingbox", v.W, L, v.zt - .3, 0, (pl + pa) / 2, .3 + (v.zt - .3) / 2) + bl("schwerpunkt", v.zp + .15) + bl("rollwiderstand", masa * (13 if v.riel else 90)) + bl("rot_pnt_long", 0 if v.riel else ej[-1]) + bl("inv_min_turnradius", .01 if v.riel else .125) + bl("ai_deltaheight", 0) + extra
    for e, y in enumerate(ej): s += bl("newachse", "achse_long", y, "achse_maxwidth", v.trocha + .2 if v.riel else 2.4, "achse_minwidth", v.trocha - .1 if v.riel else 1.6, "achse_raddurchmesser", 2 * v.rueda, "achse_feder", masa * 1000 * 9.81 / len(ej) / 2 / 55, "achse_maxforce", masa * 9.81 * (1.6 if v.riel else 2) / len(ej), "achse_daempfer", masa * 3.2, "achse_antrieb", int(v.riel or (e == len(ej) - 1 and lead or not lead)))
    if v.riel: s += bl("boogies", v.bogie) + bl("sinus", v.rueda, v.trocha, .03, .6) + bl("rail_body_osc", 1.0, 4.2, 1.6, 6.2, 2.4, 7.2, 2.6)
    if v.cabina: x, y, z = c.ojo; s += bl("add_camera_driver", x, y, z, 0, 58, 0, -5)
    s += bl("add_camera_pax", .3, .5, v.zp + 1.6, 0, 62, 0, -6) + bl("add_camera_pax", -.3, .5, v.zp + 1.6, 0, 62, 180, -6) + bl("set_camera_std", 0) + bl("set_camera_outside_center", 0, 0, 1.6); txt(f"{c.a if not rev else c.a + '_r'}{'.ovh' if v.riel else '.bus'}", s); return L


def sonidos():
    """los wav, sintetizados por tools/own_cars/genera.py"""
    de = os.environ.get("COCHES_SONIDO", os.path.join(ACA, "..", "..", "assets", "own_cars", "sound")); os.makedirs(os.path.join(SAL, "sound"), exist_ok=True); [shutil.copy(f"{de}/{w}.wav", os.path.join(SAL, "sound", f"tr_{w}.wav")) for w in ("electrico", "rodar", "puerta_abre", "puerta_cierra", "bocina")]
    cu = lambda q: "[volcurve]\nVelocity\n" + "".join(f"[pnt]\n{a}\n{b}\n" for a, b in q) + "\n"; la = lambda f, ref, vol, z, ra, q: f"[loopsound]\ntr_{f}.wav\n22050\nVelocity\n{ref}\n{vol}\n\n[3d]\n0\n0\n{z}\n{ra}\n\n" + cu(q)
    for n, ref, ro in (("riel", 45, 1.), ("calle", 40, .6)): txt(f"sound/tr_{n}.cfg", "Sonidos propios del editor (Feditor), sintetizados\n\n" + la("electrico", ref, .35, .6, 9, [(0, 0), (3, .5), (30, .8), (70, .5)]) + la("rodar", 60, ro, .3, 9, [(0, 0), (10, .15), (40, .6), (90, 1)]) + "".join(f"[sound]\ntr_{w}.wav\n{vo}\n\n[3d]\n0\n{y}\n1.5\n{ra}\n\n[trigger]\n{ev}\n\n" for w, vo, y, ra, ev in (("puerta_abre", .8, 0, 8, "ev_tr_abre"), ("puerta_cierra", .8, 0, 9, "ev_tr_cierra"), ("bocina", 1, 6, 25, "ev_AI_Horn"))))


def letra(T):
    """la del cartel: DejaVu Sans Condensed Bold (libre), hecha puntos"""
    import matplotlib; from PIL import Image, ImageDraw, ImageFont; F_ = ImageFont.truetype(matplotlib.get_data_path() + "/fonts/ttf/DejaVuSans-Bold.ttf", 46); cs = [c for c in map(lambda i: bytes([i]).decode("cp1252", "ignore"), range(33, 256)) if c and c.isprintable() and c != "\xad" and not c.isspace()]; W, H = 1024, 512; im = Image.new("L", (W, H)); p = ImageDraw.Draw(im); x = y = 2; o = "Letra del cartel de destino (Feditor)\n\n" + bl("newfont", "Feditor_Cartel", "Feditor_Cartel.bmp", "Feditor_Cartel.bmp", 60, 3)
    for c in cs:
        a, _, b, _ = F_.getbbox(c); w = int(b - a) + 1
        if x + w + 3 > W: x = 2; y += 62
        p.text((x - a, y), c, font=F_, fill=255); o += bl("char", c, x, x + w, y); x += w + 3
    assert y + 60 <= H, y; os.makedirs(os.path.join(SAL, "fonts"), exist_ok=True); im.convert("RGB").save(os.path.join(SAL, "fonts", "Feditor_Cartel.bmp")); txt("fonts/Feditor_Cartel.oft", o); D.dds(T + "/tr_cartel.dds", Image.new("RGB", (16, 16), (0, 0, 0)))


def main():
    [shutil.rmtree(os.path.join(SAL, q), ignore_errors=True) for q in ("model", "texture", "script", "fonts")]; [os.remove(os.path.join(SAL, f)) for f in os.listdir(SAL) if f.endswith((".ovh", ".bus"))]; T = os.path.join(SAL, "texture"); os.makedirs(T, exist_ok=True)
    D.dds(T + "/tr_piezas.dds", D.piezas()); D.dds(T + "/tr_vidrio.dds", D.vidrio(), (96, 60)); D.dds(T + "/tr_luces.dds", D.luces()); D.dds(T + "/tr_luces_n.dds", D.luces(True)); from PIL import Image
    D.dds(T + "/tr_luz_interior.dds", Image.new("RGB", (16, 16), (236, 238, 236))); D.dds(T + "/tr_luz_interior_n.dds", Image.new("RGB", (16, 16), (255, 252, 240))); a = np.linspace(0, 1, 128)[:, None, None]; D.dds(T + "/tr_cielo.dds", Image.fromarray(np.broadcast_to(np.where(a < .5, np.array([214, 226, 238]) * (1 - .35 * a), np.array([104, 106, 104]) * (1.25 - .5 * a)), (128, 128, 3)).astype("uint8")))
    for g, fr, z in (("riel", (1.62, 1.80), 1.02), ("calle", (1.00, 1.14), .42)):
        it = ""
        for n in D.ESQUEMAS:
            for q, su in (("limpio", .0), ("sucio", .8)): os.makedirs(f"{T}/{g}", exist_ok=True); D.dds(f"{T}/{g}/{n}_{q}.dds", D.pintura(n, su, fr, z)); it += f"[item]\n{n.replace('_', ' y ').capitalize()} {q}\ntr_pintura\n{n}_{q}.dds\n\n"
        txt(f"texture/{g}/{g}.cti", it)
    D.dds(T + "/tr_pintura.dds", D.pintura("blanco_azul", 0, (1.0, 1.14), .42)); R = {}
    def pon(c, **k): L = ficha(c, **k); R[c.a] = dict(tris=c.cu, largo=round(L, 2), sentados=len(c.as_), parados=c.pie, puertas=len(c.puertas)); print(f"{c.a:14s}", *c.cu, R[c.a])
    TV = bl("trolley_pole", "side left", "pos -0.32 -1.1 3.36", "length 6.2", "visible 0", "motor 1") + bl("trolley_pole", "side right", "pos 0.32 -1.1 3.36", "length 6.2", "visible 0", "motor 1") + bl("trolley_async", "max_force 30000") + bl("trolley_battery", "kwh 30")
    # subte: cabina, intermedio con zapata de tercer riel
    zap = "".join(bl("contact_shoe", x, y, .18, 0, 0, 0) for x in (-1.32, 1.32) for y in (5.9, -5.9)); cr = bl("rail_class", "metro") + bl("rail_power", "third_rail")
    en = lambda c, sig, rev: bl("coupling_front", 0, c.v.y1 + .25 + (c.del_.n - .1 if isinstance(c.del_, NS) else 0), .72) + bl("coupling_back", 0, c.v.y0 - .25, .72)
    sonidos(); letra(T)
    a = Coche("subte_a", subte(True), TROMPA["subte"], "paso").hace(); pon(a, en="Metro car, cab", masa=34, kw=400, fam="subte", extra=en(a, 0, 0) + cr + zap); b = Coche("subte_b", subte(False), "paso", "paso").hace(); pon(b, en="Metro car, middle", masa=31, kw=400, fam="subte", extra=en(b, 0, 0) + cr + zap); guion("subte", True, False)
    ct = bl("rail_class", "train") + bl("rail_power", "catenary") + bl("pantograph_var", "tr_panto")
    a = Coche("tren_a", tren(True), TROMPA["tren"], "paso", (pantografo(-5.6),)).hace(); pon(a, en="Commuter train, cab", masa=44, kw=600, fam="tren", extra=en(a, 0, 0) + ct); b = Coche("tren_b", tren(False), "paso", "paso").hace(); pon(b, en="Commuter train, middle", masa=39, kw=600, fam="tren", extra=en(b, 0, 0) + bl("rail_class", "train") + bl("rail_power", "catenary")); guion("tren", True, True)
    guion("calle", False, False); guion("calle_i", False, False, True)
    for su, iz in (("", lambda v: v), ("_izq", izq)):                                            # (mano derecha y mano izquierda)
        fa_ = "calle_i" if su else "calle"; no = " (left-hand traffic)" if su else ""
        a = Coche("trolebus" + su, iz(trole()), TROMPA["trolebus"], COLA_, (pertigas(6.2, -1.1, 3.36),)).hace(); pon(a, en="Trolleybus" + no, masa=12.4, kw=180, fam=fa_, extra=TV)
        va, vb = iz(bus_a()), iz(bus_b()); vb.eje0 = 2; ya, yb = va.y0, vb.y1; hu = 1.10; fa, fb = fuelle(ya - hu, ya, False), fuelle(yb, yb + hu, True); J = ya - hu / 2, yb + hu / 2
        a = Coche("trambus" + su, va, TROMPA["trambus_a"], "fuelle", (fa,)).hace(); b = Coche(f"trambus{su}_b", vb, "fuelle", COLA_, (fb,)).hace()
        pon(a, en="Tram-bus" + no, masa=11.8, kw=240, fam=fa_, extra=bl("coupling_back", 0, J[0], .32) + bl("couple_back", f"trambus{su}_b.bus", "false")); pon(b, en=None, masa=8.6, kw=0, fam=fa_, lead=False, extra=bl("coupling_front", 0, J[1], .32) + bl("coupling_front_character", 52, -12, 12, 1) + "[couple_front_open_for_sound]\n\n")
    for n, L in (("Feditor subte (4 coches)", [("subte_a", 0), ("subte_b", 0), ("subte_b", 0), ("subte_a", 1)]), ("Feditor subte (6 coches)", [("subte_a", 0)] + [("subte_b", 0)] * 4 + [("subte_a", 1)]), ("Feditor tren (3 coches)", [("tren_a", 0), ("tren_b", 0), ("tren_a", 1)]), ("Feditor tren (6 coches)", [("tren_a", 0)] + [("tren_b", 0)] * 4 + [("tren_a", 1)])): txt(f"trains/{n}.zug", "".join(f"vehicles\\{CARP}\\{a}.ovh\n{r}\n" for a, r in L))
    json.dump(R, open(os.path.join(SAL, "medidas.json"), "w"), indent=1)
if __name__ == "__main__": main(); print("falta: python cierra.py")
