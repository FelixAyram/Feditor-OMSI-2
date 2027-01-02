"""Pasa el camion detallado a los archivos de OMSI (assets/camion): por color, cabina y acoplado en una malla; los vidrios aparte"""
import numpy as np,struct,sys,os
from PIL import Image
S='trabajo/camion/v2/';A=sys.argv[1]+'/';Z=np.load(S+'mallas.npz')
def parte(k): v,t=Z['v_'+k].copy(),Z['t_'+k];return v,t
def o3d(r,ps): # ps: [(v,t,textura,brillo)]
    VV=[];TT=[];n=0
    for i,(v,t,_,_) in enumerate(ps):
        VV.append(np.column_stack([v[:,0],v[:,2],v[:,1],v[:,3],v[:,5],v[:,4],v[:,6:8]]));TT.append(np.column_stack([t[:,0],t[:,2],t[:,1]])+n);n+=len(v)
    V=np.concatenate(VV).astype('<f4');assert len(V)<65535;T=np.concatenate([np.c_[t,np.full(len(t),i)] for i,t in enumerate(TT)]).astype('<u2')
    with open(r,'wb') as f:
        f.write(struct.pack('<HBBI',0x1984,4,0,0xFFFFFFFF)+b'\x17'+struct.pack('<I',len(V))+V.tobytes()+b'\x49'+struct.pack('<I',len(T))+T.tobytes()+b'\x26'+struct.pack('<H',len(ps)))
        for _,_,x,b in ps: f.write(struct.pack('<11f',1,1,1,1,b,b,b,0,0,0,40.)+bytes([len(x)])+x.encode())
        f.write(b'\x79'+struct.pack('<16f',1,0,0,0,0,0,1,0,0,1,0,0,0,0,0,1))
    return len(T)
os.makedirs(A+'model',exist_ok=True);os.makedirs(A+'texture',exist_ok=True)
VI='Feditor_camion_vidrio.tga';Image.new('RGBA',(8,8),(20,27,32,150)).save(A+'texture/'+VI)
v,t=parte('vid');o3d(A+'model/Feditor_camion_vidrio.o3d',[(v,np.concatenate([t,t[:,::-1]]) if False else t,VI,.6)])
def sco(n,es,niveles):
    s='Camion estacionado del editor (Feditor), tools/camion; el acoplado parte de 3D (@scratchi), CC BY 4.0, modificado\n\n[friendlyname]\nFeditor '+es+'\n\n[groups]\n2\nFeditor\nService\n'
    for l,m,vid in niveles:
        s+=f'\n[LOD]\n{l}\n\n[mesh]\n{m}.o3d\n'
        if vid: s+=f'\n[mesh]\nFeditor_camion_vidrio.o3d\n\n[matl]\n{VI}\n0\n\n[matl_alpha]\n2\n'
    open(A+n+'.sco','w',encoding='cp1252',newline='\r\n').write(s+'\n[fixed]\n\n[nocollision]\n')
L=(('_medio',1.45,1),('_bajo',.35,1),('_lejos',.006,0)) # (hasta unos 15 m, 60 m y mas alla: la completa bajaba un 31 % los FPS de cerca, y la media un 9 % a 30 m)
for c,en in(('azul','Lorry, blue'),('rojo','Lorry, red'),('blanco','Lorry, white')):
    b='Feditor_camion_'+c;a='Feditor_acoplado_'+c
    for x in(b,a): Image.open(S+x+'.png').save(A+f'texture/{x}.jpg',quality=88)
    print(c,[o3d(A+f'model/{b}{n}.o3d',[(*parte('cab'+n),b+'.jpg',.3),(*parte('acop'+n),a+'.jpg',.1)]) for n,_,_ in L]);sco(b,en,[(l,b+n,g) for n,l,g in L])
b='Feditor_camion_acoplado';print('solo',[o3d(A+f'model/{b}{n}.o3d',[(*parte('acop'+n),'Feditor_acoplado_azul.jpg',.1)]) for n,_,_ in L]);sco(b,'Trailer',[(l,b+n,0) for n,l,_ in L])
