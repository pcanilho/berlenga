#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail when two names share one path tracing flag bit or rt_params slot, or C++ and GLSL disagree on one.

Several branches allocate RT_FLAG_* bits and rt_params indices at the same time, and a clean merge keeps both
(8 Dec: RT_FLAG_IR_PASSES and RT_FLAG_HYBRID_GI were both bit 19, so the reuse passes' variant compiled and bound
the GI tier's gather). Checks, for every RT_FLAG_* and RT_PARAM_* name:
  - one bit (flags) or index (params) per name within C++ and within GLSL,
  - the same value in C++ (scene_shader_raytracing.h and friends) and GLSL (#define) where both define it,
  - params below RT_PARAM_COUNT.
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

for p in problems:
    print("ALLOCATION: " + p)
print(
    f"check_shader_allocations: {len(cpp_flags) + len(glsl_flags)} flag and {len(cpp_params) + len(glsl_params)} param definitions, {len(problems)} problem(s)"
)
sys.exit(1 if problems else 0)
