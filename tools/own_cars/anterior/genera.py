"""Arma assets/own_cars: mallas (.o3d), modelos (.cfg), vehiculos (.ovh), coches estacionados (.sco), texturas, sonidos, el catalogo
que lee Feditor y version.txt. Sin scripts .osc: lo que se mueve lo mueven las variables que pone el editor (own_cars.rs).
    python genera.py [../../assets/own_cars]"""
import hashlib, os, shutil, sys, wave
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from forma import *
import coche as K, texturas as X, tipos
from ver import bisagra, MAX

ACA = os.path.dirname(os.path.abspath(__file__)); SAL = sys.argv[1] if len(sys.argv) > 1 and __name__ == "__main__" else os.path.join(ACA, "..", "..", "assets", "own_cars"); SR = 22050
VARS = "nivel puerta_0 puerta_1 puerta_2 puerta_3 puerta_3_sale asiento_0 asiento_1 asiento_2 asiento_3 ver_0 ver_1 ver_2 ver_3 guino_L guino_R".split()
PRESUPUESTO = (13000, 3200, 900, 300)                                                          # triangulos por nivel, lleno de gente
PRO = "Coche propio del editor (Feditor), generado por tools/own_cars"
def txt(p, s): p = os.path.join(SAL, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "w", encoding="cp1252", newline="\r\n").write(s)
F = lambda x: f"{float(x):.4f}".rstrip("0").rstrip(".") if abs(x) > 5e-5 else "0"
carpeta = lambda t: {"clasico": "clasicos", "taxi": "taxis", "furgoneta": "furgonetas"}.get(t.clase, "todos")


def anim(origen, tipo, var, factor, *giros): return "\n[newanim]\norigin_trans\n" + "\n".join(F(v) for v in origen) + "\n" + "".join(f"origin_rot_{e}\n{F(g)}\n" for e, g in giros) + f"{tipo}\n{var}\n{F(factor)}\n"
def luz(p, d, col, tam, var, k): return "\n[light_enh_2]\n" + "\n".join([*(F(v) for v in p), "0", str(d), "0", "0", "0", "1", "0", "0", *(str(c) for c in col), F(tam), "220", "250", var, F(k), "0.1", "1", "1", "0.04"]) + "\n"


