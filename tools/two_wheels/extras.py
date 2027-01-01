"""Script, variables y sonidos (sintetizados) de assets/two_wheels."""
import hashlib, os, sys, wave
import numpy as np
SAL = sys.argv[1]
VARS = "nivel ver_piernas ver_marcha ver_pie inclina contra parado suelo manubrio giros pedal muslo_d canilla_d muslo_i canilla_i abre guino_L guino_R bajo_carga".split()
def txt(p, s): open(os.path.join(SAL, p), "w", encoding="cp1252", newline="\r\n").write(s)
txt("script/dosruedas_varlist.txt", "".join(f"dosruedas_{v}\n" for v in VARS))
txt("script/dosruedas.osc", """'	Motos y bicis propias del editor (Feditor)

{init}
	0 (S.L.dosruedas_inclina) (S.L.dosruedas_manubrio) (S.L.dosruedas_bajo_carga)
	1 (S.L.dosruedas_parado) (S.L.dosruedas_suelo)
	0.3 (S.L.dosruedas_giros)
	360 random (S.L.dosruedas_pedal)
{end}

{frame}
'	parada: un pie en el piso y apoyada en el. En marcha: se tumba lo que pide la curva, y un vaiven chico
	(L.L.Velocity) 1.5 <
	{if}
		1 (S.L.dosruedas_parado)
		(C.L.dosruedas_apoyo) s0
	{else}
		0 (S.L.dosruedas_parado)
		1 (L.L.Velocity) 70 / 0.8 min - (C.L.dosruedas_vaiven) * (L.S.GetTime) (C.L.dosruedas_ritmo) * sin * s1
		(L.L.A_Trans_X) 5.8 * -34 max 34 min l1 + s0
	{endif}
	(L.S.Timegap) 4.5 * 1 min s2
	l0 (L.L.dosruedas_inclina) - l2 * (L.L.dosruedas_inclina) + (S.L.dosruedas_inclina)

	(L.L.Axle_Steering_0_L) 57.3 * -14 max 14 min (S.L.dosruedas_manubrio)
'	el torso se queda mas derecho que la maquina
	1 (L.L.dosruedas_parado) - (L.L.dosruedas_inclina) * -0.16 * (L.L.dosruedas_manubrio) 0.20 * - (S.L.dosruedas_contra)

'	el nivel de detalle lo pone el editor por el alto en pantalla (0 cerca, 1, 2, 3 menos de 12 puntos; nadie lo pone: 0)
	(L.L.dosruedas_nivel) 1.5 < s7 (S.L.dosruedas_ver_piernas)
	l7 (L.L.dosruedas_parado) 0 = && (S.L.dosruedas_ver_marcha)
	l7 (L.L.dosruedas_parado) 1 = && (S.L.dosruedas_ver_pie)

'	guinos
	(L.S.GetTime) 1.45 * 1 % 0.5 < s3
	l3 (L.L.AI_Blinker_L) 0 > && (S.L.dosruedas_guino_L)
	l3 (L.L.AI_Blinker_R) 0 > && (S.L.dosruedas_guino_R)

	(C.L.dosruedas_motor) 1 =
	{if}
'		motor: las vueltas por la marcha que lleva, y cuanto le pide
		(L.S.Timegap) 5 * 1 min s4
		(L.L.Velocity) (F.L.dosruedas_giros) (L.L.Throttle) 0.18 * + s5
		l5 (L.L.dosruedas_giros) - l4 * (L.L.dosruedas_giros) + (S.L.dosruedas_giros)
		(L.L.Throttle) (L.L.dosruedas_bajo_carga) - l4 * (L.L.dosruedas_bajo_carga) + (S.L.dosruedas_bajo_carga)
	{endif}

	(C.L.dosruedas_bici) 1 =
	{if}
'		pedalea cuando empuja; cuesta abajo o frenando deja los pies quietos
		(L.L.Velocity) 2 > (L.L.Throttle) 0.01 > &&
		{if}
			(L.L.dosruedas_pedal) (L.L.Velocity) 17 * (L.S.Timegap) * + 360 % (S.L.dosruedas_pedal)
		{endif}
		(L.L.dosruedas_pedal) (F.L.dosruedas_muslo) (S.L.dosruedas_muslo_d)
		(L.L.dosruedas_pedal) (F.L.dosruedas_canilla) (S.L.dosruedas_canilla_d)
'		la izquierda va del pedal al piso, y vuelve, de a poco
		(L.L.dosruedas_parado) (L.L.dosruedas_suelo) - l2 * (L.L.dosruedas_suelo) + (S.L.dosruedas_suelo)
		(L.L.dosruedas_suelo) (C.L.dosruedas_piso_abre) * (S.L.dosruedas_abre)
		(L.L.dosruedas_pedal) 180 + 360 % s6
		l6 (F.L.dosruedas_muslo) s5
		(C.L.dosruedas_piso_muslo) l5 - (L.L.dosruedas_suelo) * l5 + (S.L.dosruedas_muslo_i)
		l6 (F.L.dosruedas_canilla) s5
		(C.L.dosruedas_piso_canilla) l5 - (L.L.dosruedas_suelo) * l5 + (S.L.dosruedas_canilla_i)
	{endif}
{end}
""")
SR = 22050; rng = np.random.default_rng(7)
def guarda(n, x, pico=0.8):
    x = x / np.abs(x).max() * pico
    with wave.open(os.path.join(SAL, "sound", n), "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((x * 32767).astype("<i2").tobytes())
def filtra(x, fc, q=0.9, clase="bp"):
    """por la FFT, circular: el lazo cierra solo"""
    F = np.fft.rfft(x); f = np.fft.rfftfreq(len(x), 1 / SR) + 1e-6; r = f / fc
    H = {"bp": 1 / np.sqrt(1 + (q * (r - 1 / r)) ** 2), "lp": 1 / np.sqrt(1 + r ** 6), "hp": r ** 3 / np.sqrt(1 + r ** 6)}[clase]
    return np.fft.irfft(F * H, len(x))
def motor(fe, seg, tonos, ruido, corte):
    """un cilindro: una explosion por cada dos vueltas, a fe por segundo, un numero entero de veces en el lazo"""
    n = int(round(fe * seg)); L = int(round(n / fe * SR)); x = np.zeros(L); t = np.arange(int(SR / fe * 3)) / SR
    for k in range(n):
        a = 1 + rng.normal(0, 0.05); at = int((k + rng.normal(0, 0.006)) * L / n)
        g = sum(q * np.exp(-t * d) * np.sin(2 * np.pi * f * t) for f, d, q in tonos) + ruido * np.exp(-t * 90) * rng.normal(0, 1, len(t))
        np.add.at(x, (at + np.arange(len(t))) % L, a * g)
    mec = np.sin(2 * np.pi * (round(fe * 26 * L / SR) / (L / SR)) * np.arange(L) / SR) * 0.03 * np.abs(x).max()
    return filtra(x + mec, corte, clase="lp")
# a giros = 1 las dos suenan a la velocidad de la grabacion
guarda("moto_marcha.wav", motor(46, 1.6, [(92, 38, 1.0), (184, 55, 0.55), (410, 90, 0.35), (830, 140, 0.16)], 0.16, 3600))
guarda("moto_ralenti.wav", motor(36, 1.6, [(78, 34, 1.0), (165, 60, 0.5), (340, 95, 0.22)], 0.10, 1900))
guarda("scooter_marcha.wav", motor(58, 1.4, [(116, 60, 0.9), (240, 80, 0.6), (620, 120, 0.4), (1300, 160, 0.2)], 0.14, 4600), 0.7)
guarda("scooter_ralenti.wav", motor(42, 1.6, [(96, 48, 1.0), (210, 70, 0.5), (520, 110, 0.22)], 0.10, 2400), 0.7)
t = np.arange(int(SR * 0.55)) / SR; env = np.minimum(1, t / 0.012) * np.minimum(1, (0.55 - t) / 0.04)
b = lambda f: np.tanh(2.4 * np.sin(2 * np.pi * f * t + 0.3 * np.sin(2 * np.pi * 2 * f * t)))
guarda("moto_hupe.wav", filtra((b(470) + 0.6 * b(473.5)) * env, 1500, 0.7), 0.75)
t = np.arange(int(SR * 1.1)) / SR; y = np.zeros_like(t)
for a0 in (0.0, 0.17):
    q = np.clip(t - a0, 0, None); y += (t >= a0) * sum(k * np.exp(-q * d) * np.sin(2 * np.pi * f * q) for f, d, k in ((2350, 6, 1), (3120, 8, .6), (5480, 14, .35), (7100, 20, .2)))
guarda("bici_hupe.wav", y * np.minimum(1, (1.1 - t) / 0.05), 0.6)
L = int(SR * 1.5); x = filtra(rng.normal(0, 1, L), 900, 0.8) * (1 + 0.15 * np.sin(2 * np.pi * 6 * np.arange(L) / L)); guarda("rodar.wav", x, 0.45)
x = np.zeros(L); k = 24
for i in range(k): x[int(i * L / k):][:40] += rng.normal(0, 1, 40) * np.exp(-np.arange(40) / 9.0)
guarda("bici_rueda_libre.wav", filtra(x, 4200, 0.8) + 0.02 * filtra(rng.normal(0, 1, L), 700, 0.8), 0.35)
# el monopatin: el zumbido finito del motor de la rueda, que sube con la velocidad (a 22 km/h, la velocidad de la grabacion)
x = np.arange(L) / SR; am = 1 + 0.10 * np.sin(2 * np.pi * 14 / 1.5 * x); x = am * sum(k * np.sin(2 * np.pi * round(f * 1.5) / 1.5 * x + p) for f, k, p in ((310, 1.0, 0), (620, 0.55, 1), (930, 0.22, 2), (1860, 0.16, 0.5), (3100, 0.05, 1.3)))
guarda("monopatin_motor.wav", x + 0.35 * filtra(rng.normal(0, 1, L), 1500, 1.2), 0.32)
def curva(v, q): return f"[volcurve]\n{v}\n" + "".join(f"[pnt]\n{a}\n{b}\n" for a, b in q) + "\n"
def lazo(f, var, ref, vol, z, rango, *c): return f"[loopsound]\n{f}\n{SR}\n{var}\n{ref}\n{vol}\n\n[3d]\n0\n0\n{z}\n{rango}\n\n" + "".join(c)
for p in ("moto", "scooter"):
    txt(f"sound/{p}.cfg", "Sonidos propios del editor (Feditor), sintetizados\n\n"
        + lazo(f"{p}_marcha.wav", "dosruedas_giros", 1, 0.9 if p == "moto" else 0.7, 0.4, 7, curva("dosruedas_giros", [(0.36, 0), (0.55, 0.55), (1.0, 0.9), (1.25, 1)]), curva("dosruedas_bajo_carga", [(0, 0.55), (0.3, 0.8), (1, 1)]))
        + lazo(f"{p}_ralenti.wav", "dosruedas_giros", 0.33, 0.55, 0.4, 5, curva("dosruedas_giros", [(0.30, 1), (0.40, 0.9), (0.58, 0)]))
        + lazo("rodar.wav", "Velocity", 45, 0.45, 0, 4, curva("Velocity", [(0, 0), (15, 0.1), (50, 0.6), (90, 1)]))
        + f"[sound]\n{p if p == 'moto' else 'moto'}_hupe.wav\n1\n\n[3d]\n0\n0.5\n0.8\n12\n\n[trigger]\nev_AI_Horn\n")
txt("sound/bici.cfg", "Sonidos propios del editor (Feditor), sintetizados\n\n" + lazo("bici_rueda_libre.wav", "Velocity", 16, 0.35, 0.3, 3, curva("Velocity", [(0, 0), (4, 0.2), (15, 1)]))
    + lazo("rodar.wav", "Velocity", 30, 0.2, 0, 3, curva("Velocity", [(0, 0), (8, 0.2), (25, 1)])) + "[sound]\nbici_hupe.wav\n1\n\n[3d]\n0\n0.4\n1.0\n8\n\n[trigger]\nev_AI_Horn\n")
txt("sound/monopatin.cfg", "Sonidos propios del editor (Feditor), sintetizados\n\n" + lazo("monopatin_motor.wav", "Velocity", 22, 0.30, 0.2, 3, curva("Velocity", [(0, 0), (3, 0.35), (12, 0.8), (25, 1)]))
    + lazo("rodar.wav", "Velocity", 26, 0.30, 0, 3, curva("Velocity", [(0, 0), (6, 0.25), (25, 1)])) + "[sound]\nbici_hupe.wav\n1\n\n[3d]\n0\n0.4\n1.0\n8\n\n[trigger]\nev_AI_Horn\n")
print(sorted((f, os.path.getsize(os.path.join(SAL, "sound", f))) for f in os.listdir(os.path.join(SAL, "sound"))))

# version.txt, lo ultimo: de que se compone el juego de archivos ("+", que contiene, largo, ruta) y lo que versiones de antes
# pusieron y ya no esta ("-", ruta; viejos.txt las junta todas). two_wheels.rs renueva con esto lo instalado en el juego.
aca = os.path.dirname(os.path.abspath(__file__)); hay = sorted(os.path.relpath(os.path.join(d, f), SAL).replace(os.sep, "/") for d, _, fs in os.walk(SAL) for f in fs if f != "version.txt")
lee = lambda f: open(os.path.join(SAL, f), "rb").read(); viejos = {x.strip() for x in open(os.path.join(aca, "viejos.txt"), encoding="utf-8") if x.strip()}
with open(os.path.join(SAL, "version.txt"), "w", encoding="ascii", newline="\n") as v:
    v.write("Feditor, dos ruedas: archivos propios del editor (tools/two_wheels)\n" + "".join(f"+ {hashlib.md5(lee(f)).hexdigest()[:16]} {len(lee(f))} {f}\n" for f in hay) + "".join(f"- {f}\n" for f in sorted(viejos - set(hay))))
open(os.path.join(aca, "viejos.txt"), "w", encoding="utf-8", newline="\n").write("".join(f + "\n" for f in sorted(viejos | set(hay))))
