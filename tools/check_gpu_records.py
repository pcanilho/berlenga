#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail on ray tracing records the CPU and the GPU could read differently.

1. Hit group offsets built by hand. Each hit group slot owns RT_SBT_RAY_TYPES records in the hit SBT, after a run of
   the default one's, so a TLAS instance's offset is rt_sbt_record(slot) (render_raytracing.cpp, _rt_rd_instance()).
   An instance whose HitShaderBindingTableRange is built from a bare slot points every ray at the wrong hit group (9
   Dec: the GPU TLAS record job kept a bare slot after the bounce hit groups doubled the records, and the 4090 lost
   the device). Once the tree has rt_sbt_record(), every HitShaderBindingTableRange(...) built from a variable must go
   through it; before, once it has RT_SBT_RAY_TYPES, it must name that.
2. Struct layouts shared with GLSL. Where C++ says static_assert(sizeof(T) == N, "Must match Job in file.glsl") or
   "T must be N bytes for std430" (matched by name, T, or RT_T as T or RTT, among structs a buffer block holds), the
   GLSL struct's std430 size must be N too.
3. Trace calls. Where raytracing_inc.glsl defines RT_SBT_STRIDE, each traceRayEXT() and hitObjectTraceRayEXT() must pass
   it as sbtRecordStride: with 0, every geometry of a BLAS takes the first one's hit group, and only a plant or mesh
   of several materials shows it.

    python3 tools/check_gpu_records.py [repo root]
