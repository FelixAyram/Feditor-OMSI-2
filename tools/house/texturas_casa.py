"""Las texturas de la casa (casa_*.dds): python texturas_casa.py <carpeta con los jpg de Poly Haven> <salida>"""
import os, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
AQUI = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.environ.get("FEDITOR_COCHES") or os.path.join(AQUI, "..", "own_cars"))
import texturas as X
ori, sal = sys.argv[1:3]; os.makedirs(sal, exist_ok=True)
G = lambda n, a: X.dds(os.path.join(sal, f"casa_{n}.dds"), a, None)
A = lambda n, k=512: Image.open(os.path.join(ori, n + ".jpg")).convert("RGB").resize((k, k), Image.LANCZOS)


def claro(im, v, c=.6):
    """gris muy claro con su dibujo: el color lo pone quien pinta"""
    a = np.asarray(im.convert("L"), float); a = (a - a.mean()) / max(a.std(), 1) * 4 * c + v; return Image.fromarray(np.repeat(np.clip(a, 0, 255).astype(np.uint8)[..., None], 3, 2))


def sube(im, k): return Image.fromarray(np.clip(np.asarray(im, float) * k, 0, 255).astype(np.uint8))


for n, f in dict(piso_a="laminate_floor_02", piso_b="herringbone_parquet", baldosa_a="interior_tiles", baldosa_b="terrazzo_tiles", ladrillo_a="large_red_bricks", ladrillo_b="brick_wall_10", teja_a="clay_roof_tiles_02", teja_b="grey_roof_tiles", teja_c="roof_slates_02").items(): G(n, A(f))
G("piso_c", A("brown_planks_03").rotate(90)); G("revoque", claro(A("beige_wall_001", 256), 246, .5)); G("frente_revoque", claro(A("concrete_wall_006"), 232, 1.6)); G("cemento", sube(A("concrete_wall_006", 256), 1.7))
a = Image.new("RGB", (256, 256), (206, 208, 208)); d = ImageDraw.Draw(a)                     # azulejos de 20 cm
r = np.random.default_rng(3)
for i in range(10):
    for j in range(10): v = int(r.integers(244, 253)); k = 25.6; d.rectangle([i * k + 1, j * k + 1, (i + 1) * k - 1, (j + 1) * k - 1], fill=(v, v, v))
G("azulejo", a); G("marco", claro(A("oak_veneer_01", 64), 240, .6)); G("metal", Image.new("RGB", (16, 16), (196, 200, 204)))
for n, t, k in (("a", "oak_veneer_01", 1.), ("b", "black_walnut_veneer_01", 1.25)):        # dos tableros y el picaporte
    im = sube(A(t), k).crop((0, 0, 256, 512)) if n == "a" else Image.fromarray(np.clip(np.asarray(claro(A(t), 236, .6), float), 0, 255).astype(np.uint8)).crop((0, 0, 256, 512)); d = ImageDraw.Draw(im, "RGBA")
    for y0, y1 in ((36, 236), (276, 476)):
        for q, c in ((0, (0, 0, 0, 90)), (3, (0, 0, 0, 45)), (6, (255, 255, 255, 60))): d.rectangle([40 + q, y0 + q, 216 - q, y1 - q], outline=c, width=3)
    d.rectangle([228, 246, 244, 262], fill=(60, 60, 62, 255)); d.rectangle([204, 251, 238, 257], fill=(176, 178, 182, 255)); G("puerta_" + n, im)
X.dds(os.path.join(sal, "casa_vidrio.dds"), Image.new("RGB", (16, 16), (208, 226, 230)), 46)
w = Image.new("RGB", (64, 64), (38, 46, 56)); d = ImageDraw.Draw(w); d.polygon([(0, 40), (40, 0), (64, 0), (0, 64)], fill=(58, 70, 82)); G("ventana", w.filter(ImageFilter.GaussianBlur(5)))
print(len(os.listdir(sal)), "texturas")
