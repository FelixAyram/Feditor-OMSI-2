#!/usr/bin/env python3
"""The sounds of the refuse lorry and of the bags, made from nothing: no recording and no sound of any maker is used.

    python tools/refuse_sounds/make_refuse_sounds.py [folder]      (default: assets/editor_sfx)

A hydraulic pump under load (its piston tone and what comes above it), oil through a valve, plastic and iron knocked
against iron, rubbish falling. numpy and scipy; always the same files (fixed seeds).
"""
import sys
import wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfilt

SR = 44100


def t_of(sec):
    return np.arange(int(sec * SR)) / SR


def band(x, lo, hi, order=2):
    return sosfilt(butter(order, [lo / (SR / 2), min(hi / (SR / 2), 0.99)], "band", output="sos"), x)


def noise(n, seed):
    return np.random.default_rng(seed).uniform(-1, 1, n)


def ramp(t, up, down):
    return np.clip(t / up, 0, 1) * np.clip((t[-1] - t) / down, 0, 1)


def slow(n, seed, hz):
    """What wanders between -1 and 1, `hz` times a second."""
    r = np.random.default_rng(seed)
    k = int(n / SR * hz) + 4
    return np.interp(np.arange(n) / SR * hz, np.arange(k), r.uniform(-1, 1, k))


def pump(sec, f, load, seed):
    """A gear pump: nine teeth over the shaft's turn, uneven, louder and lower the more it lifts (load: over the time)."""
    t = t_of(sec)
    n = len(t)
    hz = f * (1 - 0.07 * load) * (1 + 0.006 * slow(n, seed, 7))
    ph = 2 * np.pi * np.cumsum(hz) / SR
    x = sum(g * np.sin(ph * m + p) for m, g, p in ((1, 0.5, 0), (2, 0.8, 1.1), (3, 0.7, 0.4), (4, 0.5, 2.0), (6, 0.34, 0.9), (9, 0.2, 1.7), (13, 0.1, 0.2)))
    x *= 1 + 0.22 * np.sin(ph / 9) + 0.08 * slow(n, seed + 1, 23)
    whine = np.sin(ph * 9.02) * 0.10 * (0.4 + load)
    return (x * 0.5 + whine) * (0.55 + 0.45 * load)


def oil(sec, seed, lo=700, hi=4200):
    n = int(sec * SR)
    return band(noise(n, seed), lo, hi) * (0.7 + 0.3 * slow(n, seed + 1, 11))


def hit(sec, modes, seed, dull=2600):
    """Something struck: its own tones, each dying at its pace, and the blow itself."""
    t = t_of(sec)
    r = np.random.default_rng(seed)
    x = sum(g * np.sin(2 * np.pi * f * t + r.uniform(0, 6.28)) * np.exp(-t / d) for f, d, g in modes)
    return x + band(noise(len(t), seed + 1), 90, dull) * np.exp(-t / 0.018) * 1.6


def put(to, what, at, gain=1.0):
    i = int(at * SR)
    n = min(len(what), len(to) - i)
    if n > 0:
        to[i:i + n] += what[:n] * gain


def rubbish(sec, seed, many, lo=200, hi=3800):
    """Bags, cans and boxes sliding down: many small blows, thinner towards the end, over a rustle."""
    r = np.random.default_rng(seed)
    n = int(sec * SR)
    t = t_of(sec)
    x = band(noise(n, seed + 7), lo, hi) * np.exp(-t / (sec * 0.35)) * (0.25 + 0.25 * np.abs(slow(n, seed + 8, 17)))
    for _ in range(many):
        at = sec * 0.75 * r.random() ** 1.6
        f = r.uniform(120, 900)
        put(x, hit(0.12, ((f, 0.02, 0.6), (f * 2.3, 0.010, 0.3)), int(r.integers(1 << 30)), 3000), at, r.uniform(0.08, 0.34))
    return x


IRON = ((78, 0.14, 0.7), (143, 0.11, 0.7), (236, 0.10, 0.7), (417, 0.08, 0.55), (705, 0.06, 0.4), (1190, 0.045, 0.22))
TUB = ((112, 0.06, 0.7), (187, 0.05, 0.7), (331, 0.04, 0.6), (520, 0.03, 0.4), (910, 0.02, 0.2))


def lift(sec=2.95):
    t = t_of(sec)
    load = np.interp(t, (0, 0.18, 1.6, sec), (0.1, 0.85, 1.0, 0.45))
    x = pump(sec, 96, load, 11) + 0.75 * oil(sec, 12) * load
    x *= ramp(t, 0.09, 0.16)
    put(x, hit(0.3, IRON, 13), 0.02, 0.30)  # it takes the weight
    put(x, hit(0.25, IRON, 14), sec - 0.22, 0.22)
    return x


