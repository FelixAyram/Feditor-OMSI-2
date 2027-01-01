"""Donde esta cada dibujo en serv_piezas.dds (1024 x 1024) y serv_baliza.dds (512 x 256)."""
# rotulos y equipo: rectangulos de serv_piezas.dds (1024 x 1024)
R = dict(policia=(0, 0, 512, 128), ambulancia=(512, 0, 512, 128), pulso=(0, 128, 512, 128), taxi_puerta=(512, 128, 256, 128), movil=(768, 128, 256, 128), higiene=(0, 256, 512, 128), rayas=(512, 256, 512, 64), reflect=(512, 320, 512, 64),
         faro=(0, 384, 128, 128), cola=(128, 384, 64, 128), guino=(192, 384, 64, 128), parrilla=(256, 384, 256, 128), chapa=(512, 384, 128, 128), basura=(640, 384, 128, 128), rejilla=(768, 384, 128, 128), acero=(896, 384, 128, 128),
         tacho=(0, 576, 256, 256), tacho_lado=(256, 576, 256, 256), conten=(512, 576, 512, 256), conten_lado=(0, 832, 256, 192), tapa=(256, 832, 256, 192), cesto=(512, 832, 256, 192), papel=(768, 832, 128, 96), patente=(896, 832, 128, 64))
LISO = {n: i for i, n in enumerate("verde verde_osc gris gris_osc negro blanco naranja amarillo azul rojo plata goma marron vidrio llanta tapizado".split())}
RGB = [(38, 112, 62), (24, 66, 40), (128, 131, 134), (66, 68, 71), (24, 24, 26), (232, 233, 231), (222, 104, 24), (236, 190, 40), (28, 62, 132), (176, 28, 30), (172, 176, 180), (30, 30, 31), (92, 66, 44), (28, 38, 46), (150, 153, 157), (52, 54, 60)]
for n, i in LISO.items(): R[n] = (i * 64, 512, 64, 64)
B = dict(b_azul=(0, 0, 128, 128), b_rojo=(128, 0, 128, 128), b_ambar=(256, 0, 128, 128), b_blanco=(384, 0, 128, 128), taxi=(0, 128, 256, 128), libre=(256, 128, 256, 128))
