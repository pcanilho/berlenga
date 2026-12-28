#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail on module shaders that read the instance's own transform in fragment() or light().

In a MultiMesh the fragment stage's MODEL_MATRIX, MODEL_NORMAL_MATRIX and NODE_POSITION_WORLD are the node's alone, without
the instance's own transform (the vertex stage's have it), so a plant or a rock is shaded as if it had never been
turned, moved or scaled. It happened three times: the crown tones and the fire's height on trees (Nov 2026), then the
far trees' light and depth (Dec 2026). Take them in vertex() and pass a varying.

Shaders that are only ever drawn by a node of their own are listed in SINGLE, with the reason.

    python3 tools/check_instance_matrix.py [repo root]
    python3 tools/check_instance_matrix.py --self-test
"""

import glob
import os
import re
import sys

SINGLE = {
    "modules/rocks/rock_moss.cpp": "a moss shell is a MeshInstance3D of its own (RockField3D::_update_moss)",
    "modules/terrain_material/terrain_material_3d.cpp": "the ground's chunks are instances of their own, never a MultiMesh",
    "modules/water/physx_water_surface_3d.cpp": "one water surface a node",
}
STAGE = re.compile(r"\bvoid\s+(fragment|light)\s*\(\s*\)")
NAMES = re.compile(r"\b(MODEL_MATRIX|MODEL_NORMAL_MATRIX|NODE_POSITION_WORLD)\b")


def shader_text(text):
    """A C++ file with everything outside its raw strings blanked, line for line (edits like find("void fragment() {") are not shaders)."""
    out = []
    at = 0
    for m in re.finditer(r'R"(\w*)\((.*?)\)\1"', text, re.S):
        out.append(re.sub(r"[^\n]", " ", text[at : m.start()]))
        out.append(m.group(2))
        at = m.end()
    out.append(re.sub(r"[^\n]", " ", text[at:]))
    return "".join(out)


def find(text):
    """(line, stage, name) of each read inside fragment() or light()."""
    out = []
    stage = None
    depth = 0
    opened = False
    for n, line in enumerate(text.split("\n"), 1):
        code = line.split("//", 1)[0]
        at = 0
        if stage is None:
            m = STAGE.search(code)
            if not m:
                continue
            stage, at, depth, opened = m.group(1), m.end(), 0, False
        for m in re.finditer(r"[{}]|" + NAMES.pattern, code[at:]):
            if m.group(0) == "{":
                depth += 1
                opened = True
            elif m.group(0) == "}":
                depth -= 1
                if opened and depth <= 0:
                    stage = None
                    break
            elif opened:
                out.append((n, stage, m.group(0)))
    return out


def self_test():
    bad = "void vertex() {\n\tv = MODEL_MATRIX[3].xyz;\n}\nvoid fragment() {\n\tif (a) {\n\t}\n\tn = mat3(MODEL_MATRIX) * n;\n}\n"
    good = "void fragment() {\n\tn = v_n; // not MODEL_MATRIX\n}\nvoid vertex() {\n\tv = MODEL_MATRIX[3].xyz;\n}\n"
    assert find(bad) == [(7, "fragment", "MODEL_MATRIX")], find(bad)
    assert find(good) == [], find(good)
    assert find("void light() { x = NODE_POSITION_WORLD; }") == [(1, "light", "NODE_POSITION_WORLD")]
    cpp = 'at = code.find("void fragment() {");\nif (at) {\nx = R"(\nMODEL_MATRIX)";\n'
    assert find(shader_text(cpp)) == [], find(shader_text(cpp))
    assert find(shader_text('x = R"(\n' + bad + ')";')) == [(8, "fragment", "MODEL_MATRIX")]
    print("check_instance_matrix: self-test passed")


def main():
    if "--self-test" in sys.argv:
        self_test()
        return 0
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    files = [f for p in ("cpp", "h", "gdshader", "gdshaderinc") for f in glob.glob(os.path.join(root, "modules/**/*." + p), recursive=True)]
    problems = []
    for f in sorted(files):
        name = os.path.relpath(f, root).replace(os.sep, "/")
        with open(f, encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        if name in SINGLE or not STAGE.search(text):
            continue
        if name.endswith((".cpp", ".h")):
            text = shader_text(text)
        problems += ["%s:%d: %s in %s()" % (name, n, what, stage) for n, stage, what in find(text)]
    for p in problems:
        print(p)
    if problems:
        print("In a MultiMesh these are the node's, not the instance's: take them in vertex() and pass a varying (see tools/check_instance_matrix.py).")
        return 1
    print("check_instance_matrix: %d files, no fragment stage reads the instance's transform" % len(files))
    return 0


if __name__ == "__main__":
    sys.exit(main())
