"""Dibuja un modelo de modelos.py en una pose: ver.py <moto|scooter|scooter_reparto|bici|bici_reparto> <textura> "incl=20,man=8,ped=40,parado=True" """
import pickle, sys, math, os, tempfile
import numpy as np
from PIL import Image
from malla import *
from modelos import BB, CAD
d=pickle.load(open(os.path.join(tempfile.gettempdir(),"dosruedas.pkl"),"rb")); D,M,K,F=d["D"],d["M"],d["K"],d["F"]
def T(p): m=np.eye(4); m[:3,3]=p; return m
def R(ax,g): m=np.eye(4); m[:3,:3]=rot(*[(g if ax==i else 0) for i in range(3)]); return m
def anim(pre,var,k,vals,trans=False):
    """igual que openOMSI anim.rs: las rotaciones con el signo cambiado"""
    m=np.eye(4)
    for a,b in pre: m=m@(T(b) if a=="t" else R("xyz".index(a),-b))
    v=vals*k; l=R(0,-v)
    return m@l@np.linalg.inv(m)
interp=lambda c,x: float(np.interp(x,[q[0] for q in c],[q[1] for q in c]))
def pose(n,incl=0,man=0,rueda=0,ped=0,parado=False):
    d=D[n]; out=[]; L=anim([("t",(0,0,0)),("z",90)],"",1,incl); S=anim([("t",d["eje"]),("x",d["cabeceo"]),("y",90)],"",1,man)
    for k,m in d["piezas"].items():
        if (k=="pierna_parado" and not parado) or (parado and k in("pierna_marcha","muslo_i","canilla_i","pie_i")): continue
        A=np.eye(4)
        if k=="frente": A=S
        if k=="rueda_d": A=S@anim([("t",d["ruedas"][0])],"",1,rueda)
        if k=="rueda_t": A=anim([("t",d["ruedas"][1])],"",1,rueda)
        if k=="plato": A=anim([("t",BB)],"",1,ped)
        for s,x in(("d",0),("i",180)):
            q=(ped+x)%360; mu=anim([("t",(0,CAD[1],CAD[2]))],"",1,interp(M,q))
            if k=="muslo_"+s: A=mu
            if k in ("canilla_"+s,"pie_"+s): A=mu@anim([("t",d["rodilla"])],"",1,interp(K,q))
            if k=="pie_"+s: A=A@anim([("t",d["tobillo"])],"",1,interp(F,q))
        out.append((m,L@A))
    return out
if __name__=="__main__":
    n=sys.argv[1]; tex=sys.argv[2]; kw=eval("dict("+(sys.argv[3] if len(sys.argv)>3 else "")+")")
    v=eval(sys.argv[4]) if len(sys.argv)>4 else ((130,14),(-50,12),(90,4),(180,4))
    dibuja(pose(n,**kw),Image.open(os.path.join(os.path.dirname(os.path.abspath(__file__)),"../../assets/two_wheels/texture",tex.split("_")[0],tex+".png")),sys.argv[5] if len(sys.argv)>5 else f"v_{n}.png",v,560,(0,0,0.9),2.05)
