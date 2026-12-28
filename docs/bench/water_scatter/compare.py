#!/usr/bin/env python3
"""Compares two outputs of main.gd: compare.py reference.bin other.bin (as in haze_ray)"""

import sys

import numpy as np


def load(path):
    head = np.fromfile(path, np.uint32, 3)
    data = np.fromfile(path, np.float32, offset=12).reshape(2, head[1], head[0], 3).astype(np.float64)
    return data[0], data[1], int(head[2])


a, a_var, a_n = load(sys.argv[1])
b, b_var, b_n = load(sys.argv[2])
error = a_var / a_n + b_var / b_n
bright = (a + b).mean(axis=2)  # both: bands by one alone would sort its noise
bands = np.quantile(bright, [0, 0.25, 0.5, 0.75, 1])
print("pixels          mean   other against it   2 standard errors   noise a frame, reference and other")
for i in range(5):
    inside = np.ones_like(bright, bool) if i == 4 else (bright >= bands[i]) & (bright <= bands[i + 1])
    mean = a[inside].mean()
    off = b[inside].mean() / mean - 1
    se = 2 * np.sqrt(error[inside].sum()) / a[inside].size / mean
    noise = [np.sqrt(v[inside].mean()) / mean for v in (a_var, b_var)]
    name = "all" if i == 4 else "quarter %d" % (i + 1)
    print(f"{name:12} {mean:8.5f}        {off:+9.4%}           {se:8.4%}   {noise[0]:.1%} {noise[1]:.1%}")
print("lowest value %.5f and %.5f" % (a.min(), b.min()))
