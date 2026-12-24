#!/usr/bin/env python3
"""Fail when small copies of a big mesh draw more than the same stones built small (docs/bench/copy_levels).

copy_levels.py BUILT.log SCALED.log: the last MM_CULL_VIEW counts, the camera within 10 % and the
shadow maps together within 25 % (their culling margins go by the mesh, and pages are drawn at different times).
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
    small = sum(tris for view, (_, tris) in built.items() if wanted(view))
    got = sum(tris for view, (_, tris) in scaled.items() if wanted(view))
    wrong = small == 0 or got == 0 or got > small * limit
    bad |= wrong
    print(f"{name}: {small}k triangles built small, {got}k scaled down{' WRONG' if wrong else ''}")
sys.exit(1 if bad else 0)
