"""Los muebles de las casas del modo historia: de glTF/GLB libres a .o3d + .dds + .sco, a medida real.
   python muebles.py <carpeta de originales> <salida> [hoja.png]
   x a la derecha, y hacia el fondo, z arriba; el frente mira a -y, el piso en z = 0, centrado en x e y."""
import json, math, os, struct, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
from PIL import Image
AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.environ.get("FEDITOR_COCHES") or os.path.join(AQUI, "..", "own_cars"))


def lee(ruta):
    """-> lista de (P, N, UV, T, imagen o color)"""
    import trimesh
    e = trimesh.load(ruta, force="scene", process=False); L = []
    for nodo in e.graph.nodes_geometry:
        M, g = e.graph[nodo]; m = e.geometry[g]
        if not isinstance(m, trimesh.Trimesh) or not len(m.faces): continue
        P = trimesh.transform_points(m.vertices, M); R = np.linalg.inv(M[:3, :3]).T; N = m.vertex_normals @ R.T; N = N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9); T = np.asarray(m.faces); T = T[:, ::-1] if np.linalg.det(M[:3, :3]) < 0 else T
        q = getattr(m.visual, "material", None); uv = getattr(m.visual, "uv", None); im = getattr(q, "baseColorTexture", None) or getattr(q, "image", None); c = getattr(q, "baseColorFactor", None); c = np.array([200, 200, 200, 255] if c is None else c, float); c = c * 255 if c.max() <= 1.001 else c
        if uv is None or im is None: uv, im = np.full((len(P), 2), .5), tuple(int(v) for v in c[:3])
        else: uv = np.column_stack([uv[:, 0], 1 - uv[:, 1]])
        L.append((P[:, [0, 2, 1]] * [1, -1, 1], N[:, [0, 2, 1]] * [1, -1, 1], uv, T, im))
    return L


def junta(L):
    """las partes por textura; los colores lisos, en una tira de celdas"""
    col = sorted({p[4] for p in L if isinstance(p[4], tuple)}); g = {}
    for P, N, U, T, im in L:
        if isinstance(im, tuple): U = np.full((len(P), 2), .5); U[:, 0] = (col.index(im) + .5) / len(col); k = "c"
        else: k = id(im)
        g.setdefault(k, (None if k == "c" else im, []))[1].append((P, N, U, T))
    o = []
    for k, (im, ps) in g.items():
        if im is None: im = Image.fromarray(np.repeat(np.repeat(np.array([col], np.uint8), 16, 0), 16, 1)); im = im.resize((2 ** math.ceil(math.log2(im.width)), 16), Image.NEAREST)
        b = np.cumsum([0] + [len(p[0]) for p in ps]); o.append([np.concatenate([p[0] for p in ps]), np.concatenate([p[1] for p in ps]), np.concatenate([p[2] for p in ps]), np.concatenate([p[3] + i for p, i in zip(ps, b)]), im])
    return o


