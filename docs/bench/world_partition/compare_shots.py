#!/usr/bin/env python3
"""Compare a run's shots with a reference run's: python3 compare_shots.py wp_streamed wp_resident
Prints, per frame, the pixels that differ at all and the largest channel difference."""
import glob
import sys

from PIL import Image, ImageChops

a_prefix, b_prefix = sys.argv[1], sys.argv[2]
worst = 0
for a in sorted(glob.glob(a_prefix + "_*.png")):
    frame = a.rsplit("_", 1)[1]
    b = b_prefix + "_" + frame
    try:
        ia, ib = Image.open(a).convert("RGB"), Image.open(b).convert("RGB")
    except FileNotFoundError:
        print(frame, "missing in", b_prefix)
        continue
    diff = ImageChops.difference(ia, ib)
    px = sum(1 for p in diff.getdata() if p != (0, 0, 0))
    mx = max(diff.getextrema(), key=lambda e: e[1])[1]
    worst = max(worst, px)
    print(f"{frame}: {px} px differ, max {mx}")
print("identical" if worst == 0 else f"worst frame: {worst} px")
