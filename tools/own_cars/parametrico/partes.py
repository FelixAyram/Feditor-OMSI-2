"""Ruedas, interior y gente."""
import math
import numpy as np
from forma import *
from superficie import *

INCLINA = 24.0                                                                                 # del volante, grados desde la vertical
MAX = 62.0                                                                                     # cuanto abre una puerta


def rueda(t, n):
    """una rueda de costado (la cara para afuera), con su centro en el origen"""
    R = t.rueda; w = .098 if t.clase != "deportivo" else .115; vieja = t.llanta in ("taza",); r = R * (.735 if not vieja and t.llanta != "chapa" else .63 if vieja else .66); m = Malla(); ll = t.llanta; osc = "llanta_oscura" in t.extra; ce = V([-.3, 0, 0]); eje = (1, 0, 0); dib = "ll_" + ll
    if n == 3:
        a = np.linspace(0, 2 * math.pi, 11)[:-1]; P = np.column_stack([0 * a + .5 * t.ancho + .003, R * np.cos(a), R * np.sin(a)]); m.pon(P, [(0, i, i + 1) for i in range(1, 9)], PIEZAS, np.column_stack([.5 + .5 * np.cos(a), .5 - .5 * np.sin(a)]), "ll_disco" if osc else dib, afuera=ce); return m
    k = (24, 20, 16)[n]; goma = lambda p: np.column_stack([np.clip(p[:, 0], -.03, .03), p[:, 1] * .8, p[:, 2] * .8])
    per = [(-w, r), (-w, R * .93), (-w * .82, R * .993), (w * .80, R), (w * .97, R * .965), (w, R * .90), (w * .985, r)][1:] if n == 0 else [(-w, R * .97), (w * .85, R), (w, R * .93), (w * .98, r)] if n == 1 else [(-w * .8, R), (w * .9, R)]
    m.pon(*torno((0, 0, 0), eje, per, k), PIEZAS, None, "caucho", filo=62, afuera=goma)
    if n:
        a = np.linspace(0, 2 * math.pi, k + 1)[:-1]
        if n == 2: P = np.column_stack([0 * a + w * .9, R * np.cos(a), R * np.sin(a)]); m.pon(P, [(0, i, i + 1) for i in range(1, k - 1)], PIEZAS, np.column_stack([.5 + .5 * np.cos(a) / 1.0, .5 - .5 * np.sin(a)]), "ll_disco" if osc else dib, afuera=ce); return m
        P = np.vstack([[w * .70, 0, 0], np.column_stack([0 * a + w * .98, r * np.cos(a), r * np.sin(a)])]); u = .5 * r / R; m.pon(P, [(0, 1 + i, 1 + (i + 1) % k) for i in range(k)], PIEZAS, np.vstack([[.5, .5], np.column_stack([.5 + u * np.cos(a), .5 - u * np.sin(a)])]), "ll_disco" if osc else dib, afuera=ce); return m
    cel = "llanta_negra" if osc else "llanta"
    m.pon(*torno((0, 0, 0), eje, [(w * .985, r), (w * 1.02, r * .985), (w * .97, r * .945), (.012, r * .90)], k), PIEZAS, None, cel, filo=45, afuera=lambda p: 2 * p - np.column_stack([p[:, 0] - .02, 0 * p[:, 0], 0 * p[:, 0]])); m.pon(*disco((.012, 0, 0), eje, r * .91, k), PIEZAS, None, "negro", afuera=ce)
    if ll in LLANTAS:
        m.pon(*torno((0, 0, 0), eje, [(.022, r * .66), (.024, r * .2)], 18), PIEZAS, None, "disco", afuera=ce); c, bar = LLANTAS[ll]; perf = lambda d: w * (.80 + .16 * suave_((d - .1) / .85))
        for i in range(c):
            h = 2 * math.pi * i / c; d, l = V([0, math.cos(h), math.sin(h)]), V([0, -math.sin(h), math.cos(h)])
            for b in bar:
                A = np.array([d * r * q + l * r * (o - a) + V([perf(q), 0, 0]) for q, o, a in b]); B = np.array([d * r * q + l * r * (o + a) + V([perf(q), 0, 0]) for q, o, a in b]); f = V([-.030, 0, 0]); G = np.stack([A + f, A, B, B + f], 1); Q, T = rejilla(G); m.pon(Q, T, PIEZAS, None, cel, filo=30, afuera=Q.mean(0) - V([.03, 0, 0]))
        m.pon(*torno((0, 0, 0), eje, [(w * .72, r * .20), (w * .90, r * .17), (w * .93, 0)], 12), PIEZAS, None, cel, filo=50, afuera=ce)
    elif ll == "chapa":
        m.pon(*torno((0, 0, 0), eje, [(w * .80, r * .92), (w * .52, r * .74), (w * .74, r * .52), (w * .60, r * .30), (w * .86, r * .24), (w * .90, 0)], 24), PIEZAS, None, "gris" if t.clase in ("furgoneta", "pickup") else cel, filo=40, afuera=ce)
        for i in range(8): h = 2 * math.pi * i / 8; c = V([w * .645, r * .63 * math.cos(h), r * .63 * math.sin(h)]); m.pon(*disco(c, (1, 0, 0), r * .075, 6), PIEZAS, None, "negro", afuera=c - V([.1, 0, 0]))
    else: m.pon(*torno((0, 0, 0), eje, [(w * .74, r * .92), (w * .55, r * .72), (w * .55, r * .64)], 24), PIEZAS, None, "crema", afuera=ce); m.pon(*torno((0, 0, 0), eje, [(w * .60, r * .66), (w * .92, r * .46), (w * .96, r * .30), (w * 1.12, r * .16), (w * 1.16, 0)], 24), PIEZAS, None, "cromo", filo=40, afuera=ce)
    return m


