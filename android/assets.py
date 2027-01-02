#!/usr/bin/env python3
"""The pictures the map generator puts on houses and streets, as the phone carries them: android/assets.py <out.zip>

They are the PC's own (assets/), with the sheets of house fronts at half their size: a quarter of the memory while a map
is made, and a download of a fifth. Their authors' files go with them. Needs Pillow.
"""
import io
import pathlib
import sys
import zipfile
from concurrent.futures import ThreadPoolExecutor

from PIL import Image

repo = pathlib.Path(__file__).resolve().parent.parent
FOLDERS = ("looks", "barrio", "places", "bays", "camion", "old_lines")


def sheet(f):
    return f.suffix == ".jpg" and f.name.startswith(("hoja_", "barrio_"))


def made(f):
    if sheet(f):
        im = Image.open(f).convert("RGB")
        o = io.BytesIO()
        im.resize((im.width // 2, im.height // 2), Image.LANCZOS).save(o, "JPEG", quality=86)
        return o.getvalue()
    if f.name == "fronts.csv":  # places on the sheets, in their points; the roofs' pictures stay as they are
        lines = []
        for l in f.read_text("utf-8-sig").splitlines():
            c = l.split(",")
            if l[:1].isdigit() and c[5] != "roof":
                x, y, w, h = (int(float(i)) for i in c[1:5])
                x0, y0 = (x + 1) // 2, (y + 1) // 2
                c[1:5] = map(str, (x0, y0, (x + w) // 2 - x0, (y + h) // 2 - y0))
            lines.append(",".join(c))
        return ("\n".join(lines) + "\n").encode()
    return f.read_bytes()


files = sorted(f for d in FOLDERS for f in (repo / "assets" / d).rglob("*") if f.is_file())
with ThreadPoolExecutor(4) as pool, zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:
    for f, b in zip(files, pool.map(made, files)):
        i = zipfile.ZipInfo(f.relative_to(repo).as_posix(), (2020, 1, 1, 0, 0, 0))  # (the same file each time)
        i.compress_type = zipfile.ZIP_STORED if f.suffix == ".jpg" else zipfile.ZIP_DEFLATED
        z.writestr(i, b)
print(sys.argv[1], pathlib.Path(sys.argv[1]).stat().st_size // 1024, "KB")
