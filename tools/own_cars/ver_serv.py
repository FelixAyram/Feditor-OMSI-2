"""Fotos de los de servicio: python ver_serv.py <own_cars> <salida.jpg> <archivo> <pintura> <vista ...>   vista: nivel,az,el,dist,x,y,z[,noche][,var=valor...]"""
import os, sys, re
import numpy as np
from PIL import Image, ImageDraw
import ver as W, texturas as X, tex_serv as S
from forma import *
from comprueba import mueve


def mallas(D, a, nivel, var, gente=(1, 2, 0, 0)):
    cfg = os.path.join(D, "model", a + ".cfg"); L = [x.strip() for x in open(cfg, encoding="cp1252")]; v = {"coche_nivel": nivel, "coche_cuerpo": 0 if nivel == 0 else 3, **{f"coche_ver_{k}": (q if k == 0 else min(q, 1)) if nivel == 0 else (11 if nivel == 1 and k < 2 and q else 0) for k, q in enumerate(gente)}, **var}; o = W.Leida(); txt = open(cfg, encoding="cp1252").read().replace("\r", "").split("[mesh]\n")[1:]; prendida = []
    for b in txt:
        nom = b.split("\n")[0]; m = re.search(r"\[visible\]\n(\S+)\n(\d+)", b)
        if m and v.get(m[1], 0) != int(m[2]): continue
        P, N, U, T, M = lee_o3d(os.path.join(D, "model", nom)); q = mueve_(b, v); l = re.search(r"serv_baliza_n.dds\n(\S+)", b)
        if l and v.get(l[1], 0) > 0: M = np.where(M == BALIZA, CAJA + 1, M)
        o.t.append((P @ q[:3, :3].T + q[:3, 3], N @ q[:3, :3].T, U, T, M))
    return o


def mueve_(b, v):
    """como comprueba.mueve, con el trozo del .cfg ya cortado"""
    import comprueba as K; m, o = np.eye(4), np.eye(4); L = [x.strip() for x in b.split("\n")]; i = -1
    while i + 1 < len(L):
        i += 1; k = L[i]
        if k == "[newanim]": o = np.eye(4)
        elif k == "origin_trans": o = o @ K.H(t=[float(x) for x in L[i + 1:i + 4]])
        elif k.startswith("origin_rot_"): o = o @ K.H(K.rot(k[-1], -float(L[i + 1])))
        elif k in ("anim_rot", "anim_trans"): w = v.get(L[i + 1], 0) * float(L[i + 2]); m = o @ (K.H(K.rot("x", -w)) if k == "anim_rot" else K.H(t=(w, 0, 0))) @ np.linalg.inv(o) @ m
    return m


def texs(carp, pint, g=0):
    c, tex, alto = carp; b, ba = None, None
    if c: b, ba = S.ESQ[c][2][pint]
    p = S.esquema(b, ba, .15, 0, alto) if c else X.pintura((200, 200, 200), .1, 0, 0); base, cie = W.texs(p, g); f = lambda im: np.asarray(im, float) / 255; return base + [f(S.piezas()), f(S.baliza(False)), f(p), f(S.baliza(True)) * 2.2], cie


def fotos(D, a, clase, pint, vs, W_=640, H_=400):
    carp = {"ambulancia": "serv_ambulancias", "patrullero": "serv_patrulleros", "taxi": "serv_taxis", "recolector": "serv_recolectores", "grua": "serv_gruas"}.get(clase); carp = (carp, *S.ESQ[carp][:2]) if carp else (None, None, 2.4); tx = texs(carp, pint); o = []
    for s in vs:
        q = s.split(","); n, az, el, d, x, y, z = (float(k) for k in q[:7]); var = {k.split("=")[0]: float(k.split("=")[1]) for k in q[7:] if "=" in k}; im = W.foto(mallas(D, a, int(n), var), tx, az, el, d, W=W_, H=H_, centro=(x, y, z), fov=34); o.append(im)
    k = 3 if len(o) > 4 else 2; h = Image.new("RGB", (W_ * k, H_ * -(-len(o) // k))); [h.paste(im, (i % k * W_, i // k * H_)) for i, im in enumerate(o)]; return h


if __name__ == "__main__": D, sal, a, clase, pint = sys.argv[1:6]; fotos(D, a, clase, pint, sys.argv[6:]).save(sal, quality=88)
