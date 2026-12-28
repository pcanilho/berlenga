#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Reach gate: a speed-up that is on must be seen working in the scenes it is for.

    python3 tools/perf_reach.py static [ROOT]             every speed-up that is on by default has an entry
    python3 tools/perf_reach.py check RUN_DIR [--only NAME ...]   the sentinel logs under RUN_DIR
    python3 tools/perf_reach.py log NAME FILE [--cloud] [--shot SHOT]   one log, as scene NAME; --cloud: from a software
                                                          driver; --shot: of a --shots launch, the one whose picture is SHOT

Why: a setting's value does not prove that its code runs, or that it runs on what it is for. By 24 Dec the ground's page
cache was merged on correct pictures and held a tenth of the pages path tracing wanted, the persistent slots kept 210 of
the valley's 3,270 entries, and the assembled plants' parts were never culled one by one. All of it was "on".

tools/perf_reach.json names, for each setting, the PERF_FEATURES counters (docs/ideas/perf-feature-audit.md) that show
its work and the least (or most) they must reach in a scene:

    "rendering/gpu_driven/part_culling": {"meadow_raster": {"parts_tested": 100000}, "none": {"valley_raster": "why"}}
    "a/b": 0.5   a share: counter a over counter b
    "a": "<=5"   the most, not the least
    "rt_material_features&SER_HINTS": 1   the bit RT_MATERIAL_FEATURE_SER_HINTS of the last trace. It says that the shaders
                 were asked, so it stands beside a count of what they reach
    "known": {"valley_pt": "what is wrong, who has it"}   printed, and not a failure until it is fixed
    "as_played": true    judged only in a log without GPU PROFILE lines, which keep async work on the main queue
    "by_turns": "why"    a share of nothing is not judged: the timed frames can miss its turn
    "uncounted": "why"   on, with no counter: say what would show it
    "watch": "what"      not a setting but what a frame must not do, whichever setting causes it: its name is free
    "picture": "what"    a look, not a speed-up

static fails for a speed-up without an entry, an entry whose setting is gone or off, and a counter the engine does not
have. check and log fail for a counter past its limit, and for one the log does not print. A log of phone_test has a line
for each shot, and every one is judged. A cloud run is started with BERLENGA_SKIP_GPU=1 (raster) or =2 (path traced) and
RD_ASYNC_COMPUTE=force, without which a software driver has no async groups, and BERLENGA_COMPUTE_RASTER=2, without which it
draws no plants in compute. Exit 1 on a failure, 2 when a log is missing or has no PERF_FEATURES line.
"""

import argparse
import functools
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SENTINELS = ("meadow_raster", "meadow_pt", "valley_raster", "valley_pt")
# With what no sentinel launch draws: the raster scenes on the Mobile renderer, and docs/bench/mobile_smoke with --measure.
# valley_floor, valley_jump and valley_ssao: shots of docs/bench/landscape/reach_shots.txt, on foot, settled, right after a jump,
# and with ambient occlusion, which has the depth pass write normals.
SCENES = SENTINELS + ("meadow_mobile", "valley_mobile", "phone_test", "valley_floor", "valley_jump", "valley_ssao")
# Where speed-ups live. A new group of settings belongs here.
GROUPS = (
    "rendering/environment/sky/",
    "rendering/forward_clustered/normals_after_depth",
    "rendering/forward_clustered/ssao_normals_from_depth",
    "rendering/forward_clustered/visibility_resolve",
    "rendering/gpu_driven/",
    "rendering/lights_and_shadows/",
    "rendering/mesh_lod/",
    "rendering/pathtracing/",
    "rendering/reflections/sky_reflections/",
    "rendering/shading/",
    "rendering/streaming/",
    "rendering/terrain/",
    "rendering/textures/stochastic_filtering",
    "rendering/textures/streaming/",
    "rendering/transparency/cull_hidden_refraction",
)
# Read back from the card, or of what a software driver lacks: 0 in a cloud count (BERLENGA_SKIP_GPU). A ground tile
# takes the pages' shader once its drawn pixels have reported (Landscape3D::_update_page_shader()).
CARD_ONLY = {"rt_reordering", "rt_omm_built", "rt_radiance_cells_percent", "rt_radiance_ready_percent", "rt_bounce_unlit_percent", "rt_tiny_culled", "ground_served_percent",
             "ground_draws_page", "ground_pages_percent", "cull_records_occluded", "cull_records_unmarked", "compute_shadow_ktris", "compute_camera_ktris", "rt_omm_two_state"}
# 0 on a driver with one queue unless the run has RD_ASYNC_COMPUTE=force.
ASYNC = {"async_groups", "sky_compute", "sky_specialized"}
WORDS = ("none", "known", "as_played", "by_turns", "uncounted", "picture", "watch")
DEFINED = re.compile(r'GLOBAL_DEF\w*\(\s*(?:PropertyInfo\(\s*Variant::BOOL,\s*)?"(rendering/[^"]+)"[^;]*?,\s*(true|false)\s*\)\s*;')
NUMBER = re.compile(r'GLOBAL_DEF\w*\(\s*PropertyInfo\(\s*Variant::(?:INT|FLOAT),\s*"(rendering/[^"]+)"[^;]*?,\s*(-?[\d.]+)f?\s*\)\s*;')
KEY_VALUE = re.compile(r"(\w+)=(-?\d+)")
SHOT = re.compile(r"_SHOT \d+ of \d+ out=(?:\S*[/\\])?([^/\\\s]+)\.\w+(?=\s|$)|^MOBILE_SMOKE shot (\w+)")


def load():
    with open(os.path.join(HERE, "perf_reach.json"), encoding="utf-8") as f:
        return json.load(f)


def switches(root):
    """Each boolean setting of GROUPS and whether it is on by default, and each number of them and whether it isn't 0."""
    out = {}
    numbers = {}
    for top in ("servers", "modules", "scene", "drivers", "core"):
        for directory, _dirs, files in os.walk(os.path.join(root, top)):
            for name in files:
                if not name.endswith(".cpp"):
                    continue
                with open(os.path.join(directory, name), encoding="utf-8", errors="replace") as f:
                    text = f.read()
                if "GLOBAL_DEF" not in text:
                    continue
                for m in DEFINED.finditer(text):
                    if m.group(1).startswith(GROUPS):
                        out[m.group(1)] = m.group(2) == "true"
                for m in NUMBER.finditer(text):
                    if m.group(1).startswith(GROUPS):
                        numbers[m.group(1)] = float(m.group(2)) != 0.0
    return out, numbers


