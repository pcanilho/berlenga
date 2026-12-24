#!/usr/bin/env python3
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
"""What a phone's run of docs/bench/mobile_smoke measured, as Markdown (tools/phone_test.sh, phone-test-device.yml).

phone_test_report.py OUT_DIR

Each feature's cost is its GPU time less the mean of the two plain shots around it, so heat building up over the run
doesn't count as a cost. Reads mobile_smoke_report.json (--measure, --times, --heat) and heat.csv from the test app.
"""

import csv
import json
import os
import sys

# PowerManager.THERMAL_STATUS_*
STATUS = ["none", "light", "moderate", "severe", "critical", "emergency", "shutdown"]


def table(p_head, p_rows):
    lines = ["| " + " | ".join(p_head) + " |", "|" + " --- |" * len(p_head)]
    return "\n".join(lines + ["| " + " | ".join(str(c) for c in row) + " |" for row in p_rows])


def features(p_shots):
    timed = [s for s in p_shots if s.get("timed") and s["shot"] != "heat"] or [s for s in p_shots if s["shot"] != "heat"]
    rows = []
    for i, shot in enumerate(timed):
        cost = ""
        around = [timed[j] for j in (i - 1, i + 1) if 0 <= j < len(timed) and timed[j]["shot"] == "lit"]
        if shot["shot"] == "lit":
            if i:
                continue
        elif around:
            cost = "%+.2f" % (shot["gpu_ms"] - sum(s["gpu_ms"] for s in around) / len(around))
        rows.append([shot["shot"], "%.2f" % shot["gpu_ms"], cost, "%.2f" % shot["cpu_ms"], "%.1f" % shot["frame_ms"],
                     shot["draws"] + shot["shadow_draws"], shot["triangles"] + shot["shadow_triangles"], shot["video_mb"]])
    return table(["Shot", "GPU ms", "cost, ms", "CPU ms", "frame ms", "draws", "triangles", "video MB"], rows)


def heat(p_shots, p_dir):
    text = []
    rows = [s for s in p_shots if s["shot"] == "heat"]
    if rows:
        first = rows[0]["seconds"]
        step = max(len(rows) // 10, 1)
        picked = rows[::step] + ([rows[-1]] if (len(rows) - 1) % step else [])
        text.append(table(["Minute of the costly shot", "GPU ms", "frame ms", "slowest ms"],
                          [["%.1f" % ((r["seconds"] - first) / 60.0), "%.2f" % r["gpu_ms"], "%.1f" % r["frame_ms"], "%.1f" % r["slowest_ms"]] for r in picked]))
    path = os.path.join(p_dir, "heat.csv")
    if os.path.exists(path):
        samples = list(csv.DictReader(open(path)))
        if samples:
            headroom = [float(s["headroom"]) for s in samples if s["headroom"] not in ("NaN", "")]
            status = max(int(s["thermal_status"]) for s in samples)
            text.append("Battery %s to %s °C, thermal status at worst %s, headroom at worst %s (1 throttles), app memory at most %d MB." % (
                samples[0]["battery_celsius"], samples[-1]["battery_celsius"], STATUS[min(status, len(STATUS) - 1)],
                "%.2f" % max(headroom) if headroom else "not given", max(int(s["memory_kb"]) for s in samples) // 1024))
    return "\n\n".join(text)


def main():
    folder = sys.argv[1]
    report = json.load(open(os.path.join(folder, "mobile_smoke_report.json")))
    print("### %s, %s\n" % (report["device"], report["gpu"]))
    print("%s, Vulkan %s, %d x %d, %s renderer\n" % (report["system"], report["driver"], report["width"], report["height"], report["renderer"]))
    print(features(report["shots"]) + "\n")
    print(heat(report["shots"], folder) + "\n")


main()
