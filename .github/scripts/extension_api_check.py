#!/usr/bin/env python3
"""Check a dumped extension_api.json for entries the binding generators reject.

  extension_api_check.py <extension_api.json>

godot-cpp and godot-rust generate their engine classes from this file. godot-rust
stops on three things that GDScript and godot-cpp accept:

- a float default that is not a number literal ("inf", "nan"),
- a default built by a constructor godot-rust cannot emit (Vector4, Basis, Plane, ...; see
  godot-codegen/src/conv/type_conversions.rs), and
- an argument or return typed "enum::Name" or "bitfield::Name" where Name is neither a
  global enum nor "Class.Enum" (a global C++ enum bound inside a class: use
  VARIANT_ENUM_CAST_EXT(Enum, Class::Enum)).

Prints one line per problem and exits 1 if there is any.
"""

import json
import math
import re
import sys

# Constructor defaults godot-rust 0.5 can generate (godot-codegen, type_conversions.rs).
RUST_CTOR_DEFAULTS = {
    "Callable", "Color", "NodePath", "RID", "Rect2", "Rect2i", "String", "StringName",
    "Transform2D", "Transform3D", "Vector2", "Vector2i", "Vector3", "Vector3i",
}


def main(path):
    api = json.load(open(path, encoding="utf-8"))
    known = {e["name"] for e in api.get("global_enums", [])}
    for c in api.get("classes", []) + api.get("builtin_classes", []):
        for e in c.get("enums", []):
            known.add(f"{c['name']}.{e['name']}")

    problems = []

    def check_type(where, t):
        for prefix in ("enum::", "bitfield::"):
            if t.startswith(prefix) and t[len(prefix) :] not in known:
                problems.append(f"{where}: type {t} names no global or class enum")

    for c in api.get("classes", []):
        for m in c.get("methods", []):
            where = f"{c['name']}.{m['name']}"
            if "return_value" in m:
                check_type(where, m["return_value"]["type"])
            for a in m.get("arguments", []):
                check_type(f"{where}({a['name']})", a["type"])
                v = a.get("default_value")
                ctor = re.match(r"^([A-Za-z0-9]+)\(", v or "")
                if ctor and not (ctor.group(1) in RUST_CTOR_DEFAULTS or ctor.group(1).startswith("Packed")):
                    problems.append(f"{where}({a['name']}): default {v} is a constructor godot-rust cannot emit")
                if v is not None and a["type"] == "float":
                    try:
                        ok = math.isfinite(float(v))
                    except ValueError:
                        ok = True  # an expression, not a bare literal
                    if not ok:
                        problems.append(f"{where}({a['name']}): float default {v} is not a finite literal")

    for p in problems:
        print(p)
    return 1 if problems else 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1]))