def engine_counters(root):
    with open(os.path.join(root, "servers/rendering/rendering_perf_features.h"), encoding="utf-8") as f:
        text = f.read()
    return set(re.findall(r'"(\w+)",', text.split("names[] = {", 1)[1].split("};", 1)[0]))


def check_static(root):
    features = load()
    on, numbers = switches(root)
    have = engine_counters(root)
    problems = []
    for setting, default in sorted(on.items()):
        if default and setting not in features:
            problems.append("%s is on by default and has no entry: name its counter, or say why there is none" % setting)
    for setting, entry in features.items():  # A number (a budget) may have an entry; it isn't asked for one.
        if "watch" in entry:
            if setting in on or setting in numbers:
                problems.append("%s is a setting: it needs no watch" % setting)
        elif setting not in on and setting not in numbers:
            problems.append("%s: no such setting" % setting)
        elif not on.get(setting, numbers.get(setting)):
            problems.append("%s is off by default: take its entry out" % setting)
        for word in entry:
            if word not in WORDS and word not in SCENES:
                problems.append("%s: %s is neither a scene nor a known word" % (setting, word))
        if not any(word in entry for word in SCENES + ("uncounted", "picture", "none")):
            problems.append("%s: the entry says nothing" % setting)
        for scene in SCENES:
            for rule in entry.get(scene, {}):
                if "&" in rule and rule.split("&")[1] not in feature_bits(root):
                    problems.append("%s: the path tracer has no feature %s" % (setting, rule.split("&")[1]))
                for counter in counters_of(rule):
                    if counter not in have:
                        problems.append("%s: the engine has no counter %s" % (setting, counter))
    for p in problems:
        print("perf_reach: " + p)
    counted = sum(1 for e in features.values() if any(s in e for s in SCENES))
    uncounted = sum(1 for e in features.values() if "uncounted" in e)
    print("perf_reach: %d settings on, %d with a count, %d without one, %d problems" % (sum(on.values()), counted, uncounted, len(problems)))
    return 1 if problems else 0


