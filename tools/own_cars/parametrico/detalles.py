"""Lo que distingue a un modelo de otro: frentes, faros, colas, lineas de panel, vidrios, paragolpes y molduras.
En el frente y en la cola las medidas van en partes: f = 0 el medio, 1 la esquina (mas alla, metros por el costado); g = 0 abajo, 1 el borde del capo."""
import math
import numpy as np
from forma import *
from superficie import *
from cuerpo import Z_, tira, par, FILAS

NEG = lambda c, **k: Z_(PIEZAS, c, **k)


def _marco(F, atras):
    L = F.L; E = L.E1 if not atras else L.S - L.E2; q = E * .5; q = q if not atras else L.S - q; a, b = L.base(q)[0], L.tope(q)[0]
    def p(f, g): s = f * E if f <= 1 else E + (f - 1); return (L.S - s if atras else s, a + g * (b - a))
    return p, E, a, b


def _pon(C, zo, nombre, p, celda, n, borde=0.0, hondo=0.0, r=.02, atras=False, pared="negro", marco="negro"):
    """una zona con su marco oscuro alrededor"""
    p = np.asarray(p, float); q = redondea(p, r, (3, 1, 0, 0)[n]) if r else p
    if borde and n == 0: C.zona(nombre + "_m", achica(q, -borde)); zo[nombre + "_m"] = NEG(marco)
    C.zona(nombre, q); c = p[(p[:, 0] > 0)] if not atras else p; a, b = p.min(0), p.max(0); zo[nombre] = NEG(celda, uv=(max(a[0], 0), a[1], b[0], b[1]), hondo=hondo if n == 0 else 0, pared=pared, rev=atras)


