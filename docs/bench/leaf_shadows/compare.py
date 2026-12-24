#!/usr/bin/env python3
"""Compares stills of docs/bench/leaf_shadows: compare.py EXACT.png OTHER.png [CROP.png]

Prints the pixels that differ, the mean brightness change, the PSNR, and the largest change left after a 3 x 3 mean (a
moved edge survives it, single pixel noise does not). CROP.png gets the busiest 160 x 120 pixels of both, side by side,
and their difference times 8.
"""
import sys

import numpy as np
from PIL import Image

a, b = (np.asarray(Image.open(p).convert("RGB"), dtype=np.float32) for p in sys.argv[1:3])
d = b - a
grey = np.abs(d).max(axis=2)
mse = float((d**2).mean())
psnr = 10 * np.log10(255.0**2 / mse) if mse > 0 else float("inf")
box = np.stack([np.roll(np.roll(d.mean(axis=2), i, 0), j, 1) for i in (-1, 0, 1) for j in (-1, 0, 1)]).mean(axis=0)
print(
    f"differ {100 * (grey > 0).mean():.2f}%  over 8/255 {100 * (grey > 8).mean():.3f}%  "
    f"mean {100 * d.mean() / a.mean():+.3f}%  psnr {psnr:.1f} dB  3x3 max {np.abs(box).max():.1f}/255"
)
if len(sys.argv) > 3:
    h, w = 120, 160
    best = max(
        ((y, x) for y in range(0, a.shape[0] - h + 1, 40) for x in range(0, a.shape[1] - w + 1, 40)),
        key=lambda p: grey[p[0] : p[0] + h, p[1] : p[1] + w].sum(),
    )
    cut = (slice(best[0], best[0] + h), slice(best[1], best[1] + w))
    sheet = np.concatenate([a[cut], b[cut], np.clip(np.abs(d[cut]) * 8, 0, 255)], axis=1)
    Image.fromarray(sheet.astype(np.uint8)).save(sys.argv[3])
