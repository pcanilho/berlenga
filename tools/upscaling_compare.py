#!/usr/bin/env python3
# Berlenga. Mozilla Public License 2.0 (see COPYRIGHT.txt).
"""Compares upscaled frames with the same frames drawn at twice the size (docs/bench/mobile_upscaling).

usage: upscaling_compare.py DIR MODE [MODE ...]

DIR holds <mode>_<frame>.png of each mode and reference_<frame>.png. Prints per mode:
  psnr   of the frames against the reference, in dB (higher is closer)
  crawl  how much the error of a block of 4x4 pixels changes from one frame to the next, mean of 255 (lower is steadier):
         shimmer, without the motion that belongs there; blur alone keeps a block's mean, and shows in psnr
  trail  the share of pixels, in percent, off by more than 40 of 255 (what ghosts and lost detail leave)
"""

import glob
import os
import re
import sys

import numpy as np
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(np.int16)


def blocks(error):
    height, width = error.shape[0] // 4 * 4, error.shape[1] // 4 * 4
    return error[:height, :width].reshape(height // 4, 4, width // 4, 4, 3).mean(axis=(1, 3))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    folder = sys.argv[1]
    frames = sorted(re.findall(r"_(\d+)\.png$", p)[0] for p in glob.glob(os.path.join(folder, "reference_*.png")))
    if not frames:
        sys.exit("No reference frames in " + folder)
    for mode in sys.argv[2:]:
        squares, crawl, trail = [], [], []
        last = None
        for frame in frames:
            error = load(f"{folder}/{mode}_{frame}.png") - load(f"{folder}/reference_{frame}.png")
            squares.append(np.mean(error.astype(np.float32) ** 2))
            trail.append(100.0 * np.mean(np.abs(error).max(axis=2) > 40))
            pooled = blocks(error)
            if last is not None:
                crawl.append(np.mean(np.abs(pooled - last)))
            last = pooled
        psnr = 10.0 * np.log10(255.0**2 / max(np.mean(squares), 1e-9))
        steady = np.mean(crawl) if crawl else 0.0
        print(f"{mode:16} psnr {psnr:6.2f}  crawl {steady:6.3f}  trail {np.mean(trail):6.2f}")


if __name__ == "__main__":
    main()