def uno(i):
    t = tipos.TIPOS[i]; a = t.archivo; os.makedirs(os.path.join(SAL, "model"), exist_ok=True); cu = {n: 0 for n in range(4)}; pint = f"coche_pintura.dds"; cfg = [f"{PRO}: {t.en}\n\n[CTC]\nColorscheme\nTexture\\{carpeta(t)}\n0\n\n[CTCTexture]\ncoche_pintura\n{pint}\n\n[CTCTexture]\ncoche_gente\ncoche_gente.dds\n\n[LOD]\n0.01\n"]
    def malla(nom, m, nivel, *extra, ver=None, cuenta=True):
        _, tr, tx = o3d(os.path.join(SAL, "model", f"{a}_{nom}.o3d"), m); cu[nivel] += tr if cuenta else 0; s = f"\n[mesh]\n{a}_{nom}.o3d\n"
        for x in tx:
            s += f"\n[matl]\n{x}\n0\n"
            if x == TEXTURA[PINTURA]: s += "\n[matl_envmap]\ncoche_cielo.dds\n1\n"
            if x == TEXTURA[VIDRIO]: s += "\n[matl_envmap]\ncoche_cielo.dds\n0.35\n\n[matl_alpha]\n2\n"
        v, q = ver or ("coche_nivel", nivel); s += f"\n[visible]\n{v}\n{q}\n"
        cfg.append(s + "".join(extra))
    s0 = K.Coche(t, 0); A = K.asientos(s0); zF, zc = t.z_trompa, t.z_cola; xf = float(s0.piel(2.55, None, z=zF - .12)[0]); yf = float(s0.piel(2.55, None, z=zF - .12)[1]) + .03; q = .62 if t.colas != "redondas" else .5; pc = s0.piel(q, None, z=zc - .16, fuera=.03); L = ""
    for l in (1, -1):
        g = "R" if l > 0 else "L"; L += luz((l * xf, yf, zF - .12), 1, (255, 244, 220), .20, "AI_Light", 1) + luz((l * (xf + .08), yf - .05, zF - .13), 1, (255, 150, 10), .10, f"coche_guino_{g}", .9)
        L += luz((l * pc[0], pc[1], pc[2] + .05), -1, (255, 14, 8), .10, "AI_Light", .6) + luz((l * pc[0], pc[1], pc[2] + .05), -1, (255, 14, 8), .20, "AI_Brakelight", 1) + luz((l * pc[0], pc[1], pc[2] - .02), -1, (255, 150, 10), .12, f"coche_guino_{g}", .9)
    # nivel 0
    C, PU, VI, VP = K.carroceria(s0); C = Malla().suma(C, K.interior(s0)); malla("cuerpo", C, 0, L)
    vc = K.volante_centro(s0); malla("volante", K.volante(s0).mueve(lambda P: P + vc), 0, anim(vc, "anim_rot", "Axle_Steering_0_L", 860, ("x", K.INCLINA), ("z", 90)))
    r = K.rueda(s0, True); ejes = (s0.eje_d, s0.eje_t); x = .5 * t.ancho - .125
    for e, y in enumerate(ejes):
        for l, g in ((1, "R"), (-1, "L")):
            m = (r if l > 0 else r.espejo()).mueve(lambda P: P + [l * x, y, t.rueda]); an = anim((l * x, y, t.rueda), "anim_rot", f"Wheel_Rotation_{e}_{g}", 57.2958)
            if e == 0: an += anim((l * x, y, t.rueda), "anim_rot", f"Axle_Steering_0_{g}", 57.2958, ("y", -90))
            malla(f"r{e}{g}", m, 0, an)
    puertas = []; vidrios = []
    for p in PU:
        for k, l in ((p, 1), (p - 1, -1)):
            if p == 3 and "corrediza" in t.extra and l < 0: C2 = Malla().suma(PU[p]).espejo(); C2.t = [x_ for x_ in C2.t]; malla(f"p{k}", C2, 0); continue        # (de ese lado, chapa fija)
            h, corre = bisagra(s0, p, l); sg = lambda m: m if l > 0 else m.espejo()
            an = anim((0, 0, 0), "anim_trans", "coche_puerta_3", -corre, ("z", -90)) + anim((0, 0, 0), "anim_trans", "coche_puerta_3_sale", .07) if corre else anim(h, "anim_rot", f"coche_puerta_{k}", l * MAX, ("y", -90))
            puertas.append((k, h, (s0.pA - s0.pB) if p == 1 else (s0.pB - s0.pC), l, corre)); malla(f"p{k}", sg(PU[p]), 0, an); vidrios += [(f"v{k}", sg(VP[p]), an)] if VP[p].t else []
    # la gente: una variable por asiento dice quien se ve y con que detalle (nivel * 10 + figura; 0 nadie)
    for k in range(len(A)):
        for quien in ((1, 2) if k == 0 else (2 if k != 2 else 1,)): malla(f"g{k}_{quien}", K.persona(s0, k, quien), 0, ver=(f"coche_ver_{k}", quien if k == 0 else 1), cuenta=quien != 2 or k > 0)
    malla("vidrio", VI, 0)
    for n_, m, an in vidrios: malla(n_, m, 0, an)
    # nivel 1: puertas y ruedas de cada eje juntas
    s1 = K.Coche(t, 1); C, _, VI, _ = K.carroceria(s1); malla("m", Malla().suma(C, K.interior(s1)), 1, L); r = K.rueda(s1, True)
    for e, y in enumerate(ejes): malla(f"mr{e}", K.par(r.mueve(lambda P: P + [x, y, t.rueda])), 1, anim((0, y, t.rueda), "anim_rot", f"Wheel_Rotation_{e}_L", 57.2958))
    for k in range(2): malla(f"mg{k}", K.persona(s1, k, 1 + k), 1, ver=(f"coche_ver_{k}", 11))
    malla("mv", VI, 1)
    for n in (2, 3): malla("lejos" if n == 3 else "l", K.lejos(K.Coche(t, n)), n, L)
    txt(f"model/{a}.cfg", "".join(cfg))
    ovh(t, s0, A, ejes); sco(t)
    lin = [f"coche {a}.ovh {t.clase} {F(t.ancho)} {F(t.largo)} {F(t.alto)} {F(t.batalla)} {F(2 * x)} {F(t.rueda)} {t.masa} {t.kw} {t.tope} {t.precio} {max(18, round(t.precio * .0032 / 5) * 5)} " + " ".join(str(cu[n]) for n in range(4)), f"es {t.es}", f"en {t.en}"]
    de = lambda k: k if t.puertas == 4 or k < 2 else k - 2
    lin += [f"asiento {F(p[0])} {F(p[1])} {F(p[2])} 0 20 {de(k)}" for k, p in enumerate(A)] + [f"puerta {k} {F(h[0])} {F(h[1])} {F(h[2])} {F(la)} {F(t.despeje + .1)} {F(t.alto - .08)} {l} {F(MAX)} {F(c)}" for k, h, la, l, c in sorted(puertas, key=lambda q: q[0])]
    return "\n".join(lin) + "\n", cu, a


