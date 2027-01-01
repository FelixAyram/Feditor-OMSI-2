"""Los modelos: medidas inventadas dentro de lo que midio medir.py (medidas.json), ninguna de un coche en particular."""
from coche import Tipo
import texturas as X

T = Tipo
TIPOS = [
    #  archivo      clase        es                     en                     largo ancho alto batalla rueda vol.  cofre tA    tB    cola
    T("hatch_a", "hatch", "Urbano chico", "Small city car", 3.62, 1.62, 1.49, 2.38, .285, .70, .92, 1.62, 3.28, 3.53, z_trompa=.70, z_cofre=.95, z_cintura=.96, z_cola=.99, puertas=2, faros="altos", colas="altas", frente="boca", llanta="chapa", masa=930, kw=51, tope=155, precio=6800, cuadrado=4.0),
    T("hatch_b", "hatch", "Compacto cinco puertas", "Five-door compact", 4.06, 1.73, 1.46, 2.56, .305, .82, 1.12, 1.92, 3.55, 3.94, z_trompa=.67, z_cofre=.93, z_cintura=.95, z_cola=.98, faros="finos", colas="anchas", frente="rejas", llanta="diez", extra=("aleron",), masa=1190, kw=81, tope=185, precio=13500),
    T("hatch_c", "hatch", "Eléctrico compacto", "Compact electric", 4.18, 1.79, 1.54, 2.70, .325, .78, .98, 1.80, 3.68, 4.07, z_trompa=.74, z_cofre=1.0, z_cintura=1.0, z_cola=1.04, faros="led", colas="tira", frente="liso", llanta="turbina", extra=("aleron",), masa=1580, kw=110, tope=160, precio=24500, cuadrado=4.0),
    T("sedan_a", "sedan", "Sedán mediano", "Mid-size saloon", 4.52, 1.76, 1.46, 2.64, .310, .90, 1.24, 2.06, 3.38, 3.98, z_trompa=.67, z_cofre=.93, z_cintura=.94, z_cola=1.0, faros="finos", colas="anchas", frente="rejas", llanta="cinco", masa=1260, kw=88, tope=190, precio=14900),
    T("sedan_b", "sedan", "Sedán ejecutivo", "Executive saloon", 4.88, 1.85, 1.45, 2.88, .335, .87, 1.36, 2.24, 3.66, 4.40, z_trompa=.67, z_cofre=.93, z_cintura=.95, z_cola=1.03, faros="led", colas="tira", frente="barras", llanta="doble", extra=("cuero",), masa=1650, kw=165, tope=235, precio=38500),
    T("familiar_a", "familiar", "Familiar", "Estate car", 4.66, 1.78, 1.49, 2.70, .318, .91, 1.24, 2.06, 4.22, 4.53, z_trompa=.67, z_cofre=.93, z_cintura=.95, z_cola=.98, faros="finos", colas="altas", frente="rejas", llanta="cinco", extra=("barras_techo",), masa=1390, kw=96, tope=195, precio=16800),
    T("suv_a", "suv", "Todoterreno familiar", "Family SUV", 4.62, 1.87, 1.70, 2.70, .360, .90, 1.16, 1.90, 4.00, 4.45, z_trompa=.84, z_cofre=1.10, z_cintura=1.10, z_cola=1.13, despeje=.23, faros="finos", colas="anchas", frente="barras", llanta="doble", extra=("campo", "barras_techo"), masa=1680, kw=125, tope=195, precio=29500, cuadrado=5.0),
    T("suv_b", "suv", "Crossover chico", "Small crossover", 4.18, 1.78, 1.60, 2.55, .335, .83, 1.05, 1.80, 3.62, 4.05, z_trompa=.77, z_cofre=1.03, z_cintura=1.04, z_cola=1.08, despeje=.20, faros="led", colas="verticales", frente="boca", llanta="turbina", extra=("campo", "llanta_oscura"), masa=1320, kw=92, tope=178, precio=19500),
    T("pickup_a", "pickup", "Camioneta doble cabina", "Double-cab pickup", 5.24, 1.85, 1.79, 3.08, .375, .92, 1.26, 1.94, 3.42, 3.62, z_trompa=.88, z_cofre=1.12, z_cintura=1.10, z_cola=1.10, despeje=.27, faros="altos", colas="verticales", frente="barras", llanta="cinco", extra=("campo",), caja="caja", masa=1950, kw=125, tope=175, precio=31000, cuadrado=6.0),
    T("pickup_b", "pickup", "Camioneta de trabajo", "Work pickup", 4.90, 1.74, 1.68, 2.90, .335, .86, 1.16, 1.78, 2.68, 2.84, z_trompa=.80, z_cofre=1.03, z_cintura=1.02, z_cola=1.0, despeje=.23, puertas=2, asientos=2, faros="cuadrados", colas="verticales", frente="rejas", llanta="chapa", caja="caja", masa=1480, kw=74, tope=155, precio=11800, cuadrado=6.5),
    T("furgo_a", "furgoneta", "Utilitario", "Small van", 4.42, 1.80, 1.84, 2.72, .312, .84, 1.00, 1.76, 4.20, 4.36, z_trompa=.78, z_cofre=1.08, z_cintura=1.08, z_cola=1.10, puertas=2, asientos=2, ventanas="chapa", faros="altos", colas="altas", frente="boca", llanta="chapa", extra=("corrediza",), masa=1420, kw=70, tope=160, precio=14200, cuadrado=5.5, tumba=.10),
    T("furgo_b", "furgoneta", "Furgón de reparto", "Delivery van", 5.52, 2.00, 2.42, 3.40, .345, .98, .92, 1.74, 5.36, 5.47, z_trompa=.92, z_cofre=1.24, z_cintura=1.24, z_cola=1.24, despeje=.22, puertas=2, asientos=2, ventanas="chapa", faros="altos", colas="altas", frente="rejas", llanta="chapa", extra=("corrediza",), masa=2150, kw=105, tope=155, precio=27500, cuadrado=6.5, tumba=.12),
    T("taxi_a", "taxi", "Taxi", "Taxi", 4.58, 1.77, 1.48, 2.68, .312, .90, 1.22, 2.04, 3.44, 4.06, z_trompa=.68, z_cofre=.94, z_cintura=.95, z_cola=1.01, faros="altos", colas="verticales", frente="rejas", llanta="chapa", extra=("cartel",), masa=1290, kw=85, tope=180, precio=15500),
    T("deportivo_a", "deportivo", "Deportivo", "Sports car", 4.36, 1.86, 1.25, 2.54, .340, .92, 1.42, 2.22, 3.02, 3.96, z_trompa=.60, z_cofre=.83, z_cintura=.86, z_cola=.92, despeje=.13, puertas=2, asientos=2, faros="led", colas="tira", frente="boca", llanta="diez", extra=("alita", "llanta_oscura", "cuero"), masa=1380, kw=235, tope=270, precio=68000, cuadrado=3.4, arco=.04, tumba=.22),
    T("clasico_a", "clasico", "Clásico de los sesenta", "Sixties classic", 4.34, 1.64, 1.46, 2.50, .315, .80, 1.24, 1.84, 3.20, 3.60, z_trompa=.78, z_cofre=.93, z_cintura=.93, z_cola=.93, puertas=2, faros="redondos", colas="redondas", frente="clasica", llanta="taza", extra=("cromado", "cuero"), masa=1060, kw=55, tope=145, precio=21000, cuadrado=5.0, tumba=.14, corona=.075),
    T("clasico_b", "clasico", "Cuadrado de los ochenta", "Boxy eighties saloon", 4.24, 1.64, 1.42, 2.46, .290, .78, 1.24, 1.84, 3.14, 3.56, z_trompa=.75, z_cofre=.90, z_cintura=.91, z_cola=.95, faros="cuadrados", colas="anchas", frente="clasica", llanta="chapa", extra=("cromado",), masa=1020, kw=60, tope=155, precio=5400, cuadrado=8.0, tumba=.13),
]


