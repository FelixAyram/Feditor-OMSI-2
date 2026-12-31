"""Los 30 coches. Las mallas son de Daniel Zhabotinsky (Sketchfab, CC BY 4.0, https://sketchfab.com/DanielZhabotinsky): ver CREDITOS.md.
Aca va lo que la malla no dice: clase, nombre, mecanica y por donde se cortan las puertas.
A, B, C: la junta de adelante, la del medio y la de atras, de abajo hacia arriba, en (y, z) metros con el origen en el medio del coche.
Sin C el coche es de dos puertas (o furgoneta, si 'corrediza': C es el borde de la corrediza)."""
from dataclasses import dataclass


@dataclass
class Auto:
    archivo: str; glb: str; clase: str; es: str; en: str
    A: tuple; B: tuple; C: tuple = ()
    masa: float = 1200; kw: float = 80; tope: float = 175; precio: int = 12000; color: str = "plata_limpio"; asientos: int = 4; extra: tuple = ()
    ajuste: dict = None                                                                          # retoques de los asientos: {0: (dy, dz), 2: (dy, dz)}
    atras: tuple = ()                                                                            # la cadera de los de atras (y, z), si no la encuentra
    chapa: int = 5300                                                                            # triangulos de la carroceria, como mucho
    ancho = largo = alto = batalla = rueda = trocha = 0.0                                        # (los mide importa.py en la malla)

    @property
    def puertas(s): return 4 if s.C and "corrediza" not in s.extra else 2