"""

import glob
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SRC = [
    f
    for p in ("servers/**/*.cpp", "servers/**/*.h", "modules/**/*.cpp", "modules/**/*.h")
    for f in glob.glob(os.path.join(ROOT, p), recursive=True)
]
GLSL = [f for p in ("servers/**/*.glsl", "modules/**/*.glsl") for f in glob.glob(os.path.join(ROOT, p), recursive=True)]


def rel(p):
    return os.path.relpath(p, ROOT)


problems = []
checked = []

# 1. Hit group offsets.
headers = "".join(open(f, errors="replace").read() for f in SRC if f.endswith(".h"))
offset_rule = next((name for name in ("rt_sbt_record", "RT_SBT_RAY_TYPES") if name in headers), None)
RANGE = re.compile(r"HitShaderBindingTableRange\s*\((.*)\)")
for f in SRC:
    if not offset_rule or re.search(r"(^|/)rendering_device[^/]*\.(cpp|h)$", f) or "/drivers/" in f:
        continue
    for n, line in enumerate(open(f, errors="replace"), 1):
        m = RANGE.search(line.split("//")[0])
        if not m:
            continue
        arg = m.group(1)
        # A constant range (1ULL << 32: one record count, offset 0) is hit group 0 for every ray type.
        if re.fullmatch(r"\s*\(?\s*1ULL\s*<<\s*32\s*\)?\s*", arg) or offset_rule in arg:
            continue
        problems.append(
            f"{rel(f)}:{n}: hit group offset built without {offset_rule} (use _rt_rd_instance()): {line.strip()[:140]}"
        )

# 3. Trace calls.
def call_arguments(text, start):
    arguments, depth, begin = [], 1, start
    for i in range(start, len(text)):
        if text[i] in "([":
            depth += 1
        elif text[i] in ")]":
            depth -= 1
        if depth == 0 or (depth == 1 and text[i] == ","):
            arguments.append(text[begin:i].strip())
            begin = i + 1
        if depth == 0:
            return arguments
    return arguments


traces = 0
RT_SHADERS = glob.glob(os.path.join(ROOT, "servers/rendering/renderer_rd/shaders/raytracing/*.glsl"))
shader_text = {f: re.sub(r"//[^\n]*", "", open(f, errors="replace").read()) for f in sorted(RT_SHADERS)}
if any(re.search(r"#define\s+RT_SBT_STRIDE\b", text) for text in shader_text.values()):
    for f, text in shader_text.items():
        for m in re.finditer(r"\b(traceRayEXT|hitObjectTraceRayEXT)\s*\(", text):
            arguments = call_arguments(text, m.end())
            stride = 4 if m.group(1) == "traceRayEXT" else 5  # The hit object comes first.
            traces += 1
            if len(arguments) != stride + 7 or arguments[stride] != "RT_SBT_STRIDE":
                line = text.count("\n", 0, m.start()) + 1
                problems.append(f"{rel(f)}:{line}: {m.group(1)}() without RT_SBT_STRIDE as its sbtRecordStride")

# 2. Shared struct layouts.
SCALAR = {"float": (4, 4), "int": (4, 4), "uint": (4, 4), "bool": (4, 4)}
for v in ("vec", "ivec", "uvec", "bvec"):
    SCALAR.update({f"{v}2": (8, 8), f"{v}3": (12, 16), f"{v}4": (16, 16)})
for c in (2, 3, 4):
    for r in (2, 3, 4):
        col_align = 8 if r == 2 else 16
        name = f"mat{c}x{r}"
        SCALAR[name] = (c * col_align, col_align)
    SCALAR[f"mat{c}"] = SCALAR[f"mat{c}x{c}"]


def strip_comments(text):
    return re.sub(r"//[^\n]*|/\*.*?\*/", "", text, flags=re.S)


def defines(text):
    d = {}
    for m in re.finditer(r"^\s*#\s*define\s+(\w+)\s+([^\n]+)$", text, re.M):
        d[m.group(1)] = m.group(2).strip()
    return d


def evaluate(expr, d):
    for _ in range(5):
        expr = re.sub(r"\b[A-Za-z_]\w*\b", lambda m: d.get(m.group(0), m.group(0)), expr)
    expr = re.sub(r"(\d+)u\b", r"\1", expr)
    if not re.fullmatch(r"[\d\s+\-*/()]+", expr):
        return None
    return int(eval(expr))  # Digits and arithmetic only (checked above).


def struct_layout(name, structs, d, seen=()):
    """std430 (size, alignment) of GLSL struct `name`, or None when a member cannot be sized."""
    if name not in structs or name in seen:
        return None
    offset, align = 0, 4
    for decl in [x.strip() for x in structs[name].split(";") if x.strip()]:
        decl = re.sub(
            r"\b(highp|mediump|lowp|flat|restrict|readonly|writeonly|coherent|volatile|precise|layout\s*\([^)]*\))\s*",
            "",
            decl,
        )
        m = re.fullmatch(r"(\w+)\s+(.+)", decl)
        if not m:
            return None
        typ, names = m.group(1), m.group(2)
        if typ in SCALAR:
            size, al = SCALAR[typ]
        else:
            sub = struct_layout(typ, structs, d, seen + (name,))
            if sub is None:
                return None
            size, al = sub
        for var in [v.strip() for v in names.split(",")]:
            count = 1
            for dim in re.findall(r"\[([^\]]*)\]", var):
                k = evaluate(dim, d)
                if k is None:
                    return None
                count *= k
            if "[" in var:
                stride = -(-size // al) * al
                offset = -(-offset // al) * al + stride * count
            else:
                offset = -(-offset // al) * al + size
            align = max(align, al)
    return -(-offset // align) * align, align


glsl_structs = {}  # file -> (structs, defines)
in_buffers = set()  # Struct names some buffer block holds: only those are layouts the CPU writes.
for f in GLSL:
    text = strip_comments(open(f, errors="replace").read())
    for body in re.findall(r"\bbuffer\s+\w+\s*\{(.*?)\}", text, re.S):
        in_buffers.update(re.findall(r"^\s*(\w+)\s+\w+\s*\[", body, re.M))
        in_buffers.update(re.findall(r"^\s*(\w+)\s+\w+\s*;", body, re.M))
    structs = {m.group(1): m.group(2) for m in re.finditer(r"\bstruct\s+(\w+)\s*\{(.*?)\}\s*;", text, re.S)}
    glsl_structs[f] = (structs, defines(text))

ASSERT = re.compile(r'static_assert\s*\(\s*sizeof\s*\(\s*([\w:]+)\s*\)\s*==\s*(\d+)\s*,\s*"([^"]*)"')
for f in SRC:
    if not f.endswith((".h", ".cpp")):
        continue
    for n, line in enumerate(open(f, errors="replace"), 1):
        m = ASSERT.search(line)
        if not m:
            continue
        cpp, size, msg = m.group(1).split("::")[-1], int(m.group(2)), m.group(3)
        target = re.search(r"[Mm]ust match (\w+) in ([\w./]+\.glsl)", msg)
        candidates = []
        if target:
            candidates = [
                (g, target.group(1)) for g in glsl_structs if g.endswith("/" + os.path.basename(target.group(2)))
            ]
        elif "std430" in msg:
            # RT_Foo (the path tracer's buffers) is Foo or RTFoo in shaders/raytracing/.
            names = {cpp, cpp.removeprefix("RT_"), cpp.replace("RT_", "RT", 1)}
            pt = cpp.startswith("RT")
            candidates = [
                (g, s)
                for g, (structs, _) in glsl_structs.items()
                for s in structs
                if s in names and s in in_buffers and (not pt or "/raytracing/" in g)
            ]
        for g, s in candidates:
            structs, d = glsl_structs[g]
            layout = struct_layout(s, structs, d)
            if layout is None:
                continue
            checked.append(f"{cpp}/{s}")
            if layout[0] != size:
                problems.append(
                    f"{rel(f)}:{n}: C++ {cpp} is {size} bytes but GLSL {s} in {rel(g)} is {layout[0]} (std430)"
                )

for p in problems:
    print("GPU RECORDS: " + p)
print(f"check_gpu_records: {len(set(checked))} C++/GLSL struct pairs compared, {traces} trace calls, {len(problems)} problem(s)")
sys.exit(1 if problems else 0)
