#!/usr/bin/env python3
"""The photographed rooms behind the windows: assets/rooms/rooms.dds out of indoor panoramas of Poly Haven (all CC0).

    python3 tools/room_panoramas.py --hdr FOLDER [--download] [--sheet look.png]

Each panorama is the inside of one real room. ROOMS says how that room lies round the camera: the direction of one wall
and how far the walls and the ceiling are, in heights of the camera over the floor. With that the picture is laid on the
walls of a cube, so the shader (window_hlsl.inc) can stretch it to any room behind any window and its walls stay straight.
One room serves several windows: any of the walls named in `backs` can be the one across from the window.

The file is a DX10 texture array, BC1 with mips: across = the direction round the room, down = the sine of the elevation
(as many texels for the walls as for floor and ceiling together would waste). The table the shader needs is written to
src/gfx/dx12/o3d/window_rooms_hlsl.inc.

Needs numpy and Pillow. Nothing else of the editor reads the panoramas: they are not kept in the repository.
"""
import argparse
import os
import struct
import urllib.request

import numpy as np
from PIL import Image, ImageDraw

W, H, MIPS = 1024, 384, 6
KINDS = ["home", "kitchen", "bedroom", "office", "shop", "stairs"]  # in the order of kRoomKind
# kind, name at polyhaven.com/a/<name>, author, walls that may be the back one (Z first wall, X to its right, z, x),
# (degrees to Z, distance to X, to x, to Z, to z, ceiling over the camera)
ROOMS = [
    ("home", "anniversary_lounge", "Greg Zaal", "Zx", (24.10, 0.85, 1.71, 1.97, 0.65, 0.44)),
    ("home", "fireplace", "Greg Zaal", "Xzx", (14.65, 0.72, 0.80, 2.57, 1.33, 1.56)),
    ("home", "photo_studio_loft_hall", "Sergej Majboroda", "Zzx", (72.76, 1.73, 3.23, 1.42, 1.81, 0.92)),
    ("home", "photo_studio_london_hall", "Sergej Majboroda", "ZXx", (6.98, 3.62, 3.37, 1.29, 3.06, 0.51)),
    ("home", "brown_photostudio_05", "Sergej Majboroda", "Zzx", (89.37, 2.16, 3.07, 2.21, 2.22, 1.12)),
    ("home", "brown_photostudio_06", "Sergej Majboroda", "ZXx", (23.12, 1.33, 3.79, 2.77, 1.93, 1.13)),
    ("home", "combination_room", "Sergej Majboroda", "ZXx", (46.68, 1.36, 1.46, 1.81, 0.84, 1.28)),
    ("home", "reading_room", "Greg Zaal", "ZXx", (30.04, 0.63, 0.94, 2.55, 3.70, 0.86)),
    ("home", "lebombo", "Greg Zaal", "ZXx", (27.17, 2.08, 2.01, 3.28, 1.71, 0.55)),
    ("home", "small_empty_house", "Greg Zaal", "XxZ", (2.94, 1.22, 1.11, 2.54, 2.42, 0.88)),
    ("home", "wooden_lounge", "Greg Zaal", "ZXzx", (73.16, 2.20, 1.79, 0.59, 3.03, 1.50)),
    ("kitchen", "blinds", "Greg Zaal", "zxZ", (27.98, 0.78, 1.83, 1.17, 1.94, 1.29)),
    ("kitchen", "kiara_interior", "Greg Zaal", "Zxz", (29.66, 1.21, 2.87, 3.80, 1.51, 0.90)),
    ("kitchen", "christmas_photo_studio_07", "Sergej Majboroda", "zxZ", (85.41, 2.38, 3.99, 3.20, 2.86, 0.58)),
    ("kitchen", "studio_country_hall", "Sergej Majboroda", "zZx", (19.76, 1.85, 1.79, 1.68, 2.48, 1.09)),
    ("bedroom", "hotel_room", "Greg Zaal", "ZXx", (16.19, 0.95, 1.73, 1.14, 1.24, 1.09)),
    ("bedroom", "relax_inn_seaview_suite", "Dario Barresi and Jenelle van Heerden", "ZXx", (17.95, 0.93, 0.96, 1.95, 1.81, 0.48)),
    ("bedroom", "cabin", "Greg Zaal", "XxZz", (62.10, 2.20, 2.26, 0.63, 0.86, 0.65)),
    ("bedroom", "lythwood_room", "Greg Zaal", "ZXx", (40.28, 2.69, 0.96, 1.76, 1.62, 0.65)),
    ("bedroom", "brown_photostudio_07", "Sergej Majboroda", "ZXx", (76.55, 3.18, 1.72, 3.71, 2.29, 0.85)),
    ("office", "poly_haven_studio", "Greg Zaal", "zZx", (43.73, 3.25, 3.19, 1.37, 1.43, 1.03)),
    ("office", "small_empty_room_1", "Sergej Majboroda", "ZXx", (30.13, 1.28, 0.87, 1.54, 2.06, 0.73)),
    ("office", "small_empty_room_2", "Sergej Majboroda", "ZXx", (39.75, 0.72, 0.92, 2.25, 1.64, 0.71)),
    ("office", "small_empty_room_3", "Sergej Majboroda", "ZXx", (36.23, 1.09, 0.51, 1.11, 1.23, 0.68)),
    ("office", "art_studio", "Oliksiy Yakovlyev", "ZXx", (17.52, 2.58, 1.02, 2.17, 3.22, 0.92)),
    ("office", "artist_workshop", "Oliksiy Yakovlyev", "ZXx", (37.20, 1.70, 1.66, 1.70, 1.22, 1.00)),
    ("office", "hospital_room", "Oliksiy Yakovlyev", "ZzxX", (89.93, 1.61, 2.20, 0.56, 0.74, 0.78)),
    ("office", "childrens_hospital", "Oliksiy Yakovlyev", "XxZ", (29.64, 1.10, 0.84, 0.56, 2.55, 0.87)),
    ("office", "newman_cafeteria", "Savva Zakharov", "Xxz", (3.23, 4.83, 2.70, 0.85, 0.98, 0.63)),
    ("shop", "decor_shop", "Sergej Majboroda", "ZXzx", (66.61, 2.10, 1.26, 3.87, 4.69, 0.90)),
    ("shop", "witsand_woolshop", "Jenelle van Heerden", "Xzx", (22.41, 3.22, 1.36, 3.68, 2.56, 0.84)),
    ("shop", "comfy_cafe", "Sergej Majboroda", "ZXzx", (23.11, 1.25, 1.13, 0.84, 4.26, 0.65)),
    ("shop", "warm_restaurant", "Greg Zaal and Jarod Guest", "ZXx", (5.31, 4.14, 1.76, 0.78, 0.91, 0.74)),
    ("shop", "bush_restaurant", "Greg Zaal", "xZz", (54.12, 1.08, 0.95, 4.07, 3.32, 1.06)),
    ("shop", "warm_bar", "Greg Zaal and Jarod Guest", "zxX", (39.32, 1.33, 1.15, 3.97, 3.48, 0.55)),
    ("stairs", "church_stairway", "Dario Barresi", "XxZ", (13.01, 0.60, 0.98, 1.38, 0.64, 1.62)),
    ("stairs", "entrance_hall", "Sergej Majboroda", "XzxZ", (40.12, 1.47, 1.42, 1.16, 1.18, 1.55)),
    ("stairs", "vestibule", "Sergej Majboroda", "Xx", (35.23, 1.38, 1.16, 2.79, 2.20, 1.59)),
]
LUM = np.array([0.2126, 0.7152, 0.0722], np.float32)


