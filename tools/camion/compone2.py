import numpy as np
from PIL import Image
S='trabajo/camion/v2/'
for g,n in(('cab','Feditor_camion'),('acop','Feditor_acoplado')):
    ao=np.load(S+f'ao_{g}.npy')/255.;k=(.30+.70*ao**.85)[...,None]
    for c in('azul','rojo','blanco'): Image.fromarray((np.load(S+f'col_{g}_{c}.npy')*k).clip(0,255).astype('u1')).save(S+f'{n}_{c}.png')
