#!/usr/bin/env python3
"""The sounds of the game's phone, made from nothing: no recording and no sound of any maker is used.

    python tools/phone_sounds/make_phone_sounds.py [folder]      (default: assets/editor_sfx)

Close and soft, as heard with the ear beside it: a dull body, very little above 6 kHz, no hard edge at the start and a
short breath of a small room after it. Only Python's own library; always the same files (fixed seeds).
"""
import math
import random
import struct
import sys
import wave
from pathlib import Path

SR = 44100
TAU = 2 * math.pi


def silence(sec):
    return [0.0] * int(sec * SR)


def noise(n, seed):
    r = random.Random(seed)
    return [r.uniform(-1, 1) for _ in range(n)]


def biquad(x, kind, f, q=0.707):
    """Low, high or band pass (RBJ)."""
    w = TAU * f / SR
    c, a = math.cos(w), math.sin(w) / (2 * q)
    if kind == "low":
        b0, b1, b2 = (1 - c) / 2, 1 - c, (1 - c) / 2
    elif kind == "high":
        b0, b1, b2 = (1 + c) / 2, -(1 + c), (1 + c) / 2
    else:
        b0, b1, b2 = a, 0.0, -a
    a0, a1, a2 = 1 + a, -2 * c, 1 - a
    x1 = x2 = y1 = y2 = 0.0
    out = []
    for v in x:
        y = (b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0
        x2, x1, y2, y1 = x1, v, y1, y
        out.append(y)
    return out


def add(to, what, at=0.0, gain=1.0):
    i0 = int(at * SR)
    for i, v in enumerate(what):
        if i0 + i < len(to):
            to[i0 + i] += v * gain


def grain(sec, f, q, attack, decay, seed):
    """A touch of skin: band-passed noise that swells in `attack` s and dies away."""
    n = int(sec * SR)
    x = biquad(noise(n, seed), "band", f, q)
    return [v * (1 - math.exp(-i / SR / attack)) * math.exp(-i / SR / decay) for i, v in enumerate(x)]


def tone(sec, f0, f1, attack, decay, partials=((1, 1.0),)):
    n = int(sec * SR)
    out, ph = [], 0.0
    for i in range(n):
        t = i / SR
        ph += TAU * (f1 + (f0 - f1) * math.exp(-t / 0.03)) / SR
        env = (1 - math.exp(-t / attack)) * math.exp(-t / decay)
        out.append(env * sum(g * math.sin(ph * m) * math.exp(-t * (m - 1) * 9) for m, g in partials))
    return out


def room(x, wet, seed):
    """A small soft room, a little different in each ear."""
    def ear(s):
        r = random.Random(s)
        taps = [(int(SR * (0.004 + 0.055 * r.random())), r.uniform(-1, 1)) for _ in range(26)]
        out = [0.0] * len(x)
        for d, g in taps:
            g *= wet * math.exp(-d / SR / 0.022) / 3
            for i in range(d, len(x)):
                out[i] += x[i - d] * g
        out = biquad(out, "low", 3200)
        return [a + b for a, b in zip(x, out)]
    return ear(seed), ear(seed + 1)


def save(path, x, peak_db, wet=0.7, seed=1):
    x = biquad(biquad(x, "low", 7500), "high", 60)
    left, right = room(x, wet, seed)
    peak = max(max(map(abs, left)), max(map(abs, right)), 1e-9)
    g = 10 ** (peak_db / 20) / peak
    n, fade = len(left), int(0.012 * SR)
    data = bytearray()
    for i in range(n):
        k = g * min(1.0, i / 24) * min(1.0, (n - 1 - i) / fade)
        for v in (left[i], right[i]):
            data += struct.pack("<h", int(max(-1.0, min(1.0, v * k)) * 32767))
    with wave.open(str(path), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(data))
    print(f"{path.name}: {n / SR:.2f} s, peak {peak_db} dB")


def tap():
    x = silence(0.16)
    add(x, tone(0.12, 210, 128, 0.0016, 0.020), 0, 0.9)          # the pad of the finger
    add(x, grain(0.10, 1500, 0.8, 0.0008, 0.010, 11), 0, 1.5)     # skin on the glass
    add(x, grain(0.12, 3400, 1.1, 0.0020, 0.006, 12), 0.002, 0.5)
    return x


def key():
    x = silence(0.13)
    add(x, tone(0.10, 330, 235, 0.0010, 0.012), 0, 0.6)
    add(x, grain(0.08, 2300, 1.0, 0.0006, 0.007, 21), 0, 1.5)
    add(x, grain(0.06, 1200, 1.2, 0.0010, 0.008, 22), 0.026, 0.5)  # and up again
    return x


def slide():
    n = int(0.34 * SR)
    a, b = biquad(noise(n, 31), "band", 900, 0.6), biquad(noise(n, 32), "band", 2600, 0.7)
    x = []
    for i in range(n):
        u = i / n
        swell = math.sin(math.pi * u ** 0.7) ** 2
        x.append(swell * (a[i] * (1 - u) + b[i] * 0.55 * u) * (1 + 0.18 * math.sin(TAU * 23 * i / SR)))
    return x


def notice():
    x = silence(1.15)
    wood = ((1, 1.0), (2.76, 0.16), (5.4, 0.04))
    for at, f, g in ((0.0, 523.25, 0.8), (0.13, 659.26, 0.7), (0.27, 587.33, 0.55)):  # three soft bars of wood
        add(x, tone(0.85, f * 1.004, f, 0.006, 0.20, wood), at, g)
        add(x, grain(0.05, 1300, 0.9, 0.001, 0.008, int(f)), at, 0.35)
    return x


def lock():
    x = silence(0.24)
    add(x, tone(0.10, 170, 96, 0.0014, 0.022), 0, 0.9)
    add(x, grain(0.07, 1100, 1.0, 0.0008, 0.009, 41), 0, 1.3)
    add(x, tone(0.10, 240, 150, 0.0012, 0.016), 0.062, 0.6)
    add(x, grain(0.06, 2000, 1.1, 0.0008, 0.007, 42), 0.062, 0.9)
    return x


def main():
    here = Path(__file__).resolve().parents[2]
    to = Path(sys.argv[1]) if len(sys.argv) > 1 else here / "assets" / "editor_sfx"
    to.mkdir(parents=True, exist_ok=True)
    save(to / "phone_tap.wav", tap(), -9, 0.6, 101)
    save(to / "phone_key.wav", key(), -12, 0.5, 103)
    save(to / "phone_slide.wav", slide(), -15, 0.8, 105)
    save(to / "phone_notice.wav", notice(), -9, 1.0, 107)
    save(to / "phone_lock.wav", lock(), -9, 0.7, 109)


if __name__ == "__main__":
    main()
