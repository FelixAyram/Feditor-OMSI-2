"""Dentro de Blender: arma las mallas (.o3d), los modelos (.cfg), los vehiculos (.ovh) y los estacionados (.sco) de cada coche.
    blender -b --factory-startup -P blender_coches.py -- <carpeta de salida> [archivo ...]        (lo llama genera.py)"""
import json, math, os, sys, time
ACA = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, ACA); sys.dont_write_bytecode = True
import bpy
import numpy as np
from forma import *
from partes import *
from importa import *
from autos import TIPOS
import espaldas, relojes

ARG = sys.argv[sys.argv.index("--") + 1:]; SAL = ARG[0]
PRO = "Coche del editor (Feditor), tools/own_cars; malla de Daniel Zhabotinsky (CC BY 4.0), modificada"
def txt(p, s): p = os.path.join(SAL, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "w", encoding="cp1252", newline="\r\n").write(s)
F = lambda x: f"{float(x):.4f}".rstrip("0").rstrip(".") if abs(x) > 5e-5 else "0"
carpeta = lambda t: {"clasico": "clasicos", "taxi": "taxis", "furgoneta": "furgonetas"}.get(t.clase, "todos")


def anim(origen, tipo, var, factor, *giros): return "\n[newanim]\norigin_trans\n" + "\n".join(F(v) for v in origen) + "\n" + "".join(f"origin_rot_{e}\n{F(g)}\n" for e, g in giros) + f"{tipo}\n{var}\n{F(factor)}\n"
def luz(p, d, col, tam, var, k): return "\n[light_enh_2]\n" + "\n".join([*(F(v) for v in p), "0", str(d), "0", "0", "0", "1", "0", "0", *(str(c) for c in col), F(tam), "220", "250", var, F(k), "0.1", "1", "1", "0.04"]) + "\n"


