#!/usr/bin/env python3
"""Fail when small copies of a big mesh draw more than the same stones built small (docs/bench/copy_levels).

copy_levels.py BUILT.log SCALED.log: the last MM_CULL_VIEW counts, the camera's triangles within 10 % and the shadow
maps' triangles per stone together within 25 %. Not the shadow maps' total: a launch prints now and then one report more
while its pipelines compile, which counts some of the same stones twice (1021k for 926k, in 2 of 12 launches), and
their culling margins, which go by the mesh, keep a few more of the scaled stones.
"""

import re
import sys


def last(path):
    views = {}
    with open(path, encoding="utf-8", errors="replace") as log:
        for m in re.finditer(r"MM_CULL_VIEW (\S+) instances=(\d+) ktris=(\d+)", log.read()):
            views[m[1]] = (int(m[2]), int(m[3]))
    return views


built, scaled = last(sys.argv[1]), last(sys.argv[2])
bad = False
for name, wanted, limit in (("camera", lambda v: v == "camera", 1.1), ("shadows", lambda v: v.startswith("shadow"), 1.25)):
    small_n, small = (sum(x) for x in zip((0, 0), *(count for view, count in built.items() if wanted(view))))
    got_n, got = (sum(x) for x in zip((0, 0), *(count for view, count in scaled.items() if wanted(view))))
    if name == "camera":
        wrong = small == 0 or got == 0 or got > small * limit
    else:
        wrong = small == 0 or got == 0 or got / got_n > small / small_n * limit
    bad |= wrong
    print(f"{name}: {small}k triangles on {small_n} stones built small, {got}k on {got_n} scaled down{' WRONG' if wrong else ''}")
sys.exit(1 if bad else 0)
