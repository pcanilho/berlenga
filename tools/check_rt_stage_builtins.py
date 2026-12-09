#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail when code compiled into a ray tracing stage that has no hit names a hit-only built-in.

The shadow callables (#[callable]) and, with raygen_inline_shadows, the raygen compile the material helpers too
(raytracing_hit_inc.glsl, raytracing_material_eval_inc.glsl, ...). Those stages have no gl_HitTEXT, gl_ObjectToWorldEXT
and so on: shared code reaches them through the RT_* macros of raytracing_inc.glsl (RT_HIT_T, RT_OBJECT_TO_WORLD, ...),
which each stage defines. A raw built-in in a shared file compiles in the closest hit and breaks every callable at
pipeline build time, on the GPU only. This walks the includes of the callable section (and the raygen's inline-shadow
block) and reports raw hit built-ins outside branches those stages skip (conditions are evaluated with RT_STAGE_CLOSEST_HIT, RT_STAGE_ANY_HIT and
RT_STAGE_INTERSECTION undefined, tools/pp_cond.py), and outside the RT_* macro definitions themselves.

    python3 tools/check_rt_stage_builtins.py [repo root]
"""

import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pp_cond import Branches  # noqa: E402

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..")
DIR = os.path.join(ROOT, "servers/rendering/renderer_rd/shaders/raytracing")
MAIN = os.path.join(DIR, "scene_raytracing_raygen.glsl")
HIT_ONLY = re.compile(
    r"\bgl_(HitTEXT|RayTmaxEXT|RayTminEXT|ObjectToWorldEXT|WorldToObjectEXT|ObjectToWorld3x4EXT|WorldToObject3x4EXT|"
    r"InstanceCustomIndexEXT|PrimitiveID|InstanceID|GeometryIndexEXT|HitKindEXT|WorldRayOriginEXT|WorldRayDirectionEXT|"
    r"ObjectRayOriginEXT|ObjectRayDirectionEXT|IncomingRayFlagsEXT|ClusterIDNV|HitTriangleVertexPositionsEXT|CullMaskEXT|"
    r"HitLSSPositionsNV|HitLSSRadiiNV|HitIsLSSNV)\b"
)
# Not defined in the callable and raygen stages; conditions on them are evaluated, other macros stay unknown.
NO_HIT_STAGE = {"RT_STAGE_CLOSEST_HIT": False, "RT_STAGE_ANY_HIT": False, "RT_STAGE_INTERSECTION": False}


def section(name):
    text = open(MAIN).read()
    m = re.search(r"^#\[" + name + r"\]\n(.*?)(?=^#\[|\Z)", text, re.S | re.M)
    return m.group(1) if m else ""


def includes(text, base):
    return [os.path.normpath(os.path.join(base, m)) for m in re.findall(r'^\s*#include "([^"]+)"', text, re.M)]


def scan(path, seen, problems):
    if path in seen or not os.path.exists(path):
        return
    seen.add(path)
    lines = open(path).read().split("\n")
    branches = Branches(NO_HIT_STAGE)  # Code under a hit-stage-only branch never reaches these stages.
    for i, line in enumerate(lines, 1):
        s = line.strip()
        if branches.directive(s):
            continue
        if branches.skipped():
            continue
        if s.startswith("#include"):
            for inc in includes(line, os.path.dirname(path)):
                scan(inc, seen, problems)
            continue
        if s.startswith("//") or s.startswith("#define RT_"):
            continue
        if HIT_ONLY.search(s.split("//")[0]):
            problems.append(f"{os.path.relpath(path, ROOT)}:{i}: {s[:120]}")


problems: list[str] = []
seen: set[str] = set()
for name in ("callable",):
    for inc in includes(section(name), DIR):
        scan(inc, seen, problems)
# The raygen's inline-shadow block includes the hit helpers with stubbed built-ins.
rg = section("raygen")
m = re.search(r"#if defined\(USE_RAY_QUERY_SHADOWS\) && defined\(RT_RAYGEN_INLINE_SHADOWS\)\n(.*?)#else", rg, re.S)
if m:
    for inc in includes(m.group(1), DIR):
        scan(inc, seen, problems)

if problems:
    print(
        "Hit-only built-ins in code compiled into callables or the raygen (use the RT_* macros of raytracing_inc.glsl):"
    )
    print("\n".join(problems))
    sys.exit(1)
print(f"OK: {len(seen)} shader files reachable from the callable and raygen-inline code use no raw hit built-in.")
