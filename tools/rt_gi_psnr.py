#!/usr/bin/env python3
"""Judge the ray-traced GI tier's stills (docs/bench/rt_gi) against the path-traced reference.

    tools/rt_gi_psnr.py OUT_BASE [--shots raster,tier] [--ref pt] [--crop x0,y0,x1,y1] [--strip strip.png]

OUT_BASE is the bench's --out path (stills are OUT_BASE_<shot>.png). Prints PSNR (dB) of each shot against the
reference over the whole frame and over the crop (fractions of the frame; default the room's interior), and with
--strip writes the shots and the reference side by side at 100% (the fork's parity rule: compare at full size).
"""

import argparse
import math
import os
import sys

import numpy as np
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64) / 255.0


def psnr(a, b):
    mse = float(np.mean((a - b) ** 2))
    return float("inf") if mse == 0.0 else 10.0 * math.log10(1.0 / mse)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out_base")
    ap.add_argument("--shots", default="raster,tier")
    ap.add_argument("--ref", default="pt")
    ap.add_argument("--crop", default="0.0,0.15,0.75,0.9")
    ap.add_argument("--strip", default="")
    args = ap.parse_args()

    base = os.path.splitext(args.out_base)[0]
    ref = load(f"{base}_{args.ref}.png")
    h, w = ref.shape[:2]
    c = [float(v) for v in args.crop.split(",")]
    x0, y0, x1, y1 = int(c[0] * w), int(c[1] * h), int(c[2] * w), int(c[3] * h)
    images = []
    for shot in args.shots.split(","):
        img = load(f"{base}_{shot}.png")
        if img.shape != ref.shape:
            print(f"RT_GI_PSNR {shot}: size {img.shape} differs from the reference {ref.shape}")
            return 1
        images.append(img)
        print(f"RT_GI_PSNR {shot} vs {args.ref}: frame {psnr(img, ref):.2f} dB, interior {psnr(img[y0:y1, x0:x1], ref[y0:y1, x0:x1]):.2f} dB")
    if args.strip:
        strip = np.concatenate(images + [ref], axis=1)
        Image.fromarray((np.clip(strip, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)).save(args.strip)
        print(f"RT_GI_PSNR strip {args.strip} ({args.shots},{args.ref})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
