#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""clang -fsyntax-only on the given C++ files, in single and in double precision (-DREAL_T_IS_DOUBLE).

Flags come from scons' compile_commands.json (compiledb=yes). A header is checked on its own with the flags of a
translation unit in its directory (Godot headers include what they use). Used by tools/precheck.sh.

    python3 tools/precheck_clang.py compile_commands.json LOGDIR FILE...
"""

import concurrent.futures
import json
import os
import shlex
import subprocess
import sys

db_path, log_dir, files = sys.argv[1], sys.argv[2], sys.argv[3:]
root = os.path.dirname(os.path.abspath(db_path))
os.makedirs(log_dir, exist_ok=True)
db = json.load(open(db_path))
by_file: dict[str, tuple[list[str], str]] = {}
by_dir: dict[str, tuple[list[str], str]] = {}
for e in db:
    f = os.path.normpath(os.path.join(e.get("directory", root), e["file"]))
    rel = os.path.relpath(f, root)
    args = e["arguments"] if "arguments" in e else shlex.split(e["command"])
    by_file[rel] = (args, e.get("directory", root))
    by_dir.setdefault(os.path.dirname(rel), (args, e.get("directory", root)))

DROP_WITH_VALUE = {"-o", "-MF", "-MT", "-MQ"}
DROP = {"-c", "-MD", "-MMD", "-fno-gnu-unique", "-fno-semantic-interposition"}


SOURCE_EXT = (".cpp", ".cc", ".c", ".mm", ".m")


def built_elsewhere(d):
    """True when directory d has sources of its own but none is in this build (e.g. Apple- or Windows-only code)."""
    full = os.path.join(root, d)
    try:
        names = os.listdir(full)
    except OSError:
        return False
    return d not in by_dir and any(n.endswith(SOURCE_EXT) for n in names)


def flags_for(rel):
    if rel in by_file:
        return by_file[rel]
    d = os.path.dirname(rel)
    if built_elsewhere(d):
        return None
    while True:
        if d in by_dir:
            return by_dir[d]
        if not d:
            return None
        d = os.path.dirname(d)


def clean(args, src):
    out, skip = ["clang++"], False
    for a in args[1:]:
        if skip:
            skip = False
            continue
        if a in DROP_WITH_VALUE:
            skip = True
            continue
        if a in DROP or a.endswith((".cpp", ".cc", ".c")) or a.startswith("-fdiagnostics-color"):
            continue
        out.append(a)
    out += ["-fsyntax-only", "-w", "-Wno-pragma-once-outside-header", "-ferror-limit=20"]
    if src.endswith((".h", ".hpp", ".inc")):
        out += ["-x", "c++"]
    return out + [src]


def run(job):
    rel, precision = job
    found = flags_for(rel)
    if found is None:
        return rel, precision, None, "not part of the linux editor build (no flags for its directory): skipped"
    args, cwd = found
    cmd = clean(args, os.path.join(root, rel))
    if precision == "double":
        cmd.insert(1, "-DREAL_T_IS_DOUBLE")
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return rel, precision, p.returncode, p.stderr


bad = 0
jobs = [(f, prec) for f in files for prec in ("single", "double")]
with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
    for rel, precision, rc, err in ex.map(run, jobs):
        log = os.path.join(log_dir, rel.replace("/", "__") + f".{precision}.log")
        open(log, "w").write(err)
        if rc is None:
            print(f"clang skip   {rel}: {err}")
        elif rc != 0:
            bad += 1
            print(f"clang FAIL   {rel} ({precision})")
            for line in [ln for ln in err.split("\n") if " error: " in ln][:8]:
                print("    " + line)
        else:
            print(f"clang ok     {rel} ({precision})")
print(f"precheck_clang: {len(files)} files x 2 precisions, {bad} failing")
sys.exit(1 if bad else 0)
