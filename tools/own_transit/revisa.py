"""Control de own_transit: archivos que faltan, texturas, variables sin declarar, mallas vacias, topes. python revisa.py"""
import os, re, glob
import ver
S = ver.SAL; mal = []; tam = 0; hay = lambda p: os.path.isfile(os.path.join(S, p.replace("\\", "/")))
MOTOR = re.compile(r"(Wheel_Rotation|Axle_Steering)_\d_[LR]$|AI_\w+$|Velocity$")
for f in sorted(glob.glob(S + "/*.ovh") + glob.glob(S + "/*.bus")):
    a = os.path.basename(f)[:-4]; s = open(f, encoding="cp1252").read().replace("\r", ""); c = open(f"{S}/model/{a}.cfg", encoding="cp1252").read(); v = set(open(S + "/" + re.search(r"script\\tr_\w+_var.txt", s)[0].replace("\\", "/")).read().split()) | ({"tr_cartel"} if "_str.txt" in s else set())
    mal += [(a, "falta", m) for m in re.findall(r"^((?:model|sound|script)\\\S+)$", s, re.M) if not hay(m)]; ms = re.findall(r"\[mesh\]\n(\S+)", c); mal += [(a, "falta", m) for m in ms if not hay("model/" + m)]; mal += [(a, "textura", t) for t in set(re.findall(r"^(tr_\w+\.dds)$", c, re.M)) if not hay("texture/" + t)]
    us = set(re.findall(r"anim_(?:rot|trans)\n(\w+)", c)) | set(re.findall(r"\n(tr_(?!pintura|\w*\.dds)\w+)\n", c)); mal += [(a, "variable", x) for x in us if x not in v and not MOTOR.match(x)]; print(a, len(ms), "mallas,", len(us), "variables")
for z in glob.glob(S + "/trains/*.zug"): L = open(z).read().split("\n"); mal += [(z, "falta", x) for x in L[::2] if x and not hay(x.split("\\")[-1])]
tam = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(S) for f in fs); print(f"{tam / 1e6:.1f} MB; fallas:", mal or 0)
