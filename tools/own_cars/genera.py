"""Arma assets/own_cars: Blender hace las mallas (blender_coches.py) y aca se dibujan las texturas y los sonidos, y se escriben el catalogo
que lee Feditor y version.txt. Sin scripts .osc: lo que se mueve lo mueven las variables que pone el editor (own_cars.rs).
    python genera.py                       todo
    python genera.py --prueba <carpeta> [modelo ...]    solo esos, en <carpeta>/own_cars, para mirarlos con ver.py"""
import hashlib, json, os, shutil, subprocess, sys, time, wave
import numpy as np
import pinturas as tipos, relojes, texturas as X
from autos import TIPOS

ACA = os.path.dirname(os.path.abspath(__file__)); SR = 22050; PRUEBA = "--prueba" in sys.argv; CUALES = [a for a in sys.argv[3:] if a[0] != '-'] if PRUEBA else []
SAL = os.path.join(os.path.abspath(sys.argv[2]), "own_cars") if PRUEBA else os.path.abspath(os.path.join(ACA, "..", "..", "assets", "own_cars"))
BLENDER = os.environ.get("BLENDER", "C:/Program Files/Blender Foundation/Blender 3.0/blender.exe")
VARS = "nivel puerta_0 puerta_1 puerta_2 puerta_3 puerta_3_sale asiento_0 asiento_1 asiento_2 asiento_3 ver_0 ver_1 ver_2 ver_3 guino_L guino_R".split()
PRESUPUESTO = (13000, 3200, 1000, 300)                                                          # triangulos por nivel, lleno de gente
def txt(p, s): p = os.path.join(SAL, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "w", encoding="cp1252", newline="\r\n").write(s)
carpeta = lambda t: {"clasico": "clasicos", "taxi": "taxis", "furgoneta": "furgonetas"}.get(t.clase, "todos")


def texturas():
    d = os.path.join(SAL, "texture"); os.makedirs(d, exist_ok=True); X.dds(d + "/coche_pintura.dds", X.pintura(X.COLORES["plata"], .1, 0, 0)); X.dds(d + "/coche_piezas.dds", X.piezas()); X.dds(d + "/coche_vidrio.dds", X.vidrio(), (84, 46)); X.dds(d + "/coche_luces.dds", X.luces()); X.dds(d + "/coche_luces_n.dds", X.luces(True)); X.dds(d + "/coche_cielo.dds", X.cielo()); X.dds(d + "/coche_interior.dds", X.interior()); X.dds(d + "/coche_relojes.dds", relojes.dibuja()); X.dds(d + "/coche_relojes_n.dds", relojes.dibuja(True))
    for k in range(4): X.dds(d + ("/coche_gente.dds" if k == 0 else f"/coche_gente_{k}.dds"), X.gente(k))
    for t in TIPOS:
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


def blender():
    """Blender sin ventana y con prioridad baja -> [{archivo, texto, tris, seg}]"""
    t = time.time(); p = subprocess.run([BLENDER, "-b", "--factory-startup", "-t", "2", "-P", os.path.join(ACA, "blender_coches.py"), "--", SAL, *CUALES], capture_output=True, text=True, encoding="utf-8", errors="replace", creationflags=getattr(subprocess, "BELOW_NORMAL_PRIORITY_CLASS", 0)); f = os.path.join(SAL, "_coches.json")
    if not os.path.isfile(f): sys.exit(p.stdout[-6000:] + p.stderr[-6000:])
    if PRUEBA: print(*[l for l in p.stdout.splitlines() if l.startswith("COCHE")], sep="\n")
    R = json.load(open(f, encoding="utf-8")); os.remove(f); print(f"Blender: {len(R)} coches en {time.time() - t:.1f} s"); return R


def cierra():
    """los creditos, version.txt y viejos.txt (sola: python genera.py --cierra)"""
    txt("creditos.txt", open(os.path.join(ACA, "CREDITOS.md"), encoding="utf-8").read().replace("**", ""))
    hay = sorted(os.path.relpath(os.path.join(d, f), SAL).replace(os.sep, "/") for d, _, fs in os.walk(SAL) for f in fs if f != "version.txt"); lee = lambda f: open(os.path.join(SAL, f), "rb").read(); v = os.path.join(SAL if PRUEBA else ACA, "viejos.txt"); viejos = {x.strip() for x in open(v, encoding="utf-8")} - {""} if os.path.isfile(v) else set()
    with open(os.path.join(SAL, "version.txt"), "w", encoding="ascii", newline="\n") as f: f.write("Feditor, coches propios: archivos del editor (tools/own_cars)\n" + "".join(f"+ {hashlib.md5(lee(x)).hexdigest()[:16]} {len(lee(x))} {x}\n" for x in hay) + "".join(f"- {x}\n" for x in sorted(viejos - set(hay))))
    open(v, "w", encoding="utf-8", newline="\n").write("".join(x + "\n" for x in sorted(viejos | set(hay))))
    return hay, lee


if __name__ == "__main__":
    assert os.path.basename(SAL) == "own_cars", SAL
    if "--cierra" in sys.argv: cierra(); sys.exit()
    if PRUEBA and os.path.isdir(os.path.join(SAL, "texture")) and "--texturas" not in sys.argv:
        for r in blender(): print(f"{r['archivo']:14}", *r["tris"], f"{r['seg']} s"); open(os.path.join(SAL, f"_{r['archivo']}.txt"), "w", encoding="utf-8").write("prueba\n" + r["texto"])
        sys.exit()
    for d in ("model", "texture", "sound", "script"): shutil.rmtree(os.path.join(SAL, d), ignore_errors=True)     # (lo que genera este mismo guion)
    txt("script/coche_varlist.txt", "".join(f"coche_{v}\n" for v in VARS + ["giros", "cuerpo", "kmh", "rpm"])); texturas(); sonidos()
    R = blender()
    open(os.path.join(SAL, "catalogo.txt"), "w", encoding="utf-8", newline="\n").write("Feditor, coches propios (tools/own_cars/genera.py). coche: archivo clase ancho largo alto batalla trocha rueda kg kW km/h precio alquiler triangulos x4 | asiento: x y z giro respaldo puerta | puerta: numero x y z largo z0 z1 lado grados corre\n" + "".join(r["texto"] for r in R))
    hay, lee = cierra()
    for r in R: print(f"{r['archivo']:14}", *r["tris"], f"{r['seg']} s")
    pasados = [(r["archivo"], n, r["tris"][n]) for r in R for n in range(4) if r["tris"][n] > PRESUPUESTO[n]]; assert not pasados, pasados
    print(len(hay), "archivos,", sum(len(lee(x)) for x in hay) // 1024, "KB")
