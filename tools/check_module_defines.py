#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail when a C++ file tests MODULE_*_ENABLED without including modules/modules_enabled.gen.h.

The build doesn't pass these on the command line. Without the include the test is silently false and its code is left out:
moving one define to another file cost raster materials their texture streaming reports, with no error anywhere. The include
counts in the file itself or in a header of the same name beside it, not by way of any other header, which may change.

    python3 tools/check_module_defines.py [repo root] | --self-test
"""

import os
import re
import sys

USE = re.compile(r"^\s*#\s*(?:if|ifdef|ifndef|elif)\b.*\bMODULE_[A-Z0-9_]+_ENABLED\b", re.M)
INCLUDE = re.compile(r'^\s*#\s*include\s+"modules/modules_enabled\.gen\.h"', re.M)
FOLDERS = ("core", "drivers", "editor", "main", "modules", "platform", "scene", "servers", "tests")
SOURCES = (".cpp", ".mm", ".m", ".h", ".hpp", ".inc")


def missing(text, own_header=""):
    return bool(USE.search(text)) and not INCLUDE.search(text) and not INCLUDE.search(own_header)


def read(path):
    with open(path, encoding="utf-8", errors="replace") as file:
        return file.read()


def self_test():
    use = "#ifdef MODULE_A_ENABLED\n#endif\n"
    include = '#include "modules/modules_enabled.gen.h"\n'
    assert missing(use)
    assert missing("#if defined(X) && defined(MODULE_A_ENABLED)\n#endif\n")
    assert missing("// " + include + use)
    assert not missing(include + use)
    assert not missing(use, include)
    assert not missing("// MODULE_A_ENABLED\n")
    print("check_module_defines: self-test passed")


def main():
    if "--self-test" in sys.argv:
        self_test()
        return 0
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    count = 0
    problems = []
    for folder in FOLDERS:
        for parent, folders, names in os.walk(os.path.join(root, folder)):
            folders[:] = [f for f in folders if f != "thirdparty"]
            for name in names:
                if not name.endswith(SOURCES) or ".gen." in name:
                    continue
                count += 1
                path = os.path.join(parent, name)
                text = read(path)
                if not missing(text):
                    continue
                header = os.path.splitext(path)[0] + ".h"
                if header == path or not os.path.exists(header) or missing(text, read(header)):
                    problems.append(os.path.relpath(path, root))
    for path in sorted(problems):
        print(f'MODULE DEFINE: {path} tests MODULE_*_ENABLED without #include "modules/modules_enabled.gen.h"')
    print(f"check_module_defines: {count} files, {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
