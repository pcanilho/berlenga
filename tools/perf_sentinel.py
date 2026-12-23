#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Sentinel gate: every GPU run times the same few product frames and fails when any pass got slower than the last
accepted run, so a regression shows in the next run instead of weeks later.

    python3 tools/perf_sentinel.py check  RUN_DIR --baselines DIR [--tol-pct 8] [--tol-ms 1.0] [--total-pct 5]
    python3 tools/perf_sentinel.py accept RUN_DIR --baselines DIR [--only NAME ...]

Why: on 22 Dec the meadow raster frame was found at 112 ms on the 4090 (about 35 ms on 9 Dec). Its depth prepass had
grown from 6 to 72 ms some time in between, and nothing compared one run's passes with the last run's.

The sentinels are fixed launches (argv in pc-jobs/sentinel.md), each with --gpu-profile and --fixed-fps 30, whose logs
come back as SENT_<name>.log anywhere under RUN_DIR (meadow_raster, meadow_pt, valley_raster, valley_pt).

check: each sentinel log against DIR/<name>.log with tools/perf_gate.py's parser (settled profile blocks, per-pass
medians). A pass fails when it is slower by more than --tol-pct percent AND --tol-ms ms (wider than perf_gate's A/B
defaults: these are separate launches, days apart); the GPU total and the frame time fail past --total-pct
(the mean of the even and the odd frames' medians where the log lists its frames, else the timing line's median).
Geometry counts (GRASS_SHADOW_PRIMS visible/shadow/draws) more than --count-pct over the baseline fail too.
A pass that is new (absent from the baseline) and above --tol-ms is reported as NEW, and fails: a new pass is a cost
someone must have meant. Exit 1 on any failure, 2 when a sentinel log or its baseline is missing or could not be parsed, 0 otherwise.
Each sentinel's drawn size is printed; a run (or baseline) that drew at another size than its scale asks for is VOID and
fails without a comparison (perf_gate.render_sizes(); 7 to 22 Dec a forced DLSS mode made every raster run draw at a third).

