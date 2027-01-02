#!/usr/bin/env python3
"""The app on a phone or an emulator, used as a person would: presses its buttons by their words, through adb.

  python3 android/tests/phone.py <app.apk> <demo folder> <folder for the pictures>

The demo folder is the output of android/demo/make_demo.py. It goes to Download/Feditor of the phone: what is there is
NOT emptied, so use a phone where that folder is not in use, or an emulator."""
import re, subprocess, sys, time
from pathlib import Path

PKG = "io.github.felixayram.feditor"
apk, demo, out = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
out.mkdir(parents=True, exist_ok=True)
shots = 0
sdk = 34


def adb(*a, check=True, binary=False, timeout=120):
    r = subprocess.run(["adb", *a], capture_output=True, timeout=timeout)
    if check and r.returncode:
        raise RuntimeError(f"adb {a}: {r.stderr.decode(errors='replace')}")
    return r.stdout if binary else r.stdout.decode("utf-8", "replace")


def shot(name):
    global shots
    shots += 1
    (out / f"{shots:02d}-{name}.png").write_bytes(adb("exec-out", "screencap", "-p", binary=True))


def nodes():
    for _ in range(4):
        if sdk >= 24:
            x = adb("exec-out", "uiautomator", "dump", "/dev/tty", check=False)
        else:
            x = adb("shell", "uiautomator dump /data/local/tmp/ui.xml > /dev/null 2>&1; cat /data/local/tmp/ui.xml; rm /data/local/tmp/ui.xml", check=False)
        v = []
        for n in re.findall(r"<node [^>]*>", x):
            g = lambda k: (re.search(rf' {k}="([^"]*)"', n) or [None, ""])[1]
            b = [int(i) for i in re.findall(r"-?\d+", g("bounds"))]
            v.append((g("text"), g("content-desc"), b))
        if v:
            return v
        time.sleep(1)
    return []


def find(*words, whole=False):
    for t, d, b in nodes():
        for w in words:
            for s in (t, d):
                if s and (s.lower() == w.lower() if whole else w.lower() in s.lower()):
                    return (b[0] + b[2]) // 2, (b[1] + b[3]) // 2
    return None


def wait(*words, secs=40, whole=False):
    end = time.time() + secs
    while time.time() < end:
        p = find(*words, whole=whole)
        if p:
            return p
        time.sleep(0.7)
    shot("not-found")
    raise RuntimeError(f"not on the screen: {words}; there is: {[t or d for t, d, _ in nodes() if t or d]}")


def tap(*words, secs=40, whole=False):
    x, y = wait(*words, secs=secs, whole=whole)
    adb("shell", "input", "tap", str(x), str(y))
    time.sleep(0.8)


def alive(when):
    if PKG not in adb("shell", "ps -A | grep " + PKG if sdk >= 26 else "ps | grep " + PKG, check=False):
        raise RuntimeError("the app closed: " + when)


def memory():
    m = adb("shell", "dumpsys", "meminfo", PKG, check=False)
    t = re.search(r"TOTAL(?: PSS)?:?\s+(\d+)", m)
    return int(t[1]) / 1024 if t else 0


def timetable():
    """A line of two stops and two entry points on the demonstration map, to choose from."""
    m = demo / "maps/Feditor_Demo"
    (m / "TTData").mkdir(exist_ok=True)
    way = [(162, 138), (164, 12), (165, 69), (217, 69), (211, 12), (212, 138)]
    (m / "TTData/Uno.ttr").write_text("\n".join(f"[track_entry]\n{i}\n0\n0\n0\n{n}\n0\n" for i, n in way))
    (m / "TTData/Ida.ttp").write_text("[trip]\nUno\nPlaza\n42\n\n[station]\n209\n0\nSur\n0\n0\n0\n0\n0\n\n[station]\n259\n5\nNorte\n0\n300\n0\n0\n0\n\n[profile]\nstandard\n5\n")
    (m / "TTData/L42.ttl").write_text("[newtour]\n1\nFeditor\n\n\n" + "".join(f"[addtrip]\nIda\n0\n{t}\n\n" for t in range(360, 1320, 30)))
    g = (m / "global.cfg").read_text(encoding="utf-16" if (m / "global.cfg").read_bytes()[:2] == b"\xff\xfe" else "latin-1")
    if "[entrypoints]" not in g:
        e = "".join(f"{i}\n{i}\n0\n{x}\n0\n{y}\n0\n0\n0\n1\n4\n{n}\n" for i, (x, y, n) in enumerate(((75, 40, "Plaza Sur"), (225, 200, "Terminal Norte"))))
        (m / "global.cfg").write_text(g + f"\n[entrypoints]\n2\n{e}\n", encoding="utf-16" if g[0] == "\ufeff" else "latin-1")


