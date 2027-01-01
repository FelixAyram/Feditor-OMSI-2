"""Las texturas de los vehiculos de servicio, dibujadas aca: rotulos genericos, sin escudos ni marcas.  python tex_serv.py <own_cars>"""
import math, os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

from rects import *


def fuente(k): return ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", k)
def rotulo(d, r, s, col, k, dy=0): x, y, w, h = r; f = fuente(k); b = d.textbbox((0, 0), s, font=f); d.text((x + (w - b[2] - b[0]) / 2, y + (h - b[3] - b[1]) / 2 + dy), s, font=f, fill=col)


def piezas():
    im = Image.new("RGB", (1024, 1024), (40, 40, 42)); d = ImageDraw.Draw(im); r = np.random.default_rng(5); q = lambda n: (R[n][0], R[n][1], R[n][0] + R[n][2] - 1, R[n][1] + R[n][3] - 1)
    for n, c in (("policia", (24, 48, 112)), ("ambulancia", (238, 239, 238)), ("pulso", (238, 239, 238)), ("taxi_puerta", (238, 239, 238)), ("movil", (24, 48, 112)), ("higiene", (238, 239, 238)), ("faro", (52, 54, 57)), ("cola", (128, 14, 14)), ("guino", (206, 110, 18)), ("parrilla", (28, 28, 30)), ("tacho", RGB[0]), ("tacho_lado", RGB[0]), ("conten", RGB[0]), ("conten_lado", RGB[0]), ("tapa", RGB[4]), ("cesto", RGB[0]), ("papel", (214, 208, 190)), ("patente", (236, 237, 236)), ("acero", (150, 153, 156)), ("chapa", (118, 120, 123)), ("rejilla", (20, 20, 21)), ("basura", (32, 32, 34))): d.rectangle(q(n), fill=c)
    for n, i in LISO.items(): d.rectangle(q(n), fill=RGB[i])
    rotulo(d, R["policia"], "POLICÍA", (245, 246, 246), 104); rotulo(d, R["ambulancia"], "AMBULANCIA", (190, 24, 28), 70); rotulo(d, R["movil"], "MÓVIL 12", (245, 246, 246), 50)
    x, y, w, h = R["pulso"]; d.line([(x, y + 70), (x + 150, y + 70), (x + 175, y + 50), (x + 200, y + 70), (x + 222, y + 14), (x + 250, y + 116), (x + 274, y + 70), (x + 330, y + 70), (x + 350, y + 56), (x + 370, y + 70), (x + w, y + 70)], fill=(190, 24, 28), width=9, joint="curve")
    rotulo(d, R["taxi_puerta"], "TAXI", (24, 24, 26), 72, -16); x, y, w, h = R["taxi_puerta"]; rotulo(d, (x, y + 84, w, 40), "LICENCIA 00000", (24, 24, 26), 24)
    rotulo(d, R["higiene"], "HIGIENE URBANA", (24, 92, 52), 56, -14); x, y, w, h = R["higiene"]; rotulo(d, (x, y + 84, w, 40), "RECOLECCIÓN DE RESIDUOS", (60, 62, 64), 28)
    for n, a, b in (("rayas", (196, 28, 30), (240, 240, 238)), ("reflect", (236, 196, 40), (196, 28, 30))):
        x, y, w, h = R[n]; t = Image.new("RGB", (w, h), b); e = ImageDraw.Draw(t); [e.polygon([(i, h), (i + 40, h), (i + 40 + h, 0), (i + h, 0)], fill=a) for i in range(-128, w, 80)]; im.paste(t, (x, y))
    x, y, w, h = R["faro"]; d.ellipse((x + 12, y + 12, x + 116, y + 116), fill=(150, 154, 160)); d.ellipse((x + 26, y + 26, x + 102, y + 102), fill=(226, 230, 234)); d.ellipse((x + 48, y + 48, x + 80, y + 80), fill=(250, 251, 252))
    for n in ("cola", "guino"): x, y, w, h = R[n]; [d.line((x, y + j, x + w - 1, y + j), fill=tuple(int(c * .75) for c in im.getpixel((x + 2, y + 2))), width=2) for j in range(8, h, 16)]
    x, y, w, h = R["parrilla"]; [d.rectangle((x + 8, y + j, x + w - 9, y + j + 7), fill=(62, 64, 67)) for j in range(10, h - 12, 20)]
    x, y, w, h = R["chapa"]; [d.line((x + i + 3, y + j + (0 if (i + j) // 16 % 2 else 8), x + i + 11, y + j + (8 if (i + j) // 16 % 2 else 0)), fill=(166, 168, 171), width=3) for i in range(0, w, 16) for j in range(0, h, 16)]
    x, y, w, h = R["rejilla"]; [d.line((x, y + j, x + w - 1, y + j), fill=(58, 60, 62), width=3) for j in range(6, h, 12)]
    x, y, w, h = R["basura"]
    for _ in range(170): a, b = r.integers(0, w - 18), r.integers(0, h - 14); d.ellipse((x + a, y + b, x + a + r.integers(8, 30), y + b + r.integers(6, 22)), fill=tuple(int(v) for v in np.array([(26, 26, 28), (40, 40, 44), (54, 54, 60), (96, 84, 64), (150, 146, 138)][r.choice(5, p=[.40, .32, .18, .06, .04])])))
    im.paste(im.crop((x, y, x + w, y + h)), (x, y))
    for n, k in (("tacho", 5), ("tacho_lado", 5), ("conten", 13), ("conten_lado", 8)):
        x, y, w, h = R[n]; c = im.getpixel((x + 1, y + 1))
        for i in range(k): u = x + (i + .5) * w / k; d.rectangle((u - 4, y + h * .12, u + 3, y + h * .93), fill=tuple(int(v * 1.16) for v in c)); d.rectangle((u + 4, y + h * .12, u + 6, y + h * .93), fill=tuple(int(v * .72) for v in c))
        d.rectangle((x, y, x + w - 1, y + h * .07), fill=tuple(int(v * .82) for v in c)); d.rectangle((x, y + h * .95, x + w - 1, y + h - 1), fill=tuple(int(v * .7) for v in c))
    for n, s, k in (("tacho", "RESIDUOS", 34), ("conten", "RESIDUOS", 45)): x, y, w, h = R[n]; W = w * (.72 if n == "tacho" else .5); d.rectangle((x + (w - W) / 2, y + h * .36, x + (w + W) / 2, y + h * .62), fill=(238, 239, 238)); rotulo(d, (x, int(y + h * .36), w, int(h * .26)), s, (24, 92, 52), k)
    x, y, w, h = R["conten"]; [im.paste(im.crop((512, 256, 640, 320)).resize((56, 28)), (int(x + a), int(y + b))) for a in (6, w - 62) for b in (24, h - 44)]
    x, y, w, h = R["tapa"]; [d.rectangle((x + i, y + 10, x + i + 5, y + h - 11), fill=(48, 48, 51)) for i in range(20, w, 36)]
    x, y, w, h = R["cesto"]; [d.rectangle((x + i, y + 22, x + i + 9, y + h - 23), fill=(16, 40, 25)) for i in range(4, w, 18)]
    x, y, w, h = R["papel"]; d.rectangle((x + 8, y + 8, x + w - 9, y + 26), fill=(150, 40, 36)); [d.line((x + 8, y + j, x + w - 12, y + j), fill=(120, 116, 106), width=2) for j in range(38, h - 6, 9)]
    x, y, w, h = R["patente"]; rotulo(d, R["patente"], "AA 000 AA", (28, 30, 34), 22)
    x, y, w, h = R["acero"]; a = np.asarray(im.crop((x, y, x + w, y + h)), float) + r.normal(0, 9, (h, 1, 1)); im.paste(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)), (x, y))
    a = np.asarray(im, float); ruido = np.asarray(Image.fromarray((r.random((64, 64)) * 255).astype(np.uint8)).resize((1024, 1024), Image.BICUBIC), float) / 255; a = a * (.95 + .08 * ruido[..., None]) + r.normal(0, 1.2, (1024, 1024, 1)); return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


def piezas_n():
    p = piezas(); im = Image.new("RGB", p.size); g = lambda n: (R[n][0], R[n][1], R[n][0] + R[n][2], R[n][1] + R[n][3])
    for n, k in (("faro", 1.1), ("cola", 1.5)): im.paste(Image.fromarray(np.clip(np.asarray(p.crop(g(n)), float) * k, 0, 255).astype(np.uint8)), g(n)[:2])
    return im


def baliza(on):
    im = Image.new("RGB", (512, 256)); d = ImageDraw.Draw(im)
    for n, c in (("b_azul", (30, 84, 255)), ("b_rojo", (255, 26, 22)), ("b_ambar", (255, 150, 16)), ("b_blanco", (250, 250, 255))):
        x, y, w, h = B[n]; c = np.array(c) * (1 if on else .42 if n != "b_blanco" else .78); d.rectangle((x, y, x + w - 1, y + h - 1), fill=tuple(int(v) for v in c)); [d.rectangle((x + i, y, x + i + 5, y + h - 1), fill=tuple(int(min(255, v * (1.0 if on else 1.35) + (90 if on else 12))) for v in c)) for i in range(4, w, 16)]
        if on: d.rectangle((x, y + 40, x + w - 1, y + 88), fill=tuple(int(min(255, v + 110)) for v in c))
    x, y, w, h = B["taxi"]; d.rectangle((x, y, x + w - 1, y + h - 1), fill=(255, 238, 190) if on else (232, 226, 206)); rotulo(d, B["taxi"], "TAXI", (22, 20, 18), 92)
    x, y, w, h = B["libre"]; d.rectangle((x, y, x + w - 1, y + h - 1), fill=(40, 4, 4) if on else (36, 14, 14)); rotulo(d, B["libre"], "LIBRE", (255, 40, 30) if on else (110, 26, 24), 76); return im


def nube(r, H, W, k): return np.asarray(Image.fromarray((r.random((k, 2 * k)) * 255).astype(np.uint8)).resize((W, H), Image.BICUBIC), float) / 255
def esquema(base, bandas, sucio, seed, alto=2.4, W=512, H=256):
    """pintura de costado: base y bandas [(z0, z1, color, u0, u1)] en metros y partes del largo; u crece hacia adelante"""
    r = np.random.default_rng(seed); a = np.tile(np.array(base, float), (H, W, 1)); z = (1 - (np.arange(H) + .5) / H) * alto; u = (np.arange(W) + .5) / W
    for z0, z1, c, u0, u1 in bandas:
        m = ((z >= z0) & (z < z1))[:, None] & ((u >= u0) & (u < u1))[None]
        if c == "damero": q = ((np.arange(H) // 7)[:, None] + (np.arange(W) // 7)[None]) % 2; a[m & (q == 0)] = (24, 48, 112); a[m & (q == 1)] = (240, 241, 240)
        else: a[m] = c
    s = (np.clip(1.15 - z / (.40 + .55 * sucio), 0, 1)[:, None] ** 1.4 * sucio * (.6 + .6 * nube(r, H, W, 12)))[..., None]; s = np.clip(s + (nube(r, H, W, 20)[..., None] - .5).clip(0) * sucio * .3, 0, .85); a = a * (1 - s) + np.array([112, 100, 84]) * s; return Image.fromarray(np.clip(a + r.normal(0, 1, (H, W, 1)), 0, 255).astype(np.uint8))


BL, AZ, NE, RO, AM = (238, 239, 238), (24, 48, 112), (26, 27, 30), (190, 24, 28), (236, 190, 40); VE, NA = (34, 112, 62), (222, 104, 24)
ESQ = {
    "serv_ambulancias": ("coche_pintura", 2.4, dict(blanco_rojo=(BL, [(.84, 1.02, RO, 0, 1), (1.05, 1.09, RO, 0, 1)]), blanco_azul=(BL, [(.84, 1.02, AZ, 0, 1), (1.05, 1.09, NA, 0, 1)]), amarillo=((228, 208, 60), [(.84, 1.02, RO, 0, 1), (1.05, 1.09, BL, 0, 1)]))),
    "serv_patrulleros": ("coche_pintura", 2.4, dict(blanco_azul=(BL, [(.0, .62, AZ, 0, 1), (.62, .68, "damero", 0, 1)]), azul=(AZ, [(.60, .68, BL, 0, 1)]), negro_blanco=(NE, [(.0, 3, BL, .33, .66)]), blanco=(BL, [(.60, .68, "damero", 0, 1)]))),
    "serv_taxis": ("coche_pintura", 2.4, dict(negro_amarillo=(NE, [(.93, 3, AM, 0, 1)]), amarillo=(AM, []), blanco=(BL, [(.62, .68, "damero", 0, 1)]), blanco_rojo=(BL, [(.55, .72, RO, 0, 1)]), verde_blanco=(BL, [(0, .9, VE, 0, 1)]))),
    "serv_gruas": ("coche_pintura", 2.4, dict(amarillo=((232, 178, 30), [(.74, .80, NE, 0, 1)]), naranja=(NA, [(.74, .80, BL, 0, 1)]), blanco_naranja=(BL, [(0, .92, NA, 0, 1)]), blanco_azul=(BL, [(.72, .92, AZ, 0, 1)]))),
    "serv_recolectores": ("serv_camion", 4.0, dict(blanco_verde=(BL, [(1.0, 1.34, VE, 0, 1), (1.42, 1.50, VE, 0, 1)]), verde=(VE, [(1.0, 1.10, BL, 0, 1)]), blanco_naranja=(BL, [(1.0, 1.34, NA, 0, 1), (3.0, 4, NA, 0, .69)]), azul_gris=((172, 177, 182), [(0, 1.45, (28, 62, 132), 0, 1)]))),
}


def todo(D):
    import texturas as X, shutil
    d = os.path.join(D, "texture"); X.dds(d + "/serv_piezas.dds", piezas()); X.dds(d + "/serv_piezas_n.dds", piezas_n()); X.dds(d + "/serv_baliza.dds", baliza(False)); X.dds(d + "/serv_baliza_n.dds", baliza(True))
    for c, (tex, alto, e) in ESQ.items():
        os.makedirs(f"{d}/{c}", exist_ok=True); it = ""; k = 0
        for n, (b, ba) in e.items():
            for s, q in (("limpio", .15), ("sucio", .75)):
                X.dds(f"{d}/{c}/{n}_{s}.dds", esquema(b, ba, q, k, alto)); w = f"{n}_{s}".replace("_", " ").capitalize(); g = k % 4; ge = "coche_gente.dds" if g == 0 else f"coche_gente_{g}.dds"; shutil.copy(f"{d}/{ge}", f"{d}/{c}/{ge}"); it += f"[item]\n{w}\n{tex}\n{n}_{s}.dds\n\n[item]\n{w}\ncoche_gente\n{ge}\n\n"; k += 1
        open(f"{d}/{c}/{c}.cti", "w", encoding="cp1252", newline="\r\n").write(it)
    X.dds(d + "/serv_camion.dds", esquema(*ESQ["serv_recolectores"][2]["blanco_verde"], .15, 0, 4.0))


if __name__ == "__main__": todo(sys.argv[1])
