#!/usr/bin/env python3
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
"""Stills of docs/bench/mobile_vrs with adaptive shading rates against full-rate ones.

vrs_compare.py ON_PREFIX OFF_PREFIX SHOT... [--sensitivity 0.025] [--slack 2] [--scale 1]

Prints the whole picture's PSNR and the worst 128 px block's, and saves ON_PREFIX_SHOT_diff.png (difference x 8).

What adaptive rates may cost follows from their sensitivity: the full-rate picture is averaged over the fragments its own
detail asks for (vrs_adaptive.glsl's estimate, 2 x 2 at most) and the worst block of that is the bar. Fails when the drawn
picture's worst block is more than --slack dB under it, which is what tiles that are too coarse for their content do.
Under 45 dB (tools/perf_gate.py's bar for a change that must not show) a difference can be seen in a close crop: said, not
failed, since the sensitivity decides it.

--scale is the drawn size over the picture's (BERLENGA_DYNRES_FORCE): fragments and tiles are that much larger on the
screen, so the bar is worked out at the drawn size and what it loses there is enlarged as the upscalers do it (GSR 1 and
FSR 1 take a Lanczos kernel; a bilinear one would hide a decibel or two of the loss)."""

import argparse
import sys

import numpy as np
from PIL import Image

BLOCK = 128
RATE_TILE = 8
ENVIRONMENT_LUMINANCE = 0.05  # rendering/vrs/adaptive_environment_luminance


def psnr(a, b):
    error = np.mean((a.astype(np.float32) - b.astype(np.float32)) ** 2)
    return 99.0 if error == 0 else 10 * np.log10(255.0**2 / error)


def worst_block(a, b):
    return min(
        (psnr(a[y : y + BLOCK, x : x + BLOCK], b[y : y + BLOCK, x : x + BLOCK]), x, y)
        for y in range(0, a.shape[0], BLOCK)
        for x in range(0, a.shape[1], BLOCK)
    )


def averaged(picture, sensitivity):
    """The full-rate picture with every rate tile averaged over the fragments its own detail allows."""
    c = picture / 255.0
    linear = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    luma = linear @ [0.299, 0.587, 0.114]
    out = linear.copy()
    for y in range(0, picture.shape[0] - RATE_TILE + 1, RATE_TILE):
        for x in range(0, picture.shape[1] - RATE_TILE + 1, RATE_TILE):
            tile = np.s_[y : y + RATE_TILE, x : x + RATE_TILE]
            bar = sensitivity * (luma[tile].mean() + ENVIRONMENT_LUMINANCE)
            # Half rate's error: half the difference of neighbours (Yang et al. 2019).
            w = 1 if np.sqrt(np.mean((np.diff(luma[tile], axis=1) / 2) ** 2)) >= bar else 2
            h = 1 if np.sqrt(np.mean((np.diff(luma[tile], axis=0) / 2) ** 2)) >= bar else 2
            mean = linear[tile].reshape(RATE_TILE // h, h, RATE_TILE // w, w, 3).mean((1, 3))
            out[tile] = mean.repeat(h, 0).repeat(w, 1)
    return np.round(255.0 * np.where(out <= 0.0031308, out * 12.92, 1.055 * out ** (1 / 2.4) - 0.055))


def resized(picture, size, filter):
    channels = [Image.fromarray(picture[..., i].astype(np.float32)).resize(size, filter) for i in range(3)]
    return np.stack([np.asarray(c) for c in channels], axis=-1)


def allowed(picture, sensitivity, scale):
    """averaged() for a picture upscaled from scale times its size."""
    if scale == 1.0:
        return averaged(picture, sensitivity)
    size = (picture.shape[1], picture.shape[0])
    drawn = resized(picture, (round(size[0] * scale), round(size[1] * scale)), Image.BOX)
    return np.clip(picture + resized(averaged(drawn, sensitivity) - drawn, size, Image.LANCZOS), 0, 255)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("on")
    parser.add_argument("off")
    parser.add_argument("shots", nargs="+")
    parser.add_argument("--sensitivity", type=float, default=0.025)
    parser.add_argument("--slack", type=float, default=2.0)
    parser.add_argument("--scale", type=float, default=1.0)
    args = parser.parse_args()
    failed = False
    for shot in args.shots:
        on, off = (np.asarray(Image.open(f"{prefix}_{shot}.png").convert("RGB")) for prefix in (args.on, args.off))
        if on.shape != off.shape:
            print(f"{shot}: sizes differ, {on.shape} and {off.shape}")
            failed = True
            continue
        worst, x, y = worst_block(on, off)
        bar = worst_block(allowed(off, args.sensitivity, args.scale), off)[0]
        verdict = "FAIL, coarser than the content allows" if worst < bar - args.slack else "ok"
        failed |= verdict != "ok"
        shows = ", shows in a close crop" if worst < 45.0 else ""
        print(
            f"{shot}: {psnr(on, off):.1f} dB, worst block {worst:.1f} dB at {x},{y} (allowed: {bar:.1f}){shows}: {verdict}"
        )
        difference = np.abs(on.astype(np.int16) - off.astype(np.int16)) * 8
        Image.fromarray(np.clip(difference, 0, 255).astype(np.uint8)).save(f"{args.on}_{shot}_diff.png")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