def frente(F, n, C, zo):
    t = F.t; p, E, a, b = _marco(F, False); P = lambda *q: [p(*x) for x in q]; pon = lambda *q, **k: _pon(C, zo, *q, n=n, **k); fr, fa = t.frente, t.faros
    # la boca de abajo y la parrilla (el medio: f = -.05, para que el corte quede limpio)
    G = dict(rejas=[("pa", "rejilla", [(-.05, .73), (.50, .73), (.56, .90), (-.05, .90)], .02), ("bo", "malla", [(-.05, .13), (.62, .13), (.72, .20), (.66, .36), (-.05, .36)], .03)],
             boca=[("pa", "panal", [(-.05, .15), (.40, .15), (.60, .42), (.52, .70), (-.05, .70)], .03), ("bo", "malla", [(.74, .16), (.95, .20), (.97, .42), (.84, .46)], .02)],
             liso=[("bo", "malla", [(-.05, .10), (.66, .10), (.74, .24), (-.05, .24)], .02), ("pa", "luz_fina", [(-.05, .845), (.44, .845), (.44, .858), (-.05, .858)], 0)],
             barras=[("pa", "rejilla", [(-.05, .50), (.42, .50), (.55, .90), (-.05, .90)], .03), ("bo", "malla", [(-.05, .12), (.70, .12), (.76, .32), (-.05, .32)], .02)],
             clasica=[("pa", "rejilla", [(-.05, .56), (.60, .56), (.60, .86), (-.05, .86)], .02)],
             ancha=[("pa", "panal", [(-.05, .52), (.52, .52), (.60, .66), (.56, .86), (-.05, .86)], .025), ("bo", "malla", [(-.05, .10), (.56, .10), (.66, .30), (-.05, .30)], .02)],
             ranuras=[("pa", "negro", [(-.05, .76), (.52, .76), (.52, .84), (-.05, .84)], .02), ("bo", "malla", [(-.05, .14), (.70, .14), (.70, .36), (-.05, .36)], .02)],
             marco=[("pa", "malla", [(-.05, .34), (.34, .34), (.50, .62), (.44, .88), (-.05, .88)], .03), ("bo", "malla", [(.62, .14), (.94, .14), (.90, .32), (.68, .28)], .02)],
             parrilla_vieja=[("pa", "rejilla", [(-.05, .52), (.98, .52), (.98, .92), (-.05, .92)], .02)])[fr]
    for nom, cel, q, h in G: pon(nom, P(*q), cel, borde=.010 if h else 0, hondo=h, r=.03 if h else 0, marco="cromo" if "cromado" in t.extra or (fr in ("barras", "marco") and nom == "pa") else "negro")
    if "antiniebla" in t.extra and n < 2 and fr not in ("boca", "marco"): pon("an", P((.80, .19), (.95, .19), (.95, .33), (.78, .33)), "faro_redondo", borde=.012, hondo=0, r=.02)
    if fa in ("redondos", "dobles"):
        for i, (f, g, r) in enumerate([(.80, .73, .092)] if fa == "redondos" else [(.86, .73, .072), (.66, .73, .064)]):
            c = np.array(p(f, g)); m = (18, 10, 6)[n]; h = np.linspace(0, 2 * math.pi, m + 1)[:-1]; o = np.column_stack([np.cos(h), np.sin(h)])
            if n < 2: C.zona(f"fo{i}", c + o * r * 1.17); zo[f"fo{i}"] = NEG("cromo")
            C.zona(f"fa{i}", c + o * r); zo[f"fa{i}"] = NEG("faro_redondo", uv=(*(c - r), *(c + r)), hondo=-.012 if n == 0 else 0)
        pon("gi", P((.92, .40), (1.03, .40), (1.03, .50), (.92, .50)) if fa == "redondos" else P((1.0, .66), (1.10, .66), (1.10, .80), (1.0, .80)), "ambar", r=.01)
    else:
        q, cel = dict(finos=([(.60, .72), (.93, .64), (1.20, .76), (1.27, .90), (1.0, .905), (.62, .875)], "faro"), altos=([(.66, .60), (.95, .55), (1.09, .66), (1.24, .93), (1.0, .93), (.70, .82)], "faro_doble"), led=([(.56, .80), (.96, .76), (1.18, .82), (1.24, .90), (1.0, .885), (.56, .868)], "faro_led"),
                      cuadrados=([(.64, .57), (1.0, .57), (1.0, .85), (.64, .85)], "faro_viejo"), rasgados=([(.50, .82), (.90, .70), (1.16, .74), (1.30, .86), (1.02, .87), (.52, .875)], "faro_led"), cajas=([(.66, .60), (1.02, .60), (1.06, .62), (1.06, .88), (.66, .88)], "faro_doble"), ovalados=([(.62, .66), (.80, .58), (1.02, .60), (1.12, .72), (1.05, .86), (.80, .88), (.64, .80)], "faro"), partidos=([(.62, .85), (1.0, .83), (1.18, .86), (1.16, .90), (.62, .895)], "luz_fina"))[fa]
        pon("fa", P(*q), cel, borde=.010, hondo=.006 if fa != "partidos" else 0, r=.03 if fa != "ovalados" else .08)
        if fa == "cuadrados": pon("gi", P((1.02, .57), (1.13, .57), (1.13, .85), (1.02, .85)), "ambar", r=.008)
        if fa == "partidos": pon("f2", P((.74, .50), (.98, .48), (1.04, .60), (1.02, .74), (.74, .74)), "faro_doble", borde=.012, hondo=.01, r=.03)
        if fa in ("led", "rasgados"): pon("f2", P((.78, .30), (.95, .30), (.97, .36), (.78, .36)), "luz_fina", borde=.01, r=.01)
    if n == 0:
        z = .47 if fr not in ("barras", "marco", "boca", "parrilla_vieja", "clasica") else None                                                        # el corte de arriba del paragolpes
        if z: C.zona("l1", tira([p(f, g) for f, g in [(-.05, z), (.5, z), (.98, z - .01), (1.04, z + .02)]] + [(F.sL(F.eje_d + F.Ra + .01, .5), a + (z + .03) * (b - a))], .005)); zo["l1"] = NEG("marco")


