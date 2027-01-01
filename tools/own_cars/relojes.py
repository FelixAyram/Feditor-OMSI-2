"""El tablero del auto que maneja el jugador: velocimetro y cuentavueltas propios, con agujas que se mueven (coche_kmh y coche_rpm, own_cars.rs),
puestos donde el original trae la foto de los suyos."""
import math, os
import numpy as np
from forma import *

ACA = os.path.dirname(os.path.abspath(__file__))
BAJA = dict(deportivo_b=.045)                                                                   # cuanto mas abajo que lo medido
KMH = (160, 200, 240, 300); RPM = (5, 6, 7, 8)                                                   # las escalas, una celda de coche_relojes.dds cada una (4 x 2)
# donde estan los relojes en las dos fotos de interiores puestas una al lado de la otra (2048 x 1024): x0 y0 x1 y1
FOTO = ((208, 5, 420, 80), (550, 478, 600, 503), (138, 752, 200, 774), (950, 848, 1024, 880), (1070, 332, 1165, 390), (1403, 350, 1490, 402), (1765, 360, 1856, 395), (1350, 514, 1455, 545), (1350, 545, 1455, 572), (1397, 622, 1450, 648), (1792, 730, 1873, 754))


def dibuja(noche=False):
    from PIL import Image, ImageDraw, ImageFont
    K = 3; L = 256 * K; im = Image.new("RGB", (4 * L, 2 * L), (0, 0, 0) if noche else (9, 10, 12)); d = ImageDraw.Draw(im); tinta = (150, 190, 175) if noche else (232, 234, 230); rojo = (190, 30, 20) if noche else (214, 44, 32)
    f = lambda k: ImageFont.truetype("arialbd.ttf", int(k * K))
    for i in range(8):
        cx, cy = (i % 4 + .5) * L, (i // 4 + .5) * L; r = .47 * L; v = i < 4; m = KMH[i] if v else RPM[i - 4]
        if not noche: d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=(17, 18, 21), outline=(96, 98, 102), width=3 * K)
        p = lambda a, q: (cx + math.sin(a) * q * L, cy - math.cos(a) * q * L); ang = lambda x: math.radians(-135 + 270 * x / m)
        if not v: d.arc((cx - .445 * L, cy - .445 * L, cx + .445 * L, cy + .445 * L), math.degrees(ang(m * .84)) - 90, 45, fill=rojo, width=5 * K)
        paso, chico = (20 if m <= 200 else 40 if m > 240 else 30, 10) if v else (1, .5)
        for j in range(int(round(m / chico)) + 1): x = j * chico; g = abs(x / paso - round(x / paso)) < 1e-6; d.line([p(ang(x), .44), p(ang(x), .375 if g else .405)], fill=tinta, width=(4 if g else 2) * K)
        for j in range(int(m / paso + 1e-6) + 1): d.text(p(ang(j * paso), .295), str(j * paso), fill=tinta, font=f(25 if v else 32), anchor="mm")
        d.text((cx, cy + .20 * L), "km/h" if v else "x1000", fill=tinta, font=f(19), anchor="mm")
    return im.resize((1024, 512), Image.LANCZOS)


def corte(archivo):
    for l in (l for f in ("fisica.txt", "fisica_servicio.txt") for l in open(os.path.join(ACA, "..", "..", "assets", "own_cars", f), encoding="utf-8")):
        p = l.split()
        if p[:1] == ["motor"] and p[1] == archivo: return float(p[6])
    return 6500.