def ovh(t, s, A, ejes):
    m = t.masa / 1000; x, y, z = A[0]
    q = f"{PRO}\n\n[registration_free]\n\n[friendlyname]\nFeditor\n{t.en}\n\n[ai_veh_type]\n{1 if t.clase == 'taxi' else 0}\n\n[model]\nmodel\\{t.archivo}.cfg\n\n[sound]\nsound\\{sonido(t)}.cfg\n\n[varnamelist]\n1\nscript\\coche_varlist.txt\n\n[mass]\n{F(m)}\n\n[momentofintertia]\n{F(m * 1.25)}\n{F(m * .36)}\n{F(m * 1.35)}\n\n[boundingbox]\n{F(t.ancho)}\n{F(t.largo)}\n{F(t.alto - .12)}\n0\n0\n{F(.12 + (t.alto - .12) / 2)}\n\n[schwerpunkt]\n{F(.36 * t.alto)}\n\n[rollwiderstand]\n{round(t.masa * .14)}\n\n[rot_pnt_long]\n{F(ejes[1])}\n\n[inv_min_turnradius]\n{F(.62 / t.batalla / 1.18)}\n\n[ai_deltaheight]\n0\n"
    for e, yy in enumerate(ejes): q += f"\n[newachse]\nachse_long\n{F(yy)}\nachse_maxwidth\n{F(t.ancho - .04)}\nachse_minwidth\n{F(t.ancho - .46)}\nachse_raddurchmesser\n{F(2 * t.rueda)}\nachse_feder\n{F(t.masa * .030)}\nachse_maxforce\n{F(t.masa * .0145)}\nachse_daempfer\n{F(t.masa * .0030)}\nachse_antrieb\n{int(e == (1 if t.clase in ('deportivo', 'clasico', 'pickup') else 0))}\nachse_inertia_inv\n0.03\n"
    q += f"\n[add_camera_driver]\n{F(x)}\n{F(y - .05)}\n{F(z + .68)}\n0\n55\n0\n-4\n\n[add_camera_pax]\n{F(-x)}\n{F(y - .05)}\n{F(z + .66)}\n0\n55\n0\n-4\n\n[set_camera_std]\n0\n\n[set_camera_outside_center]\n0\n0\n{F(t.alto * .6)}\n"; txt(t.archivo + ".ovh", q)


def sco(t):
    a = t.archivo; s = f"{PRO}\n\n[friendlyname]\nFeditor {t.en}\n\n[groups]\n2\nFeditor\nCars\n\n[CTC]\nColorscheme\nTexture\\{carpeta(t)}\n0\n\n[CTCTexture]\ncoche_pintura\ncoche_pintura.dds\n"
    # (estacionado y vacio: el nivel 1 de cerca, con su vidrio; el 2 de lejos)
    p = lambda lod, ms: f"\n[LOD]\n{lod}\n" + "".join(f"\n[mesh]\n{a}_{n}.o3d\n" + "".join(f"\n[matl]\n{x}\n0\n" + ("\n[matl_envmap]\ncoche_cielo.dds\n1\n" if x == TEXTURA[0] else "\n[matl_envmap]\ncoche_cielo.dds\n0.35\n\n[matl_alpha]\n2\n" if x == TEXTURA[2] else "") for x in tx) for n, tx in ms)
    txt(a + ".sco", s + p(.05, [("m", TEXTURA[:2]), ("mr0", TEXTURA[1:2]), ("mr1", TEXTURA[1:2]), ("mv", TEXTURA[2:3])]) + p(.005, [("l", TEXTURA[:2])]) + f"\n[collision_mesh]\n{a}_lejos.o3d\n")