def read_log(path):
    """The counters of each PERF_FEATURES line with its shot's name ("" without one), and whether the log is of a profiled run."""
    with open(path, "rb") as f:
        raw = f.read()
    text = raw.decode("utf-16" if raw[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8", errors="replace")
    lines = []
    shot = ""
    for line in text.splitlines():
        named = SHOT.search(line)
        if named:
            shot = named.group(1) or named.group(2)
        elif "PERF_FEATURES frames=" in line:
            lines.append((shot, {k: int(v) for k, v in KEY_VALUE.findall(line)}))
    return lines, "GPU PROFILE (" in text


def counters_of(rule):
    return rule.split("&")[0].split("/")


@functools.lru_cache
def feature_bits(root):
    """The path tracer's RT_MATERIAL_FEATURE_* bits by name, as the engine's source has them."""
    with open(os.path.join(root, "servers/rendering/renderer_rd/forward_clustered/scene_shader_raytracing.h"), encoding="utf-8") as f:
        return {name: int(bit) for name, bit in re.findall(r"RT_MATERIAL_FEATURE_(\w+) = (\d+);", f.read())}


def measure(rule, counters):
    """The rule's value; None when the log lacks one of its counters, or counted nothing to take a share of."""
    names = counters_of(rule)
    if any(n not in counters for n in names):
        return None
    if "&" in rule:
        return int(counters[names[0]] & feature_bits(os.path.dirname(HERE)).get(rule.split("&")[1], 0) != 0)
    if len(names) == 1:
        return counters[rule]
    return counters[names[0]] / counters[names[1]] if counters[names[1]] else None


def limit_of(limit):
    """A rule's limit as (value, whether it is the most)."""
    most = isinstance(limit, str)
    return float(limit.removeprefix("<=") if most else limit), most


def check_log(scene, path, cloud=False, shot=""):
    lines, profiled = read_log(path)
    # The phone test's far shot switches the kept shadows off, to draw what they must match.
    lines = [counters for name, counters in lines if (name == shot if shot else scene != "phone_test" or name != "far")]
    if not lines:
        print("REACH %s: no PERF_FEATURES line%s in %s" % (scene, " of shot " + shot if shot else "", path))
        return 2
    lines = lines if scene == "phone_test" else lines[-1:]
    failed = passed = 0
    for setting, entry in load().items():
        if scene not in entry:
            continue
        if entry.get("as_played") and profiled:
            print("REACH %s: not judged under --gpu-profile: %s" % (scene, setting))
            continue
        for rule, limit in entry[scene].items():
            names = counters_of(rule)
            if cloud and CARD_ONLY.intersection(names):
                print("REACH %s: needs a graphics card: %s %s" % (scene, setting, rule))
                continue
            limit, most = limit_of(limit)
            known = entry.get("known", {}).get(scene)
            missed = []
            judged = 0
            for i, counters in enumerate(lines):
                value = measure(rule, counters)
                if value is None and "by_turns" in entry and all(n in counters for n in names):
                    continue
                judged += 1
                if value is not None and (value <= limit if most else value >= limit):
                    continue
                shown = ("not printed" if any(n not in counters for n in names) else "nothing counted") if value is None else "%g" % round(value, 3)
                missed.append(shown + (" in shot %d of %d" % (i + 1, len(lines)) if len(lines) > 1 else ""))
            if not judged:
                print("REACH %s: not judged, its turn was not in the timed frames (%s): %s %s" % (scene, entry["by_turns"], setting, rule))
                continue
            if not missed:
                passed += 1
                if known:
                    print("REACH %s: reaches again, take its note out: %s (%s)" % (scene, setting, known))
                continue
            hint = "; run it with RD_ASYNC_COMPUTE=force" if cloud and ASYNC.intersection(names) else ""
            print("REACH %s: %s %s: %s %s, at %s %g%s%s" % (scene, "KNOWN" if known else "FAIL", setting, rule, ", ".join(missed), "most" if most else "least", limit, hint, " (%s)" % known if known else ""))
            failed += not known
    print("REACH %s: %d counts reached, %d failed" % (scene, passed, failed))
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="mode", required=True)
    p = sub.add_parser("static")
    p.add_argument("root", nargs="?", default=os.path.dirname(HERE))
    p = sub.add_parser("check")
    p.add_argument("run_dir")
    p.add_argument("--only", nargs="*", default=SENTINELS, choices=SCENES)
    p = sub.add_parser("log")
    p.add_argument("scene", choices=SCENES)
    p.add_argument("file")
    p.add_argument("--cloud", action="store_true")
    p.add_argument("--shot", default="")
    a = ap.parse_args()
    if a.mode == "static":
        return check_static(a.root)
    if a.mode == "log":
        return check_log(a.scene, a.file, a.cloud, a.shot)
    results = []
    for scene in a.only:
        want = "SENT_%s.log" % scene
        path = next((os.path.join(d, want) for d, _dirs, files in os.walk(a.run_dir) if want in files), None)
        if path is None:
            print("REACH %s: no %s under %s" % (scene, want, a.run_dir))
        results.append(check_log(scene, path) if path else 2)
    print("REACH " + ("FAIL" if 1 in results else "INCOMPLETE" if 2 in results else "PASS"))
    return 1 if 1 in results else 2 if 2 in results else 0


if __name__ == "__main__":
    sys.exit(main())
