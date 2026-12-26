"""Dibuja un vehiculo desde sus archivos (.cfg, .o3d y .dds), sin el editor: con las animaciones y lo que se ve segun las variables.
    python ver.py ../../assets/two_wheels moto foto.png "inclina=20,manubrio=8,pedal=40,parado=1,nivel=0" [pintura]"""
import math, os, struct, sys
import numpy as np
from PIL import Image
from forma import rot, V
import pinta


def o3d(p):
    b = open(p, "rb").read(); i = 9; n, = struct.unpack_from("<I", b, i); v = np.frombuffer(b, "<f4", n * 8, i + 4).reshape(-1, 8).astype(float); i += 4 + n * 32 + 1; n, = struct.unpack_from("<I", b, i); t = np.frombuffer(b, "<u2", n * 4, i + 4).reshape(-1, 4)[:, :3].astype(int)
    return v[:, [0, 2, 1]], v[:, [3, 5, 4]], v[:, 6:8], t[:, [0, 2, 1]]


def lee(sal, nombre):
    """las mallas del .cfg: archivo, textura, (variable, valor) que la muestra, animaciones, luces"""
    L = [x.strip() for x in open(os.path.join(sal, "model", nombre + ".cfg"), encoding="cp1252")]; out = []; i = 0
    while i < len(L):
        k = L[i]
        if k == "[mesh]": out.append(dict(archivo=L[i + 1], ver=None, anim=[], luces=[], sombra=False)); i += 1
        elif k == "[matl]" and out: out[-1]["tex"] = L[i + 1]
        elif k == "[visible]": out[-1]["ver"] = (L[i + 1], float(L[i + 2]))
        elif k == "[isshadow]": out[-1]["sombra"] = True
        elif k == "[light_enh_2]": out[-1]["luces"].append((V([float(x) for x in L[i + 1:i + 4]]), L[i + 18]))
        elif k == "[newanim]":
            pre = []; i += 1
            while L[i] != "anim_rot":
                if L[i] == "origin_trans": pre.append(("t", V([float(x) for x in L[i + 1:i + 4]]))); i += 4
                else: pre.append((L[i][-1], float(L[i + 1]))); i += 2
            out[-1]["anim"].append((pre, L[i + 1], float(L[i + 2])))
        i += 1
    return out


def T(p): m = np.eye(4); m[:3, 3] = p; return m
def R(ax, g): m = np.eye(4); m[:3, :3] = rot(*[(g if ax == i else 0) for i in range(3)]); return m


def mover(pre, v):
    """como openOMSI (anim.rs): las rotaciones con el signo cambiado"""
    m = np.eye(4)
    for a, b in pre: m = m @ (T(b) if a == "t" else R("xyz".index(a), -b))
    return m @ R(0, -v) @ np.linalg.inv(m)


def curva(sal, clase, n, x):
    s = [q.strip() for q in open(os.path.join(sal, "script", clase + "_constfile.txt"), encoding="cp1252")]; i = s.index(n, s.index("[newcurve]")); q = []
    while s[i + 1] == "[pnt]": q.append((float(s[i + 2]), float(s[i + 3]))); i += 3
    return float(np.interp(x, *zip(*q)))


def const(sal, clase, n): s = [q.strip() for q in open(os.path.join(sal, "script", clase + "_constfile.txt"), encoding="cp1252")]; return float(s[s.index("dosruedas_" + n) + 1])


def variables(sal, clase, **k):
    """lo que haria dosruedas.osc"""
    v = dict(inclina=0.0, manubrio=0.0, pedal=0.0, parado=0, nivel=0, rueda=0.0); v.update(k); p = v["parado"]
    if p and "inclina" not in k: v["inclina"] = const(sal, clase, "apoyo")
    v["contra"] = -0.16 * v["inclina"] * (1 - p) - 0.20 * v["manubrio"]; v["ver_piernas"] = int(v["nivel"] < 2); v["ver_marcha"] = int(v["nivel"] < 2 and not p); v["ver_pie"] = int(v["nivel"] < 2 and p)
    if clase == "bici":
        for s, x in (("d", 0), ("i", 180)):
            for q in ("muslo", "canilla"): v[f"{q}_{s}"] = curva(sal, clase, "dosruedas_" + q, (v["pedal"] + x) % 360)
        v["abre"] = p * const(sal, clase, "piso_abre")
        for q in ("muslo", "canilla"): v[q + "_i"] += p * (const(sal, clase, "piso_" + q) - v[q + "_i"])
    o = {"dosruedas_" + a: b for a, b in v.items()}; o["Wheel_Rotation_0_L"] = o["Wheel_Rotation_1_L"] = v["rueda"]; return o


def pose(sal, nombre, **k):
    clase = "monopatin" if "monopatin" in nombre else nombre.split("_")[0]; v = variables(sal, clase, **k); out = []; pies = []
    for m in lee(sal, nombre):
        if m["sombra"] or (m["ver"] and abs(v[m["ver"][0]] - m["ver"][1]) >= 0.5): continue
        A = np.eye(4)
        for pre, var, f in m["anim"]: A = mover(pre, v[var] * f) @ A
        P, N, uv, t = o3d(os.path.join(sal, "model", m["archivo"])); out.append((P, N, uv, t, A)); pies.append((m["archivo"], A))
    return out, pies


def textura(sal, nombre, pintura=None):
    d = os.path.join(sal, "texture", nombre); f = f"{nombre}_{pintura}.dds" if pintura else sorted(x for x in os.listdir(d) if x.endswith(".dds"))[0]; return np.asarray(Image.open(os.path.join(d, f)).convert("RGB"), float) / 255


CERCA = [(0, 5, 3.0), (180, 8, 3.0), (90, 4, 3.0), (270, 4, 3.0), (40, 14, 3.0), (215, 14, 3.0), (0, 88, 3.4), (40, 9, 15.0)]


def hoja(sal, nombre, vistas=CERCA, pintura=None, W=460, H=620, fov=42, centro=(0, 0, 0.92), ss=2, **k):
    q, _ = pose(sal, nombre, **k); im = textura(sal, nombre, pintura); return np.hstack([pinta.foto(q, im, *v, fov=fov, W=W, H=H, centro=centro, ss=ss) for v in vistas])


if __name__ == "__main__":
    k = eval("dict(" + (sys.argv[4] if len(sys.argv) > 4 else "") + ")"); Image.fromarray(hoja(sys.argv[1], sys.argv[2], pintura=sys.argv[5] if len(sys.argv) > 5 else None, **k)).save(sys.argv[3])