def read_hdr(path):
    """A Radiance picture, run-length packed, as Poly Haven writes them."""
    with open(path, "rb") as f:
        b = f.read()
    if b[:2] != b"#?":
        raise ValueError("not a Radiance picture")
    i = b.index(b"\n\n") + 2
    j = b.index(b"\n", i)
    s = b[i:j].split()
    h, w = int(s[1]), int(s[3])
    if s[0] != b"-Y" or s[2] != b"+X" or not (8 <= w <= 8192 and 0 < h <= 4096):
        raise ValueError("unexpected size")
    out = np.zeros((h, 4, w), np.uint8)
    o = j + 1
    for y in range(h):
        if b[o] != 2 or b[o + 1] != 2:
            raise ValueError("unexpected row")
        o += 4
        for c in range(4):
            x = 0
            while x < w:
                n = b[o]
                o += 1
                if n > 128:
                    n -= 128
                    out[y, c, x:x + n] = b[o]
                    o += 1
                else:
                    out[y, c, x:x + n] = np.frombuffer(b, np.uint8, n, o)
                    o += n
                x += n
    e = out[:, 3].astype(np.float32)
    f = np.where(e > 0, np.exp2(e - 136.0), 0)
    return np.stack([out[:, c] * f for c in range(3)], -1).astype(np.float32)


