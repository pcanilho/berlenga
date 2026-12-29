#!/usr/bin/env python3
# This file is part of Berlenga. Licensed under the Mozilla Public License 2.0 (see COPYRIGHT.txt).
"""What a phone's run of a docs/bench scene measured, as Markdown (tools/phone_test.sh, phone-test-device.yml).

phone_test_report.py OUT_DIR

mobile_smoke: each feature's cost is its GPU time less the mean of the two plain shots around it, so heat building up over the run
doesn't count as a cost. Reads mobile_smoke_report.json (--measure, --times, --heat, --hints).
The phone_* scenes: each one's verdict, the lines it printed and the numbers of its <name>_report.json.
Both: heat.csv from the test app.
"""

import csv
import glob
import json
import os
import re
import sys

# PowerManager.THERMAL_STATUS_*
STATUS = ["none", "light", "moderate", "severe", "critical", "emergency", "shutdown"]


def table(p_head, p_rows):
    lines = ["| " + " | ".join(p_head) + " |", "|" + " --- |" * len(p_head)]
    return "\n".join(lines + ["| " + " | ".join(str(c) for c in row) + " |" for row in p_rows])


def features(p_shots):
    still = [s for s in p_shots if s["shot"] != "heat" and "hints" not in s]
    timed = [s for s in still if s.get("timed")] or still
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


# --gpu-profile: a table of passes a second. The first one after a shot begins holds frames of the shot before, unless it is the only one.
def passes(p_dir):
    shots, tables, reading = {}, [], None
    for line in open(os.path.join(p_dir, "log.txt"), errors="replace"):
        text = re.sub(r"^.*?/godot *\([ 0-9]+\): ?", "", line.rstrip("\n"))
        if text.startswith("GPU PROFILE (total"):
            reading = {}
            tables.append(reading)
        elif reading is not None and (found := re.match(r"\s*-(.+): ([0-9.]+)ms$", text)):
            reading[found[1].strip()] = float(found[2])
        else:
            reading = None
            if "MOBILE_SMOKE measured " in text:
                row = json.loads(text.split("MOBILE_SMOKE measured ", 1)[1])
                if row["timed"]:
                    shots.setdefault(row["shot"], []).extend(tables[1:] or tables)
                tables = []
            elif found := re.match(r"PHONE_SCENE (\S+)", text):
                shots.setdefault(found[1], []).extend(tables[1:] or tables)
                tables = []
    shots = {shot: found for shot, found in shots.items() if found}
    if not shots:
        return ""
    mean = {shot: {name: sum(t.get(name, 0.0) for t in found) / len(found) for t in found for name in t} for shot, found in shots.items()}
    names = sorted({name for shot in mean.values() for name in shot}, key=lambda n: -max(shot.get(n, 0.0) for shot in mean.values()))
    rows = [[name] + ["%.2f" % shot[name] if shot.get(name, 0.0) >= 0.05 else "" for shot in mean.values()] for name in names]
    return table(["GPU ms by pass"] + list(mean), [row for row in rows if any(row[1:])])


# The same for an example (misc/dist/phone_test/example_times.gd): by stop, a table for each lap. A second's table that began before
# the ship came to the stop is left out where the stop has another.
def passes_by_stop(p_dir):
    laps, at, tables, reading = {}, None, [], None

    def close():
        if at and tables:
            lap, _, stop = at.partition("/")
            laps.setdefault(lap, {}).setdefault(stop, []).extend(tables[1:] or tables)

    for line in open(os.path.join(p_dir, "log.txt"), errors="replace"):
        text = re.sub(r"^.*?/godot *\([ 0-9]+\): ?", "", line.rstrip("\n"))
        if found := re.match(r"GPU PROFILE \(total ([0-9.]+)ms", text):
            reading = {"all": float(found[1])}
            tables.append(reading)
        elif reading is not None and (found := re.match(r"\s*-(.+): ([0-9.]+)ms$", text)):
            reading[found[1].strip()] = float(found[2])
        elif found := re.match(r"TIMES_AT (.+)", text):
            close()
            at, tables, reading = found[1].strip(), [], None
        elif text.startswith("PHONE_SCENE"):
            close()
            at, tables = None, []
    close()
    text = []
    for lap, stops_ in laps.items():
        mean = {stop: {name: sum(t.get(name, 0.0) for t in found) / len(found) for name in {n for t in found for n in t}} for stop, found in stops_.items()}
        names = sorted({n for m in mean.values() for n in m}, key=lambda n: -max(m.get(n, 0.0) for m in mean.values()))
        rows = [[n] + ["%.1f" % m[n] if m.get(n, 0.0) >= 0.1 else "" for m in mean.values()] for n in names]
        text.append("**GPU ms by pass, lap %s**\n\n" % lap + table(["Pass"] + list(mean), [r for r in rows if any(r[1:])]))
    return "\n\n".join(text)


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
            rates = [float(s["refresh_hz"]) for s in samples if s.get("refresh_hz")]
            if rates:
                share = {rate: sum(round(r) == rate for r in rates) for rate in sorted({round(r) for r in rates}, reverse=True)}
                text.append("The screen ran at %s, and can do %d Hz. No frame time can be shorter than the screen's own." % (
                    ", ".join("%d Hz (%d%% of the time)" % (rate, round(100 * n / len(rates))) for rate, n in share.items()),
                    round(float(samples[-1]["fastest_hz"]))))
    return "\n\n".join(text)


