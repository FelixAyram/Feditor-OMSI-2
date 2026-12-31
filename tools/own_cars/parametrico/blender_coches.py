"""Dentro de Blender: arma las mallas (.o3d), los modelos (.cfg), los vehiculos (.ovh) y los estacionados (.sco) de cada coche.
    blender -b --factory-startup -P blender_coches.py -- <carpeta de salida> [archivo ...]        (lo llama genera.py)"""
import json, math, os, sys, time
ACA = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, ACA); sys.dont_write_bytecode = True
import bpy
import numpy as np
from forma import *
from cuerpo import Formas, carroceria, par
from partes import *
import modelos

ARG = sys.argv[sys.argv.index("--") + 1:]; SAL = ARG[0]
PRO = "Coche propio del editor (Feditor), generado por tools/own_cars"
def txt(p, s): p = os.path.join(SAL, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "w", encoding="cp1252", newline="\r\n").write(s)
F = lambda x: f"{float(x):.4f}".rstrip("0").rstrip(".") if abs(x) > 5e-5 else "0"
carpeta = lambda t: {"clasico": "clasicos", "taxi": "taxis", "furgoneta": "furgonetas"}.get(t.clase, "todos")


def anim(origen, tipo, var, factor, *giros): return "\n[newanim]\norigin_trans\n" + "\n".join(F(v) for v in origen) + "\n" + "".join(f"origin_rot_{e}\n{F(g)}\n" for e, g in giros) + f"{tipo}\n{var}\n{F(factor)}\n"
def luz(p, d, col, tam, var, k): return "\n[light_enh_2]\n" + "\n".join([*(F(v) for v in p), "0", str(d), "0", "0", "0", "1", "0", "0", *(str(c) for c in col), F(tam), "220", "250", var, F(k), "0.1", "1", "1", "0.04"]) + "\n"


