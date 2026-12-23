#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Performance gate: compare a bench run before and after a change.

    python3 tools/perf_gate.py BEFORE.log AFTER.log [--png BEFORE.png AFTER.png] [--tol-pct 3] [--tol-ms 0.2]
                               [--min-psnr 45] [--ref REFERENCE.png [--ref-tol 0.5]]

Reads the logs the benches write with --gpu-profile:
  - the settled "GPU PROFILE (total X ms):" blocks (the timed window of a realtime run, then leading blocks more than
    10% off the run's final GPU total dropped: warm-up); each pass and the total are taken as their medians there,
  - the timing lines REALTIME / GRASS_REALTIME (mean_ms, median_ms, p95_ms) and RESULT (frame/gpu medians).
Prints one table, pass by pass, and fails (exit 1) when the after run is slower than the before run by more than
both --tol-pct percent and --tol-ms milliseconds on the GPU total, the frame median, or any single pass.

With --png, it also compares the two stills: PSNR over the whole frame and over the worst 256x256 tile (a 100%
crop check, so a change that loses detail in one corner is not averaged away). Fails under --min-psnr dB.
A change that is meant to look different (a new feature) passes --min-psnr 0 and is judged by eye.

With --ref (for sub-texel geometry such as grass and foliage, where two equally valid samplings of the same scene
differ by more than --min-psnr allows), both stills are judged against a high-resolution reference of the same
frame instead of against each other: the after still fails only when it is further from the reference than the
before still is. It fails when the whole-frame or worst-tile PSNR against the reference drops by more than
--ref-tol dB, or any single tile drops by more than three times that (a local loss the worst tile would not show).
--min-psnr is not applied in this mode.

Both runs must have drawn at the size their scale asks for (render_sizes()): a driver profile that forces a DLSS mode
makes a 0.75 raster run draw at 0.333, three to five times fewer pixels, with nothing else in the timings to show it.
A run that drew at another size fails, whatever its times. Run with BERLENGA_RENDER_SIZE_LOG=1 so the log says the size.
"""

import argparse
import math
import re
import statistics
import sys

PROFILE_HEAD = re.compile(r"^GPU PROFILE \(total ([0-9.]+)ms\)")
PROFILE_LINE = re.compile(r"^\s*-(.+?):\s*([0-9.]+)ms")
LOG_TAG = re.compile(r"^\[[a-z0-9_]+\] ")
KV = re.compile(r"(\w+)=([0-9.]+)")
TIMING_PREFIXES = ("REALTIME ", "GRASS_REALTIME ", "RESULT ")
BENCH_LINE = re.compile(r"^([A-Z][A-Z0-9_]*_BENCH) ")


SIZE_LINE = re.compile(r"RENDER_SIZE drawn=(\d+)x(\d+) asked=(\d+)x(\d+) out=(\d+)x(\d+)")
SNAP_LINE = re.compile(r"no mode takes a (\d+)x(\d+) render for a (\d+)x(\d+) output, rendering at (\d+)x(\d+)")
DEPTH_LINE = re.compile(r"\b(\d+)x(\d+) x\d+ mips \d+\s+format \d+\s+RenderBuffer render_buffers/depth\s*$")
TIMED_LINE = re.compile(r"\b(?:GRASS_)?REALTIME frames=\d+ scale=([0-9.]+) out=(\d+)x(\d+)")
SHOT_LINE = re.compile(r"\b(?:GRASS|LANDSCAPE)_SHOT \d+ of \d+")
PATH_TRACED = re.compile(r"PT_PIPELINE (?:built|rebuilt)|Path tracing: pipeline variant")


def read_lines(path):
    """A log's lines whatever wrote it: Windows PowerShell's redirections write UTF-16, everything else UTF-8."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] in (b"\xff\xfe", b"\xfe\xff"):
        text = data.decode("utf-16", "replace")
    elif data[:4096].count(b"\0") > len(data[:4096]) // 4:
        text = data.decode("utf-16-le", "replace")
    else:
        text = data.decode("utf-8-sig", "replace")
    return text.replace("\0", "").splitlines()


def render_sizes(lines):
    """For each timed line (REALTIME / GRASS_REALTIME) of a log: (asked, drawn or None, output, where the size was read).

    The size drawn is the last one the log gave before the timed line, in the same shot, for a view of the output's
    shape (the terrain's page bakes and probes are views too): a RENDER_SIZE line (BERLENGA_RENDER_SIZE_LOG=1),
    the depth buffer in a memory report (RD_MEMORY_REPORT), or the DLSS line that says no mode takes the size asked for.
    That DLSS line proves nothing for a path traced run: it comes from the raster frames drawn while the pipelines
    compile, and Ray Reconstruction then takes the size asked for without a line."""
    out, seen, said = [], [], []  # seen: this shot's (drawn, source); said: RENDER_SIZE lines, true until the next one
    traced = any(PATH_TRACED.search(line) for line in lines)
    for line in lines:
        m = SIZE_LINE.search(line)
        if m:
            said.append(((int(m.group(1)), int(m.group(2))), (int(m.group(5)), int(m.group(6)))))
            continue
        if SHOT_LINE.search(line):
            seen = []
            continue
        m = SNAP_LINE.search(line)
        if m:
            if not traced:
                seen.append(((int(m.group(5)), int(m.group(6))), "DLSS line"))
            continue
        m = DEPTH_LINE.search(line)
        if m:
            seen.append(((int(m.group(1)), int(m.group(2))), "memory report"))
            continue
        m = TIMED_LINE.search(line)
        if m:
            size = (int(m.group(2)), int(m.group(3)))
            asked = tuple(math.ceil(v * float(m.group(1)) - 1e-6) for v in size)
            drawn, source = None, ""
            for d, o in said:
                if o == size:
                    drawn, source = d, "RENDER_SIZE"
            if drawn is None:
                for d, s in seen:
                    if abs(d[0] * size[1] - d[1] * size[0]) <= 0.02 * d[0] * size[1]:
                        drawn, source = d, s
            out.append((asked, drawn, size, source))
    return out


def size_report(lines):
    """(one line of text, True if a timed line was drawn at another size than asked for)."""
    sizes = render_sizes(lines)
    if not sizes:
        return "drawn size: no timed line in the log", False
    text, bad = [], False
    for asked, drawn, size, source in dict.fromkeys(sizes):
        if drawn is None:
            text.append("%dx%d asked for, size drawn NOT IN THE LOG" % asked)
            continue
        # The bench prints its scale with two decimals (0.333 reads 0.33): a hundredth of the output is no difference.
        wrong = any(abs(d - a) > max(2, s // 100) for d, a, s in zip(drawn, asked, size))
        bad = bad or wrong
        text.append("drawn at %dx%d for %dx%d%s (%s)" % (drawn + size + (", ASKED %dx%d" % asked if wrong else "", source)))
    return "; ".join(text), bad


def parse(path, keep_last=0):
    """Per-pass medians over the settled profile blocks (see settled_blocks), the GPU total's median over the same
    blocks, the timing lines, and how many blocks were used."""
    blocks = []  # (total, {pass: ms}, index of the timing line seen before this block)
    timings = {}
    rt_at = None  # (block count when the realtime line printed, frames, mean_ms)
    current = None
    for line in read_lines(path):
        line = LOG_TAG.sub("", line.rstrip("\r\n"))  # "[landscape] REALTIME ..." reads as "REALTIME ..."
        m = PROFILE_HEAD.match(line)
        if m:
            current = {}
            blocks.append((float(m.group(1)), current))
            continue
        if current is not None:
            m = PROFILE_LINE.match(line)
            if m:
                current[m.group(1).strip()] = current.get(m.group(1).strip(), 0.0) + float(m.group(2))
                continue
            current = None
        m = BENCH_LINE.match(line)
        if m:
            # Bench summary lines (OMM_BENCH, DICE_BENCH, CLUSTER_LOD_BENCH ...): means over the measured frames.
            for k, v in KV.findall(line):
                if k.endswith("_ms"):
                    timings[m.group(1) + "." + k] = float(v)
        for p in TIMING_PREFIXES:
            if line.startswith(p):
                kv = dict(KV.findall(line))
                for k, v in kv.items():
                    if k.endswith("_ms") or k.endswith("_median") or k.endswith("_p95"):
                        timings[p.strip() + "." + k] = float(v)
                if "frames" in kv and "mean_ms" in kv and rt_at is None:
                    rt_at = (len(blocks), float(kv["frames"]), float(kv["mean_ms"]))
    used = settled_blocks(blocks, rt_at)
    if keep_last:
        used = used[-keep_last:]
    passes = {}
    for _, cur in used:
        for k, v in cur.items():
            passes.setdefault(k, []).append(v)
    # A pass missing from some blocks ran 0 ms there.
    med = {k: statistics.median(v + [0.0] * (len(used) - len(v))) for k, v in passes.items()}
    return (statistics.median([t for t, _ in used]) if used else None), med, timings, len(used)


def settled_blocks(blocks, rt_at):
    """The profile blocks (one a second) that describe the measured frames, not the warm-up.

    With a realtime timing line (frames=N mean_ms=M): only the blocks of its timed window, the last ceil(N * M / 1000)
    before it. Then, in every case, only the blocks after the last one more than 10% off the median of the last third
    count (sky reprojection filling, caches training, captures and BLAS builds still running). At least 3
    blocks are kept when there are 3."""
    if rt_at is not None:
        n, frames, mean = rt_at
        k = max(1, math.ceil(frames * mean / 1000.0))
        blocks = blocks[max(0, n - k) : n]
    if len(blocks) < 3:
        return blocks
    tail = statistics.median([t for t, _ in blocks[-max(1, len(blocks) // 3) :]])
    # The settled run: every block after the last one more than 10% off (a run can pass through several phases:
    # loading, a cover settle, the shot itself).
    i = 0
    for j, (t, _) in enumerate(blocks[:-3]):
        if abs(t - tail) > 0.1 * tail:
            i = j + 1
    blocks = blocks[i:]
    # Short runs (a still or a 100-frame bench prints 2-4 blocks): a warm-up block can sit inside the last three,
    # where the 10% rule does not look. Drop leading blocks more than 50% off the last block.
    while len(blocks) > 1 and abs(blocks[0][0] - blocks[-1][0]) > 0.5 * blocks[-1][0]:
        blocks = blocks[1:]
    return blocks


def worse(before, after, tol_pct, tol_ms):
    d = after - before
    return d > tol_ms and (before <= 0.0 or d / before * 100.0 > tol_pct)


def psnr(a, b):
    import numpy as np
    mse = float(np.mean((a - b) ** 2))
    return 99.0 if mse <= 1e-12 else 10.0 * np.log10(1.0 / mse)


def load_png(p):
    import numpy as np
    from PIL import Image
    return np.asarray(Image.open(p).convert("RGB"), dtype=np.float64) / 255.0


def tiles(shape, tile):
    for y in range(0, shape[0] - tile + 1, tile // 2):
        for x in range(0, shape[1] - tile + 1, tile // 2):
            yield x, y


def compare_ref(pb, pa, pr, tile):
    # Each still against the reference: whole frame, worst tile, and the tile whose PSNR fell the most.
    b, a, r = load_png(pb), load_png(pa), load_png(pr)
    if b.shape != r.shape or a.shape != r.shape:
        return None, "sizes differ: before %s, after %s, reference %s" % (b.shape, a.shape, r.shape)
    out = {"full": (psnr(b, r), psnr(a, r))}
    wb, wa, drop = (99.0, None), (99.0, None), (-99.0, None, 0.0, 0.0)
    for x, y in tiles(r.shape, tile):
        rt = r[y:y + tile, x:x + tile]
        tb, ta = psnr(b[y:y + tile, x:x + tile], rt), psnr(a[y:y + tile, x:x + tile], rt)
        if tb < wb[0]:
            wb = (tb, (x, y))
        if ta < wa[0]:
            wa = (ta, (x, y))
        if tb - ta > drop[0]:
            drop = (tb - ta, (x, y), tb, ta)
    out["worst"] = (wb, wa)
    out["drop"] = drop
    return out, None


def compare_png(pa, pb, tile):
    a, b = load_png(pa), load_png(pb)
    if a.shape != b.shape:
        return None, None, "sizes differ: %s vs %s" % (a.shape, b.shape)
    full = psnr(a, b)
    worst, at = 99.0, (0, 0)
    for x, y in tiles(a.shape, tile):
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
    ap.add_argument("--ref", metavar="REFERENCE_PNG", help="judge both stills against this high-resolution reference")
    ap.add_argument("--ref-tol", type=float, default=0.5)
    a = ap.parse_args()

    tb, pb, rb, nb = parse(a.before)
    ta, pa, ra, na = parse(a.after)
    if nb != na and min(nb, na) < 5:
        # Short runs: compare the same number of settled blocks from the end of each, so one side's extra, less
        # settled block does not move its median.
        n = min(nb, na)
        tb, pb, rb, nb = parse(a.before, n)
        ta, pa, ra, na = parse(a.after, n)
    failed = []
    for side, path in (("before", a.before), ("after", a.after)):
        text, bad = size_report(read_lines(path))
        print("%s: %s" % (side, text))
        if bad:
            failed.append("%s run drew at another size than asked for" % side)
    if not nb and not rb or not na and not ra:
        print("PERF_GATE FAIL: could not parse %s: no profile blocks and no timing line" % (a.before if not nb and not rb else a.after))
        return 2
    # Under 3 settled one-second profile blocks a side, the blocks are too few to judge; a bench summary line (its mean
    # over every measured frame) is the measurement then, and the profile rows are printed for information.
    profile_info = min(nb, na) < 3 and any(k.endswith("_BENCH.gpu_ms") or k.startswith("RESULT.") for k in set(rb) & set(ra))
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
        if worse(b, af, a.tol_pct, a.tol_ms) and "p95" not in name:
            if profile_info and "_BENCH." not in name and not name.startswith(("RESULT.", "REALTIME.", "GRASS_REALTIME.")):
                flag = "  slower (info: under 3 profile blocks, the bench line decides)"
            else:
                flag = "  SLOWER"
                failed.append(name)
        print("%-*s %10.3f %10.3f %+8.1f%%%s" % (w, name, b, af, pct, flag))

    if a.png and a.ref:
        res, err = compare_ref(a.png[0], a.png[1], a.ref, a.tile)
        if err:
            print("PNG: " + err)
            failed.append("png size")
        else:
            fb, fa = res["full"]
            (wb, wbat), (wa, waat) = res["worst"]
            d, dat, dtb, dta = res["drop"]
            print("PNG: against reference, whole frame %.2f -> %.2f dB, worst %dpx tile %.2f (x=%d y=%d) -> %.2f (x=%d y=%d) dB"
                  % (fb, fa, a.tile, wb, wbat[0], wbat[1], wa, waat[0], waat[1]))
            if dat is not None:
                print("PNG: largest tile drop %.2f dB at x=%d y=%d (%.2f -> %.2f)" % (d, dat[0], dat[1], dtb, dta))
            if fb - fa > a.ref_tol:
                failed.append("image vs reference (whole frame %.2f -> %.2f dB)" % (fb, fa))
            if wb - wa > a.ref_tol:
                failed.append("image vs reference (worst tile %.2f -> %.2f dB)" % (wb, wa))
            if d > 3.0 * a.ref_tol:
                failed.append("image vs reference (tile x=%d y=%d %.2f -> %.2f dB)" % (dat[0], dat[1], dtb, dta))
    elif a.png:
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
