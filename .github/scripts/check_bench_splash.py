#!/usr/bin/env python3
# Berlenga: every project under docs/ (benches, media shots, how-to templates) is a tool that saves frames or times
# them. The boot splash with progress (docs/ideas/boot-splash-progress.md) draws over the root viewport until it
# hands over, so it would land in those frames. Each such project must turn it off. With --fix, add the line.

import pathlib
import re
import sys

LINE = "boot_splash/show_progress=false"


def fix(path: pathlib.Path, text: str) -> str:
    if re.search(r"^\[application\]\n", text, re.M):
        return re.sub(r"(^\[application\]\n\n?)", lambda m: m.group(1) + LINE + "\n", text, count=1, flags=re.M)
    return text.rstrip("\n") + "\n\n[application]\n\n" + LINE + "\n"


def main() -> int:
    do_fix = "--fix" in sys.argv
    missing = []
    for path in sorted(pathlib.Path("docs").rglob("project.godot")):
        text = path.read_text(encoding="utf-8")
        if LINE in text:
            continue
        if do_fix:
            path.write_text(fix(path, text), encoding="utf-8")
            print(f"fixed {path}")
        else:
            missing.append(path)
    for path in missing:
        print(f"::error file={path}::Add '{LINE}' under [application]: the boot splash would cover saved frames.")
    if missing:
        print("Run: python3 .github/scripts/check_bench_splash.py --fix")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
