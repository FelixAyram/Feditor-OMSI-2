"""version.txt de assets/own_transit: lo que el editor instala y lo que saca (ver own_cars/genera.py --cierra). python cierra.py"""
import hashlib, os
S = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "own_transit"))
if __name__ == "__main__":
    o = "Feditor, subte, tren, trolebus y trambus propios: archivos del editor (tools/own_transit)\n"; n = t = 0
    for p in sorted(os.path.relpath(os.path.join(d, f), S).replace(os.sep, "/") for d, _, fs in os.walk(S) for f in fs):
        if p in ("version.txt", "medidas.json"): continue
        b = open(os.path.join(S, p), "rb").read(); o += f"+ {hashlib.md5(b).hexdigest()[:16]} {len(b)} {p}\n"; n += 1; t += len(b)
    open(os.path.join(S, "version.txt"), "w", encoding="ascii", newline="\n").write(o); print(n, "archivos,", t // 1024, "KB")
