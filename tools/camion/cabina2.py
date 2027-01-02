"""El camion Feditor, version detallada. Blender 3.0: modela, hornea color y sombra (AO), exporta las mallas. y adelante, z arriba, metros"""
import bpy,bmesh,math,sys,os,time
import numpy as np
from mathutils import Vector,Matrix
S='trabajo/camion/v2/';D='trabajo/camion/';t0=time.time();SM=int(os.environ.get('MUESTRAS','24'));TAM=int(os.environ.get('TAM','2048'))
bpy.ops.wm.read_factory_settings(use_empty=True);sc=bpy.context.scene;sc.render.engine='CYCLES';sc.cycles.samples=SM;sc.render.threads_mode='FIXED';sc.render.threads=6
V=lambda *a:np.array(a,float)
# ---------- materiales
MAT={}
def mat(n,c=None,img=None):
    if n in MAT: return MAT[n]
    m=bpy.data.materials.new(n);m.use_nodes=True;nt=m.node_tree;b=nt.nodes['Principled BSDF'];b.inputs['Specular'].default_value=0;b.inputs['Roughness'].default_value=1
    if img:
        t=nt.nodes.new('ShaderNodeTexImage');t.image=bpy.data.images.load(S+img);u=nt.nodes.new('ShaderNodeUVMap');u.uv_map='proj';nt.links.new(u.outputs[0],t.inputs[0]);nt.links.new(t.outputs[0],b.inputs[0]);t.name='foto'
    else: b.inputs[0].default_value=(*[(x/255)**2.2 for x in c],1)
    MAT[n]=m;return m
for n,c in dict(negro=(24,25,27),plast=(40,42,45),goma=(27,27,28),llanta=(184,187,190),agujero=(14,14,15),chasis=(46,48,51),metal=(158,161,164),cromo=(206,210,214),optica=(214,220,226),luz=(246,247,244),naranja=(232,120,16),rojo=(176,18,16),espejo=(120,134,148),interior=(44,45,49),asiento=(62,66,74),piso=(96,98,101),puerta=(214,217,218),techo=(206,208,208),amarillo=(228,190,40)).items(): mat(n,c)
mat('cab',img='cab_azul.png');mat('lona',img='lona_azul.png');mat('vidrio',(40,52,60))
GR={'cab':[],'acop':[],'vid':[]}
def ob(n,verts,faces,m,g='cab',suave=30,bisel=0,seg=2):
    me=bpy.data.meshes.new(n);me.from_pydata([tuple(map(float,v)) for v in verts],[],[tuple(f) for f in faces]);me.validate();bm=bmesh.new();bm.from_mesh(me);bmesh.ops.remove_doubles(bm,verts=bm.verts,dist=1e-5);bmesh.ops.recalc_face_normals(bm,faces=bm.faces);bm.to_mesh(me);bm.free()
    o=bpy.data.objects.new(n,me);sc.collection.objects.link(o);me.materials.append(MAT[m])
    if bisel: b=o.modifiers.new('b','BEVEL');b.width=bisel;b.segments=seg;b.limit_method='ANGLE';b.angle_limit=.6;aplica(o)
    suaviza(o,suave)
    if g: GR[g].append(o)
    return o
def suaviza(o,a):
    for p in o.data.polygons: p.use_smooth=True
    o.data.use_auto_smooth=True;o.data.auto_smooth_angle=math.radians(a)
def aplica(o):
    dg=bpy.context.evaluated_depsgraph_get();me=bpy.data.meshes.new_from_object(o.evaluated_get(dg));o.modifiers.clear();o.data=me
def caja(c,h,m,g='cab',bisel=.01,rx=0,rz=0,seg=2):
    v=[V(x*h[0],y*h[1],z*h[2]) for x in(-1,1) for y in(-1,1) for z in(-1,1)];R=np.array(Matrix.Rotation(rz,3,'Z')@Matrix.Rotation(rx,3,'X'));v=[R@p+V(*c) for p in v]
    return ob('caja',v,[(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)],m,g,35,bisel,seg)
def prisma(poli,eje,a,b,m,g=None,bisel=0,seg=2):
    n=len(poli)
    def p3(u,v,w): return {'x':(w,u,v),'y':(u,w,v),'z':(u,v,w)}[eje]
    return ob('prisma',[p3(*p,a) for p in poli]+[p3(*p,b) for p in poli],[tuple(range(n)),tuple(range(2*n-1,n-1,-1))]+[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)],m,g,35,bisel,seg)
def redondo(p,r,k=4):
    o=[];n=len(p)
    for i in range(n):
        a,b,c=V(*p[i-1]),V(*p[i]),V(*p[(i+1)%n]);u=(a-b)/np.linalg.norm(a-b);w=(c-b)/np.linalg.norm(c-b);s=b+u*r;e=b+w*r
        o+=[tuple((1-t)**2*s+2*t*(1-t)*b+t*t*e) for t in np.linspace(0,1,k+1)]
    return o
def torno(c,perf,m,g='cab',n=24,eje='x',suave=35,cerrado=False):
    v=[];f=[];k=len(perf)
    for i in range(n):
        a=2*math.pi*i/n;q=(math.cos(a),math.sin(a))
        for d,r in perf: v.append(V(c[0]+d,c[1]+r*q[0],c[2]+r*q[1]) if eje=='x' else V(c[0]+r*q[0],c[1]+d,c[2]+r*q[1]) if eje=='y' else V(c[0]+r*q[0],c[1]+r*q[1],c[2]+d))
    for i in range(n):
        for j in range(k-1+(1 if cerrado else 0)): a=i*k+j;b=i*k+(j+1)%k;e=((i+1)%n)*k;f.append((a,b,e+(j+1)%k,e+j))
    return ob('torno',v,f,m,g,suave)
