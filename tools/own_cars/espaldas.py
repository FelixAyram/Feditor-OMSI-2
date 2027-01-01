"""Los huecos que deja la reduccion en el nivel 2: el juego no dibuja la espalda de una cara, y por ahi se ve el coche transparente.
(Dentro de Blender; lo llama blender_coches.py)"""
import math
import numpy as np
from mathutils import Vector
from forma import *
from importa import Sopa, arbol


def mira(s, n=90, hondo=.15):
    """desde 14 lados, cuantos rayos ven cada triangulo de frente; de espaldas con chapa a menos de hondo metros detras (no se nota); y de espaldas sin nada (un hueco). -> fr, no, es, % de huecos de la peor vista"""
    b = arbol(s); g = np.cross(s.C[:, 1] - s.C[:, 0], s.C[:, 2] - s.C[:, 0]); fr, no, es = np.zeros((3, len(s))); peor = 0; P = s.C.reshape(-1, 3); c = (P.min(0) + P.max(0)) / 2; R = np.linalg.norm(np.ptp(P, 0)) / 2; q = (np.arange(n) + .5) / n * 2 - 1
    for az, el in [(a, e) for e in (8, 40) for a in range(20, 380, 60)] + [(0, 80), (180, 60)]:
        a, e = math.radians(az), math.radians(el); d = -V([math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), math.sin(e)]); x = unit(np.cross(d, [0, 0, 1.])); y = np.cross(x, d); S = (P - c) @ np.column_stack([x, y]) / R; dv = Vector(d); mal = to = 0; de = (g @ d) > 0
        for u in q[(q > S[:, 0].min()) & (q < S[:, 0].max())]:
            for v in q[(q > S[:, 1].min()) & (q < S[:, 1].max())]:
                h = b.ray_cast(Vector(c + (x * u + y * v - d * 1.5) * R), dv); k = h[2]
                if k is None: continue
                to += 1; f = hondo; p = h[0]; j = k
                while j is not None and de[j] and f > 0: m = b.ray_cast(p + dv * 5e-4, dv, f); j = m[2]; p = m[0]; f -= (m[3] or 0) + 5e-4
                if j is None or de[j]: es[k] += 1; mal += 1
                else: fr[j] += 1; no[k] += j != k
        peor = max(peor, 100 * mal / max(1, to))
    return fr, no, es, peor


def tapa(s, tope):
    """da vuelta la cara que solo muestra la espalda y forra, del mismo color, la que se ve por un hueco, mientras entre en el tope. -> sopa, % antes, % despues"""
    fr, no, es, antes = mira(s); s = s[np.arange(len(s))]; k = (es > 2) & (es > 5 * (fr + no)); s.C[k] = s.C[k][:, ::-1]; s.U[k] = s.U[k][:, ::-1]; s.N[k] = -s.N[k][:, ::-1]; fr, no, es, _ = mira(s)
    m = np.flatnonzero(es > no); m = m[np.argsort(-es[m])][:max(0, tope - len(s))]; g = unit(np.cross(s.C[:, 1] - s.C[:, 0], s.C[:, 2] - s.C[:, 0]))
    s = s.mas(Sopa((s.C[m] - .004 * g[m][:, None])[:, ::-1], -s.N[m][:, ::-1], s.U[m][:, ::-1], s.M[m])); return s, antes, mira(s)[3]      # (el forro, 4 mm hacia adentro)