def cola(F, n, C, zo):
    t = F.t; p, E, a, b = _marco(F, True); P = lambda *q: [p(*x) for x in q]
    if n == 3: C.zona("co", P((.66, .66), (1.05, .66), (1.05, .92), (.66, .92))); zo["co"] = NEG("rojo"); return
    pon = lambda *q, **k: _pon(C, zo, *q, n=n, atras=True, **k); co = t.colas
    q, cel = dict(anchas=([(.52, .70), (.95, .66), (1.22, .74), (1.28, .90), (1.0, .935), (.54, .89)], "cola"), verticales=([(.80, .50), (1.02, .48), (1.09, .60), (1.10, .93), (.78, .93)], "cola"), tira=([(-.05, .80), (.9, .79), (1.20, .80), (1.24, .87), (.95, .89), (-.05, .875)], "cola_tira"), altas=([(.86, .62), (1.04, .60), (1.12, .74), (1.15, .97), (.88, .97)], "cola_curva"),
                  redondas=([(.80 + .13 * math.cos(h) / 1.0, .66 + .17 * math.sin(h)) for h in np.linspace(0, 2 * math.pi, 13)[:-1]], "faro_rojo"), finas=([(.50, .80), (.95, .74), (1.24, .80), (1.30, .88), (1.0, .905), (.50, .885)], "cola_c"), cuadradas=([(.56, .54), (1.0, .54), (1.06, .56), (1.06, .84), (.56, .84)], "cola_vieja"), gancho=([(.62, .66), (.98, .52), (1.10, .56), (1.22, .88), (1.0, .93), (.62, .86)], "cola_c"), columna=([(.86, .34), (1.03, .33), (1.05, .36), (1.05, .90), (.86, .90)], "cola_vieja"))[co]
    pon("co", P(*q), cel if cel != "faro_rojo" else "cola_curva", borde=.008 if co != "tira" else .006, hondo=-.006 if n == 0 else 0, r=.03 if co not in ("cuadradas", "columna", "redondas") else .008, pared="rojo")
    if n < 2:
        if "viejo" not in t.morro and "campo" not in t.extra: C.zona("di", [p(-.05, -.1), p(.70, -.1), p(.78, .16), p(.70, .20), p(-.05, .20)]); zo["di"] = NEG("plastico")
        pon("re", P((.80, .24), (1.0, .24), (1.0, .285), (.80, .285)), "rojo", r=0)
    if n == 0:
        L = F.L; z0 = .46
        if "viejo" not in t.morro: C.zona("l2", tira(P((-.05, z0), (.5, z0), (1.0, z0), (1.05, z0 + .02)) + [(F.sL(F.eje_t - F.Ra - .01, .5), a + (z0 + .04) * (b - a))], .005)); zo["l2"] = NEG("marco")
        if not t.caja: q = P((.50, z0), (.50, .72), (.545, .9)) if co in ("anchas", "finas") else P((.74, z0), (.75, .9)); C.zona("l3", tira(q + [(q[-1][0], L.tope(q[-1][0])[0] + .05)], .005)); zo["l3"] = NEG("marco")
        else: C.zona("l3", tira([p(.80, z0), p(.80, 1.2)], .006)); zo["l3"] = NEG("marco")
        s0 = F.sL(F.eje_t - F.Ra * .55, .85); z = L.tope(s0)[0] - .19                              # la tapa del tanque
        if "electrico" not in t.extra and z > t.rueda + F.Ra + .10: C.zona("ta", tira(np.vstack([redondea([(s0 - .07, z - .065), (s0 + .07, z - .065), (s0 + .07, z + .065), (s0 - .07, z + .065)], .03, 2)] * 1 + [[(s0 - .07, z - .035)]]), .004)); zo["ta"] = NEG("marco")


def tapa(F, n, C, zo):
    """el capo y el baul: sus lineas"""
    t = F.t; L = F.L; w = lambda y: float(np.interp(-y, -L.P[L.e * K:(L.e + L.m) * K + 1, -1, 1], L.P[L.e * K:(L.e + L.m) * K + 1, -1, 0]))
    if n == 0 and F.yF - F.yA > .55:
        T = L.P[:L.e * K + 1, -1]; fy = lambda x: float(np.interp(x, T[:, 0], T[:, 1])); y0 = F.yA - .02; xa = [w(y) - .075 for y in np.linspace(fy(0) - .34, y0, 5)]; q = [(x, fy(min(x, T[-1, 0] * .97)) - .035) for x in (-.05, xa[0] * .45, xa[0] * .82)] + [(xa[0] * .97, fy(xa[0] * .9) - .10)] + [(x, y) for x, y in zip(xa, np.linspace(fy(0) - .34, y0, 5))]; C.zona("lc", tira(q, .006)); zo["lc"] = NEG("marco")
        C.zona("re", [(-.05, F.yA + .135), (w(F.yA) * .5, F.yA + .12), (w(F.yA) - .16, F.yA + .035), (w(F.yA) - .16, F.yA - .3), (-.05, F.yA - .1)]); zo["re"] = NEG("negro")
    if t.caja:
        y0, y1 = F.yR + .075, F.yD - .10; q = np.array([(-.05, y1), (w((y0 + y1) / 2) - .075, y1), (w(y0 + .1) - .075, y0), (-.05, y0)]); C.zona("cama", q); zo["cama"] = Z_(PINTURA, None, hondo=t.z_cola - .60 if n < 3 else .15, pared=None); F.cama = (y0, y1, w((y0 + y1) / 2) - .075)
        if n < 2: C.zona("riel", achica(q, -.045)); zo["riel"] = NEG("plastico"); C.zonas = [z for z in C.zonas if z[0] != "cama"] + [z for z in C.zonas if z[0] == "cama"]
    elif n == 0 and F.yD - F.yR > .22: y = F.yD - .10; xx = w(y) - .10; C.zona("lb", tira([(xx * .99, y), (w(F.yR + .15) * .80, F.yR + .10), (w(F.yR + .1) * .62, F.yR - .1)], .006)); zo["lb"] = NEG("marco")


