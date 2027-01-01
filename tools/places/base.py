"""Lo que comparten las piezas: caras planas, cajas, barras y torneados, con su losa de la textura. Corre dentro de Blender.

Cada losa cubre L x L metros; las caras mas grandes se cortan en esa cuadricula, asi una sola textura sirve para todo.
x a lo largo, y hacia afuera (el frente mira a +y), z arriba, metros."""
import math
from mathutils import Vector as V
from mathutils.geometry import tessellate_polygon

PIEDRA, LISO, LADRILLO, ZINC, HIERRO, ROJO, BLANCO, CEMENTO, VENTANA, REVOQUE, MADERA, RELOJ, CARTEL, FOCOS, TORRE, TEJA = range(16)
VIDRIO = 16                                                # material aparte, con transparencia
GRANO = [1.]                                               # de lejos la cuadricula es mas grande (junta.py)
PICTO = [(.02, .02), (.38, .02), (.38, .38), (.02, .38)]      # el bus dibujado, en un rincon de la losa FOCOS
LADO = {PIEDRA: 6, CARTEL: 12, LISO: 12, LADRILLO: 3, ZINC: 12, HIERRO: 12, ROJO: 12, BLANCO: 12, CEMENTO: 4, VENTANA: 4, REVOQUE: 4, MADERA: 2, TORRE: 8, TEJA: 4, VIDRIO: 6}


