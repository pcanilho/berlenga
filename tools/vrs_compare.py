#!/usr/bin/env python3
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
"""Stills of docs/bench/mobile_vrs with adaptive shading rates against full-rate ones.

vrs_compare.py ON_PREFIX OFF_PREFIX SHOT... [--min-tile 45]

Prints the whole picture's PSNR and the worst 128 px tile's, and saves ON_PREFIX_SHOT_diff.png (difference x 8). Fails
when a tile falls under --min-tile (tools/perf_gate.py's bar for a change that must not show)."""

import argparse
import sys

import numpy as np
from PIL import Image

TILE = 128


def psnr(a, b):
    error = np.mean((a.astype(np.float32) - b.astype(np.float32)) ** 2)
    return 99.0 if error == 0 else 10 * np.log10(255.0**2 / error)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("on")
    parser.add_argument("off")
    parser.add_argument("shots", nargs="+")
    parser.add_argument("--min-tile", type=float, default=45.0)
    args = parser.parse_args()
    failed = False
    for shot in args.shots:
        on, off = (np.asarray(Image.open(f"{prefix}_{shot}.png").convert("RGB")) for prefix in (args.on, args.off))
        if on.shape != off.shape:
            print(f"{shot}: sizes differ, {on.shape} and {off.shape}")
            failed = True
            continue
        tiles = [
            (psnr(on[y : y + TILE, x : x + TILE], off[y : y + TILE, x : x + TILE]), x, y)
            for y in range(0, on.shape[0], TILE)
            for x in range(0, on.shape[1], TILE)
        ]
        worst, x, y = min(tiles)
        failed |= worst < args.min_tile
        print(f"{shot}: {psnr(on, off):.1f} dB, worst tile {worst:.1f} dB at {x},{y}")
        difference = np.abs(on.astype(np.int16) - off.astype(np.int16)) * 8
        Image.fromarray(np.clip(difference, 0, 255).astype(np.uint8)).save(f"{args.on}_{shot}_diff.png")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