sonido = lambda t: "electrico" if "ctrico" in t.es else "diesel" if t.clase in ("furgoneta", "pickup") else "deportivo" if t.clase == "deportivo" else "nafta"


def texturas():
    d = os.path.join(SAL, "texture"); os.makedirs(d, exist_ok=True); X.dds(d + "/coche_pintura.dds", X.pintura(X.COLORES["plata"], .1, 0, 0)); X.dds(d + "/coche_piezas.dds", X.piezas()); X.dds(d + "/coche_vidrio.dds", X.Image.new("RGB", (16, 16), (40, 46, 50)), 84); X.dds(d + "/coche_cielo.dds", X.cielo())
    for k in range(4): X.dds(d + ("/coche_gente.dds" if k == 0 else f"/coche_gente_{k}.dds"), X.gente(k))
    for t in tipos.TIPOS:
        c = os.path.join(d, carpeta(t))
        if os.path.isdir(c): continue
        os.makedirs(c); it = ""
        for i, (n, im) in enumerate(tipos.pinturas(t)):
            X.dds(f"{c}/{n}.dds", im); g = i * 7 % 4; ge = "coche_gente.dds" if g == 0 else f"coche_gente_{g}.dds"; shutil.copy(os.path.join(d, ge), c); w = n.replace("_", " ").capitalize(); it += f"[item]\n{w}\ncoche_pintura\n{n}.dds\n\n[item]\n{w}\ncoche_gente\n{ge}\n\n"
        txt(f"texture/{carpeta(t)}/{carpeta(t)}.cti", it)