class Pieza:
    def __init__(s): s.t = []                              # (tres puntos, tres normales, tres uv, losa)

    def tri(s, p, losa, n=None, uv=None):
        p = [V(q) for q in p]; g = (p[1] - p[0]).cross(p[2] - p[0])
        if g.length < 1e-7: return
        g.normalize(); n = [V(x) for x in n] if n else [g] * 3
        if uv: s.t.append((p, n, uv, losa)); return
        L = LADO[losa] * GRANO[0]; ax = max(range(3), key=lambda k: abs(g[k]))
        f = [lambda q: (q.y * (1 if g.x > 0 else -1), q.z), lambda q: (q.x * (-1 if g.y > 0 else 1), q.z), lambda q: (q.x, q.y)][ax]
        pol = [(a, b, f(a)) for a, b in zip(p, n)]
        for eje in (0, 1):                                 # cortada en cada multiplo de L
            sal = []
            for q in ([pol] if eje == 0 else tiras):
                w = [c[2][eje] / L for c in q]
                for k in range(math.floor(min(w) + 1e-5), max(math.ceil(max(w) - 1e-5), math.floor(min(w) + 1e-5) + 1)):
                    r = corta(corta(q, eje, k * L, 1), eje, (k + 1) * L, -1)
                    if len(r) > 2: sal.append([(a, b, (c[0] - (k * L if eje == 0 else 0), c[1] - (k * L if eje == 1 else 0))) for a, b, c in r])
            tiras = sal
        for q in tiras:
            for i in range(1, len(q) - 1): s.t.append(([q[0][0], q[i][0], q[i + 1][0]], [q[0][1], q[i][1], q[i + 1][1]], [(c[2][0] / L, c[2][1] / L) for c in (q[0], q[i], q[i + 1])], losa))

    def cara(s, p, losa, n=None, uv=None):
        for i in range(1, len(p) - 1): s.tri([p[0], p[i], p[i + 1]], losa, n and [n[0], n[i], n[i + 1]], uv and [uv[0], uv[i], uv[i + 1]])

    def caja(s, a, b, losa, sin=""):                       # sin: caras que no se ven: x X y Y z Z
        (x, y, z), (X, Y, Z) = a, b
        for k, q in dict(x=[(x, Y, z), (x, y, z), (x, y, Z), (x, Y, Z)], X=[(X, y, z), (X, Y, z), (X, Y, Z), (X, y, Z)], y=[(x, y, z), (X, y, z), (X, y, Z), (x, y, Z)],
                         Y=[(X, Y, z), (x, Y, z), (x, Y, Z), (X, Y, Z)], z=[(x, Y, z), (X, Y, z), (X, y, z), (x, y, z)], Z=[(x, y, Z), (X, y, Z), (X, Y, Z), (x, Y, Z)]).items():
            if k not in sin: s.cara(q, losa)

    def barra(s, a, b, g, losa, lados=4):
        a, b = V(a), V(b); d = (b - a).normalized(); u = d.cross(V((0, 0, 1)) if abs(d.z) < .9 else V((1, 0, 0))).normalized(); w = d.cross(u); g /= 2
        c = [(u * math.cos(t) + w * math.sin(t)) * g * (1.414 if lados == 4 else 1.1) for t in (math.pi / 4 + 2 * math.pi * k / lados for k in range(lados))]
        for i in range(lados): j = (i + 1) % lados; s.cara([a + c[i], a + c[j], b + c[j], b + c[i]], losa, uv=[(.1, .1), (.2, .1), (.2, .9), (.1, .9)])

    def torno(s, c, perfil, n, losa, giro=0., tapa=False):  # perfil: (radio, z) de abajo hacia arriba
        c = V(c); D = [V((math.cos(giro + 2 * math.pi * k / n), math.sin(giro + 2 * math.pi * k / n), 0)) for k in range(n)]
        for (r0, z0), (r1, z1) in zip(perfil, perfil[1:]):
            m = V((0, 0, r0 - r1)); al = z1 - z0
            for k in range(n):
                a, b = D[k], D[(k + 1) % n]; na, nb = (a * al + m).normalized() if al or r0 != r1 else a, (b * al + m).normalized() if al or r0 != r1 else b
                if n <= 4: na = nb = (na + nb).normalized()
                q = [c + a * r0 + V((0, 0, z0)), c + b * r0 + V((0, 0, z0)), c + b * r1 + V((0, 0, z1)), c + a * r1 + V((0, 0, z1))]
                if r0 > 1e-4: s.tri(q[:3], losa, [na, nb, nb])
                if r1 > 1e-4: s.tri([q[0], q[2], q[3]], losa, [na, nb, na])
        if tapa: r, z = perfil[-1]; s.cara([c + d * r + V((0, 0, z)) for d in D], losa)

    def muro(s, fuera, huecos, y, fondo, losa, canto=True, jamba=None):
        """una pared en el plano y, de contorno `fuera` (x, z) contra reloj visto desde +y al reves; huecos con su jamba hasta y - fondo"""
        an = lambda P: sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(P, P[1:] + P[:1]))
        F = [fuera if an(fuera) > 0 else fuera[::-1]] + [h if an(h) < 0 else h[::-1] for h in huecos]; P = [q for r in F for q in r]
        for t in tessellate_polygon([[V((x, z, 0)) for x, z in r] for r in F]):
            q = [P[i] for i in t]; g = (q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - (q[1][1] - q[0][1]) * (q[2][0] - q[0][0])
            if g > 0: q.reverse()
            s.tri([(x, y, z) for x, z in q], losa)
        for k, r in enumerate(F):
            if k == 0 and not canto: continue
            for a, b in zip(r, r[1:] + r[:1]): s.cara([(b[0], y, b[1]), (a[0], y, a[1]), (a[0], y - fondo, a[1]), (b[0], y - fondo, b[1])], losa if k == 0 or jamba is None else jamba)

    def pano(s, contorno, y, losa):                        # un pano plano que mira a +y
        s.muro(contorno, [], y, 0, losa, canto=False)

    def mas(s, o, d=(0, 0, 0), e=(1, 1, 1), giro=0.):
        co, si = math.cos(giro), math.sin(giro); f = e[0] * e[1] * e[2] < 0
        for p, n, uv, l in o.t:
            P = [V((q.x * e[0], q.y * e[1], q.z * e[2])) for q in p]; N = [V((q.x / e[0], q.y / e[1], q.z / e[2])).normalized() for q in n]
            P = [V((q.x * co - q.y * si + d[0], q.x * si + q.y * co + d[1], q.z + d[2])) for q in P]; N = [V((q.x * co - q.y * si, q.x * si + q.y * co, q.z)) for q in N]
            s.t.append((P[::-1], N[::-1], uv[::-1], l) if f else (P, N, uv, l))
        return s


def corta(q, eje, c, lado):
    r = []
    for i in range(len(q)):
        a, b = q[i], q[(i + 1) % len(q)]; da, db = (a[2][eje] - c) * lado, (b[2][eje] - c) * lado
        if da >= -1e-6: r.append(a)
        if (da > 1e-6 and db < -1e-6) or (da < -1e-6 and db > 1e-6): t = da / (da - db); r.append((a[0].lerp(b[0], t), a[1].lerp(b[1], t), tuple(u + (v - u) * t for u, v in zip(a[2], b[2]))))
    return r


def arco(x, ancho, z0, z1, n):
    """un hueco con arco de medio punto: (x, z) de abajo a la izquierda, por arriba, a abajo a la derecha"""
    r = ancho / 2; c = z1 - r
    return [(x - r, z0)] + [(x - r * math.cos(math.pi * k / n), c + r * math.sin(math.pi * k / n)) for k in range(n + 1)] + [(x + r, z0)]


def rect(x0, x1, z0, z1): return [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]
