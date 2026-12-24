#!/usr/bin/env python3
"""Does any pose of a plant leave the boxes it is culled by (PlantGenerator.get_pose_aabb())?

    mkdir /tmp/poses
    godot --path docs/bench/plant_poses -- /tmp/poses
    python3 docs/bench/plant_poses/poses.py /tmp/poses

Replays plant_pose() (modules/vegetation/plant_generator.cpp) on every plant's own vertices with random winds, presses, snow,
distances and sizes. Change it with the shader. Fails when a vertex is outside. The ground a
plant follows is not in these boxes: the shader clamps it and the cull adds the same metres (PlantGenerator::GROUND_SINK).
"""

import glob
import os
import struct
import sys
from multiprocessing import Pool

import numpy as np

POSES = 260  # A surface, half of them near.
NEAR = 40.0  # As main.gd asks the near box for.


def rotate(v, axis, angle):
    c, s = np.cos(angle)[:, None], np.sin(angle)[:, None]
    return v * c + np.cross(axis, v) * s + axis * np.sum(axis * v, -1, keepdims=True) * (1 - c)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=1), 1e-9)[:, None]


def pose(rng, rest, uv2, card, rigid, rigid_weight, reduction, stiffness, near):
    n = len(rest)
    one = np.ones(n)
    size = rng.uniform(0.25, 1.6)
    distance = rng.uniform(0.5, NEAR) if near else 10 ** rng.uniform(0, 3)
    # Leaf cards: shrunk out by rank, the others grown, swung about their pivot.
    is_card = card[:, 3] >= 1
    pivot = np.where(is_card[:, None], card[:, :3], rest)
    keep = np.clip(np.floor(card[:, 3]) * 0.001 * size / distance * 935 / 4, 0.125, 1)
    x = np.clip((keep * 1.1 - card[:, 3] % 1) / 0.1, 0, 1)
    scale = np.where(is_card, x * x * (3 - 2 * x) / np.sqrt(keep) if reduction else 1.0, 1.0)
    v = pivot + (rest - pivot) * scale[:, None]
    turn = rng.uniform(0, 2 * np.pi)
    wind = np.array([np.cos(turn), np.sin(turn)])
    if not rigid:
        swung = pivot + rotate(v - pivot, np.broadcast_to([-wind[1], 0, wind[0]], v.shape), rng.uniform(-1, 1, n) * (0.25 * 1.3 + 0.1))
        v = np.where((is_card & (uv2[:, 0] > 0))[:, None], swung, v)
    # The bend about each organ's foot.
    w = rigid_weight * one if rigid else np.clip(uv2[:, 0], 0, 1)
    turns = np.floor(uv2[:, 1])
    out = 0 * one if rigid else (uv2[:, 1] - turns) * 2
    way = (turns + 0.5) / 1024 * 6.2831853
    foot = np.stack([np.cos(way) * out, 0 * out, np.sin(way) * out], 1)
    rel = v - foot
    reach = np.linalg.norm(rel[:, [0, 2]], axis=1)
    spread = np.where(reach[:, None] > 1e-4, rel[:, [0, 2]] / np.maximum(reach, 1e-9)[:, None], 0)
    up = one if rigid else np.maximum(rel[:, 1], 0) / np.maximum(np.maximum(rel[:, 1], 0) + reach, 1e-4)
    press = rng.choice([0, 1, rng.uniform()])
    turn = rng.uniform(0, 2 * np.pi)
    push = np.broadcast_to([np.cos(turn), np.sin(turn)], (n, 2))
    if rng.uniform() < 0.3:  # Snow: each part over its own side.
        push = np.where(reach[:, None] > 1e-4, spread, push)
    push = push * 1.2 / max(np.sqrt(stiffness), 0.3)
    share = np.sum(push * spread, 1)
    side = push - share[:, None] * spread
    laid = spread * np.abs(share)[:, None] * (1 - up)[:, None] + push * up[:, None]
    lean = (wind * rng.uniform(0, 1.1) + rng.uniform(-1.2, 1.2, 2)) * (1 - press) + laid * press
    angle = np.minimum(np.linalg.norm(lean, axis=1), 1.3) * w
    rel = rotate(rel, unit(np.stack([lean[:, 1], 0 * one, -lean[:, 0]], 1)), angle)
    swing = press * (1 - up) * (side[:, 1] * spread[:, 0] - side[:, 0] * spread[:, 1]) * 0.6 * w
    rel = rotate(rel, np.broadcast_to([0.0, -1.0, 0.0], rel.shape), swing)
    p = foot + rel
    if not rigid:
        p[:, 1] = np.maximum(p[:, 1], np.minimum(v[:, 1], 0.01 * w))
    p = np.where((w > 0)[:, None], p, v)
    if not near:
        p = p * rng.uniform(0, 1.6)  # The far scale.
    return p


def check(path):
    rng = np.random.default_rng(1)
    data = open(path, "rb").read()
    at = 0

    def read(fmt):
        nonlocal at
        r = struct.unpack_from("<" + fmt, data, at)
        at += struct.calcsize("<" + fmt)
        return r

    def floats(count, columns, rows):
        nonlocal at
        if count == 0:
            return np.zeros((rows, columns))
        r = np.frombuffer(data, "<f4", count, at).astype(float).reshape(-1, columns)
        at += 4 * count
        return r

    (surfaces,) = read("I")
    boxes = np.array(read("18f")).reshape(3, 2, 3)  # Any distance, near, at rest.
    read("f")
    worst = [-np.inf, -np.inf]
    for _ in range(surfaces):
        (n,) = read("I")
        rigid, rigid_weight, reduction, stiffness = read("4f")
        rest = floats(3 * n, 3, n)
        uv2 = floats(2 * read("I")[0], 2, n)
        card = floats(read("I")[0], 4, n)
        for t in range(POSES):
            near = t % 2
            q = rng.integers(0, n, 4000) if n > 4000 else np.arange(n)
            p = pose(rng, rest[q], uv2[q], card[q], rigid, rigid_weight, reduction, stiffness, near)
            box = boxes[1 if near else 0]
            worst[near] = max(worst[near], (box[0] - p).max(), (p - box[1]).max())
    return os.path.basename(path)[7:-4], worst


if __name__ == "__main__":
    with Pool() as pool:
        plants = pool.map(check, sorted(glob.glob(os.path.join(sys.argv[1], "*.bin"))))
    bad = [(name, worst) for name, worst in plants if max(worst) > 0]
    for name, worst in bad:
        print("FAIL %s: %.3f m outside at any distance, %.3f near" % (name, *worst))
    print("%d plants, %d with a pose outside its box" % (len(plants), len(bad)))
    sys.exit(1 if bad or not plants else 0)