def down(sec=2.5):
    t = t_of(sec)
    load = np.interp(t, (0, 0.2, 2.0, sec), (0.0, 0.25, 0.2, 0.0))
    x = 0.55 * pump(sec, 84, load, 21) + 1.0 * oil(sec, 22, 900, 5200) * np.interp(t, (0, 0.12, 1.9, sec), (0, 1, 0.8, 0))
    x *= ramp(t, 0.05, 0.1)
    put(x, hit(0.35, TUB, 23), sec - 0.36, 0.55)
    return x


def knock(sec=1.75):
    x = np.zeros(int(sec * SR))
    for k, at in enumerate((0.0, 0.45, 0.90)):
        put(x, hit(0.5, IRON, 31 + k), at, 0.95 - 0.12 * k)
        put(x, hit(0.35, TUB, 41 + k), at + 0.012, 0.8 - 0.1 * k)
    put(x, rubbish(1.5, 51, 46), 0.05, 1.5)
    return x


def press(sec=6.3):
    t = t_of(sec)
    # (the plate down, the shovel in, up under load, open again: as mod_refuse moves them)
    load = np.interp(t, (0, 0.2, 1.4, 1.6, 2.8, 3.1, 4.2, 4.6, 4.9, 6.1, sec), (0.1, 0.3, 0.35, 0.7, 1.0, 0.9, 1.0, 0.4, 0.3, 0.25, 0))
    x = pump(sec, 88, load, 61) + 0.8 * oil(sec, 62) * load
    x *= ramp(t, 0.12, 0.2)
    crush = rubbish(2.3, 63, 60, 150, 2600)
    put(x, crush, 1.7, 1.1)
    for at in (1.45, 2.95, 4.65, 6.05):
        put(x, hit(0.4, IRON, 70 + int(at * 10)), at, 0.4)
    return x


def bag(sec, seed, thud):
    t = t_of(sec)
    x = np.sin(2 * np.pi * (62 + 46 * np.exp(-t / 0.02)) * t) * np.exp(-t / 0.035) * thud * 0.45
    x += band(noise(len(t), seed), 1500, 6500) * np.exp(-t / 0.065) * (0.9 + 0.8 * np.abs(slow(len(t), seed + 1, 60)))  # its film
    x += band(noise(len(t), seed + 2), 160, 900) * np.exp(-t / 0.045) * 1.6
    return x


def bag_in():
    x = np.zeros(int(0.9 * SR))
    put(x, hit(0.6, ((96, 0.10, 0.6), (171, 0.09, 0.6), (289, 0.07, 0.5), (530, 0.05, 0.3)), 81, 1800), 0, 0.7)
    put(x, bag(0.4, 82, 0.8), 0.004, 0.8)
    put(x, rubbish(0.6, 83, 9), 0.08, 0.6)
    return x


def save(path, x, peak_db, seed):
    """In the street: a few soft answers from the walls, a little different in each ear."""
    x = band(x, 45, 9000, 1)
    ears = []
    for s in (seed, seed + 1):
        r = np.random.default_rng(s)
        y = np.concatenate([x, np.zeros(int(0.16 * SR))])
        for _ in range(14):
            d = 0.012 + 0.13 * r.random()
            i = int(d * SR)
            y[i:i + len(x)] += x[: len(y) - i] * r.uniform(-0.16, 0.16) * np.exp(-d / 0.06)
        ears.append(y)
    z = np.stack(ears, 1)
    z = np.tanh(z / np.abs(z).max() * 1.4) / np.tanh(1.4) * 10 ** (peak_db / 20)
    z[: 40] *= np.linspace(0, 1, 40)[:, None]
    z[-600:] *= np.linspace(1, 0, 600)[:, None]
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((z * 32767).astype("<i2").tobytes())
    print(f"{path.name}: {len(z) / SR:.2f} s, peak {peak_db} dB, rms {20 * np.log10(np.sqrt((z ** 2).mean())):.1f} dB")


def main():
    to = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "assets" / "editor_sfx"
    to.mkdir(parents=True, exist_ok=True)
    save(to / "refuse_lift.wav", lift(), -8, 1)
    save(to / "refuse_down.wav", down(), -10, 3)
    save(to / "refuse_knock.wav", knock(), -4, 5)
    save(to / "refuse_press.wav", press(), -8, 7)
    save(to / "bag_soft.wav", bag(0.35, 91, 1.0), -8, 9)
    save(to / "bag_in.wav", bag_in(), -5, 11)


if __name__ == "__main__":
    main()
