#!/usr/bin/env python3
"""assets/own_cars/fisica.txt: de qué está hecho cada coche propio para manejarlo (lo lee ffi/.../car_specs.rs).

Los coches son genéricos: cada fila junta cifras típicas de su clase y su época, no las de una marca. Fuentes:
- Peso adelante, altura del centro de gravedad e inercias: Heydinger y otros, "Measured Vehicle Inertial Parameters -
  NHTSA's Data Through November 1998", SAE 1999-01-1336.
- Agarre, rigidez y ángulo del pico del neumático: Pacejka, "Tire and Vehicle Dynamics", 3.ª ed.; Gillespie,
  "Fundamentals of Vehicle Dynamics" (cap. 5, 6 y 10).
- Frenos, reparto y pérdida por calor: Limpert, "Brake Design and Safety"; reparto que bloquea antes adelante: ONU R13-H.
- ABS, control de tracción y de estabilidad: Bosch, "Automotive Handbook". Obligatorios en la UE: ABS desde 2004 (acuerdo
  de los fabricantes) y ESP desde 2011-2014 (Reglamento (CE) 661/2009).
- Caída y empuje de caída, sustentación, suspensiones: Gillespie (cap. 4, 6, 7 y 10); Milliken,
  "Race Car Vehicle Dynamics" (cap. 2 y 17-19). Coeficientes de sustentación usuales: Hucho, "Aerodynamics of Road Vehicles".
- Temperatura, presión y desgaste de la goma: Clark y Gent (NHTSA), "The Pneumatic Tire" (cap. 9, 11 y 12).
- Peso, potencia, velocidad máxima, batalla y trocha: catalogo.txt (de aquí salen el arrastre y el desarrollo final).
"""
import math, os, sys
AQUI = os.path.dirname(os.path.abspath(__file__))
DIR = os.path.normpath(os.path.join(AQUI, '..', '..', 'assets', 'own_cars'))
CAJAS = {
    'm4': [3.65, 2.10, 1.40, 1.00], 'm5': [3.55, 1.95, 1.30, 0.97, 0.78], 'm5r': [3.70, 2.05, 1.36, 1.00, 0.82],
    'm6': [3.65, 2.05, 1.40, 1.05, 0.86, 0.72], 'm6s': [3.60, 2.15, 1.50, 1.15, 0.94, 0.79], 'm6f': [4.20, 2.25, 1.40, 1.00, 0.78, 0.65],
    'a3': [2.50, 1.50, 1.00], 'a4': [2.80, 1.52, 1.00, 0.72], 'a6': [4.10, 2.35, 1.52, 1.15, 0.86, 0.69],
    'a8': [4.70, 3.10, 2.10, 1.67, 1.28, 1.00, 0.84, 0.67], 'd7': [3.80, 2.25, 1.45, 1.05, 0.80, 0.66, 0.55],
}
# en qué marcha llega a su máxima (contada desde la última: 0 la última, 1 la anterior)
SOBRA = {'m4': 0, 'm5': 0, 'm5r': 0, 'm6': 1, 'm6s': 0, 'm6f': 1, 'a3': 0, 'a4': 1, 'a6': 1, 'a8': 2, 'd7': 2}
CAMBIO = {'m': 0.32, 'a': 0.28, 'd': 0.09}
# motor: rpm de la potencia, par sobre el par de la potencia, rpm del par, ralentí, corte, volante
MOTOR = {
    'aspirado': (5800, 1.17, 3900, 800, 6400, 0.13), 'viejo': (5200, 1.22, 2900, 850, 5700, 0.16),
    'v8': (4300, 1.45, 2300, 650, 5000, 0.30), 'v6': (5700, 1.20, 3800, 700, 6300, 0.20),
    'turbo': (5300, 1.38, 2000, 800, 6300, 0.15), 'deportivo': (6600, 1.16, 4700, 850, 7300, 0.12),
    'turbo_dep': (5900, 1.42, 3100, 900, 7000, 0.14), 'diesel': (3700, 1.42, 1800, 780, 4600, 0.30),
}
# archivo: del (parte de la tracción adelante), peso adelante, cdg, agarre del. y tras., ángulo pico, frec. del. y tras., rolido °/g,
#          rolido adelante, freno g, ABS, TC, ESP, autoblocante, caja, motor, asistencia de la dirección
T = {
 'hatch_a':     (1, .62, .53, .94, .97, 8.5, 1.30, 1.50, 5.4, .58, 1.20, 1, 0, 0, 0,   'm5',  'aspirado', .8),
 'hatch_b':     (1, .62, .54, .99, 1.02, 8.0, 1.30, 1.50, 4.9, .58, 1.35, 1, 1, 1, 0,  'm5',  'aspirado', 1),
 'hatch_c':     (1, .61, .53, 1.02, 1.05, 7.5, 1.40, 1.55, 4.2, .58, 1.40, 1, 1, 1, 0, 'm6s', 'turbo', 1),
 'sedan_a':     (1, .61, .53, .97, 1.00, 8.0, 1.25, 1.45, 5.2, .58, 1.30, 1, 0, 0, 0,  'm5',  'aspirado', .9),
 'sedan_b':     (0, .52, .54, 1.03, 1.08, 7.5, 1.20, 1.35, 4.2, .57, 1.45, 1, 1, 1, 0, 'a8',  'turbo', 1),
 'sedan_c':     (1, .61, .54, 1.00, 1.03, 7.8, 1.30, 1.45, 4.6, .58, 1.40, 1, 1, 1, 0, 'd7',  'turbo', 1),
 'sedan_d':     (0, .53, .56, 1.00, 1.06, 8.0, 1.10, 1.25, 4.8, .57, 1.40, 1, 1, 1, 0, 'a6',  'v6', 1),
 'sedan_e':     (0, .56, .56, .94, .99, 9.0, 1.05, 1.20, 6.2, .60, 1.20, 1, 0, 0, 0,   'a4',  'v8', 1),
 'sedan_f':     (1, .61, .53, .88, .92, 9.0, 1.20, 1.40, 6.4, .58, 1.10, 0, 0, 0, 0,   'm5',  'viejo', .2),
 'sedan_g':     (1, .63, .55, .95, .98, 8.5, 1.15, 1.35, 5.6, .58, 1.25, 1, 0, 0, 0,   'a4',  'v6', .9),
 'sedan_h':     (0, .52, .51, 1.05, 1.10, 7.2, 1.45, 1.60, 3.6, .56, 1.45, 1, 1, 1, .35, 'm6s', 'deportivo', .8),
 'sedan_i':     (0, .54, .53, .88, .94, 9.0, 1.15, 1.30, 6.4, .62, 1.10, 0, 0, 0, 0,   'm5r', 'viejo', .5),
 'familiar_a':  (0, .53, .55, .90, .96, 9.0, 1.15, 1.40, 6.2, .62, 1.15, 1, 0, 0, 0,   'm5r', 'viejo', .6),
 'familiar_b':  (0, .55, .54, .82, .88, 10., 1.20, 1.40, 7.2, .64, 1.00, 0, 0, 0, 0,   'm4',  'viejo', 0),
 'suv_a':       (1, .59, .62, .97, 1.00, 8.2, 1.25, 1.40, 5.4, .58, 1.35, 1, 1, 1, 0,  'm5',  'aspirado', 1),
 'suv_b':       (.5, .52, .76, .88, .92, 9.5, 1.30, 1.45, 6.2, .60, 1.20, 1, 1, 0, 0,  'm5r', 'diesel', .9),
 'suv_c':       (.5, .52, .72, .80, .85, 10., 1.45, 1.60, 7.0, .62, 1.00, 0, 0, 0, 0,  'm4',  'viejo', 0),
 'taxi_a':      (0, .56, .56, .94, .99, 9.0, 1.05, 1.25, 6.0, .60, 1.20, 1, 0, 0, 0,   'a4',  'v8', 1),
 'deportivo_a': (0, .53, .48, 1.02, 1.08, 7.2, 1.50, 1.60, 3.8, .60, 1.35, 1, 0, 0, .3, 'm5r', 'deportivo', .6),
 'deportivo_b': (.5, .58, .50, 1.09, 1.12, 7.0, 1.65, 1.75, 3.1, .55, 1.50, 1, 0, 0, .5, 'm6s', 'turbo_dep', .8),
 'clasico_a':   (0, .42, .50, .78, .92, 10., 1.25, 1.45, 6.6, .72, .95, 0, 0, 0, 0,    'm4',  'viejo', 0),
 'clasico_b':   (0, .56, .55, .88, .94, 9.5, 1.05, 1.20, 7.0, .62, 1.05, 0, 0, 0, 0,   'a4',  'v6', .8),
 'clasico_c':   (0, .57, .56, .84, .90, 10., .95, 1.10, 8.0, .63, 1.00, 0, 0, 0, 0,    'a3',  'v8', 1),
 'clasico_d':   (0, .55, .54, .85, .91, 9.5, 1.10, 1.30, 7.0, .63, 1.05, 0, 0, 0, 0,   'm4',  'viejo', .3),
 'pickup_a':    (0, .58, .68, .89, .95, 9.0, 1.30, 1.65, 5.8, .60, 1.15, 1, 0, 0, 0,   'm5r', 'diesel', .8),
 'pickup_b':    (1, .62, .54, .93, .95, 8.5, 1.30, 1.65, 5.2, .57, 1.20, 1, 0, 0, 0,   'm5',  'aspirado', .8),
 'furgo_a':     (1, .60, .78, .94, .97, 8.5, 1.30, 1.55, 5.4, .57, 1.25, 1, 1, 1, 0,   'm6f', 'diesel', 1),
 'furgo_b':     (0, .54, .98, .90, .95, 9.0, 1.35, 1.65, 5.0, .60, 1.15, 1, 1, 1, 0,   'm6f', 'diesel', 1),
 'furgo_c':     (0, .50, .60, .80, .88, 10., 1.30, 1.55, 6.6, .66, .95, 0, 0, 0, 0,    'm4',  'viejo', 0),
 'furgo_d':     (1, .58, .84, .94, .97, 8.5, 1.30, 1.55, 5.4, .57, 1.25, 1, 1, 1, 0,   'a6',  'diesel', 1),
}
# suspensión adelante y atrás: m McPherson, t trapecios, b barra de torsión, r eje rígido. La caída y lo demás salen de ahí
SUSP = {
 'hatch_a': 'mb', 'hatch_b': 'mb', 'hatch_c': 'mt', 'sedan_a': 'mb', 'sedan_b': 'tt', 'sedan_c': 'mt', 'sedan_d': 'tt', 'sedan_e': 'tr', 'sedan_f': 'mb',
 'sedan_g': 'mb', 'sedan_h': 'mt', 'sedan_i': 'mr', 'familiar_a': 'mr', 'familiar_b': 'tr', 'suv_a': 'mb', 'suv_b': 'tr', 'suv_c': 'rr', 'taxi_a': 'tr',
 'deportivo_a': 'mt', 'deportivo_b': 'mm', 'clasico_a': 'tt', 'clasico_b': 'tr', 'clasico_c': 'tr', 'clasico_d': 'tr', 'pickup_a': 'tr', 'pickup_b': 'mb',
 'furgo_a': 'mb', 'furgo_b': 'mr', 'furgo_c': 'tr', 'furgo_d': 'mb',
}
CAIDA = {'m': -.7, 't': -.9, 'b': -1.3, 'r': 0.0}
TURBO = {'turbo': (.40, .45), 'turbo_dep': (.45, .60), 'diesel': (.45, .55)}
def main():
    out = ["Feditor, física de los coches propios (tools/own_cars/fisica.py; las fuentes están ahí). Se puede retocar a mano.",
           "Un renglón 'fisica' por coche y otro 'caja': tipo, segundos sin tracción al cambiar, desarrollo final, marcha atrás y las marchas",
           "fisica archivo traccion_del peso_del cdg agarre_del agarre_tras pico_grados suspension_hz_del suspension_hz_tras rolido_g rolido_del freno_g ABS TC ESP autoblocante asistencia cda",
           "chasis archivo suspensiones caida_del caida_tras alza_del_m2 alza_tras_m2 turbo demora_turbo bloqueo_frenando precarga_Nm acople_central mejor_temperatura presion_bar",
           "motor archivo Nm rpm_par rpm_potencia ralenti corte volante"]
    for l in open(os.path.join(DIR, 'catalogo.txt'), encoding='utf-8'):
        if not l.startswith('coche '):
            continue
        w = l.split()
        f = w[1][:-4]
        r, m, kw, top = float(w[8]), float(w[9]), float(w[10]), float(w[11]) / 3.6
        t = T[f]
        caja, motor = t[15], t[16]
        rp, mas, rt, ral, corte, vol = MOTOR[motor]
        nm = kw * 9549.3 / rp * mas
        ruedas = kw * 1000 * 0.9
        roce = 0.011 * (1 + (top / 44.4) ** 2) * m * 9.81
        cda = (ruedas / top - roce) / (0.602 * top * top)
        g = CAJAS[caja]
        final = rp * math.tau / 60 / (top / r) / g[-1 - SOBRA[caja]]
        out.append('fisica %s %g %g %g %g %g %g %g %g %g %g %g %d %d %d %g %g %.3f' % ((w[1],) + t[:14] + (t[14], t[17], cda)) )
        out.append('motor %s %.0f %d %d %d %d %g' % (w[1], nm, rt, rp, ral, corte, vol))
        depo = f in ('sedan_h', 'deportivo_a', 'deportivo_b')
        sus = SUSP[f]
        tur = TURBO.get(motor, (0, .5))
        alza = (.02, -.03) if f == 'deportivo_b' else (.04, .04) if depo else (.12, .18) if f.startswith(('clasico', 'furgo', 'suv', 'pickup')) else (.08, .13)
        grados = [CAIDA[c] - (.6 if depo else 0) for c in sus]
        out.append('chasis %s %s %g %g %g %g %g %g %g %g %g %g %g' % (w[1], sus, grados[0], grados[1], alza[0], alza[1], tur[0], tur[1], t[14] * .55, 60 * t[14],
                   (.35 if depo else .25) if 0 < t[0] < 1 else 0, 75 if depo else 62, 2.2 + (max(0, m - 1300) / 1000) * .5))
        out.append('caja %s %s %g %.3f %.2f %s' % (w[1], {'m': 'manual', 'a': 'convertidor', 'd': 'doble'}[caja[0]], CAMBIO[caja[0]], final, g[0] * 0.95, ' '.join('%g' % x for x in g)))
    open(os.path.join(DIR, 'fisica.txt'), 'w', encoding='utf-8', newline='\n').write('\n'.join(out) + '\n')
if __name__ == '__main__':
    main()
