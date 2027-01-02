import struct,json
import numpy as np
b=open('trabajo/camion/original.glb','rb').read();n=struct.unpack('<I',b[12:16])[0];j=json.loads(b[20:20+n]);B=b[28+n:]
def acc(i):
    a=j['accessors'][i];v=j['bufferViews'][a['bufferView']];c={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']];d={5123:'<u2',5125:'<u4',5126:'<f4',5121:'u1'}[a['componentType']]
    o=v.get('byteOffset',0)+a.get('byteOffset',0);s=v.get('byteStride',0);w=np.dtype(d).itemsize*c
    if s and s!=w: return np.stack([np.frombuffer(B,d,c,o+k*s) for k in range(a['count'])])
    return np.frombuffer(B,d,a['count']*c,o).reshape(-1,c)
par={c:i for i,x in enumerate(j['nodes']) for c in x.get('children',[])}
def mat(x):
    if 'matrix' in x: return np.array(x['matrix']).reshape(4,4).T
    M=np.eye(4);q=x.get('rotation',[0,0,0,1]);X,Y,Z,W=q;R=np.array([[1-2*(Y*Y+Z*Z),2*(X*Y-Z*W),2*(X*Z+Y*W)],[2*(X*Y+Z*W),1-2*(X*X+Z*Z),2*(Y*Z-X*W)],[2*(X*Z-Y*W),2*(Y*Z+X*W),1-2*(X*X+Y*Y)]])
    M[:3,:3]=R*np.array(x.get('scale',[1,1,1]));M[:3,3]=x.get('translation',[0,0,0]);return M
P=[]
for i,x in enumerate(j['nodes']):
    if 'mesh' in x and x.get('name','').startswith('Trailer_TH'):
        M=mat(x);k=i
        while k in par: k=par[k];M=mat(j['nodes'][k])@M
        for p in j['meshes'][x['mesh']]['primitives']:
            V=acc(p['attributes']['POSITION']);V=(M@np.c_[V,np.ones(len(V))].T).T[:,:3];T=acc(p['indices']).reshape(-1,3).astype(int);P.append((x['name'],V,T));print(x['name'],len(T),V.min(0).round(2),V.max(0).round(2))
np.savez('trabajo/camion/acoplado.npz',**{f'{k}{i}':v for i,(a,V,T) in enumerate(P) for k,v in(('V',V),('T',T))})
from PIL import Image,ImageDraw
im=Image.new('RGB',(1400,1000),'white');d=ImageDraw.Draw(im);A=np.concatenate([V for _,V,_ in P]);lo=A.min(0);hi=A.max(0);ax=np.argsort(hi-lo)
L,H,W=ax[2],1,[a for a in range(3) if a not in(ax[2],1)][0];s=1300/(hi-lo)[L]
for _,V,T in P:
    for t in V[T]:
        d.polygon([(50+(q[L]-lo[L])*s,420-(q[H]-lo[H])*s) for q in t],outline='black');d.polygon([(50+(q[L]-lo[L])*s,700-(q[W]-lo[W])*s) for q in t],outline='navy');d.polygon([(60+(q[W]-lo[W])*s,990-(q[H]-lo[H])*s*.75) for q in t],outline='darkred')
im.save('trabajo/camion/acoplado.png')