Budgets: DIR/budgets.json, {"meadow_raster": {"Render Depth Pre-Pass": 12.0, "GRASS_SHADOW_PRIMS.visible": 8e6}, ...},
holds ceilings per sentinel: ms for a pass, "GPU total" or a timing key (GRASS_REALTIME.median_ms), or a count the bench
prints (GRASS_SHADOW_PRIMS visible / shadow / draws: the triangles and draws of the measured frame, which catch a
level-of-detail failure whatever the GPU's clocks). check fails any value over
its ceiling whatever the baseline says, so accepting a regressed run as the baseline does not hide a known budget.

accept: copies the run's sentinel logs over the baselines (after a check passed, or after a change that was meant
to cost time was judged). DIR/<name>.log keeps the build line, so the baseline says which build it measured.
"""

import argparse
import json
import os
import re
import shutil
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import perf_gate  # noqa: E402

SENTINELS = ("meadow_raster", "meadow_pt", "valley_raster", "valley_pt")


def find(run_dir, name):
    want = "SENT_%s.log" % name
    for dirpath, _dirs, files in os.walk(run_dir):
        if want in files:
            return os.path.join(dirpath, want)
    return None


def build_of(path):
    for line in perf_gate.read_lines(path):
        if "custom_build." in line:
            return line.split("custom_build.", 1)[1].split()[0]
    return "?"


# Count lines the benches print once per shot: geometry the frame drew (a level-of-detail failure shows here before
# it shows in timings, and does not depend on the GPU's clocks). Keys read as "GRASS_SHADOW_PRIMS.visible".
COUNT_LINE = re.compile(r"^(?:\[[a-z0-9_]+\] )?(GRASS_SHADOW_PRIMS|LANDSCAPE_PRIMS) (.*)$")


def counts(path):
    """The last value of each count key in the log (the measured frame's)."""
    out = {}
    for line in perf_gate.read_lines(path):
        m = COUNT_LINE.match(line)
        if m:
            for k, v in perf_gate.KV.findall(m.group(2)):
                out[m.group(1) + "." + k] = float(v)
    return out


def check_budget(name, cur, budget):
    """Ceilings from budgets.json for one sentinel: (lines, fails)."""
    tc, pc, rc, nc = perf_gate.parse(cur)
    vals = dict(pc)
    vals.update(rc)
    vals.update(counts(cur))
    if tc is not None:
        vals["GPU total"] = tc
    lines, fails = [], []
    for k, cap in sorted(budget.items()):
        if k not in vals:
            lines.append("  budget %-27s %9s ceiling %.2f  (not in the log)" % (k, "-", cap))
            continue
        over = vals[k] > cap
        lines.append("  budget %-27s %9.2f ceiling %.2f%s" % (k, vals[k], cap, "  OVER" if over else ""))
        if over:
            fails.append("%s %s %.6g over its %.6g budget" % (name, k, vals[k], cap))
    return lines, fails


def pair_ms(path):
    """Mean of the even and the odd frames' medians, from the bench's REALTIME_FRAMES line. Far shadow cascades draw every
    second frame, so frames alternate between two times and the median of all of them lands on either side by chance (meadow
    raster, 23 Dec: 1.75 ms of "loss" between two builds 0.8 ms apart)."""
    out = {}
    with open(path, errors="replace") as f:
        for m in re.finditer(r"^(\w*REALTIME)_FRAMES ([\d. ]+)", f.read(), re.M):
            v = [float(x) for x in m.group(2).split()]
            v = v[len(v) // 3:]  # the first third still settles
            if len(v) >= 40:
                out[m.group(1)] = (statistics.median(v[0::2]) + statistics.median(v[1::2])) / 2.0
    return out


def check_one(name, base, cur, a):
    tb, pb, rb, nb = perf_gate.parse(base)
    tc, pc, rc, nc = perf_gate.parse(cur)
    fails = []
    lines = ["%s: baseline %s (%d blocks) -> run %s (%d blocks)" % (name, build_of(base), nb, build_of(cur), nc)]
    if min(nb, nc) < 3:
        return ["%s: under 3 settled profile blocks (baseline %d, run %d): not judged" % (name, nb, nc)], ["%s: too short" % name]

    def total_row(label, b, c):
        pct = (c - b) / b * 100.0 if b > 0 else 0.0
        bad = pct > a.total_pct
        lines.append("  %-34s %9.2f %9.2f %+7.1f%%%s" % (label, b, c, pct, "  SLOWER" if bad else ""))
        if bad:
            fails.append("%s %s %+.1f%%" % (name, label, pct))

    if tb and tc:
        total_row("GPU total", tb, tc)
    vb, vc = pair_ms(base), pair_ms(cur)
    for k in ("GRASS_REALTIME", "REALTIME"):
        if k in vb and k in vc:
            total_row(k + ".pair_ms", vb[k], vc[k])
        elif k + ".median_ms" in rb and k + ".median_ms" in rc:
            total_row(k + ".median_ms", rb[k + ".median_ms"], rc[k + ".median_ms"])
    # Geometry counts: more than --count-pct over the baseline fails (the same view draws the same scene).
    cb, cc = counts(base), counts(cur)
    for k in sorted(set(cb) & set(cc)):
        if cb[k] > 0 and (cc[k] - cb[k]) / cb[k] * 100.0 > a.count_pct:
            lines.append("  %-34s %9.0f %9.0f %+7.1f%%  MORE" % (k, cb[k], cc[k], (cc[k] - cb[k]) / cb[k] * 100.0))
            fails.append("%s %s %.0f -> %.0f" % (name, k, cb[k], cc[k]))
    for k in sorted(set(pb) | set(pc), key=lambda k: -max(pb.get(k, 0.0), pc.get(k, 0.0))):
        b, c = pb.get(k), pc.get(k, 0.0)
        if b is None:
            if c > a.tol_ms:
                lines.append("  %-34s %9s %9.2f    NEW" % (k, "-", c))
                fails.append("%s new pass %s %.2f ms" % (name, k, c))
            continue
        if perf_gate.worse(b, c, a.tol_pct, a.tol_ms):
            lines.append("  %-34s %9.2f %9.2f %+7.1f%%  SLOWER" % (k, b, c, (c - b) / b * 100.0 if b > 0 else 0.0))
            fails.append("%s %s %.2f -> %.2f ms" % (name, k, b, c))
    return lines, fails


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mode", choices=("check", "accept"))
    ap.add_argument("run_dir")
    ap.add_argument("--baselines", required=True)
    ap.add_argument("--tol-pct", type=float, default=8.0)
    ap.add_argument("--tol-ms", type=float, default=1.0)
    ap.add_argument("--total-pct", type=float, default=5.0)
    ap.add_argument("--count-pct", type=float, default=15.0, help="geometry count growth over the baseline that fails")
    ap.add_argument("--only", nargs="*", default=None, help="sentinel names (default: all)")
    a = ap.parse_args()
    names = a.only or list(SENTINELS)

    if a.mode == "accept":
        os.makedirs(a.baselines, exist_ok=True)
        for n in names:
            cur = find(a.run_dir, n)
            if cur and (perf_gate.size_report(perf_gate.read_lines(cur))[1] or not perf_gate.parse(cur)[3]):
                print("SENTINEL %s: NOT accepted, it drew at another size than asked for or could not be parsed" % n)
            elif cur:
                shutil.copyfile(cur, os.path.join(a.baselines, n + ".log"))
                print("SENTINEL accepted %s (build %s)" % (n, build_of(cur)))
            else:
                print("SENTINEL %s: no SENT_%s.log under %s" % (n, n, a.run_dir))
        return 0

    fails, missing = [], []
    bpath = os.path.join(a.baselines, "budgets.json")
    budgets = json.load(open(bpath, encoding="utf-8")) if os.path.exists(bpath) else {}
    for n in names:
        cur = find(a.run_dir, n)
        if cur:
            text, bad = perf_gate.size_report(perf_gate.read_lines(cur))
            print("SENTINEL %s: %s" % (n, text))
            blocks = perf_gate.parse(cur)[3]
            if bad:
                fails.append("%s VOID: drew at another size than asked for" % n)
                continue
            if not blocks:
                missing.append(n + " (could not parse: no settled GPU PROFILE blocks in %s)" % cur)
                continue
        if cur and n in budgets:
            lines, f = check_budget(n, cur, budgets[n])
            print("\n".join(lines))
            fails += f
        base = os.path.join(a.baselines, n + ".log")
        if not cur or not os.path.exists(base):
            missing.append(n if cur else n + " (no run log)")
            print("SENTINEL %s: MISSING %s" % (n, "baseline" if cur else "run log"))
            continue
        if perf_gate.size_report(perf_gate.read_lines(base))[1] or not perf_gate.parse(base)[3]:
            missing.append(n + " (baseline drew at another size, or could not be parsed: accept a new one)")
            continue
        lines, f = check_one(n, base, cur, a)
        print("\n".join(lines))
        fails += f
    if fails:
        print("SENTINEL FAIL: " + "; ".join(fails))
        return 1
    if missing:
        print("SENTINEL INCOMPLETE: " + ", ".join(missing))
        return 2
    print("SENTINEL PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