def acomoda(G, giro=0, medida=None, techo=False):
    """giro en grados; medida (eje 0..2, metros): lo que tiene que medir de verdad"""
    a = math.radians(giro); R = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
    for g in G: g[0], g[1] = g[0] @ R.T, g[1] @ R.T
    A = np.concatenate([g[0] for g in G]); lo, hi = A.min(0), A.max(0); k = medida[1] / (hi - lo)[medida[0]] if medida else 1.; c = np.array([(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, hi[2] if techo else lo[2]])
    for g in G: g[0] = (g[0] - c) * k
    return (hi - lo) * k


def o3d(ruta, G, tex):
    P = np.concatenate([g[0] for g in G]); N = np.concatenate([g[1] for g in G]); U = np.concatenate([g[2] for g in G]); b = np.cumsum([0] + [len(g[0]) for g in G]); T = np.concatenate([np.column_stack([g[3][:, [0, 2, 1]] + i, np.full(len(g[3]), j)]) for j, (g, i) in enumerate(zip(G, b))]); assert len(P) < 65535, ruta
    v = np.column_stack([P[:, [0, 2, 1]], N[:, [0, 2, 1]], U]).astype("<f4")
    with open(ruta, "wb") as f:
        f.write(struct.pack("<HBBI", 0x1984, 4, 0, 0xFFFFFFFF) + b"\x17" + struct.pack("<I", len(v)) + v.tobytes() + b"\x49" + struct.pack("<I", len(T)) + T.astype("<u2").tobytes() + b"\x26" + struct.pack("<H", len(tex)))
        for n in tex: f.write(struct.pack("<11f", 1, 1, 1, 1, .12, .12, .12, 0, 0, 0, 20.) + bytes([len(n)]) + n.encode())
        f.write(b"\x79" + struct.pack("<16f", 1, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1))


def dibuja(G, W=230, H=190, az=30, el=20):
    """una vista de tres cuartos desde el frente, para revisar"""
    from numba import njit
    A = np.concatenate([g[0] for g in G]); c = (A.min(0) + A.max(0)) / 2; r = np.linalg.norm(A.max(0) - A.min(0)) / 2; a, e = math.radians(az), math.radians(el); d = np.array([math.sin(a) * math.cos(e), -math.cos(a) * math.cos(e), math.sin(e)]); x = np.array([math.cos(a), math.sin(a), 0]); y = np.cross(d, x); L = np.array([.3, -.5, .8]); L /= np.linalg.norm(L); k = min(W, H) / 2 / r
    I = np.full((H, W, 3), 235, np.uint8); Z = np.full((H, W), -1e9)

    @njit
    def tri(S, U, B, t, I, Z):
        h, w = Z.shape; th, tw = t.shape[:2]
        for q in range(len(S)):
            s = S[q]; D = (s[1, 0] - s[0, 0]) * (s[2, 1] - s[0, 1]) - (s[2, 0] - s[0, 0]) * (s[1, 1] - s[0, 1])
            if abs(D) < 1e-9: continue
            for j in range(max(0, int(s[:, 1].min())), min(h, int(s[:, 1].max()) + 2)):
                for i in range(max(0, int(s[:, 0].min())), min(w, int(s[:, 0].max()) + 2)):
                    b = ((i - s[0, 0]) * (s[2, 1] - s[0, 1]) - (s[2, 0] - s[0, 0]) * (j - s[0, 1])) / D; g = ((s[1, 0] - s[0, 0]) * (j - s[0, 1]) - (i - s[0, 0]) * (s[1, 1] - s[0, 1])) / D
                    if b < 0 or g < 0 or b + g > 1: continue
                    z = s[0, 2] * (1 - b - g) + s[1, 2] * b + s[2, 2] * g
                    if z <= Z[j, i]: continue
                    Z[j, i] = z; u = U[q, 0] * (1 - b - g) + U[q, 1] * b + U[q, 2] * g
                    for m in range(3): I[j, i, m] = int(t[int(u[1] * th) % th, int(u[0] * tw) % tw, m] * B[q])
    for P, N, U, T, im in G:
        Q = P - c; S = np.column_stack([W / 2 + Q @ x * k, H / 2 - Q @ y * k, Q @ d]); f = N[T].mean(1); B = .45 + .55 * np.clip(f @ L, 0, 1); tri(S[T], np.asarray(U, float)[T], B, np.asarray(im.convert("RGB")), I, Z)
    return Image.fromarray(I)


def uno(a):
    n, d, ori, sal = a
    try:
        import texturas
        L = lee(os.path.join(ori, d["de"])); G = junta(L); med = acomoda(G, d.get("giro", 0), d.get("medida"), d.get("techo", False)); tex = []
        for i, g in enumerate(G):
            t = f"casa_{n}{'' if len(G) == 1 else '_' + str(i)}.dds"; im = g[4].convert("RGB"); K = d.get("px", 512); w, h = (min(K, 2 ** round(math.log2(v))) for v in im.size); im = im.resize((w, h), Image.LANCZOS) if im.size != (w, h) else im; g[4] = im; texturas.dds(os.path.join(sal, "texture", t), im); tex.append(t)
        o3d(os.path.join(sal, "model", n + ".o3d"), G, tex); tri = sum(len(g[3]) for g in G)
        open(os.path.join(sal, n + ".sco"), "w", encoding="cp1252", errors="replace", newline="\r\n").write(f"Mueble de las casas de Feditor (tools/house). Autor y licencia: creditos.txt\n\n[friendlyname]\n{d['nombre']}\n\n[groups]\n2\nFeditor\nHouse\n\n[noterrainadd]\n\n[mesh]\n{n}.o3d\n\n" + "".join(f"[matl]\n{t}\n0\n\n" for t in tex))
        return n, tri, med.round(2).tolist(), len(tex), dibuja(G), None
    except Exception as e: return n, 0, [], 0, None, repr(e)


if __name__ == "__main__":
    ori, sal = sys.argv[1:3]; D = json.load(open(os.environ.get("MUEBLES") or os.path.join(AQUI, "muebles.json"), encoding="utf-8")); [os.makedirs(os.path.join(sal, x), exist_ok=True) for x in ("model", "texture")]
    with ProcessPoolExecutor(6) as ex: R = list(ex.map(uno, [(n, d, ori, sal) for n, d in D.items()]))
    from PIL import ImageDraw
    W = 8; H = Image.new("RGB", (W * 230, math.ceil(len(R) / W) * 220), "white"); q = ImageDraw.Draw(H); tot = 0
    for i, (n, tri, med, nt, im, err) in enumerate(R):
        x, y = i % W * 230, i // W * 220; tot += tri
        if err: print("MAL", n, err); continue
        H.paste(im, (x, y)); q.text((x + 3, y + 192), f"{n}  {tri} t", fill=0); q.text((x + 3, y + 205), " x ".join(map(str, med)), fill=0)
    json.dump({n: dict(med=med, tri=tri) for n, tri, med, nt, im, err in R if not err}, open(os.path.join(sal, "medidas.json"), "w"), indent=0)
    # clase|pieza|ancho|fondo|alto|categorias: lo que lee omsi::house (include/omsi/house_gen.hpp)
    M = {r[0]: r[2] for r in R if not r[5]}; open(os.path.join(sal, "muebles.txt"), "w", encoding="ascii", newline="\n").write("".join(f"{k}|{n}|{M[n][0]}|{M[n][1]}|{M[n][2]}|{c}\n" for n, d in D.items() if n in M for k, c in d["clase"].items()))
    if len(sys.argv) > 3: H.save(sys.argv[3])
    print(len(R), "muebles,", tot, "triangulos")