def uno(t):
    a = t.archivo; os.makedirs(os.path.join(SAL, "model"), exist_ok=True); cu = {n: 0 for n in range(4)}; nu = TIPOS.index(t); I = importa(t, nu); cfg = [f"{PRO}: {t.en}\n\n[CTC]\nColorscheme\nTexture\\{carpeta(t)}\n0\n\n[CTCTexture]\ncoche_pintura\ncoche_pintura.dds\n\n[CTCTexture]\ncoche_gente\ncoche_gente.dds\n\n[LOD]\n0.01\n"]
    def malla(nom, m, nivel, *extra, ver=None, cuenta=True):
        m = m if isinstance(m, Malla) else m.malla(); _, tr, tx = o3d(os.path.join(SAL, "model", f"{a}_{nom}.o3d"), m); cu[nivel] += tr if cuenta else 0; v, q = ver or ("coche_nivel", nivel); cfg.append(f"\n[mesh]\n{a}_{nom}.o3d\n" + "".join(matl(x) for x in tx) + f"\n[visible]\n{v}\n{q}\n" + "".join(extra))
    z = I["luz"]; L = ""
    for l in (1, -1):
        g = "R" if l > 0 else "L"; e = lambda k: z[k] * [l, 1, 1]; L += luz(e("faro"), 1, (255, 244, 220), .20, "AI_Light", 1) + luz(e("gd"), 1, (255, 150, 10), .10, f"coche_guino_{g}", .9) + luz(e("cola"), -1, (255, 14, 8), .10, "AI_Light", .6) + luz(e("freno"), -1, (255, 14, 8), .20, "AI_Brakelight", 1) + luz(e("gt"), -1, (255, 150, 10), .12, f"coche_guino_{g}", .9)
    # nivel 0
    vc = t.volante; av = anim(vc, "anim_rot", "Axle_Steering_0_L", 860, ("x", t.incl), ("z", 90))
    # (coche_cuerpo: 0 cualquiera, de cerca; 3 de lejos; 2 el que maneja el jugador, con el interior sin reducir)
    for k, cu_, vo in ((0, "cuerpo", "volante"), (2, "propio", "volante_propio")): malla(cu_, I["fijo" if k == 0 else "propio"], 0, L, ver=("coche_cuerpo", k), cuenta=k == 0); malla(vo, I["volante" if k == 0 else "volante_"].corre(vc), 0, av, ver=("coche_cuerpo", k), cuenta=k == 0)
    if I["relojes"] is not None:
        print("RELOJ", a, *[np.round(q, 3) for q in I["relojes"]], "volante", np.round(vc, 3)); pl, ags = relojes.tablero(I["relojes"], a + ".ovh", t.tope); malla("relojes", pl, 0, ver=("coche_cuerpo", 2), cuenta=False)
        for k, (m, p, inc, var, gr) in enumerate(ags): malla(f"aguja{k}", m, 0, anim(p, "anim_rot", var, gr, ("x", inc), ("z", 90)), ver=("coche_cuerpo", 2), cuenta=False)
    else: I["aviso"].append("SIN RELOJES")
    for e, y in enumerate(I["ys"]):
        for l, g in ((1, "R"), (-1, "L")):
            o = (l * I["xs"][e], y, t.rueda); an = anim(o, "anim_rot", f"Wheel_Rotation_{e}_{g}", 57.2958)
            if e == 0: an += anim(o, "anim_rot", f"Axle_Steering_0_{g}", 57.2958, ("y", 90))
            r = I["rd"][e]; malla(f"r{e}{g}", (r if l > 0 else r.espejo()).corre(o), 0, an)
    vidrios = []
    for k, h, la, l, corre, z0, z1 in t.bisagras:
        an = anim((0, 0, 0), "anim_trans", "coche_puerta_3", -corre, ("z", -90)) + anim((0, 0, 0), "anim_trans", "coche_puerta_3_sale", .09) if corre else anim(h, "anim_rot", f"coche_puerta_{k}", l * MAX, ("y", -90))
        malla(f"p{k}", I["PU"][k], 0, an); vidrios += [(f"v{k}", I["VP"][k], an)] if len(I["VP"][k]) else []
    # la gente: una variable por asiento dice quien se ve y con que detalle (nivel * 10 + figura; 0 nadie)
    for k in range(len(t.hip)):
        for quien in ((1, 2) if k == 0 else (2 if k != 2 else 1,)): malla(f"g{k}_{quien}", persona(t, 0, k, quien), 0, ver=(f"coche_ver_{k}", quien if k == 0 else 1), cuenta=quien != 2 or k > 0)
    malla("vidrio", I["vidrio"], 0)
    for n_, m, an in vidrios: malla(n_, m, 0, an)
    # nivel 1: puertas y ruedas de cada eje juntas
    malla("m", I["m1"], 1, L)
    def par(n, e): r = rueda_lejos(t, n, nu).corre((I["xs"][e], I["ys"][e], t.rueda)); return r.mas(r.espejo())
    for e, y in enumerate(I["ys"]): malla(f"mr{e}", par(1, e), 1, anim((0, y, t.rueda), "anim_rot", f"Wheel_Rotation_{e}_L", 57.2958))
    for k in range(2): malla(f"mg{k}", persona(t, 1, k, 1 + k), 1, ver=(f"coche_ver_{k}", 11))
    malla("mv", I["v1"], 1)
    for n in (2, 3):
        q = I[f"m{n}"].mas(par(n, 0), par(n, 1))
        if n == 2: q, h0, h1 = espaldas.tapa(q, TOPES.get("forro", 896)); I["info"] += f" | huecos {h0:.1f} -> {h1:.1f} %"
        malla("lejos" if n == 3 else "l", q, n, L)
    txt(f"model/{a}.cfg", "".join(cfg)); ovh(t, t.hip, I["ys"]); sco(t)
    lin = [f"coche {a}.ovh {t.clase} {F(t.ancho)} {F(t.largo)} {F(t.alto)} {F(t.batalla)} {F(t.trocha)} {F(t.rueda)} {t.masa} {t.kw} {t.tope} {t.precio} {max(18, round(t.precio * .0032 / 5) * 5)} " + " ".join(str(cu[n]) for n in range(4)), f"es {t.es}", f"en {t.en}"]
    de = lambda k: k if t.puertas == 4 or k < 2 else k - 2
    lin += [f"asiento {F(p[0])} {F(p[1])} {F(p[2])} 0 20 {de(k)}" for k, p in enumerate(t.hip)] + [f"puerta {k} {F(h[0])} {F(h[1])} {F(h[2])} {F(la)} {F(z0)} {F(max(z1, .78 * t.alto))} {l} {F(MAX)} {F(c)}" for k, h, la, l, c, z0, z1 in sorted(t.bisagras, key=lambda q: q[0])]
    return "\n".join(lin) + "\n", cu, a, I


def matl(x): return f"\n[matl]\n{x}\n0\n" + {TEXTURA[PINTURA]: "\n[matl_envmap]\ncoche_cielo.dds\n1\n", TEXTURA[VIDRIO]: "\n[matl_envmap]\ncoche_cielo.dds\n0.35\n\n[matl_alpha]\n2\n", TEXTURA[LUCES]: "\n[matl_lightmap]\ncoche_luces_n.dds\nAI_Light\n", TEXTURA[RELOJES]: "\n[matl_lightmap]\ncoche_relojes_n.dds\nAI_Light\n"}.get(x, "")


