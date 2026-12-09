#!/usr/bin/env python3
"""Flag GCC/Clang-only __builtin_* calls that MSVC would not compile.

A call is fine inside a preprocessor branch that only GCC/Clang see (#if defined(__GNUC__) / __clang__ /
!defined(_MSC_VER), or the #else of #ifdef _MSC_VER). Usage: check_msvc_builtins.py [REPO] [--rev REV]
(REV: scan the tree at that commit via git; default the work tree). Exit 1 when anything is flagged.
"""
import re, subprocess, sys

repo = "."
rev = None
args = sys.argv[1:]
if "--rev" in args:
    i = args.index("--rev"); rev = args[i + 1]; del args[i:i + 2]
if args:
    repo = args[0]
DIRS = ("core", "servers", "drivers", "scene", "modules", "editor", "main", "platform")
# Never built by MSVC: Apple/Linux/web/Android drivers and platforms.
SKIP = re.compile(r"(^|/)(thirdparty|tests)/|^drivers/(metal|apple|apple_embedded|coreaudio|coremidi|alsa|pulseaudio)/|^platform/(macos|ios|visionos|android|linuxbsd|web)/")
GNU = re.compile(r"__GNUC__|__clang__|!\s*defined\s*\(\s*_MSC_VER\s*\)|ifndef\s+_MSC_VER")
MSVC = re.compile(r"defined\s*\(\s*_MSC_VER\s*\)(?!\s*\|\|)|ifdef\s+_MSC_VER")
OK_BUILTINS = {"__builtin_expect", "__builtin_unreachable", "__builtin_trap", "__builtin_offsetof"}  # wrapped or MSVC-safe via macros

def git(*a):
    return subprocess.run(["git", "-C", repo, *a], capture_output=True, text=True, check=True).stdout

if rev:
    files = [f for f in git("ls-tree", "-r", "--name-only", rev, "--", *DIRS).split("\n")
             if f.endswith((".cpp", ".h", ".hpp", ".inc")) and not SKIP.search(f)]
    hits = git("grep", "-l", "__builtin_", rev, "--", *files).split("\n") if files else []
    hits = [h.split(":", 1)[1] for h in hits if h]
    read = lambda f: git("show", f"{rev}:{f}")
else:
    out = subprocess.run(["git", "-C", repo, "grep", "-l", "__builtin_", "--", *DIRS], capture_output=True, text=True).stdout
    hits = [f for f in out.split("\n") if f and f.endswith((".cpp", ".h", ".hpp", ".inc")) and not SKIP.search(f)]
    read = lambda f: open(f"{repo}/{f}", encoding="utf-8", errors="replace").read()

bad = []
for f in hits:
    stack = []  # per #if level: "gnu", "msvc" or ""
    for n, line in enumerate(read(f).split("\n"), 1):
        s = line.strip()
        if re.match(r"#\s*if", s):
            stack.append("gnu" if GNU.search(s) else "msvc" if MSVC.search(s) else "")
        elif re.match(r"#\s*elif", s) and stack:
            stack[-1] = "gnu" if GNU.search(s) else ""
        elif re.match(r"#\s*else", s) and stack:
            stack[-1] = "gnu" if stack[-1] == "msvc" else ""
        elif re.match(r"#\s*endif", s) and stack:
            stack.pop()
        elif "__builtin_" in line and not s.startswith(("//", "*", "#define")):
            names = set(re.findall(r"__builtin_\w+", line)) - OK_BUILTINS
            if names and "gnu" not in stack:
                bad.append(f"{f}:{n}: {' '.join(sorted(names))}: {s[:120]}")
for b in bad:
    print("MSVC: unguarded " + b)
print(f"check_msvc_builtins: {len(bad)} unguarded call(s)")
sys.exit(1 if bad else 0)
