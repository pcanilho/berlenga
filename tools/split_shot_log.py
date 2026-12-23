#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Cut a bench log taken with --shots=FILE into one log per shot.

    python3 tools/split_shot_log.py LAUNCH.log [--keep-first] [--root DIR]

The grass bench prints "GRASS_SHOT i of N out=PATH ..." as each shot starts (the landscape bench "LANDSCAPE_SHOT"). Every shot's lines (its GPU PROFILE
blocks, GRASS_REALTIME, GRASS_MEM, ...) go to PATH with .log in place of .png, so tools/perf_gate.py and
perf_gate_batch.py read each shot as if it were its own launch. The lines before the first shot (building the scene)
go to no shot. With --root DIR (logs zipped from the PC: C:/tmp/<folder>/<name>.png), each goes to
DIR/<folder>/<name>.log instead, as perf_gate_batch.py --root expects. The first shot carries the scene's warm-up, so it is skipped unless --keep-first: start a shots file
for timing with a throwaway shot.
"""

import os
import re
import sys

SHOT = re.compile(r"^(?:GRASS|LANDSCAPE)_SHOT (\d+) of (\d+) out=(\S+)")


def main():
    argv = sys.argv[1:]
    root = None
    if "--root" in argv:
        k = argv.index("--root")
        root = argv[k + 1]
        del argv[k : k + 2]
    args = [a for a in argv if not a.startswith("--")]
    keep_first = "--keep-first" in argv
    if len(args) != 1:
        print(__doc__)
        return 2
    segs = []
    with open(args[0], encoding="utf-8", errors="replace") as f:
        for line in f:
            m = SHOT.match(line)
            if m:
                segs.append([int(m.group(1)), m.group(3), []])
            if segs:
                segs[-1][2].append(line)
    if not segs:
        print("no GRASS_SHOT lines in %s (not a --shots launch?)" % args[0])
        return 1
    for i, out, lines in segs:
        if i == 1 and not keep_first:
            print("shot 1 (%s): warm-up, skipped" % out)
            continue
        stem = os.path.splitext(out.replace("\\", "/"))[0]
        if root:
            path = os.path.join(root, os.path.basename(os.path.dirname(stem)), os.path.basename(stem) + ".log")
            os.makedirs(os.path.dirname(path), exist_ok=True)
        else:
            path = stem + ".log"
        with open(path, "w", encoding="utf-8") as g:
            g.writelines(lines)
        timed = sum(1 for l in lines if l.startswith("GRASS_REALTIME "))
        print("shot %d -> %s (%d lines, %d timing lines)" % (i, path, len(lines), timed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
