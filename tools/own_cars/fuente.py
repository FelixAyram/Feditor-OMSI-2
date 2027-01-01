"""Lee los .glb originales (sin Blender): mallas en el marco de los coches propios, x a la derecha, y hacia adelante, z arriba."""
import json, os, re, struct
import numpy as np

GLB = os.environ.get("COCHES_GLB", "F:/feditor_tmp/147/coches_internet")
CT = {5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}; NC = dict(SCALAR=1, VEC2=2, VEC3=3, VEC4=4)


def carga(nombre):
    """[(nombre, material, C (n, 3, 3) esquinas, N (n, 3, 3), U (n, 3, 2))], centrado y apoyado en el suelo"""
    b = open(os.path.join(GLB, nombre + ".glb"), "rb").read(); n, = struct.unpack_from("<I", b, 12); j = json.loads(b[20:20 + n]); bi = 28 + n; R = []
    def acc(i): a = j["accessors"][i]; v = j["bufferViews"][a["bufferView"]]; c = NC[a["type"]]; d = np.dtype(CT[a["componentType"]]); return np.ndarray((a["count"], c), d, b, bi + v.get("byteOffset", 0) + a.get("byteOffset", 0), (v.get("byteStride") or d.itemsize * c, d.itemsize)).copy()
    def nodo(i, M):
        nd = j["nodes"][i]; m = np.array(nd["matrix"], float).reshape(4, 4).T if "matrix" in nd else np.eye(4)
        if "matrix" not in nd: x, y, z, w = nd.get("rotation", (0, 0, 0, 1)); m[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(nd.get("scale", (1, 1, 1))); m[:3, 3] = nd.get("translation", (0, 0, 0))
        M = M @ m; g = lambda X: X[:, [2, 0, 1]]                                                 # (glTF: x adelante, y arriba, z a la derecha)
        if "mesh" in nd:
            me = j["meshes"][nd["mesh"]]
            for p in me["primitives"]:
                A = p["attributes"]; P = g(acc(A["POSITION"]).astype(float) @ M[:3, :3].T + M[:3, 3]); N = g(acc(A["NORMAL"]).astype(float) @ np.linalg.inv(M[:3, :3])); N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9); t = acc(p["indices"]).reshape(-1, 3).astype(int); mt = j["materials"][p["material"]]["name"]
                if np.linalg.det(M[:3, :3]) < 0: t = t[:, ::-1]
                R.append((me["name"].replace("_" + mt + "_0", ""), mt, P[t], N[t], acc(A["TEXCOORD_0"]).astype(float)[t]))
        for c in nd.get("children", []): nodo(c, M)
    for i in j["scenes"][j.get("scene", 0)]["nodes"]: nodo(i, np.eye(4))
    ru = np.concatenate([r[2].reshape(-1, 3) for r in R if es_rueda(r[0])]); to = np.concatenate([r[2].reshape(-1, 3) for r in R if not es_rueda(r[0])]); o = np.array([(ru[:, 0].min() + ru[:, 0].max()) / 2, (to[:, 1].min() + to[:, 1].max()) / 2, ru[:, 2].min()]); return [(a, m, C - o, N, U) for a, m, C, N, U in R]


def es_rueda(n): return bool(re.search(r"wh+e+l+|whell", n.lower())) and not re.search(r"steer", n.lower())


def ruedas(R):
    """(y adelante, y atras), radio, x del medio de la goma, {eje: (C, N, U, material)} la derecha, con su centro en el origen"""
    g = {}
    for a, m, C, N, U in R:
        if es_rueda(a): p = C.reshape(-1, 3); c = (p.min(0) + p.max(0)) / 2; g.setdefault((int(c[1] < 0), int(c[0] > 0)), []).append((C, N, U, m, c, (p[:, 2].max() - p[:, 2].min()) / 2))
    o = {}; ys = []; xs = []; r = max(q[0][5] for q in g.values())
    for e in (0, 1):
        l = 1 if (e, 1) in g else 0; C, N, U, m, c, _ = g[e, l][0]; s = np.array([1 if l else -1, 1, 1]); C = (C - c) * s; N = N * s
        if not l: C, N, U = C[:, ::-1], N[:, ::-1], U[:, ::-1]
        o[e] = (C, N, U, m); ys.append(c[1]); xs.append(abs(c[0]))
    return ys, r, xs, o
