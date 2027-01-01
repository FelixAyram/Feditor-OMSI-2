"""Dentro de Blender: hace las piezas y las guarda en lugares.kit. Formato: "F4K1", cantidad; por pieza y nivel: nombre (16),
vertices, triangulos opacos, triangulos de vidrio (u32), vertices (8 f32: lugar, normal, uv ya en la textura) e indices (u16)."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from piezas import *

sal = sys.argv[sys.argv.index("--") + 1]; blob = b""; k = 0
for nombre, f in TODAS.items():
    for d in range(3):
        GRANO[0] = (1, 2, 50)[d]; T = f(d).t; T.sort(key=lambda t: t[3] == VIDRIO); V_, I, idx = [], [], {}; no = sum(t[3] != VIDRIO for t in T)
        for p, n, uv, l in T:
            for a, b, c in zip(p, n, uv):
                m = .004; u, v = m + (1 - 2 * m) * min(max(c[0], 0), 1), m + (1 - 2 * m) * min(max(c[1], 0), 1)
                if l != VIDRIO: u, v = (l % 4 + u) / 4, (l // 4 + 1 - v) / 4
                else: v = 1 - v
                q = tuple(round(x, 4) for x in (*a, *b, u, v))
                if q not in idx: idx[q] = len(V_); V_.append(q)
                I.append(idx[q])
        assert len(V_) < 65536, nombre
        blob += struct.pack("<16s3I", nombre.encode(), len(V_), no, len(T) - no) + b"".join(struct.pack("<8f", *q) for q in V_) + struct.pack(f"<{len(I)}H", *I); k += 1
        print("PIEZA", nombre, d, len(T), "triangulos")
open(sal, "wb").write(b"F4K1" + struct.pack("<I", k) + blob)