def ovh(t, A, ejes):
    m = t.masa / 1000; x, y, z = A[0]
    q = f"{PRO}\n\n[registration_free]\n\n[friendlyname]\nFeditor\n{t.en}\n\n[ai_veh_type]\n{1 if t.clase == 'taxi' else 0}\n\n[model]\nmodel\\{t.archivo}.cfg\n\n[sound]\nsound\\{sonido(t)}.cfg\n\n[varnamelist]\n1\nscript\\coche_varlist.txt\n\n[mass]\n{F(m)}\n\n[momentofintertia]\n{F(m * 1.25)}\n{F(m * .36)}\n{F(m * 1.35)}\n\n[boundingbox]\n{F(t.ancho)}\n{F(t.largo)}\n{F(t.alto - .12)}\n0\n0\n{F(.12 + (t.alto - .12) / 2)}\n\n[schwerpunkt]\n{F(.36 * t.alto)}\n\n[rollwiderstand]\n{round(t.masa * .14)}\n\n[rot_pnt_long]\n{F(ejes[1])}\n\n[inv_min_turnradius]\n{F(.62 / t.batalla / 1.18)}\n\n[ai_deltaheight]\n0\n"
    for e, yy in enumerate(ejes): q += f"\n[newachse]\nachse_long\n{F(yy)}\nachse_maxwidth\n{F(t.ancho - .04)}\nachse_minwidth\n{F(t.ancho - .46)}\nachse_raddurchmesser\n{F(2 * t.rueda)}\nachse_feder\n{F(t.masa * .030)}\nachse_maxforce\n{F(t.masa * .0145)}\nachse_daempfer\n{F(t.masa * .0030)}\nachse_antrieb\n{int(e == (1 if t.clase in ('deportivo', 'clasico', 'pickup') else 0))}\nachse_inertia_inv\n0.03\n"
    q += f"\n[add_camera_driver]\n{F(x)}\n{F(y - .05)}\n{F(z + .68)}\n0\n55\n0\n-4\n\n[add_camera_pax]\n{F(-x)}\n{F(y - .05)}\n{F(z + .66)}\n0\n55\n0\n-4\n\n[set_camera_std]\n0\n\n[set_camera_outside_center]\n0\n0\n{F(t.alto * .6)}\n"; txt(t.archivo + ".ovh", q)


def sco(t):
    a = t.archivo; s = f"{PRO}\n\n[friendlyname]\nFeditor {t.en}\n\n[groups]\n2\nFeditor\nCars\n\n[CTC]\nColorscheme\nTexture\\{carpeta(t)}\n0\n\n[CTCTexture]\ncoche_pintura\ncoche_pintura.dds\n"
    # (estacionado y vacio: el nivel 1 de cerca, con su vidrio; el 2 de lejos)
    usa = lambda n: lee_o3d(os.path.join(SAL, "model", f"{a}_{n}.o3d"))[4]; p = lambda lod, ms: f"\n[LOD]\n{lod}\n" + "".join(f"\n[mesh]\n{a}_{n}.o3d\n" + "".join(matl(TEXTURA[x]).split("\n[matl_lightmap]")[0] for x in sorted(set(usa(n).tolist()))) for n in ms)
    txt(a + ".sco", s + p(.05, ("m", "mr0", "mr1", "mv")) + p(.005, ("l",)) + f"\n[collision_mesh]\n{a}_lejos.o3d\n")


sonido = lambda t: "electrico" if "electrico" in t.extra else "diesel" if t.clase in ("furgoneta", "pickup") else "deportivo" if t.clase == "deportivo" else "nafta"


if __name__ == "__main__":
    bpy.ops.wm.read_factory_settings(use_empty=True); o = []; t0 = time.time(); TOPES.setdefault("nivel2", 855)
    for t in TIPOS:
        if len(ARG) > 1 and t.archivo not in ARG[1:]: continue
        t1 = time.time(); txt_, cu, a, I = uno(t); o.append(dict(archivo=a, texto=txt_, tris=[cu[n] for n in range(4)], seg=round(time.time() - t1, 2))); print("COCHE", a, *o[-1]["tris"], o[-1]["seg"], "s |", I["info"], "|", f"talla {t.talla:.2f} incl {t.incl:.0f} cadera {np.round(t.hip[0], 2)} {np.round(t.hip[-1], 2)} volante {np.round(t.volante, 2)}", *I["aviso"], flush=True)
    json.dump(o, open(os.path.join(SAL, "_coches.json"), "w", encoding="utf-8")); print("TODO", round(time.time() - t0, 1), "s")