def cabina(F, n, Sh, cor):
    """el dibujo de la cabina: vidrios, parantes y puertas"""
    t, H = F.t, F.H; op = n > 1; C = Carta(np.concatenate([np.column_stack([Sh, F.base(Sh)]), [(H.S, F.v(H.S, v)) for v in ((.35, .68) if n < 2 else (.5,))], np.column_stack([Sh, F.tope(Sh)])[::-1], [(0, F.v(0, v)) for v in ((.68, .35) if n < 2 else (.5,))]])); zo = {}; cel = "vidrio_oscuro"; e1, e2 = H.E1, H.E2; rr = (3, 1, 0, 0)[n]
    vid = lambda: Z_(PIEZAS, cel) if op else Z_(VIDRIO, None, hondo=.007 if n == 0 else 0, pared="goma"); fil = H.filas(ANGC[n], PASOC[n]); S = H.pasos((17, 34, 55, 90)[n], (.30, .7, 1.5, 3)[n])
    vv = {0: (.06, .30, .55, .78, .93), 1: (.08, .5, .92), 2: (.5,), 3: ()}[n]
    if vv: C.puntos(np.concatenate([np.column_stack([S, F.v(S, v)]) for v in vv]))
    def vidrio(nom, a, b, v0=.06, v1=.90, r=.045, chapa=False, k=6, marco=True):
        k = max(2, (k, 3, 2, 2)[n]); p = F.cinta(a, b, v0, v1, k); rad = np.zeros(len(p)); rad[[0, k - 1, k, 2 * k - 1]] = r; q = redondea(p, rad, rr) if n < 2 else p
        if n == 0 and marco: C.zona(nom + "_m", achica(q, -.014)); zo[nom + "_m"] = NEG("marco")
        C.zona(nom, q); zo[nom] = vid()
    # parabrisas y luneta
    pil = .055 if n < 2 else .05; vidrio("wp", -.05, e1 - pil, .035, .945, .05); chapa = t.ventanas == "chapa"
    if not chapa or "luneta" in t.extra: vidrio("wl", e2 + (.075 if not chapa else .16), H.S + .05, .10 if t.clase not in ("suv", "familiar", "hatch") else .13, .90, .06)
    # los costados: la puerta de adelante, la de atras, y el vidrio de mas atras
    a0 = cor[0] if cor else F.sH(F.pA); a = max(e1 + .045, a0 - .035) if n < 2 else e1 + .06; b = cor[1] if len(cor) > 1 else F.sH(F.pB); hay3 = F.pC is not None and not (t.ventanas == "chapa"); c = (cor[2] if len(cor) > 2 else F.sH(F.pC)) if F.pC is not None else b
    fin = e2 - .075; negro = "parante_negro" in t.extra
    if op: d = F.sH(F.pC) if hay3 else b
    if n == 0:
        q = np.linspace(a - .030, b, 6); C.pano("p1", np.concatenate([[(q[0], 0)], np.column_stack([q, F.v(q, .958)]), [(b, 0)]])[::-1])
        if F.pC is not None: q = np.linspace(b, c, 5); C.pano("p3", np.concatenate([[(b, 0)], np.column_stack([q, F.v(q, .958)]), [(c, 0)]])[::-1])
    elif n == 1:
        for i, q in enumerate([b] + ([c] if F.pC is not None else [])): C.zona(f"lp{i}", tira([(q, F.v(q, .02)), (q, F.v(q, .95))], .011)); zo[f"lp{i}"] = NEG("negro")
    if negro and n < 2 and hay3: C.zona("pn", F.cinta(b - .06, b + .06, .05, .92, 2)); zo["pn"] = NEG("negro")
    vidrio("w1", a + .012, b - .042, .055, .885, .035)
    if hay3 and c - b > .3:
        vidrio("w3", b + .042, min(c, fin + .03) - .045, .055, .885, .04, k=5); r0 = c + .035
    else: r0 = b + .05 if not chapa else 9
    if t.ventanas != "chapa" and fin - r0 > .16 and not ("sin_custodia" in t.extra): vidrio("wq", r0, fin, .055, .885 if fin - r0 > .35 else .80, .05, k=5)
    if t.colas == "altas" and n < 3 and not t.caja: C.zona("ca", F.cinta(e2 - .06, e2 + .055, -.1, .52, 2)); zo["ca"] = Z_(PIEZAS, "cola_curva", uv=(e2 - .06, F.v(e2, 0), e2 + .055, F.v(e2, .52)))
    if n == 0 and "bandas" in t.extra: pass
    return C, zo


