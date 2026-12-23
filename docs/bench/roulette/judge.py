#!/usr/bin/env python3
"""Judges the frames docs/bench/roulette stored: python3 judge.py DIR WIDTH HEIGHT

For each setting: the average picture's difference from the reference's, in percent with
its standard error over the frames; the noise of one frame (relative mean squared error against the reference); and
pixels below zero, which a denoiser would clip.
"""

import pathlib
import sys

import numpy as np

folder, width, height = pathlib.Path(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])


def frames(path):
    data = np.fromfile(path, np.float16).reshape(-1, height, width, 4)
    return data[..., :3].astype(np.float32)


reference = frames(folder / "reference.rgbah")
truth = reference.mean(0)
weight = 1.0 / (truth.mean(-1) ** 2 + 0.01 * truth.mean() ** 2)
print(f"reference mean {truth.mean():.5f}, {len(reference)} frames")
print("setting        mean%   +-err%   noise(relMSE)  below 0")
for path in sorted(folder.glob("floor_*.rgbah"), key=lambda p: p.stat().st_mtime):
    shot = frames(path)
    means = shot.mean((1, 2, 3))
    noise = (((shot - truth) ** 2).mean(-1) * weight).mean()
    print(
        f"{path.stem:12s} {100 * (means.mean() / truth.mean() - 1):+7.3f} "
        f"{100 * means.std(ddof=1) / len(means) ** 0.5 / truth.mean():7.3f}  {noise:12.5f}  {(shot < 0).mean():.2e}"
    )