T = Auto
TIPOS = [
    T("hatch_a", "milano_95", "hatch", "Urbano chico", "Small city car", ((.71, .27), (.715, .815)), ((-.555, .285), (-.575, .915)), masa=960, kw=54, tope=160, precio=6800, color="celeste_limpio"),
    T("hatch_b", "ace_11", "hatch", "Compacto cinco puertas", "Five-door compact", ((.64, .33), (.68, .55), (.72, .75), (.78, .915)), ((-.30, .31), (-.31, .6), (-.335, .985)), ((-.88, .33), (-.90, .42), (-.98, .62), (-1.22, .92), (-1.25, 1.05)), masa=1130, kw=74, tope=180, precio=13500, color="naranja_limpio"),
    T("hatch_c", "sigil_07", "hatch", "Compacto tres puertas", "Three-door compact", ((.75, .265), (.80, .5), (.81, .85), (.80, .90)), ((-.28, .28), (-.37, .35), (-.45, .55), (-.475, .75), (-.45, .965)), masa=1290, kw=96, tope=200, precio=15900, color="azul_limpio"),
    T("sedan_a", "kiri_94", "sedan", "Sedán mediano", "Mid-size saloon", ((.77, .265), (.80, .5), (.80, .7), (.72, .925)), ((-.24, .27), (-.24, .7), (-.295, .955)), ((-.95, .275), (-1.0, .5), (-1.13, .65), (-1.16, .8), (-1.19, .97)), masa=1180, kw=82, tope=190, precio=8900, color="azul_limpio"),
    T("sedan_b", "trinity_03", "sedan", "Sedán ejecutivo", "Executive saloon", ((.82, .255), (.82, .875)), ((-.165, .27), (-.17, .6), (-.20, .91)), ((-.75, .29), (-.85, .4), (-.98, .62), (-1.10, .77), (-1.12, .925)), masa=1660, kw=160, tope=225, precio=28500, color="plata_limpio", extra=("cuero",)),
    T("sedan_c", "kiri_10", "sedan", "Sedán compacto moderno", "Modern compact saloon", ((.92, .275), (.96, .5), (.99, .8), (.99, .93)), ((-.18, .30), (-.20, 1.04)), ((-.75, .32), (-.85, .42), (-.93, .58), (-1.15, .75), (-1.26, .92), (-1.18, 1.125)), masa=1240, kw=95, tope=195, precio=16800, color="verde_limpio"),
    T("sedan_d", "carter_98", "sedan", "Berlina de lujo", "Luxury saloon", ((.86, .33), (.88, .65), (.80, .935)), ((-.22, .33), (-.24, .985)), ((-1.0, .34), (-1.03, .47), (-1.10, .62), (-1.20, .75), (-1.21, 1.015)), masa=1750, kw=190, tope=220, precio=21500, color="negro_limpio", extra=("cuero", "sin_junta")),
    T("sedan_e", "illinois_90", "sedan", "Berlina grande de los noventa", "Large nineties saloon", ((.94, .345), (.94, .7), (.90, .93)), ((-.20, .345), (-.20, .6), (-.25, .935)), ((-.88, .345), (-.90, .5), (-1.0, .65), (-1.20, .75), (-1.22, .85), (-1.21, .935)), masa=1720, kw=140, tope=195, precio=9400, color="blanco_limpio"),
    T("sedan_f", "kiri_86", "sedan", "Sedán de los ochenta", "Eighties saloon", ((.84, .30), (.84, .65), (.82, .86)), ((-.16, .30), (-.16, .865)), ((-.76, .30), (-.80, .45), (-.97, .65), (-1.0, .865)), masa=990, kw=58, tope=165, precio=5200, color="rojo_limpio"),
    T("sedan_g", "murphy_92", "sedan", "Sedán familiar", "Family saloon", ((.83, .285), (.88, .55), (.86, .875)), ((-.20, .285), (-.20, .6), (-.21, .89)), ((-.83, .285), (-.95, .47), (-1.12, .65), (-1.18, .8), (-1.16, .90)), masa=1410, kw=104, tope=190, precio=7600, color="grafito_limpio"),
    T("sedan_h", "tozzo_98", "sedan", "Sedán deportivo", "Sports saloon", ((.82, .265), (.87, .5), (.87, .7), (.81, .855)), ((-.215, .265), (-.195, .6), (-.215, .89)), ((-.77, .27), (-.82, .45), (-1.0, .63), (-1.15, .75), (-1.20, .9), (-1.19, .95)), masa=1390, kw=145, tope=225, precio=17900, color="plata_limpio"),
    T("sedan_i", "riverside_88", "sedan", "Sedán cuadrado", "Boxy saloon", ((.80, .31), (.84, .5), (.83, .75), (.80, .865)), ((-.22, .315), (-.235, .875)), ((-.86, .32), (-.92, .5), (-.97, .6), (-1.12, .72), (-1.12, .88)), masa=1240, kw=74, tope=170, precio=5600, color="bordo_limpio"),
    T("familiar_a", "fairheaven_sw_84", "familiar", "Familiar", "Estate car", ((.83, .315), (.875, .5), (.87, .77), (.82, .885)), ((-.21, .315), (-.17, .6), (-.19, .885)), ((-.79, .315), (-.83, .5), (-.88, .61), (-1.02, .73), (-1.03, .82), (-1.02, .885)), masa=1430, kw=78, tope=165, precio=6900, color="azul_sucio", chapa=4300),
    T("familiar_b", "sialia_sw_68", "familiar", "Familiar de los sesenta", "Sixties estate", ((.80, .285), (.80, .85)), ((-.13, .285), (-.135, .85)), ((-.68, .285), (-.75, .45), (-.90, .55), (-1.05, .58), (-1.07, .85)), masa=1010, kw=58, tope=150, precio=14500, color="arena_limpio"),
    T("suv_a", "urban_10", "suv", "Todoterreno familiar", "Family SUV", ((.85, .365), (.89, .6), (.87, .85), (.85, .985)), ((-.15, .365), (-.15, .6), (-.18, 1.025)), ((-.70, .365), (-.80, .42), (-.90, .6), (-1.15, .82), (-1.18, .93), (-1.12, 1.065)), masa=1320, kw=84, tope=175, precio=18500, color="cobre_limpio"),
    T("suv_b", "bokaroo_67", "suv", "Todoterreno de campo", "Country off-roader", ((.70, .605), (.71, 1.2), (.66, 1.335), (.485, 1.79)), ((-.265, .605), (-.265, 1.79)), masa=1780, kw=110, tope=140, precio=23500, color="celeste_limpio"),
    T("suv_c", "eugene_65", "suv", "Todoterreno clásico", "Classic off-roader", ((.43, .60), (.455, .65), (.455, 1.1), (.285, 1.565)), ((-.05, .60), (-.11, .66), (-.20, .8), (-.28, .87), (-.46, .91), (-.465, 1.565)), masa=1350, kw=62, tope=115, precio=19800, color="oliva_limpio"),
    T("taxi_a", "illinois_taxi_90", "taxi", "Taxi", "Taxi", ((.94, .345), (.94, .7), (.90, .93)), ((-.20, .345), (-.20, .6), (-.25, .935)), ((-.88, .345), (-.90, .5), (-1.0, .65), (-1.20, .75), (-1.22, .85), (-1.21, .935)), masa=1740, kw=140, tope=190, precio=11500, color="amarillo_limpio"),
    T("deportivo_a", "olympic_95", "deportivo", "Cupé", "Coupé", ((.82, .235), (.86, .5), (.86, .65), (.80, .78), (.77, .815)), ((-.36, .24), (-.44, .33), (-.49, .5), (-.51, .75), (-.495, .865)), masa=1150, kw=110, tope=210, precio=12500, color="verde_limpio"),
    T("deportivo_b", "asti_89", "deportivo", "Deportivo de rally", "Rally hatchback", ((.68, .335), (.71, .6), (.70, .80), (.64, .915)), ((-.32, .335), (-.32, .925)), ((-.99, .335), (-1.02, .42), (-1.15, .63), (-1.20, .78), (-1.245, .93)), masa=1270, kw=145, tope=215, precio=48000, color="rojo_limpio"),
    T("clasico_a", "ukrainer_79", "clasico", "Clásico de motor trasero", "Rear-engined classic", ((.70, .24), (.77, .30), (.785, .6), (.78, .80), (.72, .88), (.47, 1.22)), ((-.13, .245), (-.16, .27), (-.17, .7), (-.13, .95), (-.10, 1.225)), masa=840, kw=30, tope=118, precio=9500, color="mostaza_limpio", atras=(-.52, .50)),
    T("clasico_b", "negotiator_80", "clasico", "Cuadrado de los ochenta", "Boxy eighties saloon", ((.81, .325), (.85, .55), (.84, .8), (.82, .915)), ((-.235, .325), (-.22, .7), (-.22, .92)), ((-.83, .325), (-.88, .5), (-1.08, .7), (-1.09, .85), (-1.08, .92)), masa=1540, kw=88, tope=165, precio=7400, color="verde_agua_limpio", chapa=4300),
    T("clasico_c", "chapman_73", "clasico", "Barco de los setenta", "Seventies land yacht", ((1.03, .365), (1.06, .6), (1.05, .82), (.97, 1.005)), ((-.17, .365), (-.15, .65), (-.20, 1.005)), ((-.95, .365), (-1.0, .48), (-1.16, .68), (-1.16, .8), (-1.10, 1.005)), masa=1980, kw=150, tope=180, precio=17500, color="ladrillo_limpio"),
    T("clasico_d", "fairheaven_lt_80", "clasico", "Sedán de los setenta", "Late seventies saloon", ((.83, .30), (.875, .5), (.87, .75), (.82, .87)), ((-.21, .30), (-.17, .6), (-.19, .87)), ((-.79, .30), (-.83, .5), (-.88, .6), (-1.02, .72), (-1.03, .8), (-1.02, .87)), masa=1360, kw=75, tope=160, precio=6400, color="turquesa_limpio", chapa=4100),
    T("pickup_a", "conquer_89", "pickup", "Camioneta", "Pickup", ((1.02, .505), (1.02, 1.23)), ((-.07, .505), (-.07, 1.23)), masa=1620, kw=95, tope=160, precio=15800, color="arena_limpio", asientos=2),
    T("pickup_b", "doutrive_78", "pickup", "Camioneta baja", "Car-based pickup", ((.72, .30), (.77, .5), (.76, .75), (.71, .86), (.10, 1.235)), ((-.48, .30), (-.505, .6), (-.47, .92), (-.42, 1.235)), masa=1290, kw=82, tope=170, precio=13900, color="rojo_limpio", asientos=2),
    T("furgo_a", "shvan_92", "furgoneta", "Furgón", "Panel van", ((1.27, .45), (1.37, .65), (1.50, .78), (1.62, .83), (1.755, .85), (1.755, 1.32), (1.32, 1.845)), ((.735, .45), (.735, 1.845)), ((-.58, .45), (-.58, 1.845)), masa=1980, kw=110, tope=150, precio=16200, color="blanco_limpio", asientos=2, extra=("corrediza",)),
    T("furgo_b", "lct_3000_07", "furgoneta", "Camión de reparto", "Box truck", ((2.63, .64), (2.69, 1.2), (2.66, 1.5), (2.52, 2.09)), ((1.40, .84), (1.40, 2.09)), masa=2900, kw=110, tope=125, precio=34500, color="blanco_limpio", asientos=2),
    T("furgo_c", "miner_w4_70", "furgoneta", "Furgoncito clásico", "Classic small van", ((.47, .325), (.47, .885)), ((-.44, .325), (-.44, .885)), masa=890, kw=38, tope=120, precio=11200, color="celeste_limpio", asientos=2),
    T("furgo_d", "shvan_traveller_92", "furgoneta", "Furgoneta de viaje", "Camper van", ((1.27, .45), (1.37, .65), (1.50, .78), (1.62, .83), (1.755, .85), (1.755, 1.32), (1.32, 1.845)), ((.735, .45), (.735, 1.845)), ((-.58, .45), (-.58, 1.845)), masa=2250, kw=110, tope=145, precio=22800, color="arena_limpio", asientos=2, extra=("corrediza",)),
]
