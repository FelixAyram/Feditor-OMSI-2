"""La gente: cuerpos hechos de bultos, fundidos y reducidos por Blender."""
import math
import numpy as np
from forma import *
from superficie import *

MAX = 62.0                                                                                     # cuanto abre una puerta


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


def persona(t, n, k, quien):
    """sentada en el asiento k. quien 1 pelo corto, 2 pelo largo y mas menuda"""
    x, y, z = t.hip[k]; e = round((1.0 if quien == 1 else .945) * t.talla, 2); piso = t.piso; vc = t.volante - V([x, y, z]); baja = round(float(np.clip(z - piso, .2, .6)) / .05) * .05; cl = (n, k == 0, quien, e, baja, tuple(np.round(vc, 2)) if k == 0 else 0)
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
