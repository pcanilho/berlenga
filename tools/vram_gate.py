#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""VRAM gate: read RD_MEMORY_REPORT blocks from an engine log and fail on unbounded growth or a projected
total over budget on the target GPU.

Usage: vram_gate.py LOG [--scene meadow|valley] [--budget-mb 21000] [--pixel-scale K] [--as-factor F] [--fixed-mb M]
       [--settle-samples N] [--grow-samples 3] [--grow-min-mb 64]

- Growth: a category (allocation kind + resource name) whose bytes rise in GROW_SAMPLES consecutive samples after the
  first SETTLE_SAMPLES, by more than GROW_MIN_MB in all, fails: a cache with no bound (14 Dec captured merges).
  Samples taken while pipelines were still compiling (compiles_in_flight > 0 on the categories line), and the one
  after, are warm-up and break a run: a path tracing variant that lands brings its materials' surfaces into the ray
  traced scene at once (22 Dec crop: BLAS and captured geometry 120 -> 1300 MB as 14 hit groups landed, flat after).
- Projection: render buffers x PIXEL_SCALE (target pixels / run pixels), acceleration structures x AS_FACTOR (target
  driver / this driver, calibrated from the same build on both), other memory x 1, plus FIXED_MB (upscaler, swapchain,
  driver). The peak projected sample over BUDGET_MB fails.
- Scene: its category budgets, and for a log from the target card what the whole process may hold (process=, which has
  the holes in the allocator's blocks and the driver's own memory in it). A walk through a streamed world holds what its
  last views left behind, so the valley is judged on a launch that jumps through a dozen views.
