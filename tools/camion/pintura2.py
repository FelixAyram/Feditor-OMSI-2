"""Dibuja la pintura de la cabina (derecha, izquierda, frente) y los costados del acoplado, por color"""
from PIL import Image,ImageDraw,ImageFont,ImageFilter
import numpy as np
S='trabajo/camion/v2/';E=500;K=2
Y0,Y1,Z0,Z1,X=5.6,8.2,.2,4.0,1.3
def F(t): return ImageFont.truetype('C:/Windows/Fonts/segoeuib.ttf',int(t))
COL={'azul':((22,58,122),(70,140,214),(22,58,122)),'rojo':((150,22,26),(232,120,60),(150,22,26)),'blanco':((226,229,231),(60,128,96),(44,104,78))}
for n,(c,f,l) in COL.items():
    W=int(2.6*E);H=int(3.8*E);tot=Image.new('RGB',(3*W,H))
    for p in range(3):
        im=Image.new('RGB',(W,H),c);d=ImageDraw.Draw(im)
        if p<2: q=lambda y,z:(((y-Y0) if p==0 else (Y1-y))*E,(Z1-z)*E)
        else: q=lambda x,z:((X-x)*E,(Z1-z)*E) # mirado de frente la derecha del camion queda a la izquierda
        P=lambda pts,**k:d.polygon([q(*a) for a in pts],**k)
        L=lambda pts,w=.008,fill=(10,11,13):d.line([q(*a) for a in pts],fill=fill,width=max(1,int(w*E)),joint='curve')
        gr=(38,40,43)
        if p<2:
            P([(5.6,1.02),(8.2,1.02),(8.2,0),(5.6,0)],fill=gr)
            # franja que sube hacia atras
            P([(5.6,1.95),(6.5,1.52),(7.5,1.36),(8.2,1.34),(8.2,1.27),(7.5,1.28),(6.4,1.38),(5.6,1.66)],fill=f)
            P([(5.6,2.10),(6.45,1.62),(6.9,1.50),(6.45,1.585),(5.6,2.02)],fill=f)
            dr=[(6.36,1.06),(6.36,2.86),(6.44,2.92),(7.30,2.90),(7.44,2.62),(7.60,1.95),(7.66,1.40),(7.66,1.06),(6.36,1.06)];L([(a+.008,b-.006) for a,b in dr],.006,tuple(min(255,int(v*1.25+12)) for v in c));L(dr,.011)
            P([(6.43,1.90),(7.58,1.82),(7.50,2.44),(7.32,2.87),(6.43,2.88)],fill=(14,15,17))
            L([(5.6,2.99),(8.2,2.99)],.007);L([(5.6,1.03),(8.2,1.03)],.009)
            P([(6.44,1.60),(6.66,1.60),(6.66,1.70),(6.44,1.70)],fill=tuple(int(v*.45) for v in c))
            P([(5.90,2.16),(6.24,2.16),(6.24,2.66),(5.90,2.66)],fill=(14,15,17))
            L([(5.84,1.10),(6.22,1.10),(6.22,1.46),(5.84,1.46),(5.84,1.10)],.006)
            t=F(.15*E);a=q(6.98,1.70);d.text(a,'Feditor',font=t,fill=(238,240,242) if n!='blanco' else l,anchor='mm')
            for z in (3.15,3.21,3.27): L([(5.85,z),(6.15,z)],.012)
        else:
            P([(-1.3,.72),(1.3,.72),(1.3,0),(-1.3,0)],fill=gr);L([(-1.3,1.03),(1.3,1.03)],.010)
            P([(-1.17,1.955),(1.17,1.955),(1.07,2.965),(-1.07,2.965)],fill=(14,15,17))
            P([(-1.3,1.90),(1.3,1.90),(1.3,1.99),(-1.3,1.99)],fill=(20,21,23))
            P([(-.97,1.055),(.97,1.055),(.91,1.80),(-.91,1.80)],fill=(16,17,19))
            for s in(-1,1): P([(s*1.3,1.44),(s*.97,1.36),(s*.965,1.30),(s*1.3,1.27)],fill=f);L([(s*1.07,1.05),(s*1.03,1.9)],.007)
            L([(-1.3,2.99),(1.3,2.99)],.007)
        tot.paste(im,(p*W,0))
    A=np.asarray(tot).astype(float);h=np.linspace(0,1,H)[:,None,None];A*=1.06-.10*h**3
    Image.fromarray(np.clip(A,0,255).astype('u1')).save(S+f'cab_{n}.png')
    # el costado: 13.6 x 3.4 m
    W,H=2720,680;g=np.arange(W)/200;rng=np.random.default_rng(5)
    base=np.array((226,229,230) if n!='blanco' else (232,234,232),float);pl=np.zeros(W)
    for x in np.arange(.3,13.6,.62): pl+=-.10*np.exp(-((g-x)/.018)**2)+.045*np.exp(-((g-x-.05)/.03)**2)
    for k in range(40): pl+=rng.uniform(-.012,.012)*np.sin(g*2*np.pi/rng.uniform(.3,3)+rng.uniform(0,6))
    A=np.ones((H,W,3))*base*(1+pl)[None,:,None];im=Image.fromarray(np.clip(A,0,255).astype('u1'));d=ImageDraw.Draw(im)
    d.polygon([(0,560),(900,470),(2000,520),(2720,400),(2720,440),(2000,556),(900,506),(0,600)],fill=f);d.polygon([(0,610),(900,516),(2000,566),(2720,450),(2720,640),(0,640)],fill=c if n!='blanco' else l)
    d.text((1360,270),'Feditor',font=F(330),fill=l,anchor='mm')
    A=np.asarray(im).astype(float)*(1+.8*pl)[None,:,None];im=Image.fromarray(np.clip(A,0,255).astype('u1'));d=ImageDraw.Draw(im)
    d.rectangle((0,0,W,26),fill=(150,153,156));d.rectangle((0,27,W,30),fill=(60,62,64));d.rectangle((0,640,W,680),fill=(140,143,146));d.rectangle((0,637,W,640),fill=(50,52,54))
    for x in np.arange(60,W,124): d.rectangle((x,596,x+9,668),fill=(38,40,42));d.rectangle((x-4,640,x+13,656),fill=(190,193,196));d.rectangle((x-4,655,x+13,657),fill=(50,52,54))
    for x in np.arange(95,W,248): d.rectangle((x,662,x+50,672),fill=(238,130,26))
    im.save(S+f'lona_{n}.png')
