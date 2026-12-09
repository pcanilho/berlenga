#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail when a shader file's #if/#ifdef/#ifndef and #endif do not pair up, or an #else/#elif sits outside any #if.

A clean three-way merge can still misplace preprocessor lines (8 Dec: one branch's key landed above another's
vertex_main/main switch and ate its #endif, so every raster vertex shader failed to compile on the GPU). Files with
stage sections (#[vertex], #[fragment], #[raygen], ...) are compiled one section at a time, so each section must
balance on its own.

    python3 tools/check_shader_preprocessor.py [repo root]
"""

import glob
import os
import re
import sys

ROOT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SECTION = re.compile(r"^#\[(\w+)\]\s*$")
IF = re.compile(r"^\s*#\s*if(n?def)?\b")
ELSE = re.compile(r"^\s*#\s*(else|elif)\b")
ENDIF = re.compile(r"^\s*#\s*endif\b")

files = []
for pattern in ("servers/**/*.glsl", "modules/**/*.glsl", "drivers/**/*.glsl", "scene/**/*.glsl", "editor/**/*.glsl"):
    files += glob.glob(os.path.join(ROOT, pattern), recursive=True)
files = sorted(f for f in set(files) if "/thirdparty/" not in f)

problems = []
for path in files:
    rel = os.path.relpath(path, ROOT)
    section = ""
    stack: list[int] = []

    def close(where):
        for line in stack:
            problems.append(f"{rel}:{line}: #if never closed{where}")

    for n, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
        m = SECTION.match(line)
        if m:
            close(f" before section #[{m.group(1)}]")
            section, stack = m.group(1), []
            continue
        if IF.match(line):
            stack.append(n)
        elif ELSE.match(line):
            if not stack:
                problems.append(f"{rel}:{n}: #else/#elif outside any #if{' in #[' + section + ']' if section else ''}")
        elif ENDIF.match(line):
            if stack:
                stack.pop()
            else:
                problems.append(f"{rel}:{n}: #endif without #if{' in #[' + section + ']' if section else ''}")
    close(f" in #[{section}]" if section else " at end of file")

for p in problems:
    print("PREPROCESSOR: " + p)
print(f"check_shader_preprocessor: {len(files)} files, {len(problems)} problem(s)")
sys.exit(1 if problems else 0)