def pinturas(t):
    """[(nombre, imagen)] de una clase: limpias, sucias y gastadas"""
    if t.clase == "taxi": base = dict(amarillo_negro=((34, 34, 36), (236, 190, 40)), amarillo=((238, 188, 36), None), blanco=((236, 237, 236), None), negro=((24, 25, 28), None)); return [(f"{n}_{d}", X.pintura(c, s, g, i * 7 + j, te)) for i, (n, (c, te)) in enumerate(base.items()) for j, (d, s, g) in enumerate((("limpio", .15, 0), ("sucio", .8, .2)))]
    c = X.VIEJOS | dict(blanco=X.COLORES["blanco"], negro=X.COLORES["negro"]) if t.clase == "clasico" else {k: X.COLORES[k] for k in ("blanco", "plata", "azul", "rojo", "grafito", "arena")} if t.clase == "furgoneta" else X.COLORES
    o = []
    for i, (n, q) in enumerate(c.items()):
        o.append((n + "_limpio", X.pintura(q, .12, 0, i)))
        if i % 2 == 0: o.append((n + "_sucio", X.pintura(q, .85, .15, 40 + i)))
        if i % 3 == 1: o.append((n + "_gastado", X.pintura(q, .5, 1.0, 80 + i)))
    return o


MUESTRA = dict(hatch_a="celeste_limpio", hatch_b="rojo_limpio", hatch_c="blanco_limpio", sedan_a="plata_limpio", sedan_b="negro_limpio", familiar_a="azul_sucio", suv_a="cobre_sucio", suv_b="verde_limpio", pickup_a="grafito_sucio", pickup_b="blanco_sucio", furgo_a="blanco_sucio", furgo_b="blanco_limpio", taxi_a="amarillo_negro_limpio", deportivo_a="rojo_limpio", clasico_a="turquesa_limpio", clasico_b="mostaza_limpio")
def pintura_de(t): d = dict(pinturas(t)); return d.get(MUESTRA.get(t.archivo, ""), next(iter(d.values())))