def uno(i):
    t = i; a = t.archivo; os.makedirs(os.path.join(SAL, "model"), exist_ok=True); cu = {n: 0 for n in range(4)}; pint = f"coche_pintura.dds"; cfg = [f"{PRO}: {t.en}\n\n[CTC]\nColorscheme\nTexture\\{carpeta(t)}\n0\n\n[CTCTexture]\ncoche_pintura\n{pint}\n\n[CTCTexture]\ncoche_gente\ncoche_gente.dds\n\n[LOD]\n0.01\n"]
    def malla(nom, m, nivel, *extra, ver=None, cuenta=True):
        _, tr, tx = o3d(os.path.join(SAL, "model", f"{a}_{nom}.o3d"), m); cu[nivel] += tr if cuenta else 0; s = f"\n[mesh]\n{a}_{nom}.o3d\n"
        for x in tx:
            s += f"\n[matl]\n{x}\n0\n"
            if x == TEXTURA[PINTURA]: s += "\n[matl_envmap]\ncoche_cielo.dds\n1\n"
            if x == TEXTURA[VIDRIO]: s += "\n[matl_envmap]\ncoche_cielo.dds\n0.35\n\n[matl_alpha]\n2\n"
        v, q = ver or ("coche_nivel", nivel); s += f"\n[visible]\n{v}\n{q}\n"
        cfg.append(s + "".join(extra))
    F_ = Formas(t); A = asientos(F_); L_ = F_.L; q = L_.E1 * .84; zf = float(L_.tope(q)[0]) - .12; pf = L_.en(q, zf)[0][0]; xf, yf = pf[0], pf[1] + .03; q = L_.S - (L_.S - L_.E2) * .90; zq = float(L_.tope(q)[0]) - .13; pc, nc = (v[0] for v in L_.en(q, zq)); pc = pc + nc * .03; L = ""
    for l in (1, -1):
        g = "R" if l > 0 else "L"; L += luz((l * xf, yf, zf), 1, (255, 244, 220), .20, "AI_Light", 1) + luz((l * (xf + .08), yf - .05, zf - .01), 1, (255, 150, 10), .10, f"coche_guino_{g}", .9)
        L += luz((l * pc[0], pc[1], pc[2] + .03), -1, (255, 14, 8), .10, "AI_Light", .6) + luz((l * pc[0], pc[1], pc[2] + .03), -1, (255, 14, 8), .20, "AI_Brakelight", 1) + luz((l * pc[0], pc[1], pc[2] - .03), -1, (255, 150, 10), .12, f"coche_guino_{g}", .9)
    # nivel 0
    C, PU, VI, VP = carroceria(F_, 0); C = Malla().suma(C, interior(F_, 0)); malla("cuerpo", C, 0, L)
    vc = volante_centro(F_); malla("volante", volante(F_).mueve(lambda P: P + vc), 0, anim(vc, "anim_rot", "Axle_Steering_0_L", 860, ("x", INCLINA), ("z", 90)))
    r = rueda(t, 0); ejes = (F_.eje_d, F_.eje_t); x = .5 * t.ancho - .125
    for e, y in enumerate(ejes):
        for l, g in ((1, "R"), (-1, "L")):
            m = (r if l > 0 else r.espejo()).mueve(lambda P: P + [l * x, y, t.rueda]); an = anim((l * x, y, t.rueda), "anim_rot", f"Wheel_Rotation_{e}_{g}", 57.2958)
            if e == 0: an += anim((l * x, y, t.rueda), "anim_rot", f"Axle_Steering_0_{g}", 57.2958, ("y", -90))
            malla(f"r{e}{g}", m, 0, an)
    puertas = []; vidrios = []
    for p in PU:
        for k, l in ((p, 1), (p - 1, -1)):
            if p == 3 and "corrediza" in t.extra and l < 0: C2 = Malla().suma(PU[p]).espejo(); C2.t = [x_ for x_ in C2.t]; malla(f"p{k}", C2, 0); continue        # (de ese lado, chapa fija)
            h, corre = bisagra(F_, p, l); sg = lambda m: m if l > 0 else m.espejo()
            an = anim((0, 0, 0), "anim_trans", "coche_puerta_3", -corre, ("z", -90)) + anim((0, 0, 0), "anim_trans", "coche_puerta_3_sale", .07) if corre else anim(h, "anim_rot", f"coche_puerta_{k}", l * MAX, ("y", -90))
            puertas.append((k, h, (F_.pA - F_.pB) if p == 1 else (F_.pB - F_.pC), l, corre)); malla(f"p{k}", sg(PU[p]), 0, an); vidrios += [(f"v{k}", sg(VP[p]), an)] if VP[p].t else []
    # la gente: una variable por asiento dice quien se ve y con que detalle (nivel * 10 + figura; 0 nadie)
    for k in range(len(A)):
        for quien in ((1, 2) if k == 0 else (2 if k != 2 else 1,)): malla(f"g{k}_{quien}", persona(F_, 0, k, quien), 0, ver=(f"coche_ver_{k}", quien if k == 0 else 1), cuenta=quien != 2 or k > 0)
    malla("vidrio", VI, 0)
    for n_, m, an in vidrios: malla(n_, m, 0, an)
    # nivel 1: puertas y ruedas de cada eje juntas
    C, _, VI, _ = carroceria(F_, 1); malla("m", Malla().suma(C, interior(F_, 1)), 1, L); r = rueda(t, 1)
    for e, y in enumerate(ejes): malla(f"mr{e}", par(r.mueve(lambda P: P + [x, y, t.rueda])), 1, anim((0, y, t.rueda), "anim_rot", f"Wheel_Rotation_{e}_L", 57.2958))
    for k in range(2): malla(f"mg{k}", persona(F_, 1, k, 1 + k), 1, ver=(f"coche_ver_{k}", 11))
    malla("mv", VI, 1)
    for n in (2, 3): malla("lejos" if n == 3 else "l", lejos(F_, n), n, L)
    txt(f"model/{a}.cfg", "".join(cfg))
    ovh(t, A, ejes); sco(t)
    lin = [f"coche {a}.ovh {t.clase} {F(t.ancho)} {F(t.largo)} {F(t.alto)} {F(t.batalla)} {F(2 * x)} {F(t.rueda)} {t.masa} {t.kw} {t.tope} {t.precio} {max(18, round(t.precio * .0032 / 5) * 5)} " + " ".join(str(cu[n]) for n in range(4)), f"es {t.es}", f"en {t.en}"]
    de = lambda k: k if t.puertas == 4 or k < 2 else k - 2
    lin += [f"asiento {F(p[0])} {F(p[1])} {F(p[2])} 0 20 {de(k)}" for k, p in enumerate(A)] + [f"puerta {k} {F(h[0])} {F(h[1])} {F(h[2])} {F(la)} {F(t.despeje + .1)} {F(t.alto - .08)} {l} {F(MAX)} {F(c)}" for k, h, la, l, c in sorted(puertas, key=lambda q: q[0])]
    return "\n".join(lin) + "\n", cu, a


