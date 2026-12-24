#!/usr/bin/env python3
"""Checks that steady frames rebuild no material (docs/bench/material_updates, BERLENGA_FRAME_CPU_STATS=20).

Every frame of the bench's last part sets one global texture three times, ending on the one it had, frees an instance
after each, and sets every material's parameters to the values they have. A renderer that requeues materials on each
set, or applies what is set so far when an instance is freed, rebuilds their uniform
sets and re-caches every instance drawn with them, each frame: 14 ms of CPU in a scene with 1,000 plant materials.

    tools/material_updates_gate.py LOG
"""

import re
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
        lines = f.read().split("MATERIALS_STEADY", 1)
    if len(lines) != 2:
        print("material updates FAIL: no MATERIALS_STEADY line")
        return 1
    # The first report after the line still holds frames from before it.
    reports = [line for line in lines[1].splitlines() if line.startswith("FRAME_CPU_SETUP")][1:]
    if not reports:
        print("material updates FAIL: no FRAME_CPU_SETUP line of steady frames (BERLENGA_FRAME_CPU_STATS=20)")
        return 1
    worst = 0.0
    for line in reports:
        for key in ("materials", "material_sets_made"):
            # "materials=" is also a timing (mean/max): the counts come after the bar.
            m = re.search(r"\b%s=([0-9.]+)" % key, line.split("|", 1)[1])
            worst = max(worst, float(m.group(1)) if m else float("inf"))
    if worst > 0.0:
        print(f"material updates FAIL: {worst:g} materials rebuilt per steady frame, 0 expected")
        return 1
    print(f"material updates PASS: 0 materials rebuilt in {len(reports)} reports of steady frames")
    return 0


if __name__ == "__main__":
    sys.exit(main())
