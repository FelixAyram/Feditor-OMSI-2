"""The sounds of a bus brushing through a tree, cut out of one recording (it is not kept here):
"Rustling leaves" by Gravity Sound, CC BY 4.0
https://commons.wikimedia.org/wiki/File:Rustling_leaves_(Gravity_Sound).wav

python make_leaf_sounds.py <the .wav, 24 bit> <assets/editor_sfx>
leaves_brush.wav: a loop, evened out; leaves_hit.wav, leaves_snap.wav: the first touch and a branch giving way."""
import struct
import sys
import wave

import numpy as np

SR = 44100


def read(path):
    d = open(path, "rb").read()
    i, fmt, raw = 12, None, b""
    while i < len(d) - 8:
        k, n = d[i:i + 4], struct.unpack("<I", d[i + 4:i + 8])[0]
        if k == b"fmt ":
            fmt = struct.unpack("<HHIIHH", d[i + 8:i + 24])
        if k == b"data":
            raw = d[i + 8:i + 8 + n]
            break
        i += 8 + n + (n & 1)
    assert fmt and fmt[2] == SR and fmt[5] == 24
    a = np.frombuffer(raw[:len(raw) // 3 * 3], np.uint8).reshape(-1, 3).astype(np.int32)
    v = ((a[:, 0] | a[:, 1] << 8 | a[:, 2] << 16) << 8) >> 8
    return v.reshape(-1, fmt[1]).mean(1) / 8388608.0


def high_pass(x, hz):  # (the rumble under the leaves is the microphone's)
    f = np.fft.rfft(x)
    q = np.fft.rfftfreq(len(x), 1 / SR) / hz
    return np.fft.irfft(f * q ** 4 / (1 + q ** 4), len(x))


def even(x, window):  # its loudness made the same all along, the single cracks held back
    n = int(window * SR)
    p = np.convolve(x * x, np.hanning(n) / np.hanning(n).sum(), "same")
    y = x / np.sqrt(p + 1e-7)
    return np.tanh(y / 3.0) * 3.0


def join(parts, fade):  # one after the other and the last into the first, at equal power
    n = int(fade * SR)
    up, down = np.sin(np.linspace(0, np.pi / 2, n)), np.cos(np.linspace(0, np.pi / 2, n))
    out = parts[0].copy()
    for p in parts[1:]:
        out[-n:] = out[-n:] * down + p[:n] * up
        out = np.concatenate([out, p[n:]])
    out[:n] = out[:n] * up + out[-n:] * down
    return out[:-n]


def write(path, x, peak):
    x = x / np.abs(x).max() * peak
    with wave.open(path, "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(SR)
        w.writeframes((x * 32767).astype("<i2").tobytes())


def main():
    x, to = high_pass(read(sys.argv[1]), 180.0), sys.argv[2]
    cut = lambda a, b: x[int(a * SR):int(b * SR)]
    write(to + "/leaves_brush.wav", join([even(cut(a, b), 0.25) for a, b in ((5.4, 7.35), (11.6, 14.1), (8.3, 9.85))], 0.3), 0.8)
    for name, a, b in (("leaves_hit", 9.2, 9.85), ("leaves_snap", 15.7, 16.2)):
        s = cut(a, b).copy()
        n = len(s)
        s *= np.minimum(1.0, np.arange(n) / (0.006 * SR)) * np.minimum(1.0, (n - np.arange(n)) / (0.6 * n)) ** 1.5
        write(to + "/" + name + ".wav", np.tanh(s / np.abs(s).max() * 2.5), 0.85)


main()
