#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""TLAS fill gate: read the BERLENGA_TLAS_CPU_STATS lines of an engine log and fail when the steady-state work the
render thread redoes every frame is over budget (docs/ideas/persistent-instances.md, stage C).

Usage: tlas_cpu_gate.py LOG [--budget tools/tlas_cpu_budget.json] [--scene grass_wind] [--skip-samples 1]

The 4090 meadow frame was CPU-bound on this work three times (8 Nov open world, 22 Dec tet cage rows, 22 Dec MultiMesh
gathers): each time a kind of instance fell back to being gathered, expanded and uploaded again every frame, and nothing
noticed. This gate reads, per settled sample (RT_TLAS_* lines after the scene has no pending surface):
- frame_rows: geometry rows rebuilt and uploaded this frame (RT_TLAS_CPU);
- written_instances: TLAS instances written this frame, per-frame ones plus slots written again (RT_TLAS_CPU
  per_frame_instances + slot_written);
- mm_not_kept: listed MultiMesh instances that didn't keep their slot (RT_TLAS_KEEP, every outcome but "kept").
They are counts on a fixed scene and frame count, so they are exact on any machine. Milliseconds are printed for the
record, never judged: lavapipe's timings move 20% between launches (lessons 24, 33).

The budget is a ratchet: each stage C step lowers it to what it measured. Work that must run every frame raises it in
the same commit, where a reviewer sees it.
Exit 0 PASS, 1 FAIL, 2 no samples.
"""

import argparse
import json
import os
import re
import sys

CPU = re.compile(r"^RT_TLAS_CPU (.*)$")
KEEP = re.compile(r"^RT_TLAS_KEEP [^:]*: (.*)$")
KEEP_ITEM = re.compile(r"(\d+) \(MultiMesh (\d+)\)")
PENDING = re.compile(r"pending_surfaces=(\d+)")
METRICS = ("frame_rows", "written_instances", "mm_not_kept")


def read_samples(path):
	"""Settled samples: each RT_TLAS_CPU line (with the RT_TLAS_KEEP line after it) once an RT_MEM_STATS line said
	pending_surfaces=0. A sample whose interval started before that is dropped by --skip-samples."""
	samples = []
	settled = False
	current = None
	with open(path, encoding="utf-8", errors="replace") as f:
		for line in f:
			line = line.rstrip("\n")
			m = PENDING.search(line)
			if m and line.startswith("RT_MEM"):
				settled = int(m.group(1)) == 0
				continue
			m = CPU.match(line)
			if m:
				vals = {}
				for kv in m.group(1).split():
					if "=" in kv:
						k, v = kv.split("=", 1)
						try:
							vals[k] = float(v)
						except ValueError:
							pass
				current = {
					"settled": settled,
					"frame_rows": vals.get("frame_rows", 0.0),
					"written_instances": vals.get("per_frame_instances", 0.0) + vals.get("slot_written", 0.0),
					"total_ms": vals.get("total_ms", 0.0),
					"instances": vals.get("instances", 0.0),
					"mm_not_kept": None,
				}
				samples.append(current)
				continue
			m = KEEP.match(line)
			if m and current is not None:
				items = KEEP_ITEM.findall(m.group(1))
				current["mm_not_kept"] = float(sum(int(mm) for _, mm in items[1:]))
	return samples


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("log")
	ap.add_argument("--budget", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "tlas_cpu_budget.json"))
	ap.add_argument("--scene", default="grass_wind")
	ap.add_argument("--skip-samples", type=int, default=1, help="settled samples dropped first (interval straddling the settle)")
	args = ap.parse_args()

	with open(args.budget, encoding="utf-8") as f:
		budget = json.load(f)[args.scene]
	samples = [s for s in read_samples(args.log) if s["settled"]][args.skip_samples:]
	if not samples:
		print(f"TLAS CPU gate: NO SAMPLES (no settled RT_TLAS_CPU line in {args.log}; BERLENGA_TLAS_CPU_STATS set?)")
		return 2

	failed = []
	report = []
	for metric in METRICS:
		values = [s[metric] for s in samples if s[metric] is not None]
		if not values:
			failed.append(f"{metric}: no samples")
			continue
		worst = max(values)
		limit = float(budget[metric])
		report.append(f"{metric} max {worst:.0f} (budget {limit:.0f})")
		if worst > limit:
			failed.append(f"{metric} {worst:.0f} over budget {limit:.0f}")
	ms = sorted(s["total_ms"] for s in samples)
	report.append(f"TLAS fill median {ms[len(ms) // 2]:.1f} ms (not judged)")
	print(f"TLAS CPU gate ({args.scene}, {len(samples)} settled samples): " + ", ".join(report))
	if failed:
		print("TLAS CPU gate: FAIL: " + "; ".join(failed) + ". Steady-state work per frame grew: a kind of instance is gathered, expanded or uploaded again every frame (docs/ideas/persistent-instances.md, stage C). Fix it, or raise tools/tlas_cpu_budget.json in the same commit and say why.")
		return 1
	print("TLAS CPU gate: PASS")
	return 0


if __name__ == "__main__":
	sys.exit(main())
