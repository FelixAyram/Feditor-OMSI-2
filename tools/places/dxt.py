"""Guarda una imagen como .dds con sus mips: DXT1, o DXT5 si lleva transparencia."""
import math, struct
import numpy as np
from PIL import Image


def bloques(a): h, w = a.shape[:2]; return a.reshape(h // 4, 4, w // 4, 4, -1).transpose(0, 2, 1, 3, 4).reshape(-1, 16, a.shape[2])


def color(b):
    b = b[:, :, :3].astype(float); m = b.mean(1, keepdims=True); d = b - m; c = np.einsum("nij,nik->njk", d, d); v = np.ones((len(b), 3)) / math.sqrt(3)
    for _ in range(6): v = np.einsum("njk,nk->nj", c, v) + 1e-9; v /= np.linalg.norm(v, axis=1, keepdims=True)
    p = np.einsum("nij,nj->ni", d, v); hi, lo = m[:, 0] + v * p.max(1, keepdims=True), m[:, 0] + v * p.min(1, keepdims=True)
    q = lambda x: sum(np.clip(np.round(x[:, i] * n / 255), 0, n).astype(int) << s for i, n, s in ((0, 31, 11), (1, 63, 5), (2, 31, 0)))
    u = lambda e: np.stack([(e >> 11) * 255 / 31, ((e >> 5) & 63) * 255 / 63, (e & 31) * 255 / 31], -1)
    a, z = q(hi), q(lo); e0, e1 = np.maximum(a, z), np.minimum(a, z); c0, c1 = u(e0), u(e1); pal = np.stack([c0, c1, (2 * c0 + c1) / 3, (c0 + 2 * c1) / 3], 1)
    k = ((b[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1); k[e0 == e1] = 0; o = np.zeros(len(b), [("a", "<u2"), ("b", "<u2"), ("c", "<u4")])
    o["a"], o["b"], o["c"] = e0, e1, (k.astype("u8") << (2 * np.arange(16, dtype="u8"))).sum(1); return o


def transparencia(b):                                    # a0 = 255, a1 = 0 y los seis del medio
    k = np.round((255 - b[:, :, 3].astype(float)) / 255 * 7).astype(int); k = np.array([0, 2, 3, 4, 5, 6, 7, 1])[k]; v = (k.astype("u8") << (3 * np.arange(16, dtype="u8"))).sum(1)
    o = np.zeros((len(b), 8), "u1"); o[:, 0] = 255; o[:, 2:] = v.astype("<u8").view("u1").reshape(-1, 8)[:, :6]; return o


def dds(ruta, im, alfa=False):
    W, H = im.size; im = im.convert("RGBA" if alfa else "RGB"); datos = []; n = int(math.log2(max(W, H))) + 1
    for i in range(n):
        w, h = max(1, W >> i), max(1, H >> i); a = np.asarray(im.resize((w, h), Image.BOX) if i else im)
        if w < 4 or h < 4: a = np.tile(a, (math.ceil(4 / h), math.ceil(4 / w), 1))[:max(4, h), :max(4, w)]
        b = bloques(a); c = color(b); datos.append(np.concatenate([transparencia(b), c.view("u1").reshape(-1, 8)], 1).tobytes() if alfa else c.tobytes())
    cab = struct.pack("<4s7I44x", b"DDS ", 124, 0xA1007, H, W, len(datos[0]), 0, n) + struct.pack("<2I4s5I", 32, 4, b"DXT5" if alfa else b"DXT1", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    with open(ruta, "wb") as f: f.write(cab + b"".join(datos))
