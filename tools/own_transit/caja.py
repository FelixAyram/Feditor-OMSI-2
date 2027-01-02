"""La caja de un vehiculo: costados con ventanas y puertas de verdad, techo, puntas e interior, por nivel de detalle d (0 cerca .. 2 lejos)."""
from types import SimpleNamespace as NS
from malla import *


class Caja:
    """v: L largo sin las puntas (y0..y1), W ancho, z0 abajo, zp piso, zb antepecho, zv arriba del vidrio, zs hombro, zt techo, der / izq: puertas (centro, ancho) de cada lado, ejes, riel"""
    def __init__(s, v): s.v = v; s.dy = lambda l: v.der if l > 0 else v.izq
    def fx(s, C):                                                                                # (los costados se cierran apenas hacia arriba y hacia abajo)
        v = s.v; C = np.array(C, float); z = C[..., 2]; k = np.maximum(0, z - v.zb) / (v.zs - v.zb); q = np.maximum(0, v.z0 + .35 - z) / .35; C[..., 0] *= 1 - v.cierra * k ** 2 - .02 * q ** 2; return C

    def tramos(s, l):
        """[(y0, y1, clase)] del lado l, de atras hacia adelante: panel, ventana, puerta"""
        v = s.v; o = []; y = v.y0
        for c, w in sorted(s.dy(l)): o += s.ventanas(y, c - w / 2, l) + [(c - w / 2, c + w / 2, "puerta")]; y = c + w / 2
        return o + s.ventanas(y, v.y1, l)
    def ventanas(s, a, b, l):
        v = s.v; m = v.parante
        if b - a < .02: return []
        if b - a < .75: return [(a, b, "panel")]
        n = max(1, round((b - a - m) / v.ventana)); w = (b - a - m) / n; o = []
        for i in range(n): y = a + i * w; o += [(y, y + m, "panel"), (y + m, y + w, "ventana")]
        return o + [(b - m, b, "panel")]

    def costado(s, l, d):
        """-> fijo, vidrio, [(puerta, hojas)]"""
        v = s.v; f, g = Malla(), Malla(); X = l * v.W / 2; af = (l, 0, 0); ad = (-l, 0, 0); xi = X - l * .07; G = ("chapa", l, d); R = [(e, v.rueda + .10) for e in v.ejes] if not v.riel and d < 2 else []
        P = lambda a, b, z0, z1, m=PINTURA, n="gris", x=X, h=af: f.cara((x, a, z0), (x, b, z0), (x, b, z1), (x, a, z1), n, m, h, grupo=G if m == PINTURA else None)
        def bajo(a, b, z0, z1, x=X, h=af, m=PINTURA, n="gris"):
            """el panel de abajo, con el arco de las ruedas"""
            ys = sorted({a, b, *[q for e, r in R for q in np.clip(e + r * np.cos(np.linspace(0, math.pi, 13 if d == 0 else 7)), a, b)]}); A = lambda y: max([z0] + [v.rueda + math.sqrt(max(0, r * r - (y - e) ** 2)) if abs(y - e) < r + 1e-6 else z0 for e, r in R])
            for p, q in zip(ys, ys[1:]):
                if q - p > 1e-5: f.cara((x, p, A(p + 1e-7)), (x, q, A(q - 1e-7)), (x, q, z1), (x, p, z1), n, m, h, grupo=G if m == PINTURA else None)
        if d == 2:
            for a, b, k in [(v.y0, v.y1, "x")]: bajo(a, b, v.z0, v.zb); P(a, b, v.zv, v.zs); P(a, b, v.zb, v.zv, PIEZAS, "vidrio_osc")
            for c, w in s.dy(l): P(c - w / 2, c + w / 2, v.zp + .06, v.zv - .05, PIEZAS, "vidrio_osc", X + l * .012)
            return f, g, []
        pu = []
        for a, b, k in s.tramos(l):
            if k == "puerta":
                P(a, b, v.zv, v.zs); z = v.zp - .03; P(a, b, v.z0, z) if z - v.z0 > .02 else 0
                for y, h in ((a, 1), (b, -1)): f.cara((X, y, z), (xi - l * .02, y, z), (xi - l * .02, y, v.zv), (X, y, v.zv), "negro", hacia=(0, h, 0))
                f.cara((X, a, v.zv), (X, b, v.zv), (xi - l * .02, b, v.zv), (xi - l * .02, a, v.zv), "negro", hacia=(0, 0, -1)); f.cara((X, a, z), (X, b, z), (xi - l * .05, b, z + .03), (xi - l * .05, a, z + .03), "amarillo", hacia=(0, 0, 1))
                if d == 0: P(a, b, v.zv, v.zi, PIEZAS, "gris_claro", xi - l * .02, ad)
                pu.append(((a, b), s.hojas(l, a, b, d))); continue
            bajo(a, b, v.z0, v.zb); P(a, b, v.zv, v.zs)
            if k == "panel":
                if v.cinta: P(a, b, v.zb, v.zv, PIEZAS, "negro")                                 # (la cinta negra entre ventanas)
                else: P(a, b, v.zb, v.zv)
            else:
                g.cara((X - l * .008, a, v.zb), (X - l * .008, b, v.zb), (X - l * .008, b, v.zv), (X - l * .008, a, v.zv), m=VIDRIO, hacia=af, doble=d == 0)
                if d == 0:
                    e = .035; z0, z1 = v.zb, v.zv
                    for p in (((a, z0), (b, z0), (b - e, z0 + e), (a + e, z0 + e)), ((a, z1), (b, z1), (b - e, z1 - e), (a + e, z1 - e)), ((a, z0), (a, z1), (a + e, z1 - e), (a + e, z0 + e)), ((b, z0), (b, z1), (b - e, z1 - e), (b - e, z0 + e))): f.cara(*[(X - l * .004, *q) for q in p], n="goma", hacia=af)
                    if b - a > .9: f.cara((X - l * .004, a, z1 - .42), (X - l * .004, b, z1 - .42), (X - l * .004, b, z1 - .39), (X - l * .004, a, z1 - .39), "goma", hacia=af)
            if d == 0:                                                                           # por dentro
                P(a, b, v.zp, v.zb, PIEZAS, "plastico", xi, ad); P(a, b, v.zv, v.zi, PIEZAS, "gris_claro", xi, ad)
                if k == "panel": P(a, b, v.zb, v.zv, PIEZAS, "gris_claro", xi, ad)
                else:
                    f.cara((xi, a, v.zb), (xi, b, v.zb), (X, b, v.zb), (X, a, v.zb), "gris", hacia=(0, 0, 1)); f.cara((xi, a, v.zv), (xi, b, v.zv), (X, b, v.zv), (X, a, v.zv), "gris", hacia=(0, 0, -1))
                    for y, h in ((a, 1), (b, -1)): f.cara((X, y, v.zb), (xi, y, v.zb), (xi, y, v.zv), (X, y, v.zv), "gris", hacia=(0, h, 0))
        for e, r in R:                                                                           # el hueco de la rueda
            q = [(e + r * math.cos(t), v.rueda + r * math.sin(t)) for t in np.linspace(0, math.pi, 9 if d == 0 else 5)]; xo = X - l * .62
            for (a, b), (c, w) in zip([(e + r, v.z0)] + q, q + [(e - r, v.z0)]): f.cara((X, a, b), (xo, a, b), (xo, c, w), (X, c, w), "negro", hacia=lambda m, e=e: V([[0, e, v.rueda]]) - m * [0, 1, 1])
            f.tri([((xo, e, v.z0), (xo, *q[i]), (xo, *q[i + 1])) for i in range(len(q) - 1)] + [((xo, e, v.z0), (xo, e + r, v.z0), (xo, *q[0])), ((xo, e, v.z0), (xo, e - r, v.z0), (xo, *q[-1]))], celda("negro", V(.5, .5)), PIEZAS, hacia=af)
        return f, g, pu

    def hojas(s, l, a, b, d):
        """las dos hojas: cada una (malla, vidrio, hacia donde corre)"""
        v = s.v; X = l * (v.W / 2 - (.035 if v.riel else .012)); m = (a + b) / 2; o = []
        for p, q, h in ((a, m, -1), (m, b, 1)):
            f, g = Malla(), Malla(); e = .07 if v.riel else .045; z0, z1 = v.zp - .02, v.zv - .01; zb = v.zb - .12 if v.riel else v.zp + .16; w0, w1 = p + e, q - e; zt = z1 - .12
            for x, dr, mt, n in ((X, l, PINTURA if v.riel else PIEZAS, "gris_osc"), (X - l * .035, -l, PIEZAS, "gris_claro" if v.riel else "gris_osc")):
                if d and dr != l: continue
                for A, B, C, D in ((p, q, z0, zb), (p, q, zt, z1), (p, w0, zb, zt), (w1, q, zb, zt)): f.cara((x, A, C), (x, B, C), (x, B, D), (x, A, D), n, mt, (dr, 0, 0))
            g.cara((X - l * .015, w0, zb), (X - l * .015, w1, zb), (X - l * .015, w1, zt), (X - l * .015, w0, zt), m=VIDRIO, hacia=(l, 0, 0), doble=d == 0)
            y = m; f.cara((X + l * .002, y - .012 * (h < 0), z0), (X + l * .002, y + .012 * (h > 0), z0), (X + l * .002, y + .012 * (h > 0), z1), (X + l * .002, y - .012 * (h < 0), z1), "goma", hacia=(l, 0, 0))
            if d == 0:
                for y, c in ((p, -1), (q, 1)): f.cara((X, y, z0), (X - l * .035, y, z0), (X - l * .035, y, z1), (X, y, z1), "goma", hacia=(0, c, 0))
                if not v.riel: yy = w1 - .03 if h < 0 else w0 + .03; f.tubo([(X - l * .06, yy, v.zp + .75), (X - l * .06, yy, v.zp + 1.45)], .014, "amarillo", 5)
            o.append((f, g, h))
        return o

    def techo(s, y0, y1, d):
        v = s.v; f = Malla(); n = (10, 6, 4)[d]; a = np.linspace(0, math.pi, n + 1); Q = [(v.W / 2 * v_, v.zs + (v.zt - v.zs) * w) for v_, w in zip(np.cos(a), np.sin(a) ** .8)]
        for (x0, z0), (x1, z1) in zip(Q, Q[1:]): f.cara((x0, y0, z0), (x0, y1, z0), (x1, y1, z1), (x1, y0, z1), m=PINTURA, hacia=(x0 + x1, 0, 1.5), grupo=("techo", d))
        return f

    def punta(s, d, k):
        """adelante (dibujada en +y desde y1; la de atras se da vuelta). k: n largo, p redondez, cae cuanto se tumba, vz (abajo, arriba) del parabrisas, vx su ancho (0..1), luz (celda, z0, z1, x0, x1), cartel"""
        v = s.v; f, g = Malla(), Malla(); vz0, vz1 = k.vz; lu = k.luz; zc = v.zs; xs = [0, .35, lu[3], (lu[3] + lu[4]) / 2, lu[4], k.vx, .97, .992, 1.] if d < 2 else [0, lu[3], lu[4], k.vx, 1.]; xs = sorted(set(xs)); xs = [-x for x in xs[::-1] if x] + xs
        zs = sorted({v.z0, lu[1], lu[2], v.zb, vz0, vz1, zc, *([.5 * (vz0 + vz1)] if d < 2 else [])}); ca = [zc + (v.zt - zc) * t for t in ((.35, .65, .88, 1.) if d < 2 else (.6, 1.))]
        def pt(x, z):
            t = np.clip((z - zc) / (v.zt - zc), 0, 1); w = v.W / 2 * (math.sqrt(max(0, 1 - t ** 2.5)) if t < 1 else 0); r = k.cae * max(0, z - k.quiebre) / (v.zt - k.quiebre) + k.mete * max(0, k.quiebre - z) / k.quiebre * .5; e = (k.n - r) * (1 - .55 * t ** 3); return V(x * w, v.y1 + max(.02, e) * (1 - abs(x) ** k.p) ** (1 / k.p), z)
        gr = ("punta", d, k.atras); c = V(0, v.y1 - 1.5, 1.6); H = lambda q: q - c
        for z0, z1 in zip(zs + ca[:-1], (zs + ca)[1:]):
            for x0, x1 in zip(xs, xs[1:]):
                q = [pt(x0, z0), pt(x1, z0), pt(x1, z1), pt(x0, z1)]; m = max(abs(x0), abs(x1)); mi = min(abs(x0), abs(x1)); en = vz0 - 1e-6 <= z0 and z1 <= vz1 + 1e-6
                if en and m <= k.vx + 1e-6: (g if d < 2 else f).cara(*q, n="vidrio_osc", m=VIDRIO if d < 2 else PIEZAS, hacia=H, doble=d == 0, uv=[(.5, .5)] * 4)
                elif en or (vz1 - 1e-6 <= z0 and z1 <= zc + 1e-6 and m <= k.vx + 1e-6): f.cara(*q, n="negro", hacia=H)
                elif lu[1] - 1e-6 <= z0 and z1 <= lu[2] + 1e-6 and mi >= lu[3] - 1e-6 and m <= lu[4] + 1e-6: e = abs(lu[4] - lu[3]); u = lambda x: (abs(x) - lu[3]) / e; f.cara(*q, n=lu[0], m=LUCES, hacia=H, uv=[(u(x0), 1), (u(x1), 1), (u(x1), 0), (u(x0), 0)])
                else: f.cara(*q, m=PINTURA, hacia=H, grupo=gr)
                if d == 0 and not (en and m <= k.vx + 1e-6) and z1 > v.zp - .3: f.cara(*[p * [.985, 1, 1] - V(0, .02, 0) for p in q], n="gris_osc", hacia=lambda q: c - q, grupo=("dentro", k.atras))
        if d < 2 and k.cartel: z = .5 * (vz1 + zc); h = .5 * (zc - vz1) * .8; y = max(pt(0, zc)[1], pt(0, vz1)[1]) + .012; f.caja((0, y - .01, z), (.62, .02, h), "cartel"); s.cartel = (y + .014, z, .60, h * .92)
        if d < 2:                                                                                # paragolpes, y limpiaparabrisas o enganche
            b = v.z0 + .10; q = [pt(x, b) + V(0, .03, 0) for x in xs]
            for p, r in zip(q, q[1:]): f.cara(p - V(0, 0, .12), r - V(0, 0, .12), r + V(0, 0, .10), p + V(0, 0, .10), "gris_osc", hacia=H, grupo=("par", d, k.atras))
            if d == 0 and not k.atras:
                for x in ((-.62, .08) if not v.riel else (-.45,)): a, e = pt(x, vz0 + .02) + V(0, .03, 0), pt(min(.8, x + .55), vz0 + .5 * (vz1 - vz0)) + V(0, .03, 0); f.tubo([a, e], .012, "negro", 4)
        s.pt = pt; return f, g

    def tapa(s, d, y, h, paso, fuelle=True):
        """una punta plana (h: +1 mira adelante), con el paso al otro coche"""
        v = s.v; f = Malla(); n = (10, 6, 4)[d]; a = np.linspace(0, math.pi, n + 1); Q = [(v.W / 2, v.z0), (v.W / 2, v.zb), (v.W / 2, v.zs)] + [(v.W / 2 * c, v.zs + (v.zt - v.zs) * w) for c, w in zip(np.cos(a)[1:-1], np.sin(a)[1:-1] ** .8)] + [(-v.W / 2, v.zs), (-v.W / 2, v.zb), (-v.W / 2, v.z0)]
        w, z0, z1 = paso; k_ = lambda q: (float(np.clip(q[0], -w, w)), float(np.clip(q[1], z0, z1)))
        for p, q in zip(Q, Q[1:] + Q[:1]):                                                       # (el marco: de la silueta al paso)
            a, b = k_(p), k_(q); f.cara((p[0], y, p[1]), (q[0], y, q[1]), (b[0], y, b[1]), (a[0], y, a[1]), m=PINTURA, hacia=(0, h, 0))
            if d == 0: t = y - h * .05; e = [(np.clip(r[0], -v.W / 2 + .06, v.W / 2 - .06), t, np.clip(r[1], v.zp, v.zi)) for r in (p, q)]; f.cara(*e, (b[0], t, b[1]), (a[0], t, a[1]), "gris_claro", hacia=(0, -h, 0))
        if d == 0:
            for (a, b), (c, e), o in (((-w, z0), (-w, z1), (1, 0, 0)), ((w, z0), (w, z1), (-1, 0, 0)), ((-w, z1), (w, z1), (0, 0, -1)), ((-w, z0), (w, z0), (0, 0, 1))): f.cara((a, y, b), (c, y, e), (c, y - h * .06, e), (a, y - h * .06, b), "gris_osc", hacia=o)
        else: f.cara((-w, y - h * .02, z0), (w, y - h * .02, z0), (w, y - h * .02, z1), (-w, y - h * .02, z1), "negro", hacia=(0, h, 0))
        if fuelle and d < 2:
            f.cara((-w, y - h * .06, z0), (w, y - h * .06, z0), (w, y + h * .25, z0), (-w, y + h * .25, z0), "acero", hacia=(0, 0, 1))
            for k in range(3 if d == 0 else 1):                                                  # (los fuelles)
                e = .02 * (k % 2); yy = y + h * (.05 + .08 * k)
                for c, m in (((-w - .06, yy, .5 * (z0 + z1)), (.07 + e, .045, .5 * (z1 - z0) + .08)), ((w + .06, yy, .5 * (z0 + z1)), (.07 + e, .045, .5 * (z1 - z0) + .08)), ((0, yy, z1 + .06), (w, .045, .07 + e))): f.caja(c, m, "fuelle")
        return f

    def interior(s, d):
        """piso, cielo con las tiras de luz, asientos y caños. -> malla, luces, asientos [(x, y, z, giro)]"""
        s.d = d; v = s.v; f, g = Malla(), Malla(); X = v.W / 2 - .07; y0, y1 = v.y0 + .05, v.y1 - .02; zi = v.zi; as_ = []
        xa = v.W / 2 * (1 - v.cierra) - .06
        ys = np.linspace(y0, y1, max(2, int((y1 - y0) / (1.2 if d == 0 else 4)) + 1)); ce = [(.5, .5)] * 4
        for a_, b_ in zip(ys, ys[1:]):                                                           # (en tramos: la luz de adentro se calcula por punto)
            for a, b, n in ((-X, -.45, "piso"), (-.45, .45, "piso_goma"), (.45, X, "piso")): f.cara((a, a_, v.zp), (b, a_, v.zp), (b, b_, v.zp), (a, b_, v.zp), n, hacia=(0, 0, 1))
            for a, b, z0, z1 in ((-xa, -.55, zi - .16, zi), (-.55, .55, zi, zi), (.55, xa, zi, zi - .16)): f.cara((a, a_, z0), (b, a_, z1), (b, b_, z1), (a, b_, z0), "techo", hacia=(0, 0, -1), uv=ce)
        ya = v.cabina if v.cabina else y1; n = max(2, int((ya - y0) / 1.4))
        for i in range(n):
            a, b = [y0 + .15 + (ya - y0 - .3) * (i + t) / n for t in (.04, .96)]
            for l in (-1, 1): g.cara((l * .62, a, zi - .025), (l * .74, a, zi - .06), (l * .74, b, zi - .06), (l * .62, b, zi - .025), m=LUZINT, hacia=(0, 0, -1))
        libre = lambda l, y, m=.45: all(abs(y - c) > w / 2 + m for c, w in s.dy(l)) and y0 + .45 < y < ya - .5
        rued = lambda y, m=.0: not v.riel and any(abs(y - e) < v.rueda + .12 + m for e in v.ejes)
        for l in (-1, 1):
            if v.asientos == "largo":                                                            # a lo largo, mirando al pasillo
                y = y0 + .5; fila = []
                while y < ya - .4:
                    if libre(l, y, .30): fila.append(y); y += .48
                    else: y += .06
                for y in fila: s.asiento(f, l * (X - .26), y, v.zp, -90 * l, "tela" if len(as_) % 7 else "tela_b"); as_.append((l * (X - .28), y, v.zp + .45, 270 if l > 0 else 90))
            else:                                                                                # de a dos, hacia adelante
                y = y0 + .55
                while y < ya - .6:
                    e = v.zp
                    if rued(y): e = v.rueda * 2 + .06 - .0
                    if libre(l, y, .38) and not rued(y, .28):
                        for x in ((X - .24, X - .70) if v.doble else (X - .24,)): s.asiento(f, l * x, y, v.zp, 0, "tela" if len(as_) % 9 else "tela_b"); as_.append((l * x, y + .02, v.zp + .45, 0))
                        y += .78
                    else: y += .06
            for e in v.ejes if not v.riel else ():                                               # la caja de cada rueda
                r = v.rueda + .13; f.caja((l * (X - .27), e, .5 * (v.zp + 2 * v.rueda + .12)), (.27, r, .5 * (2 * v.rueda + .12 - v.zp)), "gris_claro", 0, "X" if l > 0 else "x")
        if d: return f, g, as_
        for l in (-1, 1):                                                                        # caños: uno a cada lado de cada puerta, y el pasamanos con agarraderas
            for c, w in s.dy(l):
                for h in (-1, 1):
                    y = c + h * (w / 2 + .10); x = l * (X - .52 if v.asientos == "largo" else X - .50)
                    if y0 + .1 < y < ya - .1: f.tubo([(x, y, v.zp), (x, y, zi - .02)], .017, "amarillo" if not v.riel else "acero", 6); f.cara((l * X, y, v.zp + .30), (x, y, v.zp + .30), (x, y, v.zp + 1.15), (l * X, y, v.zp + 1.15), "plastico", hacia=(0, h, 0), doble=True)
            x = l * .60; f.tubo([(x, y0 + .3, zi - .22), (x, ya - .3, zi - .22)], .015, "acero", 6)
            for y in np.arange(y0 + .5, ya - .4, .55): f.caja((x, y, zi - .33), (.006, .012, .10), "goma"); f.caja((x, y, zi - .44), (.008, .065, .012), "amarillo")
            for y in np.arange(y0 + .9, ya - .5, 2.2): f.tubo([(x, y, zi - .22), (x, y, zi)], .010, "acero", 5)
        if v.riel:
            for c, w in v.der or v.izq: f.tubo([(0, c, v.zp), (0, c, zi)], .019, "acero", 8)
        return f, g, as_

    def asiento(s, f, x, y, z, giro, n):
        """uno solo, mirando a +y, girado en sentido horario visto de arriba"""
        o = Malla()
        if s.d: o.caja((0, .02, .43), (.22, .22, .02), n, sin="z"); o.caja((0, -.225, .76), (.22, .03, .32), n, sin="z")
        else: o.caja((0, .0, .41), (.215, .20, .035), n, .02); o.caja((0, -.215, .74), (.21, .03, .31), n, .02); o.caja((0, -.252, .72), (.215, .012, .33), "plastico"); o.caja((0, -.02, .19), (.03, .12, .19), "gris_osc", sin="zZ")
        if giro == 0 and not s.d: o.tubo([(-.17, -.23, 1.04), (-.17, -.235, 1.11), (.17, -.235, 1.11), (.17, -.23, 1.04)], .012, "amarillo", 5, False)
        a = math.radians(-giro); R = V([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]); f.suma(o.cambia(lambda C: C @ R.T + V(x, y, z)))

    def puesto(s, d, k):
        if s.v.conductor < 0 and getattr(s.v, "izquierda", False):                                 # (volante a la derecha: el mismo, espejado)
            s.v.izquierda = False; f, (o, c, i) = s.puesto(d, k); s.v.izquierda = True; q = Malla(); q.t = [((C * [-1, 1, 1])[:, ::-1], U[:, ::-1], M, g, a) for C, U, M, g, a in f.t]; s.ojo = (-s.ojo[0], *s.ojo[1:]); return q, (o, c * [-1, 1, 1], i)
        """el del conductor: tabique, tablero, asiento, volante o manija. -> fijo, volante (malla, centro, inclinacion)"""
        v = s.v; f = Malla(); X = v.W / 2 - .07; yc = v.cabina; zi = v.zi; xo = v.conductor; yf = v.y1; zd = k.vz[0] - .10
        b = 1.0 if v.riel else 0
        if v.riel:
            for x0, x1, z0, z1, n in ((-X, -.42, v.zp, zi, "gris_claro"), (.42, X, v.zp, zi, "gris_claro"), (-.42, .42, v.zp, v.zp + 1.05, "gris"), (-.42, .42, v.zp + 1.95, zi, "gris")): f.cara((x0, yc, z0), (x1, yc, z0), (x1, yc, z1), (x0, yc, z1), n, hacia=(0, -1, 0), doble=True)
        else: f.cara((-X, yc, v.zp), (-.32, yc, v.zp), (-.32, yc, v.zp + 1.95), (-X, yc, v.zp + 1.95), "gris_osc", hacia=(0, -1, 0), doble=True); f.cara((-.32, yc, v.zp), (-.32, yf - .9, v.zp), (-.32, yf - .9, v.zp + .95), (-.32, yc, v.zp + .95), "gris", hacia=(1, 0, 0), doble=True)
        w = X - .02; e = k.n * .45; f.caja((0, yf - .12 + e * .5, .5 * (v.zp + zd)), (w * .96, .28 + e * .5, .5 * (zd - v.zp)), "gris_osc", .04); f.caja((xo, yf - .46, zd - .03), (.42, .12, .07), "tablero", .02)
        for x, n in ((-.22, "pantalla"), (.02, "tablero"), (.26, "pantalla")): f.cara((xo + x - .10, yf - .40, zd + .02), (xo + x + .10, yf - .40, zd + .02), (xo + x + .10, yf - .33, zd + .19), (xo + x - .10, yf - .33, zd + .19), n, hacia=(0, -1, .4)); f.caja((xo + x, yf - .33, zd + .10), (.11, .025, .10), "negro")
        y = yf - 1.02; z = v.zp + (.10 if v.riel else .22); f.caja((xo, y, z), (.20, .20, z - v.zp), "gris_osc"); f.caja((xo, y, z + .30), (.24, .24, .06), "azul", .03); f.caja((xo, y - .24, z + .68), (.23, .05, .36), "azul", .03); f.caja((xo, y - .24, z + 1.12), (.13, .04, .09), "azul", .03); f.caja((xo, y, z + .12), (.10, .10, .13), "negro"); s.ojo = (xo, y - .02, z + 1.10)
        if v.riel:
            x = .30; f.tubo([(xo + x, yf - .50, zd + .02), (xo + x, yf - .52, zd + .15)], .012, "acero", 6); f.caja((xo + x, yf - .52, zd + .17), (.045, .02, .02), "rojo", .008)
            # la manija de marcha y freno, desde su eje; y el velocimetro: fondo, marcas y aguja (0 a 120 km/h en 270 grados)
            m = Malla(); m.tubo([(0, 0, 0), (0, 0, .17)], .012, "acero", 6); m.caja((0, 0, .19), (.045, .02, .02), "negro", .008)
            o = V(xo + .02, yf - .44, zd + .13); R = .085; P = lambda g, r: o + (r * math.sin(g), 0, r * math.cos(g)); G = lambda t: math.radians(-135 + 270 * t); a = np.linspace(0, 2 * math.pi, 25)
            for g, h in zip(a, a[1:]): f.cara(o, o, P(g, R), P(h, R), "negro", hacia=(0, -1, 0))
            f.tubo([P(g, R) for g in a], .006, "acero", 5, False)
            for t in range(13): w = .0035 if t % 2 else .006; u = V(math.cos(G(t / 12)), 0, -math.sin(G(t / 12))) * w; r = .066 if t % 2 else .058; A, B = P(G(t / 12), r), P(G(t / 12), .078); D_ = V(0, -.003, 0); f.cara(A - u + D_, A + u + D_, B + u + D_, B - u + D_, "blanco", hacia=(0, -1, 0))
            ag = Malla(); ag.cara((-.005, 0, -.018), (.005, 0, -.018), (.0022, 0, .070), (-.0022, 0, .070), "rojo", hacia=(0, -1, 0)); s.mandos = (m, V(xo - .30, yf - .50, zd - .01)), (ag, o + (0, -.007, 0))
            return f, None
        c = V(xo, yf - .70, zd + .07); inc = math.radians(35); n_ = V(0, -math.sin(inc), math.cos(inc)); u, q = V(1, 0, 0), np.cross(n_, V(1, 0, 0)); o = Malla(); a = np.linspace(0, 2 * math.pi, 21); o.tubo([.225 * (math.cos(t) * u + math.sin(t) * q) for t in a], .016, "negro", 6, False); o.tubo([(0, 0, 0), -n_ * .25], .035, "negro", 6)
        for t in (0, math.pi, -math.pi / 2): o.tubo([(0, 0, 0), .22 * (math.cos(t) * u + math.sin(t) * q)], .014, "gris_osc", 5)
        return f, (o, c, 90 - math.degrees(inc))
