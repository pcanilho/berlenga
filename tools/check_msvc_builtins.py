#!/usr/bin/env python3
"""Flag GCC/Clang-only __builtin_* calls that MSVC would not compile.

A call is fine inside a preprocessor branch MSVC is known to skip (conditions evaluated with _MSC_VER and _WIN32
defined, __GNUC__ and __clang__ undefined, other macros unknown). Usage: check_msvc_builtins.py [REPO] [--rev REV]
(REV: scan the tree at that commit via git; default the work tree). Exit 1 when anything is flagged.
"""

import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from pp_cond import Branches  # noqa: E402

repo = "."
rev = None
args = sys.argv[1:]
if "--rev" in args:
    i = args.index("--rev")
    rev = args[i + 1]
    del args[i : i + 2]
if args:
    repo = args[0]
DIRS = ("core", "servers", "drivers", "scene", "modules", "editor", "main", "platform")
# Never built by MSVC: Apple/Linux/web/Android drivers and platforms.
SKIP = re.compile(
    r"(^|/)(thirdparty|tests)/|^drivers/(metal|apple|apple_embedded|coreaudio|coremidi|alsa|pulseaudio)/|^platform/(macos|ios|visionos|android|linuxbsd|web)/"
)
# Conditions are evaluated as MSVC sees them (tools/pp_cond.py); other macros stay unknown, so only a branch MSVC is
# known to skip counts as guarded.
MSVC_SEES = {"_MSC_VER": True, "_WIN32": True, "__GNUC__": False, "__clang__": False}
OK_BUILTINS = {
    "__builtin_expect",
    "__builtin_unreachable",
    "__builtin_trap",
    "__builtin_offsetof",
    # MSVC has these two itself since Visual Studio 2019 16.6; its <source_location> is made of them.
    "__builtin_FILE",
    "__builtin_LINE",
}  # wrapped or MSVC-safe via macros


def git(*a):
    return subprocess.run(["git", "-C", repo, *a], capture_output=True, text=True, check=True).stdout


if rev:
    files = [
        f
        for f in git("ls-tree", "-r", "--name-only", rev, "--", *DIRS).split("\n")
        if f.endswith((".cpp", ".h", ".hpp", ".inc")) and not SKIP.search(f)
    ]
    hits = (
        subprocess.run(
            ["git", "-C", repo, "grep", "-l", "__builtin_", rev, "--", *files], capture_output=True, text=True
        ).stdout.split("\n")
        if files
        else []
    )
    hits = [h.split(":", 1)[1] for h in hits if h]

    def read(f):
        return git("show", f"{rev}:{f}")

else:
    out = subprocess.run(
        ["git", "-C", repo, "grep", "-l", "__builtin_", "--", *DIRS], capture_output=True, text=True
    ).stdout
    hits = [f for f in out.split("\n") if f and f.endswith((".cpp", ".h", ".hpp", ".inc")) and not SKIP.search(f)]

    def read(f):
        return open(f"{repo}/{f}", encoding="utf-8", errors="replace").read()


bad = []
for f in hits:
    branches = Branches(MSVC_SEES)
    for n, line in enumerate(read(f).split("\n"), 1):
        s = line.strip()
        if branches.directive(s):
            continue
        if "__builtin_" in line and not s.startswith(("//", "*", "#define")):
            names = set(re.findall(r"__builtin_\w+", line)) - OK_BUILTINS
            if names and not branches.skipped():
                bad.append(f"{f}:{n}: {' '.join(sorted(names))}: {s[:120]}")
for b in bad:
    print("MSVC: unguarded " + b)
print(f"check_msvc_builtins: {len(bad)} unguarded call(s)")
sys.exit(1 if bad else 0)