def tap(a, u, v):
    """Between the four nearest texels; u goes round."""
    h, w, _ = a.shape
    x, y = u * w - 0.5, np.clip(v * h - 0.5, 0, h - 1.001)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[..., None], (y - y0)[..., None]
    x0, x1 = x0 % w, (x0 + 1) % w
    return (a[y0, x0] * (1 - fx) + a[y0, x1] * fx) * (1 - fy) + (a[y0 + 1, x0] * (1 - fx) + a[y0 + 1, x1] * fx) * fy


def lay_out(pano, box):
    """The panorama on the walls of the cube [-1, 1]^3, seen from its middle."""
    yaw, px, nx, pz, nz, top = box
    n = 2  # (each texel is the mean of n x n places)
    u = (np.arange(W * n) + 0.5) / (W * n)
    v = (np.arange(H * n) + 0.5) / (H * n)
    a, s = np.meshgrid(u * 2 * np.pi, 1 - 2 * v)
    c = np.sqrt(1 - s * s)
    d = np.stack([np.sin(a) * c, s, np.cos(a) * c], -1)
    q = d / np.abs(d).max(-1, keepdims=True)  # on the cube
    x = (q[..., 0] + 1) / 2 * (px + nx) - nx
    y = (q[..., 1] + 1) / 2 * (top + 1) - 1
    z = (q[..., 2] + 1) / 2 * (pz + nz) - nz
    az = np.arctan2(x, z) / (2 * np.pi) + yaw / 360
    el = np.arctan2(y, np.hypot(x, z))
    p = tap(pano, az % 1.0, 0.5 - el / np.pi)
    return p.reshape(H, n, W, n, 3).mean((1, 3))


def develop(a):
    """As a photograph: the room's own brightness evened out, some of a coloured lamp's cast taken away."""
    l = a @ LUM
    a = a * (0.17 / np.exp(np.mean(np.log(l + 1e-4))))
    mean = np.median(a.reshape(-1, 3), 0)
    a = a * np.clip((mean @ LUM / np.maximum(mean, 1e-3)) ** 0.45, 0.75, 1.3)
    l = (a @ LUM)[..., None]
    a = a * (1 + l / 16) / (1 + l)
    grey = (a @ LUM)[..., None]
    a = grey + (a - grey) * 1.08
    return np.clip(a, 0, 1) ** (1 / 2.2)


