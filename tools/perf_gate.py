#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Performance gate: compare a bench run before and after a change.

    python3 tools/perf_gate.py BEFORE.log AFTER.log [--png BEFORE.png AFTER.png] [--tol-pct 3] [--tol-ms 0.2]
                               [--min-psnr 45]

Reads the logs the benches write with --gpu-profile:
  - every "GPU PROFILE (total X ms):" block; each pass is taken as its median over the blocks of the run,
  - the timing lines REALTIME / GRASS_REALTIME (mean_ms, median_ms, p95_ms) and RESULT (frame/gpu medians).
Prints one table, pass by pass, and fails (exit 1) when the after run is slower than the before run by more than
both --tol-pct percent and --tol-ms milliseconds on the GPU total, the frame median, or any single pass.

With --png, it also compares the two stills: PSNR over the whole frame and over the worst 256x256 tile (a 100%
crop check, so a change that loses detail in one corner is not averaged away). Fails under --min-psnr dB.
A change that is meant to look different (a new feature) passes --min-psnr 0 and is judged by eye.
"""

import argparse
import re
import statistics
import sys

PROFILE_HEAD = re.compile(r"^GPU PROFILE \(total ([0-9.]+)ms\)")
PROFILE_LINE = re.compile(r"^\s*-(.+?):\s*([0-9.]+)ms")
KV = re.compile(r"(\w+)=([0-9.]+)")
TIMING_PREFIXES = ("REALTIME ", "GRASS_REALTIME ", "RESULT ")


def parse(path):
    passes = {}
    totals = []
    timings = {}
    current = None
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\r\n")
            m = PROFILE_HEAD.match(line)
            if m:
                if current:
                    for k, v in current.items():
                        passes.setdefault(k, []).append(v)
                totals.append(float(m.group(1)))
                current = {}
                continue
            if current is not None:
                m = PROFILE_LINE.match(line)
                if m:
                    current[m.group(1).strip()] = current.get(m.group(1).strip(), 0.0) + float(m.group(2))
                    continue
                for k, v in current.items():
                    passes.setdefault(k, []).append(v)
                current = None
            for p in TIMING_PREFIXES:
                if line.startswith(p):
                    for k, v in KV.findall(line):
                        if k.endswith("_ms") or k.endswith("_median") or k.endswith("_p95"):
                            timings[p.strip() + "." + k] = float(v)
    if current:
        for k, v in current.items():
            passes.setdefault(k, []).append(v)
    blocks = len(totals)
    # A pass missing from some blocks ran 0 ms there.
    med = {k: statistics.median(v + [0.0] * (blocks - len(v))) for k, v in passes.items()}
    return (statistics.median(totals) if totals else None), med, timings, blocks


def worse(before, after, tol_pct, tol_ms):
    d = after - before
    return d > tol_ms and (before <= 0.0 or d / before * 100.0 > tol_pct)


def psnr(a, b):
    import numpy as np
    mse = float(np.mean((a - b) ** 2))
    return 99.0 if mse <= 1e-12 else 10.0 * np.log10(1.0 / mse)


def compare_png(pa, pb, tile):
    import numpy as np
    from PIL import Image
    a = np.asarray(Image.open(pa).convert("RGB"), dtype=np.float64) / 255.0
    b = np.asarray(Image.open(pb).convert("RGB"), dtype=np.float64) / 255.0
    if a.shape != b.shape:
        return None, None, "sizes differ: %s vs %s" % (a.shape, b.shape)
    full = psnr(a, b)
    worst, at = 99.0, (0, 0)
    for y in range(0, a.shape[0] - tile + 1, tile // 2):
        for x in range(0, a.shape[1] - tile + 1, tile // 2):
            p = psnr(a[y:y + tile, x:x + tile], b[y:y + tile, x:x + tile])
            if p < worst:
                worst, at = p, (x, y)
    return full, (worst, at), None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("before")
    ap.add_argument("after")
    ap.add_argument("--png", nargs=2, metavar=("BEFORE_PNG", "AFTER_PNG"))
    ap.add_argument("--tol-pct", type=float, default=3.0)
    ap.add_argument("--tol-ms", type=float, default=0.2)
    ap.add_argument("--min-psnr", type=float, default=45.0)
    ap.add_argument("--tile", type=int, default=256)
    a = ap.parse_args()

    tb, pb, rb, nb = parse(a.before)
    ta, pa, ra, na = parse(a.after)
    failed = []
    print("profile blocks: before %d, after %d" % (nb, na))
    rows = []
    if tb is not None and ta is not None:
        rows.append(("GPU total", tb, ta))
    for k in sorted(set(rb) | set(ra)):
        if k in rb and k in ra:
            rows.append((k, rb[k], ra[k]))
    for k in sorted(set(pb) | set(pa), key=lambda k: -max(pb.get(k, 0.0), pa.get(k, 0.0))):
        rows.append((k, pb.get(k, 0.0), pa.get(k, 0.0)))
    w = max([len(r[0]) for r in rows] + [10])
    print("%-*s %10s %10s %9s" % (w, "pass", "before ms", "after ms", "change"))
    for name, b, af in rows:
        pct = (af - b) / b * 100.0 if b > 0.0 else 0.0
        flag = ""
        if worse(b, af, a.tol_pct, a.tol_ms) and not name.endswith("p95_ms"):
            flag = "  SLOWER"
            failed.append(name)
        print("%-*s %10.3f %10.3f %+8.1f%%%s" % (w, name, b, af, pct, flag))

    if a.png:
        full, worst, err = compare_png(a.png[0], a.png[1], a.tile)
        if err:
            print("PNG: " + err)
            failed.append("png size")
        else:
            print("PNG: PSNR %.2f dB whole frame, %.2f dB worst %dpx tile at x=%d y=%d" % (full, worst[0], a.tile, worst[1][0], worst[1][1]))
            if worst[0] < a.min_psnr:
                failed.append("image (worst tile %.2f dB < %.1f)" % (worst[0], a.min_psnr))

    if failed:
        print("PERF_GATE FAIL: " + ", ".join(failed))
        return 1
    print("PERF_GATE PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
