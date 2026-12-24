#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Fail when a colour-pass pixel shader writes a buffer or image without forcing early depth tests.

A pixel shader with side effects is depth tested after it ran, so every hidden layer of the surface is shaded in full
(https://therealmjp.github.io/posts/to-earlyz-or-not-to-earlyz/). The ground's page feedback did that. The only cost
is time, so no picture check or validation layer finds it.

  python3 tools/early_depth_gate.py DUMP_DIR     (BERLENGA_SHADER_CHECK_DUMP's folder: *.spv and index.tsv)

Judged: fragment modules of the scene shaders (names below) with a colour output that write storage and do not write
depth. Exit 1 lists the ones without the EarlyFragmentTests execution mode.

One kind has to be late and passes, counted apart: a shader that discards while its draw writes depth or stencil
(index.tsv's third column: depth_draw_always, as refraction and transmission set, or stencil_write). Early tests would
write the depth of the pixels it discards. Discarding alone is no excuse on Forward+: the ground discards (camera
cutout) and its colour pass writes no depth, the prepass did.

The Mobile renderer is judged the other way round. It has no prepass: its colour pass writes the depth, any draw may
discard (a MultiMesh's crossfade, the camera cut-out), and forced early tests would write the depth of the pixels it
discards: holes in what is drawn later. Its feedback writes are compiled out but in a draw's turn (one frame in 8), so
the hardware tests early by itself. There a module fails when it forces early tests, discards and may write depth.
"""

import os
import struct
import sys

SCENE_SHADERS = ("SceneForwardClustered", "SceneForwardMobile")
OP_ENTRY_POINT, OP_EXECUTION_MODE, OP_VARIABLE = 15, 16, 59
OP_STORE, OP_COPY_MEMORY, OP_IMAGE_WRITE = 62, 63, 99
OP_DECORATE = 71
ATOMIC_WRITES = {228, 229, 230, *range(232, 243), 6035, 5614, 5615}  # AtomicStore .. AtomicXor, float add, min, max
POINTER_OPS = {65, 66, 67, 70, 83}  # access chains and copies: the base pointer is operand 3
MODE_EARLY, MODE_DEPTH_REPLACING = 9, 12
DISCARDS = {252, 4416, 5380}  # Kill, TerminateInvocation, DemoteToHelperInvocation
FRAGMENT = 4
STORAGE_BUFFER, OUTPUT, PHYSICAL = 12, 3, 5349


def read_module(path):
    """(early, writes depth, colour outputs, storage writes, discards) of a fragment module, None for other stages."""
    data = open(path, "rb").read()
    words = struct.unpack("<%dI" % (len(data) // 4), data)
    fragment = early = depth = False
    storage, outputs, located, images = set(), set(), set(), 0
    writes = 0
    discards = False
    i = 5
    while i < len(words):
        count, op = words[i] >> 16, words[i] & 0xFFFF
        if count == 0:
            raise ValueError("%s: broken instruction at word %d" % (path, i))
        a = words[i + 1 : i + count]
        if op == OP_ENTRY_POINT:
            fragment = fragment or a[0] == FRAGMENT
        elif op == OP_EXECUTION_MODE:
            early = early or a[1] == MODE_EARLY
            depth = depth or a[1] == MODE_DEPTH_REPLACING
        elif op == OP_DECORATE and a[1] == 30:  # Location
            located.add(a[0])
        elif op == OP_VARIABLE:
            if a[2] in (STORAGE_BUFFER, PHYSICAL):
                storage.add(a[1])
            elif a[2] == OUTPUT:
                outputs.add(a[1])
        elif op in POINTER_OPS:
            if a[2] in storage:
                storage.add(a[1])
        elif op in (OP_STORE, OP_COPY_MEMORY):
            writes += a[0] in storage
        elif op in ATOMIC_WRITES:
            pointer = a[0] if op == 228 else a[2]
            writes += pointer in storage
        elif op == OP_IMAGE_WRITE:
            images += 1
        elif op in DISCARDS:
            discards = True
        i += count
    if not fragment:
        return None
    return early, depth, len(outputs & located), writes + images, discards


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = sys.argv[1]
    judged = needed = 0
    late = []
    holes = []
    for line in open(os.path.join(folder, "index.tsv"), encoding="utf-8", errors="replace"):
        cells = line.rstrip("\n").split("\t")
        name = next((c for c in cells if c.endswith(".spv")), "")
        path = os.path.join(folder, os.path.basename(name))
        if not name or not any(s in line for s in SCENE_SHADERS) or not os.path.exists(path):
            continue
        module = read_module(path)
        if module is None:
            continue
        early, depth, colours, writes, discards = module
        if not colours or not writes or depth:
            continue
        judged += 1
        states = set(cells[2].split()) if len(cells) > 2 else set()
        if "SceneForwardMobile" in line:
            if early and discards and ("no_depth_write" not in states or "stencil_write" in states):
                holes.append(line.strip()[:200])
            continue
        if early:
            continue
        if discards and states & {"depth_draw_always", "stencil_write"}:
            needed += 1
        else:
            late.append(line.strip()[:200])
    for line in late[:12]:
        print("EARLY_DEPTH late:", line)
    for line in holes[:12]:
        print("EARLY_DEPTH forced on a shader that discards and writes depth:", line)
    print(
        "EARLY_DEPTH_GATE: %s, %d pixel shaders write storage, %d of them depth tested late without need, %d late because they discard and write depth or stencil, %d on Mobile forced early that may leave holes"
        % ("FAIL" if late or holes else "PASS", judged, len(late), needed, len(holes))
    )
    sys.exit(1 if late or holes else 0)


if __name__ == "__main__":
    main()