def bc1(img):
    """img: h x w x 3, 0..1, both a multiple of 4 -> the blocks' bytes."""
    h, w, _ = img.shape
    p = (img.reshape(h // 4, 4, w // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3) * 255).astype(np.float32)
    mid = p.mean(1, keepdims=True)
    d = p - mid
    cov = np.einsum("nij,nik->njk", d, d)
    axis = np.ones((len(p), 3), np.float32)
    for _ in range(6):
        axis = np.einsum("njk,nk->nj", cov, axis)
        axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-6)
    t = np.einsum("nij,nj->ni", d, axis)
    a = mid[:, 0] + axis * t.max(1, keepdims=True)
    b = mid[:, 0] + axis * t.min(1, keepdims=True)
    step = np.array([31, 63, 31], np.float32)

    def pack(c):
        q = np.clip(np.round(c / 255 * step), 0, step).astype(np.uint32)
        return (q[:, 0] << 11) | (q[:, 1] << 5) | q[:, 2], q / step * 255

    def choose(a, b):
        ca, qa = pack(a)
        cb, qb = pack(b)
        swap = ca < cb  # (the first one larger: four colours, no hole)
        ca, cb = np.where(swap, cb, ca), np.where(swap, ca, cb)
        qa, qb = np.where(swap[:, None], qb, qa), np.where(swap[:, None], qa, qb)
        pal = np.stack([qa, qb, (2 * qa + qb) / 3, (qa + 2 * qb) / 3], 1)
        e = ((p[:, :, None] - pal[:, None]) ** 2).sum(-1)
        k = e.argmin(-1)
        k[ca == cb] = 0
        return ca, cb, k, np.take_along_axis(e, k[..., None], -1)[..., 0].sum(1)

    one = choose(a, b)
    share = np.array([1, 0, 2 / 3, 1 / 3], np.float32)[one[2]]  # the best two ends for those choices
    aa, bb, ab = (share ** 2).sum(1), ((1 - share) ** 2).sum(1), (share * (1 - share)).sum(1)
    det = aa * bb - ab * ab
    pa, pb = np.einsum("ni,nij->nj", share, p), np.einsum("ni,nij->nj", 1 - share, p)
    ok = np.abs(det) > 1e-3
    inv = np.where(ok, 1 / np.where(ok, det, 1), 0)[:, None]
    a2 = np.where(ok[:, None], (pa * bb[:, None] - pb * ab[:, None]) * inv, a)
    b2 = np.where(ok[:, None], (pb * aa[:, None] - pa * ab[:, None]) * inv, b)
    two = choose(np.clip(a2, 0, 255), np.clip(b2, 0, 255))
    better = two[3] < one[3]
    ca, cb = np.where(better, two[0], one[0]), np.where(better, two[1], one[1])
    k = np.where(better[:, None], two[2], one[2]).astype(np.uint32)
    bits = (k << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype(np.uint32)
    out = np.zeros(len(p), np.dtype([("a", "<u2"), ("b", "<u2"), ("k", "<u4")]))
    out["a"], out["b"], out["k"] = ca, cb, bits
    return out.tobytes()


def dds(layers):
    """layers: pictures H x W x 3 -> a DX10 array with mips."""
    head = struct.pack("<7I44x", 124, 0xA1007, H, W, W * H // 2, 0, MIPS)
    head += struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    out = [b"DDS ", head, struct.pack("<5I", 71, 3, 0, len(layers), 0)]  # BC1_UNORM, 2D
    for a in layers:
        for m in range(MIPS):
            out.append(bc1(a))
            if m + 1 < MIPS:
                a = a.reshape(a.shape[0] // 2, 2, a.shape[1] // 2, 2, 3).mean((1, 3))
    return b"".join(out)


def table():
    """kRoomKind: first room and how many of each kind; kRoomBacks: 2 bits a wall, how many of them in bits 8 and up."""
    first = [next(i for i, r in enumerate(ROOMS) if r[0] == k) for k in KINDS]
    many = [sum(r[0] == k for r in ROOMS) for k in KINDS]
    backs = [sum("ZXzx".index(c) << (2 * i) for i, c in enumerate(r[3])) | len(r[3]) << 8 for r in ROOMS]
    rows = ",\n    ".join(", ".join("%du" % b for b in backs[i:i + 12]) for i in range(0, len(backs), 12))
    return ("// The photographed rooms in assets/rooms/rooms.dds. Written by tools/room_panoramas.py: do not edit.\n"
            'R"(\n'
            "static const int2 kRoomKind[%d] = { %s }; // %s\n" % (len(KINDS), ", ".join("int2(%d, %d)" % x for x in zip(first, many)), ", ".join(KINDS))
            + "static const uint kRoomBacks[%d] = {\n    %s };\n" % (len(ROOMS), rows) + ')"\n')


def look_in(a, turn, w=300, h=220, aside=0.0, up=0.0):
    """One room as seen through its window, for the contact sheet: a box 4.2 m wide, 2.7 high, 4 deep."""
    x, y = np.meshgrid((np.arange(w) + 0.5) / w * 2 - 1, 1 - (np.arange(h) + 0.5) / h * 2)
    s = np.stack([x * 1.5, y * 1.1, np.zeros_like(x)], -1)
    d = s - np.array([aside, up, -3.0])
    lo, hi = np.array([-2.1, -1.5, 0]), np.array([2.1, 1.2, 4.0])
    with np.errstate(divide="ignore"):
        t = np.where(d > 0, (hi - s) / d, (lo - s) / d).min(-1, keepdims=True)
    q = (s + d * t - (lo + hi) / 2) / ((hi - lo) / 2)
    l = np.linalg.norm(q, axis=-1)
    return tap(a, (np.arctan2(q[..., 0], q[..., 2]) / (2 * np.pi) + turn / 4) % 1.0, 0.5 - 0.5 * q[..., 1] / l)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--hdr", required=True, help="folder with <name>.hdr, 2k")
    ap.add_argument("--download", action="store_true", help="fetch those that are missing from Poly Haven")
    ap.add_argument("--out", default=os.path.join(root, "assets", "rooms", "rooms.dds"))
    ap.add_argument("--table", default=os.path.join(root, "src", "gfx", "dx12", "o3d", "window_rooms_hlsl.inc"))
    ap.add_argument("--sheet", help="a picture of every room as its window shows it")
    o = ap.parse_args()
    layers = []
    for kind, name, author, backs, box in ROOMS:
        path = os.path.join(o.hdr, name + ".hdr")
        if not os.path.exists(path) and o.download:
            url = "https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/2k/%s_2k.hdr" % name
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "room-panoramas"}), timeout=120) as r, open(path, "wb") as f:
                f.write(r.read())
        layers.append(develop(lay_out(read_hdr(path), box)).astype(np.float32))
        print("%-8s %-28s %s" % (kind, name, author), flush=True)
    os.makedirs(os.path.dirname(o.out), exist_ok=True)
    data = dds(layers)
    with open(o.out, "wb") as f:
        f.write(data)
    with open(o.table, "w", encoding="utf-8", newline="\n") as f:
        f.write(table())
    print("%d rooms, %.1f MB" % (len(layers), len(data) / 1e6))
    if o.sheet:
        cols = 8
        cells = [(r[1], a, "ZXzx".index(r[3][i % len(r[3])]), i) for r, a in zip(ROOMS, layers) for i in (0, 1)]
        im = Image.new("RGB", (cols * 304, (len(cells) + cols - 1) // cols * 224))
        for k, (name, a, turn, i) in enumerate(cells):
            t = Image.fromarray((np.clip(look_in(a, turn, aside=-1.6 * i, up=-1.0 * i), 0, 1) * 255).astype(np.uint8))
            ImageDraw.Draw(t).text((4, 4), name, fill=(255, 60, 60))
            im.paste(t, (k % cols * 304, k // cols * 224))
        im.save(o.sheet)


if __name__ == "__main__":
    main()