def run():
    global sdk
    sdk = int(adb("shell", "getprop", "ro.build.version.sdk"))
    timetable()
    adb("install", "-r", *(["-g"] if sdk >= 23 else []), apk, timeout=300)
    for _ in range(60):  # (the memory card of an old one comes some time after the rest)
        adb("shell", "mkdir -p /sdcard/Download/Feditor", check=False)
        if "Feditor" in adb("shell", "ls /sdcard/Download", check=False):
            break
        time.sleep(2)
    for d in sorted(demo.iterdir()):
        adb("push", str(d), "/sdcard/Download/Feditor/", timeout=300)
    adb("shell", "settings", "put", "secure", "immersive_mode_confirmations", "confirmed", check=False)  # (the system's own hint over the map)
    adb("logcat", "-c", check=False)
    adb("shell", "am", "start", "-W", "-n", f"{PKG}/.MainActivity")
    wait("Pick folder", "Elegir carpeta")
    shot("first")
    tap("Pick folder", "Elegir carpeta")
    shot("picker")
    tap("Use this folder", "Usar esta carpeta")
    if sdk >= 29:
        tap("Allow", "Permitir", whole=True)
    wait("tiles", "zonas")
    time.sleep(1)
    shot("home")
    tap("tiles", "zonas")
    tap("See what is missing", "Ver qué le falta")
    wait("Nothing is missing", "No falta nada")
    shot("check")
    adb("shell", "input", "keyevent", "4")
    tap("tiles", "zonas")
    tap("Open", "Abrir", whole=True)
    wait("Look", "Mirar", whole=True)
    time.sleep(6)
    alive("opening a map")
    shot("map")
    w, h = [int(i) for i in re.findall(r"(\d+)x(\d+)", adb("shell", "wm", "size"))[-1]]
    adb("shell", "input", "swipe", str(w // 2), str(h // 2), str(w // 4), str(h // 2 + 200), "400")
    time.sleep(3)
    shot("moved")
    # an object put on the map, moved, turned
    tap("Objects", "Objetos", whole=True)
    wait("Search by name", "Buscar por nombre")
    shot("objects")
    x, y = wait("Search by name", "Buscar por nombre")
    adb("shell", "input", "tap", str(x), str(y))
    adb("shell", "input", "text", "arbol")
    time.sleep(2)
    shot("search")
    hits = [(b[0] + b[2]) // 2 for t, d, b in nodes() if "·" in t], [(b[1] + b[3]) // 2 for t, d, b in nodes() if "·" in t]
    if not hits[0]:
        raise RuntimeError("the search found nothing")
    adb("shell", "input", "tap", str(hits[0][0]), str(hits[1][0]))
    time.sleep(1.5)
    adb("shell", "input", "tap", str(w // 2), str(h // 2))
    wait("Delete", "Borrar", whole=True)
    time.sleep(1.5)
    shot("placed")
    tap("Raise", "Subir", whole=True)
    tap("Ground", "Terreno", whole=True)
    time.sleep(1)
    adb("shell", "input", "swipe", str(w // 3), str(h // 2), str(w * 2 // 3), str(h // 2), "1500")
    time.sleep(3)
    shot("ground")
    tap("Undo", "Deshacer", whole=True)
    tap("Redo", "Rehacer", whole=True)
    tap("Save", "Guardar", whole=True)
    shot("save")
    p = [((b[0] + b[2]) // 2, (b[1] + b[3]) // 2) for t, d, b in nodes() if t in ("Save", "Guardar")]
    adb("shell", "input", "tap", str(p[-1][0]), str(p[-1][1]))
    time.sleep(3)
    shot("saved")
    alive("saving")
    files = adb("shell", "ls -R /sdcard/Download/Feditor/maps/Feditor_Demo/Feditor_backup", check=False)
    if ".map" not in files:
        raise RuntimeError("no copy of the map was made before saving")
    print("copies kept:", len(files.split("\n")) - 1)
    streets(w, h)
    # lying down, leaving and coming back
    adb("shell", "settings", "put", "system", "accelerometer_rotation", "0")
    adb("shell", "settings", "put", "system", "user_rotation", "1")
    time.sleep(4)
    shot("lying")
    alive("turning the phone")
    adb("shell", "input", "keyevent", "3")
    time.sleep(3)
    adb("shell", "am", "start", "-W", "-n", f"{PKG}/.MainActivity")
    time.sleep(6)
    shot("back-again")
    alive("coming back")
    print(f"memory: {memory():.0f} MB")
    tap("More", "Más", whole=True)
    time.sleep(1)
    shot("more")
    extra()


def streets(w, h):
    """Two streets over each other, and the crossing that joins them; and the ends to join (AA)."""
    tap("Streets", "Calles", whole=True)
    time.sleep(2)
    if find("Search by name", "Buscar por nombre"):
        adb("shell", "input", "tap", *map(str, wait("Search by name", "Buscar por nombre")))
        adb("shell", "input", "text", "call")
        time.sleep(3)
        shot("streets-search")
        tap("calle  ·")
        time.sleep(1.5)
    x, y = w // 2, h * 2 // 5
    for a, b, c, d in ((x - w // 4, y, x + w // 4, y), (x, y - w // 4, x, y + w // 4)):
        adb("shell", "input", "swipe", str(a), str(b), str(c), str(d), "900")
        time.sleep(2)
    shot("streets-drawn")
    tap("Streets", "Calles", whole=True)
    tap("Join (AA)", "Unir (AA)", whole=True)
    time.sleep(2)
    shot("join-ends")
    tap("Crossings", "Cruces", whole=True)
    time.sleep(1)
    adb("shell", "input", "tap", str(x), str(y))
    time.sleep(5)
    shot("crossing")
    alive("making a crossing")
    if find("Roundabout", "Rotonda", whole=True):
        tap("Roundabout", "Rotonda", whole=True)
        time.sleep(5)
        shot("roundabout")
        alive("making a roundabout")
    else:
        print("no crossing was made there:", [t for t, _, _ in nodes() if t])


def extra():
    """Driving, lying down."""
    adb("shell", "input", "keyevent", "4")
    tap("Drive", "Conducir", whole=True)
    wait("Choose a bus", "Elegí un bus")
    shot("buses")
    tap("trolebus.bus")
    wait("Entry points", "Puntos de entrada", secs=40, whole=True)
    time.sleep(3)
    shot("routes")
    tap("Entry points", "Puntos de entrada", whole=True)
    time.sleep(1)
    shot("entry-points")
    tap("Routes", "Rutas", whole=True)
    tap("→")
    time.sleep(2)
    shot("route-chosen")
    tap("Drive this route", "Conducir esta ruta", whole=True)
    time.sleep(1)
    shot("departures")
    tap("At any hour", "A cualquier hora")
    wait("km/h", secs=90)
    shot("driving")
    time.sleep(8)
    w, h = [int(i) for i in re.findall(r"(\d+)x(\d+)", adb("shell", "wm", "size"))[-1]]
    w, h = max(w, h), min(w, h)
    x, y = wait("Gas", "Acelerar", whole=True)
    was = [t for t, d, b in nodes() if "km/h" in t]
    adb("shell", "input", "swipe", str(x), str(y), str(x), str(y - 60), "7000")
    now = [t for t, d, b in nodes() if "km/h" in t]
    shot("moving")
    print("driving:", was, "->", now)
    alive("driving")
    if not now or now[0].startswith("0 "):
        raise RuntimeError("the bus does not move")
    x, y = wait("Look left", "Mirar izq.", whole=True)
    adb("shell", "input", "swipe", str(x), str(y), str(x), str(y), "900")
    shot("look-left")
    tap("Look ahead", "Centrar", whole=True)
    for n in ("driver", "passenger"):
        tap("Camera", "Cámara", whole=True)
        time.sleep(2)
        shot(n)
    tap("Door 1", "Puerta 1", whole=True)
    tap("Camera", "Cámara", whole=True)
    time.sleep(3)
    shot("door")
    tap("Board", "Tablero", whole=True)
    shot("board")
    tap("Board", "Tablero", whole=True)
    tap("Map", "Mapa", whole=True)
    time.sleep(2)
    shot("chart")
    adb("shell", "input", "keyevent", "4")
    for n, words in (("trip", ("Trip", "Viaje")), ("controls", ("Controls", "Manejo")), ("picture", ("Picture", "Imagen")), ("bus", ("Bus",))):
        if n == "trip":
            tap("More", "Más", whole=True)
        tap(*words, whole=True)
        shot("settings-" + n)
    adb("shell", "input", "keyevent", "4")
    tap("More", "Más", whole=True)
    tap("Controls", "Manejo", whole=True)
    for _ in range(5):
        if find("Move and resize", "Mover y cambiar"):
            break
        adb("shell", "input", "swipe", str(w // 2), str(h * 3 // 4), str(w // 2), str(h // 4), "400")
        time.sleep(1)
    tap("Move and resize", "Mover y cambiar")
    time.sleep(2)
    shot("layout")
    x, y = wait("Brake", "Frenar", whole=True)
    adb("shell", "input", "swipe", str(x), str(y), str(x - w // 12), str(y - h // 10), "600")
    tap("+", "Bigger", "Más grande", whole=True)
    shot("layout-moved")
    tap("Save", "Guardar", whole=True)
    time.sleep(1)
    for p in [q for q in (find("Fold away", "Minimizar", whole=True),) if q]:
        adb("shell", "input", "tap", str(p[0]), str(p[1]))
        time.sleep(1)
    shot("layout-kept")
    adb("shell", "settings", "put", "system", "user_rotation", "0")
    time.sleep(4)
    shot("driving-upright")
    print(f"memory driving: {memory():.0f} MB")
    adb("shell", "input", "keyevent", "3")
    time.sleep(3)
    adb("shell", "am", "start", "-W", "-n", f"{PKG}/.MainActivity")
    wait("Driving is paused", "La conducción está en pausa")
    shot("paused")
    tap("Back to the map", "Volver al mapa", whole=True)
    wait("Look", "Mirar", whole=True)
    alive("leaving the bus")
    new_map()


def new_map():
    """A small map of a real place. The services of others may be down: then that is said, and no error."""
    adb("shell", "appops", "set", PKG, "MANAGE_EXTERNAL_STORAGE", "allow", check=False)
    adb("shell", "am", "force-stop", PKG)
    adb("shell", "am", "start", "-W", "-n", f"{PKG}/.MainActivity")
    time.sleep(5)
    tap("New map", "Crear mapa", whole=True)
    tap("A place", "Una zona", whole=True)
    shot("new-map")
    tap("Town, neighbourhood or street", "Pueblo, barrio o calle")
    adb("shell", "input", "text", "Miramar%sBuenos%sAires")
    tap("Search", "Buscar", whole=True)
    time.sleep(12)
    shot("new-places")
    hit = find("Miramar,")
    if not hit:
        print("new map: the search of places did not answer:", [t for t, _, _ in nodes() if t])
        return
    if not find("Make the map", "Crear el mapa", whole=True):
        adb("shell", "input", "tap", str(hit[0]), str(hit[1]))
        time.sleep(1)
    w, h = [int(i) for i in re.findall(r"(\d+)x(\d+)", adb("shell", "wm", "size"))[-1]]
    for _ in range(6):
        if find("Make the map", "Crear el mapa", whole=True):
            break
        adb("shell", "input", "swipe", str(w // 2), str(h * 3 // 4), str(w // 2), str(h // 4), "300")
        time.sleep(1)
    shot("new-options")
    tap("Make the map", "Crear el mapa", whole=True)
    time.sleep(2)
    shot("new-name")
    tap("Make the map", "Crear el mapa", whole=True)
    top, began = 0, time.time()
    while time.time() < began + 420:
        time.sleep(5)
        alive("making a map")
        top = max(top, memory())
        if find("The map is ready", "El mapa está listo", "The map was not finished", "El mapa no se terminó"):
            break
    shot("new-made")
    print(f"new map: {time.time() - began:.0f} s, memory {top:.0f} MB:", [t for t, _, _ in nodes() if t][:6])
    if find("The map is ready", "El mapa está listo"):
        tap("Open", "Abrir", whole=True)
        wait("Look", "Mirar", whole=True)
        time.sleep(15)
        shot("new-open")
        alive("opening the new map")


try:
    run()
    print("the app passed")
finally:
    (out / "logcat.txt").write_text(adb("logcat", "-d", check=False), encoding="utf-8")
    bad = [l for l in (out / "logcat.txt").read_text(encoding="utf-8").split("\n") if re.search(r"FATAL|AndroidRuntime.*E|F DEBUG| E Feditor", l)]
    print("\n".join(bad[:60]))
