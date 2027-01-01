"""Los colores de cada clase de coche."""
import texturas as X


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


def pintura_de(t): d = dict(pinturas(t)); return d.get(t.color, next(iter(d.values())))
