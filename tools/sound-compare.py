"""Compares the sounds in <folder>/old and <folder>/new (tools/sound-compare.sh). The largest difference of a single sample, and in
dB how far the loudness of 0.1 s pieces is apart: typical, in quiet parts (-60 to -35 dB) and at worst (above -60 dB)."""
import glob
import os
import sys

import numpy as np


def read(path):
    data = open(path, "rb").read()
    start = data.index(b"data") + 8
    return np.frombuffer(data[start:start + (len(data) - start) // 8 * 8], np.float32).astype(float).reshape(-1, 2)


def loudness(x, piece=4800):
    n = len(x) // piece
    return 10 * np.log10((x[:n * piece].reshape(n, -1) ** 2).mean(1) + 1e-12)


print(os.path.basename(sys.argv[1]))
for path in sorted(glob.glob(sys.argv[1] + "/old/*.wav")):
    a, b = read(path), read(os.path.join(sys.argv[1], "new", os.path.basename(path)))
    n = min(len(a), len(b))
    apart = np.abs(a[:n] - b[:n]).max()
    la, lb = loudness(a[:n]), loudness(b[:n])
    heard, quiet = la > -60, (la > -60) & (la < -35)
    typical = lambda which: np.sqrt(((lb - la)[which] ** 2).mean()) if which.any() else 0
    print(f"  {os.path.basename(path)[:-4]:24} {n / 48000:5.1f} s ({(len(b) - len(a)) / 48:+.0f} ms)  one sample at most {apart:.6f}  typical {typical(heard):5.2f} dB, "
          f"quiet {typical(quiet):5.2f} dB, mean {(lb - la)[heard].mean():+5.2f}, worst {np.abs(lb - la)[heard].max():5.2f} dB")
