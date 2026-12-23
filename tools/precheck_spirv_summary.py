#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Prints why spirv-val refused modules (tools/precheck.sh): each distinct message once, with how many modules it
hits, the variants they come from and the first one in full. One cause usually breaks many variants, and their
messages differ only in ids and line numbers.

Usage: precheck_spirv_summary.py DUMP_DIR   (val_failed.txt, index.tsv and the *.spv.val files of the dump)
"""

import collections
import os
import re
import sys

MAX_MESSAGES = 20
MAX_VARIANTS = 6


def main():
    dump = sys.argv[1]
    variants = {}
    with open(os.path.join(dump, "index.tsv"), encoding="utf-8", errors="replace") as f:
        for line in f:
            cells = line.rstrip("\n").split("\t")
            if len(cells) > 1:
                variants.setdefault(cells[0], cells[1])
    groups = collections.OrderedDict()
    with open(os.path.join(dump, "val_failed.txt"), encoding="utf-8") as f:
        failed = [line.strip() for line in f if line.strip()]
    for path in failed:
        try:
            with open(path + ".val", encoding="utf-8", errors="replace") as f:
                text = f.read().strip()
        except OSError:
            text = ""
        first = text.split("\n", 1)[0] or "(no message: spirv-val crashed or was killed)"
        # Ids keep their names ('728[%mesh_gl_position]' -> %mesh_gl_position), unnamed ones and lines go.
        key = re.sub(r"\d+\[(%[^\]]*)\]", r"\1", first)
        key = re.sub(r"\bline \d+", "line N", key)
        key = re.sub(r"%\d+\b", "%N", key)
        name = os.path.basename(path)
        groups.setdefault(key, []).append((variants.get(name) or variants.get(name[:-4]) or name, name, text))
    for key, hits in sorted(groups.items(), key=lambda g: -len(g[1]))[:MAX_MESSAGES]:
        print(f"spirv-val: {len(hits)} modules: {key}")
        names = list(collections.OrderedDict.fromkeys(h[0] for h in hits))
        for name in names[:MAX_VARIANTS]:
            print(f"    in {name}")
        if len(names) > MAX_VARIANTS:
            print(f"    and {len(names) - MAX_VARIANTS} more variants")
        print(f"    first ({hits[0][1]}):")
        for line in hits[0][2].split("\n")[:8]:
            print(f"        {line}")
    if len(groups) > MAX_MESSAGES:
        print(f"spirv-val: {len(groups) - MAX_MESSAGES} more distinct messages")


if __name__ == "__main__":
    main()