def ovh(t, A, ejes):
    m = t.masa / 1000; x, y, z = A[0]
    q = f"{PRO}\n\n[registration_free]\n\n[friendlyname]\nFeditor\n{t.en}\n\n[ai_veh_type]\n{1 if t.clase == 'taxi' else 0}\n\n[model]\nmodel\\{t.archivo}.cfg\n\n[sound]\nsound\\{sonido(t)}.cfg\n\n[varnamelist]\n1\nscript\\coche_varlist.txt\n\n[mass]\n{F(m)}\n\n[momentofintertia]\n{F(m * 1.25)}\n{F(m * .36)}\n{F(m * 1.35)}\n\n[boundingbox]\n{F(t.ancho)}\n{F(t.largo)}\n{F(t.alto - .12)}\n0\n0\n{F(.12 + (t.alto - .12) / 2)}\n\n[schwerpunkt]\n{F(.36 * t.alto)}\n\n[rollwiderstand]\n{round(t.masa * .14)}\n\n[rot_pnt_long]\n{F(ejes[1])}\n\n[inv_min_turnradius]\n{F(.62 / t.batalla / 1.18)}\n\n[ai_deltaheight]\n0\n"
    for e, yy in enumerate(ejes): q += f"\n[newachse]\nachse_long\n{F(yy)}\nachse_maxwidth\n{F(t.ancho - .04)}\nachse_minwidth\n{F(t.ancho - .46)}\nachse_raddurchmesser\n{F(2 * t.rueda)}\nachse_feder\n{F(t.masa * .030)}\nachse_maxforce\n{F(t.masa * .0145)}\nachse_daempfer\n{F(t.masa * .0030)}\nachse_antrieb\n{int(e == (1 if t.clase in ('deportivo', 'clasico', 'pickup') else 0))}\nachse_inertia_inv\n0.03\n"
    q += f"\n[add_camera_driver]\n{F(x)}\n{F(y - .05)}\n{F(z + .68)}\n0\n55\n0\n-4\n\n[add_camera_pax]\n{F(-x)}\n{F(y - .05)}\n{F(z + .66)}\n0\n55\n0\n-4\n\n[set_camera_std]\n0\n\n[set_camera_outside_center]\n0\n0\n{F(t.alto * .6)}\n"; txt(t.archivo + ".ovh", q)


def sco(t):
    a = t.archivo; s = f"{PRO}\n\n[friendlyname]\nFeditor {t.en}\n\n[groups]\n2\nFeditor\nCars\n\n[CTC]\nColorscheme\nTexture\\{carpeta(t)}\n0\n\n[CTCTexture]\ncoche_pintura\ncoche_pintura.dds\n"
    # (estacionado y vacio: el nivel 1 de cerca, con su vidrio; el 2 de lejos)
    p = lambda lod, ms: f"\n[LOD]\n{lod}\n" + "".join(f"\n[mesh]\n{a}_{n}.o3d\n" + "".join(f"\n[matl]\n{x}\n0\n" + ("\n[matl_envmap]\ncoche_cielo.dds\n1\n" if x == TEXTURA[0] else "\n[matl_envmap]\ncoche_cielo.dds\n0.35\n\n[matl_alpha]\n2\n" if x == TEXTURA[2] else "") for x in tx) for n, tx in ms)
    txt(a + ".sco", s + p(.05, [("m", TEXTURA[:2]), ("mr0", TEXTURA[1:2]), ("mr1", TEXTURA[1:2]), ("mv", TEXTURA[2:3])]) + p(.005, [("l", TEXTURA[:2])]) + f"\n[collision_mesh]\n{a}_lejos.o3d\n")


sonido = lambda t: "electrico" if "electrico" in t.extra else "diesel" if t.clase in ("furgoneta", "pickup") else "deportivo" if t.clase == "deportivo" else "nafta"


def bisagra(F, p, lado):
    y = F.pA if p == 1 else F.pB; return V([lado * (F.medio(y, .55) - .03), y, 0]), (abs(F.pB - F.pC) - .05 if p == 3 and "corrediza" in F.t.extra and lado > 0 else 0)


def lejos(F, n):
    """niveles 2 y 3: una sola malla, con las ruedas y todo, sin vidrio transparente"""
    t = F.t; C, _, VI, _ = carroceria(F, n); r = rueda(t, n)
    for e in (F.eje_d, F.eje_t): C.suma(par(r.mueve(lambda P: P + [.5 * t.ancho - .125 if n == 2 else 0, e, t.rueda])))
    return C.suma(VI)


if __name__ == "__main__":
    bpy.ops.wm.read_factory_settings(use_empty=True); o = []; t0 = time.time()
    for t in modelos.TIPOS:
        if len(ARG) > 1 and t.archivo not in ARG[1:]: continue
        t1 = time.time(); txt_, cu, a = uno(t); o.append(dict(archivo=a, texto=txt_, tris=[cu[n] for n in range(4)], seg=round(time.time() - t1, 2))); print("COCHE", a, *o[-1]["tris"], o[-1]["seg"], "s", flush=True)
    json.dump(o, open(os.path.join(SAL, "_coches.json"), "w", encoding="utf-8")); print("TODO", round(time.time() - t0, 1), "s")