def sonidos():
    from scipy.signal import butter, sosfiltfilt
    os.makedirs(os.path.join(SAL, "sound"), exist_ok=True); r = np.random.default_rng(3)
    def guarda(n, x, pico=.8):
        x = x / np.abs(x).max() * pico
        with wave.open(os.path.join(SAL, "sound", n), "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype("<i2").tobytes())
    def filtra(x, f, k="lp"): return sosfiltfilt(butter(3, np.array(f) / (SR / 2), k, output="sos"), np.tile(x, 3))[len(x):2 * len(x)]
    def motor(fe, seg, arm, ruido, corte):                                                       # (en lazo: todo con periodos enteros)
        L = int(SR * seg); t = np.arange(L) / SR; f0 = round(fe * seg) / seg; j = 1 + .06 * np.sin(2 * np.pi * round(fe / 4 * seg) / seg * t); x = sum(k * np.sin(2 * np.pi * f0 * m * t + p) for m, k, p in arm) * j; return filtra(x + ruido * filtra(r.normal(0, 1, L), 1800) * (1 + .5 * np.sin(2 * np.pi * f0 * t)), corte)
    S = dict(nafta=(motor(100, 1.2, [(.5, .5, 0), (1, 1, .4), (2, .45, 1.1), (3, .22, .2), (4, .10, 2)], .20, 2600), .55), diesel=(motor(80, 1.2, [(.5, .7, 0), (1, 1, .8), (2, .6, .3), (3, .4, 2), (5, .3, 1), (8, .16, .7)], .55, 3400), .6), deportivo=(motor(150, 1.2, [(.5, .7, 0), (1, 1, .2), (1.5, .5, 1), (2, .6, .9), (3, .4, .4), (5, .16, 2)], .18, 4200), .7), electrico=(motor(420, 1.2, [(1, 1, 0), (2, .3, 1), (3.5, .2, 2)], .1, 5200), .22))
    for n, (x, v) in S.items(): guarda(n + ".wav", x)
    L = int(SR * 1.5); guarda("rodar.wav", filtra(r.normal(0, 1, L), 850), .5); t = np.arange(int(SR * .6)) / SR; e = np.minimum(1, t / .01) * np.minimum(1, (.6 - t) / .05); guarda("bocina.wav", filtra(sum(np.tanh(2 * np.sin(2 * np.pi * f * t)) for f in (415, 523)) * e, 2600), .75)
    def golpe(f, d, n): t = np.arange(int(SR * .35)) / SR; return np.sin(2 * np.pi * f * t) * np.exp(-t * d) + n * r.normal(0, 1, len(t)) * np.exp(-t * d * 2.2)
    guarda("puerta_cierra.wav", filtra(golpe(82, 20, .5), 1600), .8); guarda("puerta_abre.wav", filtra(golpe(240, 45, .7), 3000), .4)
    curva = lambda v, q: f"[volcurve]\n{v}\n" + "".join(f"[pnt]\n{a}\n{b}\n" for a, b in q) + "\n"; lazo = lambda f, var, ref, vol, z, rango, c: f"[loopsound]\n{f}\n{SR}\n{var}\n{ref}\n{vol}\n\n[3d]\n0\n{z}\n0.5\n{rango}\n\n{c}"
    # (el trafico no tiene motor de verdad: el tono sigue a la velocidad; quieto, un ralenti bajo)
    for n, (x, v) in S.items(): txt(f"sound/{n}.cfg", "Sonidos propios del editor (Feditor), sintetizados\n\n" + lazo(n + ".wav", "coche_giros", 1, v, 1.4, 6, curva("coche_giros", [(0, 0), (.25, .0 if n == "electrico" else .4), (.5, .6), (1, .9), (1.6, 1)])) + lazo("rodar.wav", "Velocity", 55, .5, 0, 5, curva("Velocity", [(0, 0), (12, .08), (50, .6), (100, 1)])) + "".join(f"[sound]\n{w}.wav\n1\n\n[3d]\n0\n{y}\n0.6\n{rango}\n\n[trigger]\n{ev}\n\n" for w, y, rango, ev in (("bocina", 1.8, 12, "ev_AI_Horn"), ("puerta_abre", 0, 4, "ev_coche_abre"), ("puerta_cierra", 0, 7, "ev_coche_cierra"))))


if __name__ == "__main__":
    SAL = os.path.abspath(SAL); assert os.path.basename(SAL) == "own_cars", SAL
    for d in ("model", "texture", "sound", "script"): shutil.rmtree(os.path.join(SAL, d), ignore_errors=True)     # (lo que genera este mismo guion)
    txt("script/coche_varlist.txt", "".join(f"coche_{v}\n" for v in VARS + ["giros"])); texturas(); sonidos()
    with ProcessPoolExecutor(3) as ex: R = list(ex.map(uno, range(len(tipos.TIPOS))))
    open(os.path.join(SAL, "catalogo.txt"), "w", encoding="utf-8", newline="\n").write("Feditor, coches propios (tools/own_cars/genera.py). coche: archivo clase ancho largo alto batalla trocha rueda kg kW km/h precio alquiler triangulos x4 | asiento: x y z giro respaldo puerta | puerta: numero x y z largo z0 z1 lado grados corre\n" + "".join(r[0] for r in R))
    hay = sorted(os.path.relpath(os.path.join(d, f), SAL).replace(os.sep, "/") for d, _, fs in os.walk(SAL) for f in fs if f != "version.txt"); lee = lambda f: open(os.path.join(SAL, f), "rb").read(); v = os.path.join(ACA, "viejos.txt"); viejos = {x.strip() for x in open(v, encoding="utf-8")} - {""} if os.path.isfile(v) else set()
    with open(os.path.join(SAL, "version.txt"), "w", encoding="ascii", newline="\n") as f: f.write("Feditor, coches propios: archivos del editor (tools/own_cars)\n" + "".join(f"+ {hashlib.md5(lee(x)).hexdigest()[:16]} {len(lee(x))} {x}\n" for x in hay) + "".join(f"- {x}\n" for x in sorted(viejos - set(hay))))
    open(v, "w", encoding="utf-8", newline="\n").write("".join(x + "\n" for x in sorted(viejos | set(hay))))
    for _, c, a in R: print(a, c)
    pasados = [(a, n, c[n]) for _, c, a in R for n in range(4) if c[n] > PRESUPUESTO[n]]; assert not pasados, pasados
    print(len(hay), "archivos,", sum(len(lee(x)) for x in hay) // 1024, "KB")
