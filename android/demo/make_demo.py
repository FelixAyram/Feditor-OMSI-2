#!/usr/bin/env python3
"""A small map made of Feditor's own pictures and vehicles (no file of OMSI in it), to try the app and for its tests.

    python3 android/demo/make_demo.py <output folder>      -> <output>/maps/Feditor_Demo, Splines, Sceneryobjects...
"""
import math, os, random, shutil, struct, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(sys.argv[1])
TILE = 300.0


def text(path, s):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(s.replace("\n", "\r\n").encode("cp1252"))


def copy(src, dst):
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst)


def o3d(path, faces, textures):
    """faces: (texture number, four corners (x, y, z), four uv); z up, the corners clockwise as seen from outside"""
    v, t = [], []
    for tex, p, uv in faces:
        a = [p[1][i] - p[0][i] for i in range(3)]
        b = [p[2][i] - p[0][i] for i in range(3)]
        n = (b[1] * a[2] - b[2] * a[1], b[2] * a[0] - b[0] * a[2], b[0] * a[1] - b[1] * a[0])
        l = math.sqrt(sum(c * c for c in n)) or 1
        i = len(v)
        for q, w in zip(p, uv):
            v.append((*q, *(c / l for c in n), *w))
        t += [(i, i + 2, i + 1, tex), (i, i + 3, i + 2, tex)]  # (OMSI's own run the other way round)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as f:
        f.write(struct.pack("<HBBI", 0x1984, 4, 0, 0xFFFFFFFF) + b"\x17" + struct.pack("<I", len(v)))
        for q in v:
            f.write(struct.pack("<8f", *q))
        f.write(b"\x49" + struct.pack("<I", len(t)))
        for q in t:
            f.write(struct.pack("<4H", *q))
        f.write(b"\x26" + struct.pack("<H", len(textures)))
        for name in textures:
            f.write(struct.pack("<11f", 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1) + bytes([len(name)]) + name.encode("cp1252"))


def box(w, d, h, wall, roof, m=6.0):
    x, y = w / 2, d / 2
    f = []
    for a, b, l in (((-x, -y), (x, -y), w), ((x, -y), (x, y), d), ((x, y), (-x, y), w), ((-x, y), (-x, -y), d)):
        f.append((wall, [(a[0], a[1], 0), (a[0], a[1], h), (b[0], b[1], h), (b[0], b[1], 0)], [(0, h / m), (0, 0), (l / m, 0), (l / m, h / m)]))
    f.append((roof, [(-x, -y, h), (-x, y, h), (x, y, h), (x, -y, h)], [(0, 0), (0, d / m), (w / m, d / m), (w / m, 0)]))
    return f


def picture(path, draw, size=256):
    from PIL import Image, ImageDraw
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw(ImageDraw.Draw(im), im)
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path)