# --hints: the same shot with Android's performance hints on, off, off and on, and what the engine says it reported (--verbose).
def hints(p_shots, p_dir):
    scales, scale = [], "" # Of dynamic resolution at each row's end (--verbose).
    for line in open(os.path.join(p_dir, "log.txt"), errors="replace"):
        if found := re.search(r"DYNRES scale [0-9.]+ -> ([0-9.]+)", line):
            scale = found[1]
        elif re.search(r'MOBILE_SMOKE measured .*"hints":', line):
            scales.append(scale)
    rows = [[s["shot"].removeprefix("hints_"), "on" if s["hints"] else "off", "%.2f" % s["gpu_ms"], "%.2f" % s["cpu_ms"],
             "%.1f" % s["frame_ms"], "%.1f" % s["slowest_ms"]] for s in p_shots if "hints" in s]
    for row, found in zip(rows, scales):
        row.append(found if "scaled" in row[0] else "")
    if not rows:
        return ""
    said = [line.split("Android performance hints: ", 1)[1].strip() for line in open(os.path.join(p_dir, "log.txt"), errors="replace") if "Android performance hints: " in line]
    return table(["Shot", "Performance hints", "GPU ms", "CPU ms", "frame ms", "slowest ms", "render scale at the end"], rows) + "\n\nThe engine on its hints: " + (" ".join(said[:2] + said[-2:]) or "nothing")


# What the driver allows, of vulkan.json, and decides which path a feature takes.
LIMITS = ["maxPerStageDescriptorStorageBuffers", "maxPerStageDescriptorStorageImages", "maxComputeWorkGroupInvocations", "shaderFloat16",
          "storageBuffer16BitAccess", "shaderStorageImageReadWithoutFormat", "shaderStorageImageWriteWithoutFormat", "shaderInt64", "multiDrawIndirect",
          "drawIndirectFirstInstance"]


def driver(p_dir):
    path = os.path.join(p_dir, "vulkan.json")
    try:
        caps = json.load(open(path))
    except (OSError, ValueError):
        return ""
    found = {}

    def look(p_node):
        for key, value in p_node.items() if isinstance(p_node, dict) else enumerate(p_node):
            if isinstance(value, (dict, list)):
                look(value)
            elif key in LIMITS:
                found.setdefault(key, value)

    look(caps)
    return table(["The driver", "Allows"], [[k, found.get(k, "not given")] for k in LIMITS])


def said_wrong(p_dir):
    lines = []
    for line in open(os.path.join(p_dir, "log.txt"), errors="replace"):
        found = re.search(r"[WE]/godot *\([ 0-9]+\): (.*)", line)
        if found and re.match(r"((SHADER|SCRIPT|USER) )?(ERROR|WARNING): ", found[1]) and found[1] not in lines:
            lines.append(found[1].strip())
    return "Warnings and errors:\n\n" + "\n".join("- " + line for line in lines) if lines else ""


def stops(p_dir):
    text = []
    for path in sorted(glob.glob(os.path.join(p_dir, "*_report.json"))):
        report = json.load(open(path))
        rows = report.get("stops", [])
        for lap in dict.fromkeys(r["lap"] for r in rows):
            text.append("**Lap: %s**\n\n" % lap + table(
                ["Stop", "fps", "aim", "late", "p99 ms", "worst ms", "GPU ms", "GPU p99", "render CPU ms", "physics ms", "steps", "drawn scale", "draws", "triangles"],
                [[r["stop"], r["fps"], r["target"], "%.1f%%" % (100 * r["late"]), r["ms_p99"], r["ms_worst"], r["gpu_ms"], r["gpu_ms_p99"],
                    r["cpu_ms"], r["physics_ms"], r.get("steps", ""), r["scale"], r["draws"], r["triangles"]] for r in rows if r["lap"] == lap]))
        if rows and report["resolution_held"]:
            text.append("\n".join("- " + line for line in report["resolution_held"]))
    return "\n\n".join(text)


def phone_scenes(p_dir):
    text = []
    verdicts, said = [], []
    for line in open(os.path.join(p_dir, "log.txt"), errors="replace"):
        found = re.search(r"(PHONE_[A-Z]+) (.*)", line)
        if found and found[1] == "PHONE_SCENE":
            name, _, verdict = found[2].strip().partition(" ")
            verdicts.append([name, verdict])
        elif found:
            said.append(found[2].strip())
    if not verdicts:
        return ""
    text.append(table(["Scene", "Result"], verdicts))
    if said:
        text.append("\n".join("- " + line for line in said))
    for name, _ in verdicts:
        path = os.path.join(p_dir, name + "_report.json")
        if os.path.exists(path):
            report = json.load(open(path))
            text.append("**%s**\n\n" % name + table(["What", "Value"], [[k, round(v, 3) if isinstance(v, float) else v] for k, v in report.items() if k not in ("fails", "stops", "resolution_held")]))
    return "\n\n".join(text)


def main():
    folder = sys.argv[1]
    smoke = os.path.join(folder, "mobile_smoke_report.json")
    if os.path.exists(smoke):
        report = json.load(open(smoke))
        print("### %s, %s\n" % (report["device"], report["gpu"]))
        print("%s, Vulkan %s, %d x %d, %s renderer\n" % (report["system"], report["driver"], report["width"], report["height"], report["renderer"]))
        print(features(report["shots"]) + "\n")
    else:
        report = {"shots": []}
        print("### %s\n" % os.path.basename(os.path.abspath(folder)))
    for text in (passes(folder), stops(folder), passes_by_stop(folder), phone_scenes(folder), heat(report["shots"], folder), hints(report["shots"], folder), driver(folder), said_wrong(folder)):
        if text:
            print(text + "\n")


main()