ANGC, PASOC = (20, 40, 70, 90), (.2, .5, .9, 2)


def parche(F, a, b, z0, z1, celda, fuera, k, mat=PIEZAS, uv=False, m=None, sup=None, canto="negro", nz=1):
    """un pano apoyado en la chapa, con su canto; z0 y z1 en metros (o funciones de s)"""
    L = sup or F.L; m = m if m is not None else Malla(); S = np.linspace(a, b, k + 1); f = lambda z: z(S) if callable(z) else np.interp(np.linspace(0, 1, k + 1), np.linspace(0, 1, len(np.atleast_1d(z))), np.atleast_1d(z)); A, B = f(z0), f(z1); G, N, H = [], [], []
    for v in np.linspace(0, 1, nz + 1): P, q = L.en(S, A + (B - A) * v); H.append(P - q * .004); G.append(P + q * fuera); N.append(q)
    G, H = np.stack(G, 1), np.stack(H, 1); ce = lambda q: q - np.column_stack([q[:, 0] * 0 + np.sign(q[:, 0]) * .2, np.clip(q[:, 1], F.yR + .5, F.yF - .5), 0 * q[:, 0] + .5]); P, T = rejilla(G); m.pon(P, T, mat, uvs(k + 1, nz + 1) if uv else None, celda, afuera=lambda q: np.column_stack([0 * q[:, 0], np.clip(q[:, 1], F.yR + .5, F.yF - .5), 0 * q[:, 0] + .5]))
    if fuera > .003: v = lambda G: np.concatenate([G[:, 0], G[-1, 1:], G[::-1, -1][1:], G[0, ::-1][1:]]); P, T = rejilla(np.stack([v(G), v(H)], 1)); m.pon(P, T, PIEZAS if canto else mat, None, canto, afuera=G.reshape(-1, 3).mean(0))
    return m


def barra(F, a, b, z, alto, fuera, k, celda, mat=PIEZAS):
    """un paragolpes de barra que da la vuelta"""
    S = np.linspace(a, b, k + 1); P, N = F.L.en(S, z); N = unit(N * [1, 1, 0]); o = [(-.03, -.5), (fuera * .8, -.45), (fuera, -.2), (fuera, .2), (fuera * .8, .45), (-.03, .5)]; G = np.stack([P + N * u + [0, 0, w * alto] for u, w in o], 1); Q, T = rejilla(G); m = Malla(); m.pon(Q, T, mat, None, celda, afuera=P.mean(0) * [0, .8, 1] if 1 else None, filo=50); return m