def main():
    rnd = random.Random(7)
    if OUT.exists() and any(OUT.iterdir()):
        sys.exit(f"{OUT} is not empty")
    looks = ROOT / "assets/looks/calles"
    # ---- streets ----
    sp = OUT / "Splines/Feditor_Demo"
    for n in ("asfalto.jpg", "hormigon_vereda.jpg", "cordon_hormigon.jpg"):
        copy(looks / n, sp / "texture" / n)

    def sli(name, half, walk):
        road = f"[texture]\nasfalto.jpg\n\n[texture]\ncordon_hormigon.jpg\n\n[texture]\nhormigon_vereda.jpg\n\n"
        prof = [(0, [(-half, 0, 0), (half, 0, half / 2)])]
        prof += [(1, [(-half - .2, .15, 0), (-half, .15, .5), (-half, 0, 1)]), (1, [(half, 0, 1), (half, .15, .5), (half + .2, .15, 0)])]
        prof += [(2, [(-half - walk, .15, 0), (-half - .2, .15, walk / 2)]), (2, [(half + .2, .15, 0), (half + walk, .15, walk / 2)])]
        s = "Feditor\n\n" + road
        s += f"[heightprofile]\n{-half}\n{half}\n0\n0\n\n[heightprofile]\n{-half-walk}\n{-half}\n0.15\n0.15\n\n[heightprofile]\n{half}\n{half+walk}\n0.15\n0.15\n\n"
        for tex, pts in prof:
            s += f"[profile]\n{tex}\n\n" + "".join(f"[profilepnt]\n{x}\n{z}\n{u}\n0.25\n\n" for x, z, u in pts)
        for x, d in ((half / 2, 0), (-half / 2, 1)):
            s += f"[path]\n0\n{x}\n0\n3\n{d}\n\n"
        for x in (-half - walk / 2, half + walk / 2):
            s += f"[path]\n1\n{x}\n0.15\n1.5\n2\n\n"
        text(sp / name, s)

    sli("calle.sli", 3.5, 2.5)
    # ---- objects ----
    so = OUT / "Sceneryobjects/Feditor_Demo"
    for n in ("ladrillo_calle.jpg", "hormigon_calle.jpg", "ladrillo_vereda.jpg"):
        copy(looks / n, so / "texture" / n)

    def sco(name, body):
        text(so / name, f"Feditor\n\n[friendlyname]\n{name[:-4]}\n\n[groups]\n1\nFeditor\n\n{body}")

    houses = []
    for i, (w, d, h) in enumerate(((10, 9, 6), (14, 11, 9), (18, 12, 15), (22, 14, 27))):
        o3d(so / f"model/casa{i}.o3d", box(w, d, h, 0, 1), ["ladrillo_calle.jpg" if i % 2 else "ladrillo_vereda.jpg", "hormigon_calle.jpg"])
        sco(f"casa{i}.sco", f"[fixed]\n\n[mesh]\ncasa{i}.o3d\n\n" + (f"[collision_mesh]\ncasa{i}.o3d\n\n" if i % 2 else f"[boundingbox]\n{w}\n{d}\n{h}\n0\n0\n{h / 2}\n\n"))
        houses.append((w, d))
    # a crossing: a flat square that the streets end at
    c = 6.0
    def block(w, d, lo, hi, side, top, x=0.0, y=0.0):
        return [(t, [(px + x, py + y, pz + lo) for px, py, pz in p], uv) for t, p, uv in box(w, d, hi - lo, side, top)]
    f = block(2 * c + .1, 2 * c + .1, -1, .03, 0, 0)
    for sx in (-1, 1):
        for sy in (-1, 1):
            f += block(2.55, 2.55, -1, .15, 1, 1, sx * 4.775, sy * 4.775)
    o3d(so / "model/cruce.o3d", f, ["asfalto.jpg", "hormigon_calle.jpg"])
    copy(looks / "asfalto.jpg", so / "texture/asfalto.jpg")
    ways = ""
    for h in range(4):  # from each side: on, to the right, to the left (x y z heading radius length slopes kind width direction indicator)
        a = math.radians(h * 90)
        x, y = 1.75 * math.cos(a) - c * math.sin(a), -1.75 * math.sin(a) - c * math.cos(a)
        for r, l, blink in ((0, 2 * c, 0), (4.25, 4.25 * math.pi / 2, 3), (-7.75, 7.75 * math.pi / 2, 2)):
            ways += "[path]\n" + "\n".join(str(v) for v in (round(x, 4), round(y, 4), .03, h * 90, r, round(l, 4), 0, 0, 0, 3, 0, blink)) + "\n\n"
    sco("cruce.sco", "[fixed]\n\n[surface]\n\n[absheight]\n\n[mesh]\ncruce.o3d\n\n" + ways)

    def leaves(d, im):
        r = random.Random(3)
        d.rectangle((120, 150, 136, 255), fill=(92, 70, 50, 255))
        for _ in range(900):
            a, q = r.random() * 6.283, math.sqrt(r.random())
            x, y, s = 128 + math.cos(a) * q * 105, 88 + math.sin(a) * q * 80, r.randint(5, 13)
            g = r.randint(70, 140)
            d.ellipse((x - s, y - s, x + s, y + s), fill=(g // 2, g, g // 4, 255))
    picture(so / "texture/arbol.png", leaves)
    sco("arbol.sco", "[tree]\narbol.png\n5\n9\n0.8\n1.0\n\n")

    def post(d, im):
        d.rectangle((0, 0, 255, 255), fill=(30, 90, 170, 255))
        d.ellipse((60, 60, 196, 196), fill=(255, 255, 255, 255))
        d.rectangle((92, 98, 164, 150), fill=(30, 90, 170, 255))
    picture(so / "texture/parada.png", post)
    f = box(.08, .08, 2.4, 1, 1)
    f += [(0, [(-.3, -.05, 1.9), (-.3, -.05, 2.5), (.3, -.05, 2.5), (.3, -.05, 1.9)], [(0, 1), (0, 0), (1, 0), (1, 1)]),
          (0, [(.3, .05, 1.9), (.3, .05, 2.5), (-.3, .05, 2.5), (-.3, .05, 1.9)], [(0, 1), (0, 0), (1, 0), (1, 1)])]
    o3d(so / "model/parada.o3d", f, ["parada.png", "hormigon_calle.jpg"])
    sco("parada.sco", "[fixed]\n\n[busstop]\n\n[mesh]\nparada.o3d\n\n")
    # its own lorries, parked
    for p in (ROOT / "assets/camion").rglob("*"):
        if p.is_file():
            copy(p, OUT / "Sceneryobjects/Feditor_Camiones" / p.relative_to(ROOT / "assets/camion"))
    # ---- a bus to drive and a few cars ----
    own = ROOT / "assets/own_transit"
    for p in own.rglob("*"):
        r = p.relative_to(own)
        if p.is_file() and (r.parts[0] in ("script", "sound", "texture") or p.name == "trolebus.bus" or (p.name.startswith("trolebus") and "_izq" not in p.name)):
            copy(p, OUT / "Vehicles/Feditor_Transporte" / r)
    for p in (own / "fonts").iterdir():
        copy(p, OUT / "Fonts" / p.name)
    own, cars = ROOT / "assets/own_cars", ("sedan_a", "hatch_a", "furgo_a")
    for p in own.rglob("*"):
        r = p.relative_to(own)
        if p.is_file() and (r.parts[0] in ("script", "sound", "texture") or p.name.startswith(cars)):
            copy(p, OUT / "Vehicles/Feditor_Coches" / r)
    text(OUT / "maps/Feditor_Demo/ailists.cfg", "[aigroup_2]\nCoches\n\n" + "".join(f"Vehicles\\Feditor_Coches\\{n}.ovh\t1\n" for n in cars) + "[end]\n\n")
    # ---- the map: 3 x 3 tiles, a street every 150 m ----
    md = OUT / "maps/Feditor_Demo"
    for n, t in (("pasto.png", (88, 122, 62)), ("tierra.png", (134, 112, 82))):
        def grass(d, im, t=t):
            r = random.Random(5)
            px = im.load()
            for y in range(256):
                for x in range(256):
                    k = r.randint(-16, 16)
                    px[x, y] = tuple(max(0, min(255, q + k)) for q in t) + (255,)
        picture(OUT / "Texture/Feditor_Demo" / n, grass)
    g = "[name]\nFeditor_Demo\n\n[friendlyname]\nFeditor: mapa de prueba\n\n[description]\nHecho con contenido propio de Feditor.\n[end]\n\n[version]\n14\n\n[NextIDCode]\n100000\n\n"
    g += "[mapcam]\n1\n1\n75\n9\n60\n25\n-25\n90\n\n"
    for n, rep in (("pasto.png", 30), ("tierra.png", 30)):
        g += f"[groundtex]\nTexture\\Feditor_Demo\\{n}\nTexture\\Feditor_Demo\\{n}\n0\n{rep}\n60\n\n"
    ident = [10]

    def new():
        ident[0] += 1
        return ident[0]

    def hill(x, y):  # (flat where the streets are)
        u, v = abs((x % 150) - 75), abs((y % 150) - 75)
        far = max(0.0, min(1.0, (min(u, v) - 14) / 30))
        return far * (2.0 + 2.0 * math.sin(x / 47) * math.cos(y / 61))

    for gx in range(3):
        for gy in range(3):
            g += f"[map]\n{gx}\n{gy}\ntile_{gx}_{gy}.map\n\n"
            s = "File created with Feditor\n\n[version]\n14\n\n[terrain]\n\n[variable_terrainlightmap]\n\n[variable_terrain]\n\n"

            def spline(x, y, head, length):
                i = new()
                vals = ["0", "Splines\\Feditor_Demo\\calle.sli", i, 0, 0, x, 0.05, y, head, length, 0, 0, 0, 0, 0, 0, 0, 0]
                return "[spline]\n" + "\n".join(map(str, vals)) + "\n\n[spline_terrain_align_2]\n1\n\n"

            def obj(path, x, y, z, yaw, extra=(0,)):
                vals = ["0", path, new(), x, y, z, yaw, 0, 0, *extra]
                return "[object]\n" + "\n".join(map(str, vals)) + "\n\n"

            for a in (75, 225):
                for k in (75, 225):
                    s += obj("Sceneryobjects\\Feditor_Demo\\cruce.sco", a, k, .05, 0)
                    s += spline(a, k + c, 0, 150 - 2 * c if k == 75 else 75 - c)
                    s += spline(k + c, a, 90, 150 - 2 * c if k == 75 else 75 - c)
                s += spline(a, 0, 0, 75 - c)
                s += spline(0, a, 90, 75 - c)
            for bx in range(-1, 3):
                for by in range(-1, 3):
                    for k in range(4):
                        h = rnd.randrange(4)
                        w, d = houses[h]
                        x, y = bx * 150 + 75 + 30 + k * 27, by * 150 + 75 + 8 + d / 2
                        if 8 < x < 292 and 8 < y < 292 and min(abs(x % 150 - 75), 999) > 16:
                            s += obj(f"Sceneryobjects\\Feditor_Demo\\casa{h}.sco", round(x, 2), round(y, 2), -.3, 0)
                        x2, y2 = bx * 150 + 75 + 20 + k * 30, by * 150 + 75 - 5
                        if 0 < x2 < 300 and 0 < y2 < 300 and min(abs(x2 % 150 - 75), 999) > 12:
                            s += obj("Sceneryobjects\\Feditor_Demo\\arbol.sco", round(x2, 2), round(y2, 2), 0, rnd.randrange(360), (3, "arbol.png", round(rnd.uniform(5, 9), 1), .9))
            s += obj("Sceneryobjects\\Feditor_Demo\\parada.sco", 79.6, 120, .15, 90, (7, "Parada Feditor", 5, 1, 5, 0.3, 0, ""))
            s += obj("Sceneryobjects\\Feditor_Camiones\\Feditor_camion_azul.sco", 77.3, 150, 0.05, 0)
            text(md / f"tile_{gx}_{gy}.map", s)
            hs = [hill(gx * 300 + x * 5, gy * 300 + y * 5) for y in range(61) for x in range(61)]
            (md / f"tile_{gx}_{gy}.map.terrain").write_bytes(struct.pack("<I", 60) + struct.pack(f"<{61*61}f", *hs))
    text(md / "global.cfg", g)
    (md / "texture/map").mkdir(parents=True)
    # bare earth around a corner of the middle tile (an 8-bit mask, as the game keeps them)
    px = bytes(max(0, min(255, int(600 - 9 * math.hypot(x - 128, y - 128)))) for y in range(256) for x in range(256))
    head = struct.pack("<31I", 124, 0x1007, 256, 256, 256, 0, 0, *([0] * 11), 32, 2, 0, 8, 0, 0, 0, 255, 0x1000, 0, 0, 0, 0)
    (md / "texture/map/tile_1_1.map.1.dds").write_bytes(b"DDS " + head + px)


main()
