"""Todo el pack de servicio, de una: python arma_servicio.py <own_cars>   (en una carpeta con las texturas comunes del pack de coches)
Texturas, Blender, variables, catalogo y control. COCHES_GLB: la carpeta de los .glb."""
import glob, os, re, subprocess, sys
import numpy as np
ACA = os.path.dirname(os.path.abspath(__file__)); D = os.path.abspath(sys.argv[1])
VARS = "serv_baliza_A serv_baliza_B serv_frente_A serv_frente_B serv_cartel serv_libre serv_trabajo serv_brazo serv_peine serv_placa serv_pala serv_porton serv_carga serv_brazo_sale serv_brazo_sube serv_brazo_vuelca serv_pinza serv_sirena".split()
TOPE = (13000, 3250, 1960, 340)
def sirenas(d):
    """dos sirenas propias, en lazo (periodos enteros), y los sonidos del coche de base con su sirena, que suena mientras serv_sirena vale 1"""
    import wave
    SR = 22050
    def guarda(n, f):                                                                            # (f: la frecuencia en cada muestra, en vuelta)
        f = f * round(f.sum() / SR) / (f.sum() / SR); p = 2 * np.pi * np.cumsum(f) / SR; x = sum(np.sin(p * m) / m ** 1.3 for m in range(1, 7) if m * f.max() < SR / 2.2); x = np.tanh(1.6 * x); x = x / np.abs(x).max() * .75
        with wave.open(f"{d}/sound/{n}.wav", "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype("<i2").tobytes())
    t = np.arange(int(SR * 4.4)) / SR / 4.4; guarda("serv_ulula", 560 * (1350 / 560) ** np.where(t < .38, np.sin(t / .38 * np.pi / 2), np.cos((t - .38) / .62 * np.pi / 2) ** 1.4))
    s = 1.3; t = np.arange(int(SR * s)) / SR; k = np.convolve(np.tile((t < s / 2) * 1., 3), np.hanning(401) / np.hanning(401).sum(), "same")[len(t):2 * len(t)]; guarda("serv_dos_tonos", 445 + 148 * k)
    for n, base, w in (("serv_patrulla", "nafta", "serv_ulula"), ("serv_ambulancia", "diesel", "serv_dos_tonos")):
        b = open(f"{d}/sound/{base}.cfg", encoding="cp1252").read().rstrip(); open(f"{d}/sound/{n}.cfg", "w", encoding="cp1252", newline="\r\n").write(b + f"\n\n[loopsound]\n{w}.wav\n{SR}\nserv_sirena\n1\n0.8\n\n[3d]\n0\n0.4\n1.4\n28\n\n[volcurve]\nserv_sirena\n[pnt]\n0\n0\n[pnt]\n1\n1\n")
if "--control" not in sys.argv:
    import tex_serv; tex_serv.todo(D); sirenas(D)
    p = subprocess.run([os.environ.get("BLENDER", "C:/Program Files/Blender Foundation/Blender 3.0/blender.exe"), "-b", "--factory-startup", "-t", "2", "-P", ACA + "/servicio.py", "--", D], capture_output=True, text=True, errors="replace"); print(*[l for l in p.stdout.splitlines() if l.startswith(("COCHE", "TACHO"))], sep="\n")
    if "Traceback" in p.stdout + p.stderr: sys.exit((p.stdout + p.stderr)[-3000:])
    open(D + "/script/serv_varlist.txt", "w", newline="\r\n").write("".join(v + "\n" for v in VARS)); s = "Feditor, vehiculos de servicio (tools/own_cars/arma_servicio.py). El mismo formato que catalogo.txt\n"
    for f in sorted(glob.glob(D + "/_*.txt")): s += open(f, encoding="utf-8").read().split("\n", 1)[1]; os.remove(f)
    open(D + "/catalogo_servicio.txt", "w", encoding="utf-8", newline="\n").write(s)
    for f in glob.glob(D + "/*.ovh"): t = open(f, encoding="cp1252").read(); open(f, "w", encoding="cp1252", newline="\r\n").write(t.replace("[varnamelist]\n1\nscript\\coche_varlist.txt\n", "[varnamelist]\n2\nscript\\coche_varlist.txt\nscript\\serv_varlist.txt\n"))
    for f in glob.glob(D + "/*.sco"):                                                             # (los estacionados, con su barra o su cartel, apagados)
        a = os.path.basename(f)[:-4]; m = "".join(f"\n[mesh]\n{os.path.basename(q)}\n\n[matl]\nserv_baliza.dds\n0\n" for q in sorted(glob.glob(f"{D}/model/{a}_m*.o3d")) if re.search("_m(baliza|frente|cartel)", q)); t = open(f, encoding="cp1252").read()
        if m: open(f, "w", encoding="cp1252", newline="\r\n").write(t.replace("\n[LOD]\n0.005", m + "\n[LOD]\n0.005").replace("\n[collision_mesh]", m + "\n[collision_mesh]"))
    import forra; [(os.path.basename(f)[:-4] in forra.SHVAN and forra.liso(D, os.path.basename(f)[:-4]), forra.forra(D, os.path.basename(f)[:-4]), forra.camara(D, os.path.basename(f)[:-4])) for f in sorted(glob.glob(D + "/*.ovh")) if re.match("ambulancia|patrullero|recolector|taxi_b|grua", os.path.basename(f))]      # (las cabinas, por dentro)
# ---- control: archivos que existen, variables declaradas, mallas sanas, topes
from forma import lee_o3d
mal = []; decl = set(open(D + "/script/coche_varlist.txt").read().split()) | set(VARS) | {"serv_tapa"}; usadas = set()
for f in glob.glob(D + "/model/*.cfg") + glob.glob(D + "/*.sco") + glob.glob(D + "/sound/serv_*.cfg"):
    t = open(f, encoding="cp1252").read(); usadas |= set(re.findall(r"serv_[a-zA-Z_]+(?=\n)", t)) - {"serv_recolectores", "serv_camion", "serv_ambulancias", "serv_ambulancia", "serv_patrulla", "serv_taxis", "serv_patrulleros", "serv_gruas"}
    for m in set(re.findall(r"\[mesh\]\n(\S+)", t) + re.findall(r"\[collision_mesh\]\n(\S+)", t)): os.path.isfile(f"{D}/model/{m}") or mal.append((f, m))
    for m in re.findall(r"^(\S+\.wav)$", t, re.M): os.path.isfile(f"{D}/sound/{m}") or mal.append((f, m))
    for m in set(re.findall(r"(\S+\.dds)", t)): os.path.isfile(f"{D}/texture/{m}") or mal.append((f, m))
    for m in re.findall(r"Texture\\(\S+)", t): os.path.isfile(f"{D}/texture/{m}/{m}.cti") or mal.append((f, m))
for f in glob.glob(D + "/*.ovh"):
    for m in re.findall(r"^((?:sound|script|model)\\\S+)", open(f, encoding="cp1252").read(), re.M): os.path.isfile(f"{D}/" + m.replace("\\", "/")) or mal.append((f, m))
for f in glob.glob(D + "/model/*.o3d"):
    P, N, U, T, M = lee_o3d(f); L = np.linalg.norm(N, axis=1)
    if not (np.isfinite(P).all() and np.isfinite(U).all() and T.max() < len(P) and abs(L - 1).max() < .02): mal.append((f, "malla", float(abs(L - 1).max())))
for l in open(D + "/catalogo_servicio.txt", encoding="utf-8"):
    if l.startswith("coche "): q = [int(x) for x in l.split()[-4:]]; any(a > b for a, b in zip(q, TOPE)) and mal.append((l.split()[1], q))
mal += [("sin declarar", v) for v in usadas - decl] + [("sin uso", v) for v in set(VARS) - usadas]; print("MAL" if mal else "BIEN", *mal, sep="\n")
