"""Dentro de Blender: los vehiculos de servicio.   blender -b --factory-startup -P servicio.py -- <own_cars> [archivo ...]"""
import json, os, sys, time
ACA = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, ACA); sys.dont_write_bytecode = True
import bpy
import blender_coches as B, livianos as L
try: import camion as C
except ImportError: C = None

ARG = sys.argv[sys.argv.index("--") + 1:]; bpy.ops.wm.read_factory_settings(use_empty=True); _matl = B.matl
B.matl = lambda x: "\n[matl]\nserv_piezas.dds\n0\n\n[matl_lightmap]\nserv_piezas_n.dds\nAI_Light\n" if x == "serv_piezas.dds" else "\n[matl]\nserv_camion.dds\n0\n\n[matl_envmap]\ncoche_cielo.dds\n0.6\n" if x == "serv_camion.dds" else _matl(x)
for t in L.lista():
    if len(ARG) > 1 and t.archivo not in ARG[1:]: continue
    t0 = time.time(); s, _, a, I, cu = L.uno(t); c = s.split("\n"); q = c[0].split(); q[-4:] = [str(cu[n]) for n in range(4)]; c[0] = " ".join(q); open(os.path.join(ARG[0], f"_{a}.txt"), "w", encoding="utf-8").write("servicio\n" + "\n".join(c)); print("COCHE", a, *q[-4:], round(time.time() - t0, 1), I["info"], *I["aviso"], flush=True)
if C: C.todo(ARG)
import grua; grua.todo(ARG)