def cano(pts,r,m,g='cab',k=8):
    cu=bpy.data.curves.new('c','CURVE');cu.dimensions='3D';sp=cu.splines.new('POLY');sp.points.add(len(pts)-1)
    for p,q in zip(sp.points,pts): p.co=(*q,1)
    cu.bevel_depth=r;cu.bevel_resolution=max(0,k//4-1);cu.use_fill_caps=True;o=bpy.data.objects.new('c',cu);sc.collection.objects.link(o);dg=bpy.context.evaluated_depsgraph_get();me=bpy.data.meshes.new_from_object(o.evaluated_get(dg));bpy.data.objects.remove(o)
    o=bpy.data.objects.new('cano',me);sc.collection.objects.link(o);me.materials.clear();me.materials.append(MAT[m]);suaviza(o,50);GR[g].append(o);return o
def letras(t,alto,m,M,g='cab',ex=.008):
    f=bpy.data.fonts.get('SegoeUI-Bold') or bpy.data.fonts.load('C:/Windows/Fonts/segoeuib.ttf');cu=bpy.data.curves.new('t','FONT');cu.font=f;cu.body=t;cu.size=alto*1.35;cu.extrude=ex;cu.resolution_u=2;cu.align_x='CENTER';cu.align_y='CENTER'
    o=bpy.data.objects.new('t',cu);sc.collection.objects.link(o);dg=bpy.context.evaluated_depsgraph_get();me=bpy.data.meshes.new_from_object(o.evaluated_get(dg));bpy.data.objects.remove(o);me.transform(M);o=bpy.data.objects.new('letras',me);sc.collection.objects.link(o);me.materials.clear();me.materials.append(MAT[m]);suaviza(o,30);GR[g].append(o);return o
def corta(o,cs,op='DIFFERENCE'):
    for c in cs:
        b=o.modifiers.new('x','BOOLEAN');b.operation=op;b.object=c;b.solver='EXACT'
    aplica(o)
    for c in cs: bpy.data.objects.remove(c)
# ---------- la chapa de la cabina
def pchip(x,y):
    x,y=V(*x),V(*y);h=np.diff(x);d=np.diff(y)/h;m=np.zeros(len(x));m[0],m[-1]=d[0],d[-1]
    for i in range(1,len(x)-1): m[i]=0 if d[i-1]*d[i]<=0 else 2*d[i-1]*d[i]/(d[i-1]+d[i])
    def f(t):
        i=int(np.clip(np.searchsorted(x,t)-1,0,len(h)-1));s=(t-x[i])/h[i];return (1+2*s)*(1-s)**2*y[i]+s*(1-s)**2*h[i]*m[i]+s*s*(3-2*s)*y[i+1]+s*s*(s-1)*h[i]*m[i+1]
    return f
YB=5.72
yf=pchip([.30,.42,.70,1.05,1.50,1.95,2.45,2.95,3.25,3.50,3.68,3.78],[7.97,8.06,8.09,8.07,8.05,8.01,7.86,7.68,7.53,7.30,6.98,6.60])
hw=pchip([.30,1.0,1.9,2.9,3.3,3.55,3.70,3.78],[1.235,1.245,1.245,1.215,1.17,1.09,.98,.84]);rr=pchip([.30,1.05,1.95,2.9,3.4,3.78],[.24,.28,.36,.44,.52,.56]);bow=.10
def anillo(z,off=0,ns=9,nc=8,nf=12):
    w,y,r=hw(z)-off,yf(z)-off,rr(z);yc=y-bow-r;L=[(-w,t) for t in np.linspace(YB+off,yc,ns)]
    L+=[(-w+r-r*math.cos(a),yc+r*math.sin(a)) for a in np.linspace(0,math.pi/2,nc+1)[1:]]
    L+=[(x,y-bow*(x/(w-r))**2) for x in np.linspace(-w+r,0,nf//2+1)[1:]]
    return L+[(-x,t) for x,t in L[-2::-1]]
def sup_y(x,z,off=0):
    w,y,r=hw(z)-off,yf(z)-off,rr(z);a=abs(x)
    return y-bow*(a/(w-r))**2 if a<=w-r else y-bow-r+math.sqrt(max(0,r*r-(a-w+r)**2))
def sup_x(y,z,off=0):
    w,f,r=hw(z)-off,yf(z)-off,rr(z);yc=f-bow-r
    return w if y<=yc else w-r+math.sqrt(max(0,r*r-(y-yc)**2))
def solido(zs,off,m,g=None):
    R=[anillo(z,off) for z in zs];n=len(R[0]);v=[(x,y,z) for r,z in zip(R,zs) for x,y in r];f=[(i*n+j,i*n+j+1,(i+1)*n+j+1,(i+1)*n+j) for i in range(len(zs)-1) for j in range(n-1)]
    f+=[(i*n,(i+1)*n,(i+1)*n+n-1,i*n+n-1) for i in range(len(zs)-1)]
    k=(len(zs)-1)*n;h=n//2
    for b in(0,k): f+=[(b+j,b+j+1,b+n-2-j,b+n-1-j) for j in range(h-1)]+[(b+h-1,b+h,b+h+1)]
    return ob('cab',v,f,m,g,40)
zs=[.30,.34,.42,.55,.70,.88,1.05,1.3,1.5,1.72,1.95,2.15,2.35,2.55,2.75,2.95,3.10,3.25,3.38,3.50,3.60,3.68,3.74,3.78]
cab=solido(zs,0,'cab');hueco=solido([1.18,1.5,1.95,2.45,2.95,3.3,3.5],.045,'interior')
PB=redondo([(-1.105,2.03),(1.105,2.03),(1.015,2.90),(-1.015,2.90)],.07);VL=redondo([(6.50,1.99),(7.52,1.91),(7.44,2.42),(7.27,2.80),(6.50,2.81)],.06);VT=redondo([(5.96,2.22),(6.18,2.22),(6.18,2.60),(5.96,2.60)],.05)
PA=redondo([(-.92,1.10),(.92,1.10),(.87,1.76),(-.87,1.76)],.06)
FA=lambda s:redondo([(s*.70,.76),(s*1.30,.80),(s*1.30,1.02),(s*.76,1.00)],.03)
def bajo(poli,prof,m='negro'): # hueco de poca hondura en el frente, que sigue la chapa
    n=len(poli);a=[(x,sup_y(x,z)-prof,z) for x,z in poli];b=[(x,8.4,z) for x,z in poli];return ob('bajo',a+b,[tuple(range(n)),tuple(range(2*n-1,n-1,-1))]+[(i,(i+1)%n,(i+1)%n+n,i+n) for i in range(n)],m,None)
cs=[hueco,prisma(PB,'y',7.2,8.4,'negro'),bajo(PA,.10),prisma(redondo([(-.62,.40),(.62,.40),(.58,.62),(-.58,.62)],.04),'y',7.9,8.4,'negro')]
for s in(-1,1):
    cs+=[prisma(VL,'x',*sorted((s*.9,s*1.5)),'negro'),prisma(VT,'x',*sorted((s*.9,s*1.5)),'negro'),bajo(FA(s),.09),torno((s*1.1,6.75,.51),[(-.42,0),(-.42,.63),(.42,.63),(.42,0)],'negro',None,36)]
    cs+=[caja((s*1.24,7.70,z),(.11,.14,.085),'negro',None,.01) for z in(.47,.76)]
corta(cab,cs);suaviza(cab,32)
cab.data.materials.clear();[cab.data.materials.append(MAT[m]) for m in('cab','interior','negro')]
for p in cab.data.polygons:
    c=p.center;h=min(hw(c.z)-abs(c.x),yf(c.z)-bow-c.y) if c.y<yf(c.z)-bow-rr(c.z) or abs(c.x)<hw(c.z)-rr(c.z) else rr(c.z)-math.hypot(abs(c.x)-hw(c.z)+rr(c.z),c.y-yf(c.z)+bow+rr(c.z))
    if abs(c.x)<hw(c.z)-rr(c.z): h=sup_y(c.x,c.z)-c.y if c.y>6.9 else min(hw(c.z)-abs(c.x),c.y-YB)
    if c.y<YB+.002 or c.z>3.70: h=0
    d=(c-Vector((0,6.7,2.2))).normalized().dot(p.normal)
    p.material_index=0 if h<.006 or (d>.25 and h<.05) or (c.z>3.5 and d>0) else 2 if h<.032 or c.z<1.15 or (c.y>7.6 and c.z<1.9) else 1
GR['cab'].append(cab)
# vidrios, por dentro de la chapa
def paño(q,n,k,fn):
    q=[V(*p) for p in q];v=[fn(*((1-b)*((1-a)*q[0]+a*q[1])+b*((1-a)*q[3]+a*q[2]))) for b in np.linspace(0,1,k+1) for a in np.linspace(0,1,n+1)];return v,[(j*(n+1)+i,j*(n+1)+i+1,(j+1)*(n+1)+i+1,(j+1)*(n+1)+i) for j in range(k) for i in range(n)]
ob('pb',*paño([(-1.13,2.0),(1.13,2.0),(1.04,2.93),(-1.04,2.93)],18,5,lambda x,z:(x,sup_y(x,z,.018),z)),'vidrio','vid')
for s in(-1,1):
    ob('vl',*paño([(6.47,1.90),(7.57,1.88),(7.30,2.84),(6.47,2.84)],6,4,lambda y,z:(s*sup_x(y,z,.018),y,z)),'vidrio','vid');ob('vt',*paño([(5.93,2.19),(6.21,2.19),(6.21,2.63),(5.93,2.63)],1,1,lambda y,z:(s*sup_x(y,z,.018),y,z)),'vidrio','vid')
# parrilla: lamas que siguen la curva del frente, marco y nombre
def faja(x0,x1,z,h,sal,fondo,m,n=14,inc=0):
    v=[];f=[]
    for i,x in enumerate(np.linspace(x0,x1,n+1)): y=sup_y(x,z);v+=[(x,y-fondo,z-h+inc),(x,y+sal,z-h),(x,y+sal,z+h),(x,y-fondo,z+h+inc)]
    for i in range(n): f+=[(4*i+j,4*i+(j+1)%4,4*i+4+(j+1)%4,4*i+4+j) for j in range(4)]
    return ob('faja',v,f+[(0,1,2,3),(4*n,4*n+3,4*n+2,4*n+1)],m,'cab',35,.004,1)
for i,z in enumerate((1.17,1.27,1.37,1.47)): faja(-.895+i*.006,.895-i*.006,z,.026,-.012,.085,'plast',inc=.03);faja(-.89+i*.006,.89-i*.006,z+.020,.0045,-.006,.03,'cromo',10)
faja(-.875,.875,1.635,.085,-.018,.08,'negro');faja(-.875,.875,1.535,.007,-.006,.03,'cromo')
letras('Feditor',.125,'cromo',Matrix.Translation((0,sup_y(0,1.635)-.004,1.635))@Matrix(((-1,0,0,0),(0,0,1,0),(0,1,0,0),(0,0,0,1))))
# faros: dos lentes, tira de dia, intermitente
for s in(-1,1):
    for x,r in((.84,.075),(1.00,.066)):
        y=sup_y(x,.9)-.075;torno((s*x,y,.90),[(.0,0),(.012,r*.5),(.03,r*.82),(.05,r),(.056,r*1.12),(.02,r*1.2)],'cromo','cab',18,'y');torno((s*x,y+.02,.90),[(.022,0),(.016,r*.45),(.0,r*.72)],'luz','cab',14,'y')
    n=8;X=np.linspace(.79,1.17,n+1);v=[]
    for x in X: y=sup_y(x,.995);v+=[(s*x,y-.03,.974),(s*x,y-.004,.974),(s*x,y-.004,.992),(s*x,y-.03,.992)]
    ob('dia',v,[(4*i+j,4*i+(j+1)%4,4*i+4+(j+1)%4,4*i+4+j) for i in range(n) for j in range(4)]+[(0,1,2,3),(4*n,4*n+3,4*n+2,4*n+1)],'luz')
    v=[]
    for x in np.linspace(1.09,1.205,5): y=sup_y(x,.88);v+=[(s*x,y-.06,.83),(s*x,y-.008,.83),(s*x,y-.008,.945),(s*x,y-.06,.945)]
    ob('inter',v,[(4*i+j,4*i+(j+1)%4,4*i+4+(j+1)%4,4*i+4+j) for i in range(4) for j in range(4)]+[(0,1,2,3),(16,19,18,17)],'naranja')
    y=sup_y(.86,.56);torno((s*.86,y+.012,.56),[(.0,0),(.028,.045),(.036,.062),(.03,.074),(-.02,.078)],'cromo','cab',16,'y');torno((s*.86,y+.027,.56),[(.018,0),(.012,.045)],'luz','cab',12,'y')
    for z in(.415,.70): caja((s*1.20,7.70,z),(.05,.125,.010),'metal',bisel=.003,seg=1)
    # manija, agarradera, vierteaguas
    caja((s*1.258,6.555,1.655),(.012,.085,.014),'plast',bisel=.006);cano([(s*1.25,6.25,1.25),(s*1.29,6.25,1.29),(s*1.29,6.25,2.05),(s*1.25,6.25,2.09)],.013,'cromo')
    # espejos
    Ym=sup_y(1.12,2.3)+.02;x=1.50
    caja((s*x,Ym,2.38),(.115,.062,.235),'plast',bisel=.05,seg=3,rz=-s*.12);caja((s*x,Ym-.004,1.985),(.112,.062,.115),'plast',bisel=.045,seg=3,rz=-s*.12)
    for zz,hh in((2.38,.19),(1.985,.078)): caja((s*x+s*-.006,Ym-.062,zz),(.088,.004,hh),'espejo',bisel=.003,seg=1,rz=-s*.12)
    cano([(s*1.17,Ym-.22,2.70),(s*1.33,Ym-.06,2.68),(s*x,Ym,2.60)],.017,'plast');cano([(s*1.20,Ym-.20,1.80),(s*1.34,Ym-.05,1.82),(s*x,Ym,1.90)],.017,'plast')
    # limpiaparabrisas
    a=V(s*.40+.22,0,2.03);b=V(s*.40-.26,0,2.15);P=lambda p,o=.012:(p[0],sup_y(p[0],p[2])+o,p[2]);cano([P(a),P((a+b)/2+V(0,0,.01),.03),P(b)],.007,'negro',k=4);cano([P(b+V(-.22,0,-.05),.008),P(b,.012),P(b+V(.30,0,.07),.008)],.009,'negro',k=4)
    # deflectores laterales y guardabarros de atras
    v=[(s*1.225,5.74,1.15),(s*1.20,5.28,1.15),(s*1.17,5.28,2.95),(s*1.205,5.74,2.95),(s*1.10,5.74,3.50),(s*1.09,5.30,3.50)];w=[V(*p)-V(s*.025,0,0) for p in v];F=[(0,1,2,3),(3,2,5,4)]
    ob('defl',v+w,F+[tuple(i+6 for i in f[::-1]) for f in F]+[(0,6,7,1),(1,7,8,2),(2,8,11,5),(5,11,10,4)],'cab')
# visera
v=[];n=14
for x in np.linspace(-1.06,1.06,n+1): a=sup_y(x,2.97);b=sup_y(x,2.84);v+=[(x,a-.01,3.00),(x,b+.16,2.83),(x,b+.155,2.815),(x,a-.01,2.975)]
ob('visera',v,[(4*i+j,4*i+(j+1)%4,4*i+4+(j+1)%4,4*i+4+j) for i in range(n) for j in range(4)]+[(0,1,2,3),(4*n,4*n+3,4*n+2,4*n+1)],'negro')
for x in(-.62,-.31,0,.31,.62): z=3.33;caja((x,sup_y(x,z)+.016,z),(.055,.026,.017),'naranja',bisel=.008)
for s in(-1,1): torno((s*.46,6.18,3.865),[(.0,.0),(.0,.03),(-.10,.032),(.42,.035),(.50,.055),(.56,.085),(.54,.07),(.44,.0)][1:],'cromo','cab',14,'y')
# spoiler de techo
v=[];n=8
for x in np.linspace(-1.0,1.0,n+1): k=1-.10*abs(x)**4;v+=[(x,6.55-.12*x*x,3.74),(x,6.30-.1*x*x,3.74+.20*k),(x,5.95,3.74+.34*k),(x,5.74,3.74+.38*k),(x,5.74,3.72)]
ob('spoiler',v,[(5*i+j,5*i+(j+1)%5,5*i+5+(j+1)%5,5*i+5+j) for i in range(n) for j in range(5)]+[(0,1,2,3,4),tuple(5*n+j for j in(4,3,2,1,0))],'cab',suave=40)
letras('Feditor',.105,'negro',Matrix.Translation((0,sup_y(0,.50)+.004,.512))@Matrix(((-1,0,0,0),(0,0,1,0),(0,1,0,0),(0,0,0,1)))).data.materials[0]=MAT['cromo']
# interior
caja((0,7.38,1.80),(1.10,.26,.13),'interior',bisel=.06,seg=3);caja((-.52,7.14,1.93),(.20,.10,.05),'interior',bisel=.03);caja((0,5.84,2.3),(1.1,.04,.9),'interior',bisel=0)
for s in(-1,1):
    caja((s*.56,6.68,1.56),(.25,.25,.09),'asiento',bisel=.05,seg=3);caja((s*.56,6.45,1.98),(.24,.075,.40),'asiento',bisel=.06,seg=3,rx=.14);caja((s*.56,6.40,2.48),(.14,.05,.10),'asiento',bisel=.04)
o=torno((0,0,0),[(.018*math.cos(a),.22+.018*math.sin(a)) for a in np.linspace(0,2*math.pi,7)[:-1]],'negro','cab',20,'z',60,True);o.data.transform(Matrix.Translation((-.56,7.03,2.0))@Matrix.Rotation(-.6,4,'X'));caja((-.56,7.06,1.98),(.20,.02,.02),'negro',bisel=0,rx=-.6)
# ---------- chasis
for s in(-1,1):
    caja((s*.40,4.55,.86),(.035,2.75,.13),'chasis',bisel=.01);caja((s*.37,4.55,.975),(.06,2.75,.012),'chasis',bisel=0);caja((s*.37,4.55,.745),(.06,2.75,.012),'chasis',bisel=0)
    prisma([(a,b) for a,b in [(3.15+.66*math.cos(t),.52+.66*math.sin(t)) for t in np.linspace(.25,math.pi-.25,13)]+[(3.15+.635*math.cos(t),.52+.635*math.sin(t)) for t in np.linspace(math.pi-.25,.25,13)]],'x',*sorted((s*.66,s*1.25)),'plast','cab')
    caja((s*.955,2.47,.42),(.28,.008,.24),'goma',bisel=0);caja((s*.80,1.84,.80),(.24,.03,.07),'plast',bisel=.015);caja((s*.90,1.805,.80),(.10,.012,.05),'rojo',bisel=.008);caja((s*.70,1.805,.80),(.06,.012,.05),'naranja',bisel=.008)
for y in(1.95,2.6,3.9,4.7,5.4): caja((0,y,.86),(.37,.05,.09),'chasis',bisel=0)
T=redondo([(4.18,.42),(5.44,.42),(5.44,1.02),(4.18,1.02)],.02)
def tanque(s,m,y0,y1):
    o=prisma(redondo([(s*.60,.40),(s*1.22,.40),(s*1.22,1.02),(s*.60,1.02)],.13,5),'y',y0,y1,m,'cab',.012,1);return o
tanque(-1,'metal',4.12,5.52)
for y in(4.40,5.22): prisma(redondo([(-.595,.394),(-1.228,.394),(-1.228,1.028),(-.595,1.028)],.13,5),'y',y-.03,y+.03,'negro','cab')
torno((-1.05,4.75,1.0),[(.05,0),(.05,.055),(.0,.06)],'negro','cab',14,'z')
caja((.93,5.20,.72),(.29,.32,.30),'plast',bisel=.03);caja((1.225,5.20,.72),(.006,.27,.25),'chasis',bisel=.004)
for z in(.52,.84): torno((.98,4.08,z),[(.0,0),(.02,.09),(.06,.135),(.66,.135),(.70,.09),(.72,0)],'metal','cab',16,'y')
prisma([(-.38,4.02),(.38,4.02),(.38,5.55),(-.38,5.55)],'z',.99,1.005,'piso','cab')
# quinta rueda: plato con la boca en V
prisma([(-.42,3.62),(-.46,3.2),(-.40,2.86),(-.20,2.62),(-.045,3.05),(.045,3.05),(.20,2.62),(.40,2.86),(.46,3.2),(.42,3.62)],'z',1.10,1.15,'metal','cab',.01,1);caja((0,3.25,1.04),(.36,.22,.05),'chasis')
cano([(.35,5.62,1.9),(.35,5.5,1.2),(.25,5.2,1.25),(.12,4.9,1.5),(.1,5.35,1.95)],.016,'rojo');cano([(.18,5.62,1.9),(.18,5.45,1.15),(.05,5.15,1.2),(-.05,4.95,1.5),(0,5.35,1.95)],.016,'amarillo');cano([(0,5.62,1.9),(0,5.4,1.1),(-.15,5.1,1.2),(-.2,4.95,1.5),(-.1,5.35,1.95)],.016,'negro')
# ---------- ruedas
RUE=[]
def rueda(g,ancho,hondo,x,y,r=.51):
    s=1 if x>0 else -1;q=ancho/2;L=[]
    def P(p): return [(s*a,b) for a,b in p]
    L.append(torno((x,y,r),P([(q-.045,.30),(q-.004,.34),(q,.40),(q-.012,.455),(q-.035,.495),(q-.075,r),(-q+.075,r),(-q+.035,.495),(-q,.40),(-q+.03,.30)]),'goma',None,28,'x',38))
    L.append(torno((x,y,r),P([(q-.05,.30),(q-.018,.300),(q-.018,.286),(q-.05,.272),(q-hondo,.258),(q-hondo-.005,.21),(q-hondo+.045,.165),(q-hondo+.045,.10)]),'llanta',None,28,'x',32))
    L.append(torno((x,y,r),P([(q-hondo+.045,.105),(q-hondo+.10,.095),(q-hondo+.125,.07),(q-hondo+.13,0)]),'metal',None,18,'x',32))
    for i in range(10):
        a=2*math.pi*i/10;c=(x+s*(q-hondo+.052),y+.135*math.cos(a),r+.135*math.sin(a));L.append(torno(c,P([(0,.015),(.028,.013),(.034,0)]),'cromo',None,6))
        b=a+math.pi/10;n=V(s*.05,-.045*math.cos(b),-.045*math.sin(b));c=V(x+s*(q-hondo+.020),y+.2355*0+.212*math.cos(b),r+.212*math.sin(b));u=V(0,-math.sin(b),math.cos(b))*.026;w=V(s*.038,-math.cos(b)*.034,-math.sin(b)*.034)*.55
        L.append(ob('hueco',[c+V(s*.006,0,0)+u*math.cos(t)+w*math.sin(t) for t in np.linspace(0,2*math.pi,9)[:-1]],[tuple(range(8))],'agujero',None))
    bpy.ops.object.select_all(action='DESELECT')
    for o in L: o.select_set(True)
    bpy.context.view_layer.objects.active=L[0];bpy.ops.object.join();o=L[0];GR[g].append(o);return o
def copia(o,g,a,b): # traslada, o da vuelta media para el otro lado
    c=o.copy();sc.collection.objects.link(c);M=Matrix.Translation(b)@(Matrix.Rotation(math.pi,4,'Z') if a[0]*b[0]<0 else Matrix.Identity(4))@Matrix.Translation(-Vector(a));c.matrix_world=M;RUE.append((c,g));return c
f=rueda('cab',.33,.07,1.07,6.75);copia(f,'cab',(1.07,6.75,.51),(-1.07,6.75,.51))
t=rueda('cab',.30,.19,1.085,3.15);copia(t,'cab',(1.085,3.15,.51),(-1.085,3.15,.51))
torno((0,3.15,.51),[(-.95,.07),(-.25,.07),(-.15,.17),(.15,.17),(.25,.07),(.95,.07)],'chasis','cab',12);cano([(-.95,6.75,.48),(.95,6.75,.48)],.06,'chasis')
for s in(-1,1): torno((s*.755,3.15,.51),[(-.14,.28),(-.15,.47),(-.10,.51),(.10,.51),(.15,.47),(.14,.28)],'goma','cab',20)
# ---------- acoplado: marco, piso y rieles del autor; lo demas, nuestro
z=np.load(D+'acoplado.npz');DY=.98
for k in [n[1:] for n in z if n[0]=='V']:
    P=z['V'+k];P=np.c_[-P[:,0],P[:,2]+DY,P[:,1]];T=z['T'+k];_,w=np.unique(P.round(4),axis=0,return_inverse=True);w=w.reshape(-1);pa=list(range(w.max()+1))
    def raiz(i):
        while pa[i]!=i: pa[i]=pa[pa[i]];i=pa[i]
        return i
    for t in T: pa[raiz(w[t[0]])]=raiz(w[t[1]]);pa[raiz(w[t[1]])]=raiz(w[t[2]])
    g=np.array([raiz(i) for i in w]);ta={i:np.ptp(P[g==i],0).max() for i in set(g.tolist())};ob('marco',P,[t for t in T.tolist() if ta[g[t[0]]]>.045],'piso' if len(T)<100 else 'metal','acop',30)
y0,y1,ps=-9.20+DY,4.40+DY,.72+DY
for s in(-1,1):
    for a,b,h in((y0,ps,1.02),(ps,y1,1.38)):
        n=max(2,int((b-a)/.31));Y=np.linspace(a,b,n+1);v=[(s*(1.283+(.010*math.sin(i*math.pi/2+.6) if 0<i<n else 0)*(1 if zz in(1.9,3.2) else .3)),y,zz) for zz in(h,1.9,3.2,4.28) for i,y in enumerate(Y)];ob('lona',v,[(j*(n+1)+i,j*(n+1)+i+1,(j+1)*(n+1)+i+1,(j+1)*(n+1)+i) for j in range(3) for i in range(n)],'lona','acop',60)
prisma([(-1.285,4.27),(-1.25,4.325),(0,4.345),(1.25,4.325),(1.285,4.27)],'y',y0-.01,y1+.10,'techo','acop')
prisma(redondo([(-1.27,1.38),(1.27,1.38),(1.27,4.27),(-1.27,4.27)],.04),'y',y1-.02,y1+.09,'puerta','acop',.015)
for s in(-1,1):
    caja((s*.632,y0-.03,2.64),(.622,.022,1.60),'puerta','acop',.008)
    for x in(.20,.92): cano([(s*x,y0-.085,1.06),(s*x,y0-.085,4.22)],.016,'metal','acop');[caja((s*x,y0-.068,zz),(.035,.018,.022),'metal','acop',.005,seg=1) for zz in(1.15,1.95,2.9,3.9)]; caja((s*(x+.11),y0-.10,1.72),(.13,.008,.016),'metal','acop',.004,seg=1)
    for zz in(1.3,2.1,3.0,3.95): caja((s*1.235,y0-.06,zz),(.055,.014,.035),'metal','acop',.005,seg=1)
    for i in range(5): caja((s*(.14+i*.245),y0-.056,1.11),(.058,.003,.03),'rojo' if i%2==0 else 'luz','acop',0)
    caja((s*.46,(y0+ps)/2+.1,.88),(.06,(ps-y0)/2-.15,.125),'chasis','acop',.01)
    caja((s*.95,ps-1.0,.66),(.06,.06,.36),'metal','acop',.01);caja((s*.95,ps-1.0,.30),(.045,.045,.22),'cromo','acop',.006);caja((s*.95,ps-1.0,.075),(.15,.13,.018),'metal','acop',.006)
    for zz in(.50,.78): caja((s*1.215,ps-3.55,zz),(.018,1.95,.055),'metal','acop',.012)
    for yy in(ps-5.2,ps-3.55,ps-1.9): caja((s*1.18,yy,.74),(.02,.03,.28),'chasis','acop',.005,seg=1)
    caja((s*.90,y0+.02,.74),(.27,.05,.085),'plast','acop',.02)
    for x,mm in((1.06,'rojo'),(.90,'naranja'),(.76,'rojo')): torno((s*x,y0-.03,.74),[(.0,.066),(-.012,.06),(-.022,.03),(-.024,0)],mm,'acop',14,'y')
    torno((s*1.2,y0+.0,4.2),[(-.05,0),(-.05,.03),(.0,.032)],'rojo','acop',10,'y')
    for yy in(y0+.9,y0+2.1,y0+5.9,ps-.4,y1-1.0): caja((s*1.292,yy+1,1.0 if yy+1<ps else 1.34),(.008,.045,.018),'naranja','acop',.004,seg=1)
    prisma([(y0+3.31+a,b) for a,b in((-1.98,.62),(-1.90,.95),(1.90,.95),(1.98,.62),(1.95,.62),(1.88,.93),(-1.88,.93),(-1.95,.62))],'x',*sorted((s*.84,s*1.26)),'plast','acop')
    caja((s*1.05,y0+1.25,.36),(.21,.008,.26),'goma','acop',0)
caja((0,y0+.08,.50),(1.18,.045,.06),'metal','acop',.012);letras('Feditor',.17,'negro',Matrix.Translation((.56,y0-.053,3.45))@Matrix.Rotation(math.pi/2,4,'X'),'acop',.002).data.materials[0]=MAT['cab_letra'] if 'cab_letra' in MAT else MAT['chasis']
for i,yy in enumerate((y0+2.0,y0+3.31,y0+4.62)):
    cano([(-.95,yy,.47),(.95,yy,.47)],.065,'chasis','acop')
    if i==0: ra=rueda('acop',.37,.07,1.07,yy,.47+.04);
    for s in(-1,1):
        if i or s<0: copia(ra,'acop',(1.07,y0+2.0,.51),(s*1.07,yy,.51))
# ---------- uv de la pintura (proyectada) y union
def proy(o):
    me=o.data;u=me.uv_layers.new(name='proj')
    for p in me.polygons:
        n=p.normal;mm=me.materials[p.material_index].name if me.materials else ''
        for l in p.loop_indices:
            c=me.vertices[me.loops[l].vertex_index].co
            if mm=='lona': a=(c.y-y0)/13.6 if n.x>0 else 1-(c.y-y0)/13.6;u.data[l].uv=(a,(c.z-.98)/3.34)
            else:
                v=(c.z-.2)/3.8
                if abs(n.x)>.72: a=(c.y-5.6)/2.6 if n.x>0 else (8.2-c.y)/2.6+1
                else: a=(1.3-c.x)/2.6+2
                u.data[l].uv=(min(max(a/3,0),1),v)
def une(L,n):
    for o in L: proy(o)
    bpy.ops.object.select_all(action='DESELECT')
    for o in L: o.select_set(True)
    bpy.context.view_layer.objects.active=L[0];bpy.ops.object.join();L[0].name=n;return L[0]
RD={}
for g in('cab','acop'):
    ult=[o for o in GR[g] if o.name.startswith('torno') and any(o.data==c.data for c,_ in RUE)]
    RD[g]=ult
C=une(GR['cab'],'tractor') if False else None
# las ruedas copiadas comparten la imagen: se hornean las originales aparte pero en el mismo atlas
def atlas(g):
    R=RD[g];N=[o for o in GR[g] if o not in R]
    M=une(N,g)
    for o in R: proy(o)
    L=[M]+R
    bpy.ops.object.select_all(action='DESELECT')
    for o in L:
        o.data.uv_layers.new(name='uv');o.data.uv_layers.active=o.data.uv_layers['uv'];o.data.uv_layers['uv'].active_render=True;o.select_set(True)
    # proyeccion por el eje de cada cara, a escala real; lo que mas se mira, mas grande
    KU={'cab':2.1,'lona':1.5,'interior':.35,'chasis':.35,'goma':.45,'agujero':.2,'negro':.55,'piso':.25,'techo':.3,'puerta':.8,'asiento':.4,'cromo':1.0,'plast':.7,'metal':.7,'llanta':1.0}
    for o in L:
        me=o.data;u=me.uv_layers['uv'].data
        for p in me.polygons:
            n=p.normal;a=max(range(3),key=lambda q:abs(n[q])*(1.25 if q==0 else 1));b,c=[q for q in range(3) if q!=a];k=KU.get(me.materials[p.material_index].name,1);d=(a*2+(n[a]>0))*100+p.material_index*1000
            for l in p.loop_indices: v=me.vertices[me.loops[l].vertex_index].co;u[l].uv=((v[b]*k+d)*.001,v[c]*k*.001)
    bpy.ops.object.select_all(action='DESELECT')
    for o in L: o.select_set(True)
    bpy.context.view_layer.objects.active=M;bpy.ops.object.mode_set(mode='EDIT');bpy.ops.mesh.select_all(action='SELECT');bpy.ops.uv.select_all(action='SELECT');bpy.ops.uv.pack_islands(rotate=True,margin=.001);bpy.ops.object.mode_set(mode='OBJECT')
    u=np.array([x.uv[:] for o in L for x in o.data.uv_layers['uv'].data]);print(g,'uv',u.min(0),u.max(0))
    return L
A={g:atlas(g) for g in('cab','acop')};Vd=une(GR['vid'],'vid');print('modelado',round(time.time()-t0),'s',{g:sum(len(p.vertices)-2 for o in L for p in o.data.polygons)+sum(sum(len(p.vertices)-2 for p in c.data.polygons) for c,k in RUE if k==g) for g,L in A.items()},flush=True)
bpy.ops.mesh.primitive_plane_add(size=60);suelo=bpy.context.object;suelo.data.materials.append(MAT['chasis']);Vd.hide_render=True
w=bpy.data.worlds.new('w');sc.world=w;w.light_settings.distance=1.2
def hornea(g,tipo):
    im=bpy.data.images.new(g+tipo,TAM,TAM);sc.cycles.use_denoising=False;L=A[g]
    for m in MAT.values():
        nt=m.node_tree;n=nt.nodes.get('sal') or nt.nodes.new('ShaderNodeTexImage');n.name='sal';n.image=im;nt.nodes.active=n
    bpy.ops.object.select_all(action='DESELECT')
    for o in L: o.select_set(True)
    bpy.context.view_layer.objects.active=L[0]
    if tipo=='AO': bpy.ops.object.bake(type='AO',margin=4)
    else: sc.cycles.samples=1;bpy.ops.object.bake(type='DIFFUSE',pass_filter={'COLOR'},margin=4);sc.cycles.samples=SM
    a=np.empty(TAM*TAM*4,'f4');im.pixels.foreach_get(a);return a.reshape(TAM,TAM,4)[::-1,:,:3]
for g in A:
    ao=hornea(g,'AO')[...,0];np.save(S+f'ao_{g}.npy',(ao*255).clip(0,255).astype('u1'));print(g,'sombra',round(time.time()-t0),flush=True)
    for c in('azul','rojo','blanco'):
        for m,f in(('cab','cab_'),('lona','lona_')): MAT[m].node_tree.nodes['foto'].image=bpy.data.images.load(S+f+c+'.png',check_existing=True)
        np.save(S+f'col_{g}_{c}.npy',(hornea(g,'C'+c)*255).clip(0,255).astype('u1'))
    print(g,'color',round(time.time()-t0),flush=True)
# ---------- exporta
def arr(obs,uvn):
    R=[]
    for o,M in obs:
        me=o.data;me.calc_loop_triangles();me.calc_normals_split();u=me.uv_layers[uvn].data;N=M.to_3x3()
        for t in me.loop_triangles:
            for l in t.loops: R.append((*(M@me.vertices[me.loops[l].vertex_index].co),*(N@me.loops[l].normal),u[l].uv[0],1-u[l].uv[1]))
    a=np.array(R,float);k,i,inv=np.unique(a.round(4),axis=0,return_index=True,return_inverse=True);return a[i],inv.reshape(-1,3)
def baja(o,r):
    c=o.copy();c.data=o.data.copy();sc.collection.objects.link(c);m=c.modifiers.new('d','DECIMATE');m.ratio=r;aplica(c);suaviza(c,40);return c
sal={}
for niv,r in(('',1),('_medio',.34),('_bajo',.14),('_lejos',.055)):
    for g in A:
        L=[(o if r==1 else baja(o,r),o) for o in A[g]];obs=[(a,Matrix.Identity(4)) for a,_ in L]
        for c,k in RUE:
            if k==g: b=next(a for a,o in L if o.data==c.data);obs.append((b,c.matrix_world.copy()))
        v,t=arr(obs,'uv');sal[f'v_{g}{niv}']=v;sal[f't_{g}{niv}']=t;print(g+niv,len(t),'caras',len(v),'vertices')
v,t=arr([(Vd,Matrix.Identity(4))],'proj');sal['v_vid'],sal['t_vid']=v,t
np.savez(S+'mallas.npz',**sal);print('listo',round(time.time()-t0),'s')
