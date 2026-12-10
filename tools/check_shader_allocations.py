#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail when two names share one path tracing flag bit or rt_params slot, or C++ and GLSL disagree on one.

Several branches allocate RT_FLAG_* bits and rt_params indices at the same time, and a clean merge keeps both
(8 Dec: RT_FLAG_IR_PASSES and RT_FLAG_HYBRID_GI were both bit 19, so the reuse passes' variant compiled and bound
the GI tier's gather). Checks, for every RT_FLAG_* and RT_PARAM_* name:
  - one bit (flags) or index (params) per name within C++ and within GLSL,
  - the same value in C++ (scene_shader_raytracing.h and friends) and GLSL (#define) where both define it,
  - params below RT_PARAM_COUNT,
  - no RT_FLAG_* bit inside the bits hit stages are specialized without (RT_HIT_STAGE_FLAGS_MASK in
    scene_shader_raytracing.h; the sample mode field), and no hit stage code reading those bits: a hit stage would
    see them as 0 and a flag there would silently never reach it (9 Dec: ReSTIR's hybrid replay was bit 27).
A deliberate alias says so on its line ("alias") or is defined as the other name.

    python3 tools/check_shader_allocations.py [repo root]
"""

import glob
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
BIT = r"\(?\s*1u?\s*<<\s*(\d+)\s*\)?"
CPP_FLAG = re.compile(r"^\s*(RT_FLAG_\w+)\s*=\s*" + BIT + r"\s*,?(.*)$")
GLSL_FLAG = re.compile(r"^\s*#\s*define\s+(RT_FLAG_\w+)\s+" + BIT + r"(.*)$")
CPP_PARAM = re.compile(r"^\s*static\s+constexpr\s+(?:int|uint32_t|unsigned)\s+(RT_PARAM_\w+)\s*=\s*(\d+)\s*;(.*)$")
GLSL_PARAM = re.compile(r"^\s*#\s*define\s+(RT_PARAM_\w+)\s+\(?(\d+)u?\)?(.*)$")


def scan(patterns, regex):
    found = {}  # name -> (value, where, rest)
    for pattern in patterns:
        for path in glob.glob(os.path.join(ROOT, pattern), recursive=True):
            rel = os.path.relpath(path, ROOT)
            for n, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
                m = regex.match(line)
                if m:
                    found.setdefault(m.group(1), []).append((int(m.group(2)), f"{rel}:{n}", m.group(3)))
    return found


CPP = ["servers/rendering/**/*.h", "modules/**/*.h"]
GLSL = ["servers/rendering/**/*.glsl", "modules/**/*.glsl"]
problems = []


def check(kind, cpp, glsl, skip=()):
    for side, table in (("C++", cpp), ("GLSL", glsl)):
        by_value = {}
        for name, defs in table.items():
            if name in skip:
                continue
            values = {v for v, _, _ in defs}
            if len(values) > 1:
                problems.append(
                    f"{kind} {name} has different values in {side}: " + ", ".join(f"{v} at {w}" for v, w, _ in defs)
                )
            for v, where, rest in defs:
                if "alias" in rest.lower():
                    continue
                by_value.setdefault(v, {}).setdefault(name, where)
        for v, names in sorted(by_value.items()):
            if len(names) > 1:
                problems.append(
                    f"{kind} {v} taken by {len(names)} names in {side}: "
                    + ", ".join(f"{n} ({w})" for n, w in sorted(names.items()))
                )
    for name in sorted(set(cpp) & set(glsl)):
        if name in skip:
            continue
        cv, gv = cpp[name][0], glsl[name][0]
        if cv[0] != gv[0]:
            problems.append(f"{kind} {name}: C++ {cv[0]} ({cv[1]}) but GLSL {gv[0]} ({gv[1]})")


cpp_flags, glsl_flags = scan(CPP, CPP_FLAG), scan(GLSL, GLSL_FLAG)
check("RT flag bit", cpp_flags, glsl_flags)
cpp_params, glsl_params = scan(CPP, CPP_PARAM), scan(GLSL, GLSL_PARAM)
check("rt_params index", cpp_params, glsl_params, skip=("RT_PARAM_COUNT",))
count = cpp_params.get("RT_PARAM_COUNT", [(None,)])[0][0]
if count is not None:
    for table in (cpp_params, glsl_params):
        for name, defs in table.items():
            for v, where, _ in defs:
                if name != "RT_PARAM_COUNT" and v >= count:
                    problems.append(f"rt_params index {name} = {v} at {where} is past RT_PARAM_COUNT {count}")

# Bits hit stages never see: the complement of RT_HIT_STAGE_FLAGS_MASK, defined as ~(MASK << SHIFT).
def _hit_cleared_bits():
    header = os.path.join(ROOT, "servers/rendering/renderer_rd/forward_clustered/scene_shader_raytracing.h")
    if not os.path.exists(header):
        return set(), None
    text = open(header, encoding="utf-8", errors="replace").read()
    m = re.search(r"RT_HIT_STAGE_FLAGS_MASK\s*=\s*~\(\s*(\w+)\s*<<\s*(\w+)\s*\)", text)
    if not m:
        return set(), None

    def value(name):
        v = re.search(r"\b" + name + r"\s*=\s*(0x[0-9A-Fa-f]+|\d+)", text)
        return int(v.group(1), 0) if v else None

    mask, shift = value(m.group(1)), value(m.group(2))
    if mask is None or shift is None:
        problems.append("RT_HIT_STAGE_FLAGS_MASK: could not read " + m.group(1) + " or " + m.group(2))
        return set(), None
    return {b for b in range(32) if (mask << shift) >> b & 1}, (m.group(1), m.group(2))


hit_cleared, hit_names = _hit_cleared_bits()
if hit_cleared:
    for table in (cpp_flags, glsl_flags):
        for name, defs in table.items():
            for v, where, _ in defs:
                if v in hit_cleared:
                    problems.append(
                        f"RT flag {name} = bit {v} at {where} is in the bits hit stages are specialized without "
                        f"(RT_HIT_STAGE_FLAGS_MASK, bits {min(hit_cleared)}-{max(hit_cleared)}): hit stages would never see it"
                    )
    # Hit stage code: every ray tracing shader except the [raygen] and [miss] sections of the raygen file (they get
    # the full flags). Includes count too, as hit stages may call into them; the macro definitions are skipped.
    READS = [
        (re.compile(r"\bRT_GET_SAMPLE_(?:MODE|COUNT)\s*\("), None),
        (re.compile(r"\bRT_FLAGS\s*>>\s*(\d+)"), "shift"),
        (re.compile(r"\bRT_FLAGS\s*&\s*\(?\s*1u?\s*<<\s*(\d+)"), "bit"),
        (re.compile(r"\bRT_FLAGS\s*&\s*\(?\s*(0x[0-9A-Fa-f]+)u?"), "mask"),
    ]
    files = set()
    for pattern in ("servers/rendering/renderer_rd/shaders/raytracing/**/*.glsl", "modules/**/*.glsl"):
        files.update(glob.glob(os.path.join(ROOT, pattern), recursive=True))
    for path in sorted(files):
        rel = os.path.relpath(path, ROOT)
        section = None
        in_define = False
        for n, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
            sm = re.match(r"^#\[(\w+)\]", line)
            if sm:
                section = sm.group(1)
                continue
            starts_define = re.match(r"^\s*#\s*define\s+RT_", line) is not None
            skip = in_define or starts_define
            in_define = (in_define or starts_define) and line.rstrip().endswith("\\")
            if section in ("raygen", "miss") or skip:
                continue
            code = line.split("//", 1)[0]
            for regex, kind in READS:
                for m in regex.finditer(code):
                    bad = False
                    if kind is None:
                        bad = True
                    elif kind == "shift":
                        bad = any(b >= int(m.group(1)) for b in hit_cleared)
                    elif kind == "bit":
                        bad = int(m.group(1)) in hit_cleared
                    else:
                        bad = any(int(m.group(1), 16) >> b & 1 for b in hit_cleared)
                    if bad:
                        problems.append(
                            f"{rel}:{n}: hit stage code reads rt_flags bits {min(hit_cleared)}-{max(hit_cleared)}, which hit stages are "
                            f"specialized without (RT_HIT_STAGE_FLAGS_MASK); read them in raygen or move the flag: {code.strip()}"
                        )

for p in problems:
    print("ALLOCATION: " + p)
print(
    f"check_shader_allocations: {len(cpp_flags) + len(glsl_flags)} flag and {len(cpp_params) + len(glsl_params)} param definitions, {len(problems)} problem(s)"
)
sys.exit(1 if problems else 0)