Exit 0 PASS, 1 FAIL, 2 no samples.
"""

import argparse
import re
import sys

HEADER = re.compile(
	r"RD memory \(frame (\d+)\): total ([\d.]+) MB, textures ([\d.]+) MB \(render buffers ([\d.]+) MB in \d+, other ([\d.]+) MB\), buffers ([\d.]+) MB, acceleration structures ([\d.]+) MB\."
)
CATEGORIES_LINE = re.compile(r"RD memory categories \(MB, frame (\d+)\): (.*)$")
# Meadow budget at 1440p, DLSS 0.75, fitting a 12 GB card (docs/ideas/vram-budget.md, VRAM thread 14 Dec), MB.
CATEGORY_BUDGETS = {
	"as": 1536.0,  # blas + blas_captured + tlas + clas_pool (persistent CLAS of streamed groups) + level_blas_pool
	"rt_geometry": 1024.0,
	"mesh_multimesh": 1536.0,  # mesh + multimesh + geometry_pool + geometry_root (streamed pages replace mesh buffers)
	"textures": 3072.0,
	"render_targets": 512.0,
	"pt_state": 307.0,
	"scratch_staging": 410.0,
	"outside_allocator": 2048.0,
	"unattributed": 102.0,
}
# The valley (landscape bench, streamed), path traced at 1440p, DLSS 0.75, with its plants (docs/ideas/vram-budget.md).
VALLEY_BUDGETS = {
	**CATEGORY_BUDGETS,
	"mesh_multimesh": 2048.0,
	"process": 10240.0,
}
SCENE_BUDGETS = {"meadow": CATEGORY_BUDGETS, "valley": VALLEY_BUDGETS}
CATEGORY = re.compile(r"^\s+([\d.]+) MB\s+in (\d+) (buffers|textures|acceleration structures)(?: \([^)]*\))?\s+(.*?)\s*$")


def read_category_lines(path):
	out = []
	with open(path, encoding="utf-8", errors="replace") as f:
		for line in f:
			m = CATEGORIES_LINE.search(line)
			if m:
				vals = {}
				for kv in m.group(2).split():
					if "=" in kv:
						k, v = kv.split("=", 1)
						try:
							vals[k] = float(v.rstrip(",."))
						except ValueError:
							pass
				vals["as"] = vals.get("blas", 0.0) + vals.get("blas_captured", 0.0) + vals.get("tlas", 0.0) + vals.get("clas_pool", 0.0) + vals.get("level_blas_pool", 0.0)
				vals["mesh_multimesh"] = vals.get("mesh", 0.0) + vals.get("multimesh", 0.0) + vals.get("geometry_pool", 0.0) + vals.get("geometry_root", 0.0)
				out.append((int(m.group(1)), vals))
	return out


def read_samples(path):
	samples = []
	current = None
	with open(path, encoding="utf-8", errors="replace") as f:
		for line in f:
			m = HEADER.search(line)
			if m:
				current = {
					"frame": int(m.group(1)),
					"total": float(m.group(2)),
					"render_buffers": float(m.group(4)),
					"textures_other": float(m.group(5)),
					"buffers": float(m.group(6)),
					"as": float(m.group(7)),
					"categories": {},
				}
				samples.append(current)
				continue
			if current is not None:
				c = CATEGORY.match(line)
				if c:
					name = re.sub(r"\s*\[[^\]]*\]$", "", c.group(4)) or "(unnamed)"
					key = c.group(3) + ": " + name
					mb, count = float(c.group(1)), int(c.group(2))
					prev = current["categories"].get(key, (0.0, 0))
					current["categories"][key] = (prev[0] + mb, prev[1] + count)
				elif line.strip() and not line.startswith(" "):
					current = None
	return samples


def main():
	ap = argparse.ArgumentParser()
	ap.add_argument("log")
	ap.add_argument("--scene", choices=sorted(SCENE_BUDGETS), default="meadow", help="whose category budgets")
	ap.add_argument("--budget-mb", type=float, default=21000.0)
	ap.add_argument("--pixel-scale", type=float, default=1.0)
	ap.add_argument("--as-factor", type=float, default=1.0)
	ap.add_argument("--fixed-mb", type=float, default=0.0)
	ap.add_argument("--settle-samples", type=int, default=1)
	ap.add_argument("--grow-samples", type=int, default=3)
	ap.add_argument("--grow-min-mb", type=float, default=64.0)
	ap.add_argument("--category-budgets", choices=["off", "warn", "fail"], default="warn",
			help="the scene's per-category budget (12 GB card target): warn until the VRAM work reaches it, then fail")
	a = ap.parse_args()

	samples = read_samples(a.log)
	cat_lines = read_category_lines(a.log)
	if not samples and not cat_lines:
		print("VRAM_GATE NO SAMPLES (run with RD_MEMORY_REPORT=<frames>)")
		return 2
	fail = False
	if samples:
		peak = None
		for s in samples:
			projected = s["render_buffers"] * a.pixel_scale + s["as"] * a.as_factor + s["textures_other"] + s["buffers"] + a.fixed_mb
			if peak is None or projected > peak[0]:
				peak = (projected, s)
		projected, s = peak
		verdict = "FAIL" if projected > a.budget_mb else "PASS"
		fail = fail or verdict == "FAIL"
		print(f"VRAM_GATE {verdict} projected peak {projected:.0f} MB (budget {a.budget_mb:.0f}) at frame {s['frame']}: logged total {s['total']:.0f} MB, AS {s['as']:.0f} MB x {a.as_factor}, render buffers {s['render_buffers']:.0f} MB x {a.pixel_scale}, buffers {s['buffers']:.0f} MB")
		if verdict == "FAIL":
			top = sorted(s["categories"].items(), key=lambda kv: -kv[1][0])[:5]
			for k, (mb, n) in top:
				print(f"  largest: {mb:9.1f} MB in {n:6d}  {k}")

	if cat_lines and a.category_budgets != "off":
		peak_cat = {}
		for _, vals in cat_lines[a.settle_samples:] or cat_lines:
			for k, v in vals.items():
				peak_cat[k] = max(peak_cat.get(k, 0.0), v)
		for k, budget in SCENE_BUDGETS[a.scene].items():
			if k in peak_cat and peak_cat[k] > budget:
				level = "FAIL" if a.category_budgets == "fail" else "WARN"
				print(f"VRAM_GATE {level} category {k}: peak {peak_cat[k]:.0f} MB over budget {budget:.0f} MB")
				fail = fail or level == "FAIL"
		af, proc = peak_cat.get("allocator_free", 0.0), peak_cat.get("process", 0.0)
		if proc > 0 and af > 0.1 * proc:
			level = "FAIL" if a.category_budgets == "fail" else "WARN"
			print(f"VRAM_GATE {level} category allocator_free: {af:.0f} MB is over 10% of process {proc:.0f} MB")
			fail = fail or level == "FAIL"

	compiling = {frame: vals.get("compiles_in_flight", 0.0) > 0 for frame, vals in cat_lines}
	tail = samples[a.settle_samples:]
	warm = []
	for i, t in enumerate(tail):
		before = tail[i - 1]["frame"] if i > 0 else None
		warm.append(compiling.get(t["frame"], False) or (before is not None and compiling.get(before, False)))
	if any(warm):
		print(f"VRAM_GATE note: {sum(warm)} of {len(tail)} samples are pipeline warm-up (compiles in flight), not judged for growth")
	keys = set()
	for t in tail:
		keys.update(t["categories"].keys())
	for k in sorted(keys):
		series = [t["categories"].get(k, (0.0, 0)) for t in tail]
		run = 0
		start = 0
		for i in range(1, len(series)):
			if warm[i]:
				run = 0
				continue
			if series[i][0] > series[i - 1][0] + 0.05:
				if run == 0:
					start = i - 1
				run += 1
				if run >= a.grow_samples and series[i][0] - series[start][0] > a.grow_min_mb:
					print(f"VRAM_GATE FAIL growth: {k} rose in {run} samples in a row, {series[start][0]:.0f} -> {series[i][0]:.0f} MB, count {series[start][1]} -> {series[i][1]}")
					fail = True
					break
			else:
				run = 0
	print(f"VRAM_GATE {'FAIL' if fail else 'PASS'} ({len(samples)} samples)")
	return 1 if fail else 0


if __name__ == "__main__":
	sys.exit(main())