def sueltos(F, n, C, PU):
    """lo que va apoyado o cuelga: patentes, espejos, manijas, molduras, limpiaparabrisas, barras del techo..."""
    t, L, H = F.t, F.L, F.H; p, E, a, b = _marco(F, False); r, Er, ar, br = _marco(F, True); s = lambda f, g: p(f, g)
    if n < 2:
        g = dict(boca=.10, marco=.20, barras=.36, clasica=.30, parrilla_vieja=.24, liso=.36).get(t.frente, .42); z = a + g * (b - a) - (.0 if t.frente != "barras" else .02)
        if "viejo" in t.morro: z = a + .16 * (b - a)
        x1 = L.s_x(.26, z + .05); parche(F, 0, x1, z - .005, z + .115, "negro", .010, 2, m=C); parche(F, 0, L.s_x(.25, z + .05), z + .005, z + .105, "blanco", .014, 1, m=C)
        g = .56 if not t.caja and t.clase not in ("sedan", "taxi", "clasico", "deportivo") else .52 if t.caja else .60; z = ar + g * (br - ar) if t.colas not in ("anchas", "tira", "cuadradas") or t.clase in ("sedan", "taxi") else ar + .50 * (br - ar)
        if "viejo" in t.morro: z = ar + .60 * (br - ar)
        if t.colas in ("cuadradas",): z = ar + .56 * (br - ar)
        x1 = L.s_x(.25, z + .05, True); parche(F, x1, L.S, z, z + .105, "blanco", .012, 1, m=C)
        if n == 0: x1 = L.s_x(.29, z + .13, True); parche(F, x1, L.S, z + .112, z + .135, "cromo" if t.precio > 14000 or "cromado" in t.extra else "negro", .016, 2, m=C)
    if "viejo" in t.morro:                                                                        # paragolpes de barra
        k = (14, 7, 4)[n]; ce = "cromo" if "cromado" in t.extra else "plastico"; q = F.sL(F.eje_d + F.Ra + .03, .4); C.suma(barra(F, 0, min(q, L.E1 + .42), t.despeje + .20, .12, .055, k, ce)); q = F.sL(F.eje_t - F.Ra - .03, .4); C.suma(barra(F, max(q, L.E2 - .42), L.S, t.despeje + .22, .12, .055, k, ce))
    # espejos
    y = F.yA - .15; q = F.sH(y); P, _ = H.en(q, F.v(q, .06)); P = P[0]; al = .062 if t.alto < 1.8 else .13; c = P + V([.115, -.015, .055 if t.alto < 1.8 else .10]); neg = "campo" in t.extra or t.clase == "furgoneta" or t.clase == "clasico" and "cromado" not in t.extra; cr = "cromado" in t.extra and "viejo" in t.morro; me = PU[1] if n == 0 else C
    if n == 0:
        X, T = blando(c, (.108, .070, al * 1.05), 0, 3.2, fino=4); T_ = T; X = X.copy(); X[:, 1] = np.maximum(X[:, 1], c[1] - .038); d = c[1] - X[:, 1] > .0379; X[:, 0] -= .015 * (X[:, 2] - c[2]) / al; me.pon(X, T, PIEZAS if neg or cr else PINTURA, None, "plastico" if neg else "cromo" if cr else None, afuera=c); A = [c + V([sx * .083, -.0395, sz * (al - .016)]) for sx, sz in ((-1, -.7), (-.7, -1), (.7, -1), (1, -.7), (1, .7), (.7, 1), (-.7, 1), (-1, .7))]; me.pon(np.vstack([[c + V([0, -.0395, 0])], A]), [(0, 1 + i, 1 + (i + 1) % 8) for i in range(8)], PIEZAS, None, "espejo", afuera=c + V([0, 1, 0])); me.pon(*tubo([P + V([-.01, .0, .0]), c + V([-.06, .01, -al * .5])], .020, 6), PIEZAS, None, "negro")
    else: me.pon(*caja(c, (.10, .05, al)), PIEZAS if neg or cr else PINTURA, None, "plastico" if neg else "cromo" if cr else None)
    if "barras_techo" in t.extra and n < 2:
        yy = np.linspace(F.yDt + .16, F.yAt - .22, 6); xx = float(H.en(H.E1 + .5, H.tope(H.E1 + .5))[0][0, 0]) - .035; Q = V([[xx, y, F.techo(y, xx) + d] for y, d in zip(yy, (.0, .042, .046, .046, .042, .0))]); C.pon(*tubo(Q, .015, 6 if n == 0 else 4, chato=.8), PIEZAS, None, "plata" if t.precio > 17000 else "negro")
    if "aleron" in t.extra:
        y0 = F.yDt + .05; xs = np.linspace(.80, 0, (5, 3, 2)[n]) * float(H.P[(H.e + H.m) * K, -1, 0]); G = []
        for x in xs: z = F.techo(y0, x); w = 1 - .25 * (x / xs[0]) ** 2; G.append([(x, y0, z + .002), (x, y0 - .13 * w, z + .000), (x, y0 - .215 * w, z - .022), (x, y0 - .20 * w, z - .040), (x, y0 - .06, z - .055)])
        Q, T = rejilla(np.array(G)); C.pon(Q, T, PINTURA, filo=50, afuera=lambda m, z=F.techo(y0): np.column_stack([m[:, 0], 0 * m[:, 0] + y0 - .08, 0 * m[:, 0] + z - .025]))
    if "alita" in t.extra:
        z = F.zc(F.yR + .2) + .03; yy = F.yR + .13; C.pon(*blando((.32, yy, z + .13), (.36, .11, .014), -5), PINTURA); C.pon(*caja((.42, yy + .01, z + .05), (.012, .05, .085), .004), PIEZAS, None, "negro")
    if n == 1 or n == 2: return
    # solo de cerca
    for q, ce in ((-.17, 0), (.42, 1)):                                                            # limpiaparabrisas
        s0 = q + .20; X = [(abs(q), .02, .012), (abs(q) + .02 if ce else .12, .10, .020)]
    w = [H.en(S, F.v(S, v))[0][0] + H.en(S, F.v(S, v))[1][0] * d for S, v, d in ((.52, .012, .012), (.36, .10, .016), (.06, .20, .012))]; C.pon(*tubo(w[:2], .006, 4), PIEZAS, None, "negro"); C.pon(*tubo([H.en(S, F.v(S, v))[0][0] + H.en(S, F.v(S, v))[1][0] * .008 for S, v in ((.60, .06), (.10, .10))], .006, 4), PIEZAS, None, "negro")
    q = t.despeje
    if "electrico" not in t.extra: C.pon(*tubo([V([.44, F.yR + .34, q + .05]), V([.44, F.yR + .085, q + .045])], .026, 8), PIEZAS, None, "plata")
    man = "cromo" if "cromado" in t.extra or t.precio > 28000 else None
    for d in PU:                                                                                  # manijas y moldura
        a, b = (F.pB, F.pA) if d == 1 else (F.pC, F.pB); corre = d == 3 and "corrediza" in t.extra; y = b - .16 if corre else a + .16; S = F.sL(y, .8); z = L.tope(S)[0] - (.115 if t.alto < 1.65 else .15); Q, N = L.en(S, z); PU[d].pon(*blando(Q[0] + N[0] * .018, (.011, .095, .014), fino=2), PIEZAS if man else PINTURA, None, man); PU[d].suma(parche(F, S - .075, S + .075, z - .022, z + .018, "negro", .001, 1))
        if "moldura" in t.extra:
            sa, sb = F.sL(b - .012, .5), F.sL(a + .012, .5); zz = .50 if t.alto < 1.65 else .62
            if d == 3 and not corre: sb = min(sb, F.sL(F.eje_t + math.sqrt(max((F.Ra + .06) ** 2 - (zz - t.rueda) ** 2, 0)), zz))
            PU[d].suma(parche(F, sa, sb, zz - .03, zz + .03, "plastico" if "cromado" not in t.extra else "cromo", .010, 4))
    if "antena" in t.extra or t.clase in ("hatch", "familiar", "suv", "sedan"): y = F.yDt + .22; C.pon(*blando((0, y, F.techo(y) + .010), (.020, .085, .026), 8, 2.5), PINTURA if t.precio > 13000 else PIEZAS, None, None if t.precio > 13000 else "negro")


def cartel(F, C):
    """el cartel del techo (entero, sin espejar: lleva letras)"""
    y = .5 * (F.pB + F.yAt); c = V([0, y, F.techo(y) - .004]); h, w = .15, .23
    for d in (1, -1): C.pon(c + V([-w * d, -.075 * -d, 0], [w * d, .075 * d, 0], [w * .9 * d, .045 * d, h], [-w * .9 * d, .045 * d, h]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(1, 1), (0, 1), (0, 0), (1, 0)], "taxi", afuera=c + V([0, 0, .05]))
    for d in (1, -1): C.pon(c + V([w * d, -.075, 0], [w * d, .075, 0], [w * .9 * d, .045, h], [w * .9 * d, -.045, h]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(.04, .95)] * 4, "taxi", afuera=c + V([0, 0, .05]))
    C.pon(c + V([-w * .9, -.045, h], [w * .9, -.045, h], [w * .9, .045, h], [-w * .9, .045, h]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(.04, .95)] * 4, "taxi", afuera=c)