def suave_(x): x = np.clip(x, 0, 1); return x * x * (3 - 2 * x)


def asientos(F):
    """caderas: [(x, y, z)] conductor, acompanante, atras izquierda, atras derecha"""
    t = F.t; x = .215 * t.ancho; al = "alta" in t.extra; zc = {"furgoneta": .82, "pickup": .72, "suv": .64}.get(t.clase, .50); zc = .62 if al else zc; zc = min(zc, t.alto - .06 - .83 * (1 if t.clase != "deportivo" else .955)); a = [(-x, F.cadera_y, zc), (x, F.cadera_y, zc)]
    if t.asientos > 2: a += [(-x * .98, F.cadera_y - .80, zc + .015), (x * .98, F.cadera_y - .80, zc + .015)]
    return a


def interior(F, n):
    """tablero, butacas y piso; el volante va aparte (se mueve)"""
    t = F.t; m = Malla(); A = asientos(F); piso = t.despeje + .12; hx, hy, hz = A[1]; w = F.medio(hy) - .085; tap = "cuero" if "cuero" in t.extra else ("tapizado_claro", "tela", "tapizado")[int(t.masa) // 10 % 3]; tab = "beige" if "claro" in t.extra else "tablero"; op = lambda *q, **k: m.pon(*blando(*q, **k), PIEZAS, None, tap)
    zt = lambda y: F.zc(float(np.clip(y, F.yR + .2, F.yF - .3))); fondo = max(F.yD + .05, (A[2][1] if len(A) > 2 else hy) - .45); fr = F.yA + .10; wc = lambda y: F.medio(float(np.clip(y, F.yR + .25, F.yF - .3)), t.z_cintura - .06) - .07
    plano = lambda y0, y1, z, c, wa=None: m.pon(V([-(wa or w), y0, z], [wa or w, y0, z], [wa or w, y1, z], [-(wa or w), y1, z]), [(0, 1, 2), (0, 2, 3)], PIEZAS, None, c, afuera=V([0, .5 * (y0 + y1), z - 1]))
    zA = float(F.L.arriba(0, F.yA + .02)[0][0, 2]); zl = min(zA, F.zc(F.yA) + .03) - .025
    if n == 1:
        z = zt(hy) - .12; plano(fondo, fr, z, "negro")
        for x, y, q in A[:2]: m.pon(*caja((x, y - .17, q + .30), (.21, .06, .33), 0, 18), PIEZAS, None, tap)
        if len(A) > 2: m.pon(*caja((0, A[2][1] - .17, A[2][2] + .25), (w * .85, .06, .30), 0, 20), PIEZAS, None, tap)
        m.pon(*caja((0, F.yA - .20, zl - .06), (wc(F.yA - .1) - .05, .22, .06)), PIEZAS, None, tab); return m
    plano(fondo, fr, piso, "alfombra")
    alto = min(.33, (F.techo(hy - .25) - hz - .30) / 2)
    def butaca(x, y, z):
        op((x, y + .15, z - .125), (.215, .28, .085), 7); op((x, y - .205, z + .24), (.20, .075, alto), 17); op((x, y - .33, z + .665), (.115, .05, .085), 12, fino=2)
        for l in (-1, 1): op((x + l * .195, y + .14, z - .085), (.05, .25, .075), 7, fino=2); op((x + l * .185, y - .165, z + .20), (.05, .075, .24), 17, fino=2)
        m.pon(*caja((x, y + .10, (z - .19 + piso) / 2), (.17, .20, max((z - .19 - piso) / 2, .02))), PIEZAS, None, "negro"); [m.pon(*tubo([(x + l, y - .30, z + .52), (x + l, y - .325, z + .60)], .008, 4, False), PIEZAS, None, "plata") for l in (-.05, .05)]
    for a in A[:2]: butaca(*a)
    if len(A) > 2:
        y, z = A[2][1], A[2][2]; a = min(w * .93, .66)
        for q in (-1, 1): op((q * a / 2, y + .13, z - .125), (a / 2, .28, .085), 6); op((q * a / 2, y - .19, z + .21), (a / 2, .075, .32), 19)
        m.pon(*caja((0, y + .06, (piso + z - .2) / 2), (a, .18, max((z - .2 - piso) / 2, .02))), PIEZAS, None, "negro")
        for q in A[2:]: op((q[0], y - .325, z + .57), (.115, .045, .075), 14, fino=2)
        b = y - .30; z1 = zt(max(b - .1, F.yD)) - .02
        if not t.caja and b - F.yD > .06: plano(F.yD + .03, b, z1, "negro", wc(b - .1))
        elif t.caja: m.pon(V([-w, F.yD + .06, piso], [w, F.yD + .06, piso], [w, F.yD + .06, z1], [-w, F.yD + .06, z1]), [(0, 1, 2), (0, 2, 3)], PIEZAS, None, "negro", afuera=V([0, F.yD - 1, .5]))
    else:
        b = hy - .47; alta = t.ventanas == "chapa"; z1 = min(zt(b), hz + .4); zm = z1 - .02; q = F.H.s_y(min(b, F.pB + .02), 1.3)[0]; wa = float(F.H.en(q, F.v(q, .92))[0][0, 0]) - .05 if alta else w; za = F.techo(b, wa) - .05 if alta else z1; m.pon(V([-w, b, piso], [w, b, piso], [w, b, zm], [wa, b, za], [-wa, b, za], [-w, b, zm]), [(0, 1, 2), (0, 2, 5), (5, 2, 3), (5, 3, 4)], PIEZAS, None, "gris", afuera=V([0, b - 1, 0]))
        if not alta and b - F.yD > .06: plano(F.yD + .03, b, z1 - .02, "negro", wc(b - .1))
    # el tablero: un perfil que se curva hacia los costados
    yd = max(hy + .70, F.yA - .52); xs = np.array([-1, -.8, -.42, 0, .42, .8, 1]); wd = wc(F.yA - .12); P = []
    for j, k in enumerate(xs): c = .05 * (1 - k * k); P.append([(k * wd, y, z) for y, z in [(F.yA + .09, zl), (F.yA - .06, zl + .008), (yd + .05 - c, zl + .004), (yd + .005 - c, zl - .03), (yd + .012 - c, zl - .11), (yd + .07 - c, zl - .17), (yd + .10, zl - .30), (F.yA - .02, zl - .36)]])
    Q, T = rejilla(np.array(P)); m.pon(Q, T, PIEZAS, None, tab, filo=60, afuera=lambda p: np.column_stack([p[:, 0], 0 * p[:, 0] + F.yA, 0 * p[:, 0] + zl - .16])); y0 = yd - .05; h = abs(hx)
    op2 = lambda c, *q, **k: m.pon(*blando(*q, **k), PIEZAS, None, c); op2("plastico", (-h, y0 + .05, zl + .025), (.185, .09, .035), fino=2); m.pon(V([-h - .14, y0 - .008, zl - .055], [-h + .14, y0 - .008, zl - .055], [-h + .14, y0 + .004, zl + .035], [-h - .14, y0 + .004, zl + .035]), [(0, 1, 2), (0, 2, 3)], PIEZAS, [(0, 1), (1, 1), (1, 0), (0, 0)], "pantalla", afuera=V([0, y0 + 1, zl]))
    if t.clase != "clasico": m.pon(*caja((.01, y0 - .008, zl - .015), (.13, .010, .065), .005, 8), PIEZAS, None, "negro"); m.pon(*caja((.01, y0 - .002, zl - .125), (.11, .012, .025), .004), PIEZAS, None, "gris")
    for x in (-wd * .93, wd * .93): m.pon(*caja((x, y0 + .012, zl - .06), (.045, .012, .028), .004), PIEZAS, None, "negro")
    if t.clase not in ("furgoneta",): op2(tab, (0, hy + .24, hz - .10), (.075, .44, .09), fino=2); m.pon(*tubo([(0, hy + .34, hz - .03), (0, hy + .355, hz + .075)], .012, 5), PIEZAS, None, "negro"); m.pon(*esfera((0, hy + .355, hz + .09), .026, 7, 4), PIEZAS, None, "negro")
    y = F.yAt - .03; m.pon(*blando((0, y, F.techo(y) - .115), (.11, .014, .03), fino=2), PIEZAS, None, "negro"); m.pon(*tubo([(0, y + .01, F.techo(y) - .09), (0, y + .03, F.techo(y) - .03)], .008, 4, False), PIEZAS, None, "negro"); return m


def volante_centro(F): x, y, z = asientos(F)[0]; t = F.t; return V([x, y + (.44 if t.clase != "furgoneta" else .42), z + (.27 if t.clase != "deportivo" else .29)])


def volante(F):
    m = Malla(); R = .185; a = math.radians(INCLINA); eje = V([0, -math.cos(a), math.sin(a)]); u = V([1, 0, 0]); w = np.cross(eje, u); h = np.linspace(0, 2 * math.pi, 18); m.pon(*tubo([R * (math.cos(q) * u + math.sin(q) * w) for q in h], .015, 5, False, arriba=eje), PIEZAS, None, "volante", filo=80); m.pon(*torno((0, 0, 0), eje, [(-.03, .070), (.012, .066), (.024, .04), (.026, 0)], 12), PIEZAS, None, "volante", filo=60, afuera=-eje * .05)
    for q in (0, math.pi, -math.pi / 2): d = math.cos(q) * u + math.sin(q) * w; m.pon(*tubo([d * .05, d * (R - .005)], .014, 4, False, chato=.5, arriba=eje), PIEZAS, None, "gris")
    return m


# ------------------------------------------------------------------ la gente
_gente = {}
def _funde(trozos, n, voxel=.017, liso=5):
    """varios bultos hechos uno solo: Remesh, Smooth y Decimate"""
    P, T, k = [], [], 0
    for p, t in trozos: P.append(p); T.append(np.asarray(t) + k); k += len(p)
    P, T = np.concatenate(P), np.concatenate(T); ob = objeto(P, T); m = ob.modifiers.new("r", "REMESH"); m.mode = "VOXEL"; m.voxel_size = voxel; m = ob.modifiers.new("s", "SMOOTH"); m.iterations = liso; m.factor = .5; m = ob.modifiers.new("d", "DECIMATE"); a, _, t = malla_de_n(ob, m, n); borra(ob); g = np.cross(a[t[:, 1]] - a[t[:, 0]], a[t[:, 2]] - a[t[:, 0]]); vol = (g * a[t].mean(1)).sum(); return a, t if vol > 0 else t[:, [0, 2, 1]]


def malla_de_n(ob, m, n): m.ratio = 1.0; _, _, t = malla_de(ob); m.ratio = min(1, n / len(t)); return malla_de(ob)


def _cano(a, b, ra, rb, k=10):
    a, b = V(a), V(b); return tubo([a - unit(b - a) * ra * .5, a, b, b + unit(b - a) * rb * .5], [ra * .6, ra, rb, rb * .6], k)


def persona(F, n, k, quien):
    """sentada en el asiento k. quien 1 pelo corto, 2 pelo largo y mas menuda"""
    t = F.t; x, y, z = asientos(F)[k]; e = (1.0 if quien == 1 else .945) * (1 if t.clase != "deportivo" else .955); piso = t.despeje + .14; vc = volante_centro(F) - V([x, y, z]); baja = round(float(np.clip(z - piso, .2, .6)) / .05) * .05; cl = (n, k == 0, quien, e, baja, tuple(np.round(vc, 2)) if k == 0 else 0)
    if cl not in _gente: _gente[cl] = _persona(n, k == 0, quien, e, baja, vc)
    m = Malla(); o = V([x, y, z]); dos = (k + quien) % 2 == 0; cam = dict(piel="piel2", remera="remera2", cara="cara2", pelo="pelo2") if dos else {}
    for P, T, cel, uv in _gente[cl]: m.pon(P + o, T, GENTE, uv, cam.get(cel, cel), filo=85)
    return m


def _persona(n, maneja, quien, e, baja, vc):
    f = quien == 2; p = lambda a, b, c: V([a, b, c]) * e; hw = .178 if not f else .152; cuo = lambda a, b: a if n == 0 else b; o = []; el = lambda c, r, a=0: (lambda q: (blando_r(q[0], c, a), q[1]))(esfera((0, 0, 0), V(r) * e, 14, 9))
    def blando_r(P, c, a): a = math.radians(a); return P @ V([[1, 0, 0], [0, math.cos(a), -math.sin(a)], [0, math.sin(a), math.cos(a)]]).T + p(*c)
    # (respaldo a 17 grados: la espalda acompana)
    tor = [el((0, -.03, -.03), (.172 if not f else .178, .125, .10)), el((0, -.075, .13), (.150 if not f else .130, .105, .16), 15), el((0, -.125, .31), (.168 if not f else .148, .112, .17), 17), el((0, -.165, .435), (hw * .92, .078, .070), 15)]
    if f: tor += [el((l * .068, -.045, .31), (.060, .055, .06)) for l in (-1, 1)]
    piel = [_cano(p(0, -.165, .45), p(0, -.150, .57), .052 * e, .050 * e, 12)]; pan = []; zap = []
    for l in (-1, 1):
        ho = p(l * hw, -.160, .415); tor.append((lambda q: (q[0], q[1]))(el((l * hw * .96, -.160, .415), (.062, .062, .060))))
        if maneja: ma = vc + V([l * .172, -.012, .055]); co = .5 * (ho + ma) + V([l * .075, -.045, -.135])
        else: ma = p(l * .085, .30, .075); co = p(l * (hw + .055), -.015, .150)
        md = ho * .42 + co * .58; tor.append(_cano(ho, md, .054 * e, .050 * e)); piel += [_cano(ho * .5 + co * .5, co, .043 * e, .039 * e), _cano(co, ma, .040 * e, .026 * e), (lambda q: (q[0] + ma, q[1]))(esfera((0, 0, 0), V([.036, .046, .040]) * e, 10, 7))]
        ro = V([l * .125, .44 * e, .09]); pi = V([l * .115, .44 * e + max(.24, .40 - baja * .25), -baja + .05]); pan += [_cano(p(l * .088, .0, -.025), ro, .088 * e, .064 * e), _cano(ro, pi, .062 * e, .045 * e)]; zap.append((lambda q: (q[0] + pi + V([0, .06, -.02]), q[1]))(esfera((0, 0, 0), (.046, .125, .045), 9, 5)))
    c = p(0, -.128, .672); r = e * (1 if not f else .965); cab = [esfera(c + V([0, -.012, .022]) * r, V([.074, .096, .094]) * r, 16, 10), esfera(c + V([0, .018, -.042]) * r, V([.058, .072, .078]) * r, 14, 9), esfera(c + V([0, .092, -.012]) * r, V([.013, .020, .024]) * r, 8, 5)] + [esfera(c + V([l * .076, -.008, -.006]) * r, V([.010, .020, .030]) * r, 7, 5) for l in (-1, 1)]
    pel = [esfera(c + V([0, -.026, .036]) * r, V([.083, .100, .096]) * r, 16, 10)] + ([esfera(c + V([0, -.075, -.05]) * r, V([.080, .052, .13]) * r, 14, 9)] + [esfera(c + V([l * .066, -.030, -.05]) * r, V([.026, .050, .11]) * r, 10, 7) for l in (-1, 1)] if f else [esfera(c + V([0, .045, .088]) * r, V([.060, .045, .026]) * r, 10, 7)])
    if n: P, T = _funde(tor, 80, .03); o.append((P, T, "remera", None)); P, T = _funde(cab, 56, .02, 2); o.append((P, T, "piel", None)); P, T = _funde(pel, 34, .02, 2); o.append((P, T, "pelo", None)); [o.append((*_cano(piel[i][0].mean(0) * 0 + a, b, .038, .028, 3), "piel", None)) for i, (a, b) in enumerate([])]; P, T = _funde(piel[1:], 60, .02, 1); o.append((P, T, "piel", None)); return o
    P, T = _funde(tor, 156); o.append((P, T, "remera", None)); P, T = _funde(piel, 100, .014, 3); o.append((P, T, "piel", None)); P, T = _funde(pan, 76); o.append((P, T, "pantalon", None))
    for q in zap: P, T = achata(*suelda(*q), 18); o.append((P, T, "calzado", None))
    P, T = _funde(cab, 122, .0095, 3); d = P - c; uv = np.column_stack([.5 + d[:, 0] / (.19 * r), .5 - (d[:, 2] + .010 * r) / (.25 * r)]); q = T; g = np.cross(P[q[:, 1]] - P[q[:, 0]], P[q[:, 2]] - P[q[:, 0]]); fr = (unit(g)[:, 1] > -.1) & (P[q].mean(1)[:, 1] > c[1] - .02 * r); o.append((P, T[fr], "cara", uv)); o.append((P, T[~fr], "piel", None))
    P, T = _funde(pel, 64 if not f else 84, .012, 2); d = P - c; tapa = (d[:, 1] > .050 * r) & (d[:, 2] < .062 * r); P = P.copy(); P[tapa, 1] = c[1] + .030 * r; o.append((P, T, "pelo", None)); return o