def lugar(s, cen, tira):
    """(centro, arriba, normal, ancho, alto) del vidrio de los relojes: los puntos del interior s que llevan su foto, delante del volante cen"""
    G = []
    m = (s.M == INTERIOR) & (np.abs(s.C[..., 0].mean(1) - cen[0]) < .8); C, U = s.C[m], s.U[m] * [2048, 1024]
    for x0, y0, x1, y1 in FOTO:
        gx, gy = np.meshgrid(np.linspace(x0, x1, 33), np.linspace(y0, y1, 17)); q = np.column_stack([gx.ravel(), gy.ravel()]); W = []
        for c, u in zip(C, U):
            if u[:, 0].max() < x0 or u[:, 0].min() > x1 or u[:, 1].max() < y0 or u[:, 1].min() > y1: continue
            A = np.column_stack([u[1] - u[0], u[2] - u[0]])
            if abs(np.linalg.det(A)) < 1e-6: continue
            b = (q - u[0]) @ np.linalg.inv(A).T; k = (b.min(1) > -1e-6) & (b.sum(1) < 1 + 1e-6); W.append(c[0] + b[k] @ np.stack([c[1] - c[0], c[2] - c[0]]))
        W = np.concatenate(W) if W else np.zeros((0, 3)); W = W[(np.abs(W[:, 0] - cen[0]) < .30) & (W[:, 1] > cen[1] - .02) & (W[:, 1] < cen[1] + .55) & (np.abs(W[:, 2] - cen[2]) < .32)] if len(W) else W
        if len(W) > 60 and np.ptp(np.percentile(W[:, 2], (1, 99))) < .15: G.append(W)
    if not G:                                                                                    # (sin foto de relojes: lo que hay detras del volante)
        W = [h for x in np.linspace(-.10, .10, 7) for z in np.linspace(.0, .14, 8) if (h := tira(cen + V([x, .03, z]), (0, 1, 0))) is not None]
        if not W: return None
        W = V(W); W = W[(W[:, 1] > cen[1] + .02) & (W[:, 1] < cen[1] + .6)]
        if len(W) < 8: return None
        c = np.median(W, 0); u = unit(V([0, .25, 1])); n = V([0, -u[2], u[1]]); k = np.abs(W[:, 1] - c[1]) < .08; c[0] = cen[0]; c = c + n * (((W[k] - c) @ n).max() + .004); return c, u, n, .25, .105
    W = max(G, key=len); lo, hi = np.percentile(W, 1, 0), np.percentile(W, 99, 0); c = (lo + hi) / 2; q = W - W.mean(0)
    pend = np.polyfit(q[:, 2], q[:, 1], 1)[0] if np.ptp(q[:, 2]) > .02 else 0.; pend = float(np.clip(pend, -.2, 1.)); u = unit(V([0, pend, 1])); n = np.cross(u, V([1, 0, 0])); n = n if n[1] < 0 else -n; h = (W - c) @ n; c = c + n * (np.percentile(h, 97) + .004)
    return c, u, n, hi[0] - lo[0], float(np.ptp(np.percentile((W - c) @ u, (1, 99))))


def tablero(L, archivo, tope):
    """-> la placa con los dos relojes, [(aguja, su centro, su inclinacion, variable, grados por unidad)]"""
    from importa import de_malla, paleta, NADA
    c, u, n, w, h = L; b = BAJA.get(archivo[:-4], 0); c = c - u * b + n * .15 * b; x = V([1, 0, 0]); r = min(.5 * h, .245 * w); r = float(np.clip(r, .034, .062)); s = max(.25 * w, r * 1.06); o = NADA(); A = []; w = max(w, 2 * (s + r) + .008); h = max(h, 2 * r + .008)
    rect = lambda p, a, b: [p - x * a - u * b, p + x * a - u * b, p + x * a + u * b, p - x * a + u * b]; T = [(0, 1, 2), (0, 2, 3)]
    if np.cross(x, u) @ n < 0: T = [t[::-1] for t in T]
    o = o.mas(de_malla(rect(c, w / 2, h / 2), T, paleta("negro"), PIEZAS))
    vk = next((k for k, m in enumerate(KMH) if m >= tope * 1.06), 3); cut = corte(archivo); rk = next((k for k, m in enumerate(RPM) if m * 1000 >= cut * 1.04), 3)
    for lado, k, var, m in ((-1, vk, "coche_kmh", KMH[vk]), (1, 4 + rk, "coche_rpm", RPM[rk])):
        p = c + x * lado * s + n * .0015; q = V([(0, 1), (1, 1), (1, 0), (0, 0)]) * .96 + .02; uv = (q + [k % 4, k // 4]) / [4, 2]; d = de_malla(rect(p, r, r), T, paleta("negro"), RELOJES); d.U = uv[np.array(T)]; o = o.mas(d)
        a = math.radians(-135); e = x * math.sin(a) + u * math.cos(a); l = np.cross(e, n); f = lambda P: de_malla(P, [(0, 1, 2), (0, 2, 3)] if np.cross(P[1] - P[0], P[2] - P[0]) @ n > 0 else [(2, 1, 0), (3, 2, 0)], paleta("rojo"), PIEZAS); z = p + n * .002
        ag = f([z - e * r * .16 - l * r * .045, z - e * r * .16 + l * r * .045, z + e * r * .84 + l * r * .016, z + e * r * .84 - l * r * .016]); b = np.arange(8) * math.pi / 4; H = [z + n * .0012 + (x * math.cos(j) + u * math.sin(j)) * r * .13 for j in b]; J = [(0, j, j + 1) for j in range(1, 7)]; J = J if np.cross(H[1] - H[0], H[2] - H[0]) @ n > 0 else [t[::-1] for t in J]
        A.append((ag.mas(de_malla(H, J, paleta("negro"), PIEZAS)), p, math.degrees(math.atan2(n[2], -n[1])), var, 270 / m))
    return o, A
