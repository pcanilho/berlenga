#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Check the displacement fade on docs/bench/dice's --fade-check stills.

  python3 tools/dice_fade_gate.py STILLS LOG [--max-share 0.25] [--near 0.35] [--max-pixels 0.002]

STILLS_on.png, STILLS_off.png and STILLS_on2.png are the fade on, off and on again from one launch, LOG its output with
BERLENGA_DICE_RATE_STATS=1. Fails when:
- the fade does not stop the dicing: over --max-share of the surfaces diced with the fade off still are with it on;
- the near ground changes: any pixel of the lowest --near of the frame differs between on and off;
- it shows further off: over --max-pixels of the frame's pixels differ;
- it leaves a trace: on and on2 differ anywhere.
--noisy (path traced stills): on against on2 holds the noise alone, so on against off may be at most 1 dB further apart
than those, over the frame and over its lowest --near.
"""

import argparse
import math
import re
import sys

from PIL import Image, ImageChops

THRESHOLD = 2  # of 255: under it, two stills count as equal


def surfaces(log):
    """The last count of diced surfaces of each phase."""
    counts, phase = {}, None
    for line in open(log, errors="replace"):
        if m := re.match(r"FADE_CHECK (begin|end) (\w+)", line):
            phase = m[2] if m[1] == "begin" else None
        elif phase and (m := re.match(r"DICE_NEEDS frame \d+ surfaces (\d+)", line)):
            counts[phase] = int(m[1])
    return counts


def differing(a, b, top=0):
    """Pixels under row top that differ in any channel by more than THRESHOLD."""
    r, g, bl = ImageChops.difference(a, b).crop((0, top, a.width, a.height)).split()
    return sum(ImageChops.lighter(ImageChops.lighter(r, g), bl).histogram()[THRESHOLD + 1 :])


def psnr(a, b, top=0):
    h = ImageChops.difference(a, b).crop((0, top, a.width, a.height)).histogram()
    mse = sum(h[i] * (i % 256) ** 2 for i in range(768)) / (3 * a.width * (a.height - top))
    return 10.0 * math.log10(255.0**2 / max(mse, 1e-4))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("stills")
    p.add_argument("log")
    p.add_argument("--max-share", type=float, default=0.25)
    p.add_argument("--near", type=float, default=0.35)
    p.add_argument("--max-pixels", type=float, default=0.002)
    p.add_argument("--noisy", action="store_true")
    args = p.parse_args()
    counts = surfaces(args.log)
    if any(k not in counts for k in ("on", "off")):
        print(f"no DICE_NEEDS counts for both phases in {args.log}: {counts}")
        return 1
    on, off, on2 = (Image.open(f"{args.stills}_{k}.png").convert("RGB") for k in ("on", "off", "on2"))
    near_top = int(on.height * (1.0 - args.near))
    near = differing(on, off, near_top)
    share = differing(on, off) / (on.width * on.height)
    again = differing(on, on2)
    print(f"diced surfaces {counts['off']} -> {counts['on']}, near pixels changed {near}, all {100.0 * share:.3f}%, on again {again}")
    fails = []
    if counts["off"] == 0 or counts["on"] == 0 or counts["on"] > args.max_share * counts["off"]:
        fails.append("the fade does not limit the dicing to the near surfaces")
    if args.noisy:
        for name, top in (("frame", 0), ("near ground", near_top)):
            changed, noise = psnr(on, off, top), psnr(on, on2, top)
            print(f"{name}: on against off {changed:.2f} dB, noise {noise:.2f} dB")
            if changed < noise - 1.0:
                fails.append(f"the {name} changed past the noise")
        near = again = share = 0
    if near:
        fails.append("the near ground changed")
    if share > args.max_pixels:
        fails.append("the fade shows")
    if again:
        fails.append("the fade left a trace")
    for f in fails:
        print("FAIL:", f)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
