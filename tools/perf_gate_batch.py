#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Run tools/perf_gate.py over every A/B pair of a PC batch and print one summary.

    python3 tools/perf_gate_batch.py GATES.txt --root DIR [--keep-going] [--verbose]

GATES.txt holds one gate per line (blank lines and '#' comments are skipped):

    <owner>  <before>  <after>  [--min-psnr N] [--tol-pct N] [--tol-ms N]

<before> and <after> are paths without extension, relative to the bench output root (C:/tmp on the PC, the folder
the returned zips were unpacked into here), for example "istate/raster_off  istate/raster_on". The log is <stem>.log;
when both <stem>.png exist the stills are compared too. "--ref <stem>" (a path like the pair's, no extension) judges
both stills against that high-resolution reference still instead (perf_gate.py --ref, for grass and foliage). A path that is not under DIR directly is looked up anywhere
below it (zips are often unpacked one folder deeper). Extra flags go to perf_gate.py as they are.

Each gate prints PASS, FAIL or MISSING (a log was not returned). Exit 1 when any gate fails, 2 when none failed but
some were missing, 0 when all passed.
"""

import argparse
import os
import shlex
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def find(root, rel):
    p = os.path.join(root, rel)
    if os.path.exists(p):
        return p
    rel = rel.replace("\\", "/")
    tail = rel.split("/")
    for dirpath, _dirs, files in os.walk(root):
        if tail[-1] in files and dirpath.replace("\\", "/").endswith("/".join([""] + tail[:-1])):
            return os.path.join(dirpath, tail[-1])
    return None


def summary_line(out):
    # The perf_gate verdict and the rows it flagged as worse.
    keep = [l for l in out.splitlines() if "SLOWER" in l or l.startswith("PERF_GATE FAIL") or l.startswith("PNG:")]
    return keep


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("gates")
    ap.add_argument("--root", required=True)
    ap.add_argument("--verbose", action="store_true", help="print the full perf_gate table of every gate")
    a = ap.parse_args()

    rows = []
    with open(a.gates, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            parts = shlex.split(line)
            if len(parts) < 3:
                print("%s:%d: need <owner> <before> <after>" % (a.gates, n), file=sys.stderr)
                return 3
            owner, before, after, extra = parts[0], parts[1], parts[2], parts[3:]
            bl, al = find(a.root, before + ".log"), find(a.root, after + ".log")
            if not bl or not al:
                rows.append((owner, before, after, "MISSING", [("no " + (before if not bl else after) + ".log")]))
                continue
            if "--ref" in extra:
                i = extra.index("--ref")
                ref = find(a.root, extra[i + 1] + ".png") if i + 1 < len(extra) else None
                if not ref:
                    rows.append((owner, before, after, "MISSING", ["no reference " + (extra[i + 1] if i + 1 < len(extra) else "") + ".png"]))
                    continue
                extra = extra[:i] + ["--ref", ref] + extra[i + 2:]
            cmd = [sys.executable, os.path.join(HERE, "perf_gate.py"), bl, al] + extra
            bp, apng = find(a.root, before + ".png"), find(a.root, after + ".png")
            if bp and apng:
                cmd += ["--png", bp, apng]
            r = subprocess.run(cmd, capture_output=True, text=True)
            verdict = "PASS" if r.returncode == 0 else "FAIL"
            if a.verbose:
                print("==== %s: %s -> %s" % (owner, before, after))
                print(r.stdout + r.stderr)
            notes = summary_line(r.stdout) if verdict == "FAIL" else []
            if r.returncode not in (0, 1):
                notes = (r.stderr.strip().splitlines() or ["perf_gate error"])[-1:]
            rows.append((owner, before, after, verdict, notes))

    w1 = max([len(r[0]) for r in rows] + [5])
    w2 = max([len(r[1]) + len(r[2]) + 4 for r in rows] + [4])
    print("%-*s  %-*s  %s" % (w1, "owner", w2, "pair", "verdict"))
    for owner, b, af, v, notes in rows:
        print("%-*s  %-*s  %s" % (w1, owner, w2, b + " -> " + af, v))
        for nline in notes:
            print("%s    %s" % (" " * w1, nline.strip()))
    fails = sum(1 for r in rows if r[3] == "FAIL")
    missing = sum(1 for r in rows if r[3] == "MISSING")
    print("\n%d gates: %d pass, %d fail, %d missing" % (len(rows), len(rows) - fails - missing, fails, missing))
    return 1 if fails else (2 if missing else 0)


if __name__ == "__main__":
    sys.exit(main())
