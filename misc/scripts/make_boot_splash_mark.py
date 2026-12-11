#!/usr/bin/env python3
# Berlenga: builds scene/main/boot_splash_mark.inc, the silver mark of the default boot splash as a mesh, for the
# live intro (docs/ideas/boot-splash-progress.md). The outline is the approved mark (fork-name mark-r3: ring, tower,
# bands, beam, lantern and hill fused into one shape clipped to the ring's outer circle). Needs shapely and
# mapbox_earcut. Run from the repository root: python misc/scripts/make_boot_splash_mark.py

import math
import sys

import mapbox_earcut as ec
import numpy as np
from shapely.geometry import Point, Polygon
from shapely.ops import unary_union

# ---- outline (geom.py) ----
# viewBox -100..100, y down. Shapes as polygons (lists of (x,y)).
RC, RW = 78.0, 12.0  # ring centre radius, ring width
G0, G1 = 24.0, 63.0  # gap in the ring (degrees, clockwise from +x, y down)


def P(r, a):
    a = math.radians(a)
    return (r * math.cos(a), r * math.sin(a))


def arc(r, a0, a1, n=96):
    return [P(r, a0 + (a1 - a0) * i / n) for i in range(n + 1)]


VA = 20.0  # the ring's inner edge ends this many degrees before its outer edge: a mitred cut the beam meets
LT, LB = (5, -57), (5, -50)  # beam root at the lantern (top and bottom corners)


def ring():
    ro, ri = RC + RW / 2, RC - RW / 2
    return arc(ro, G1, G0 + 360) + arc(ri, G0 + 360 - VA, G1)


def joint():
    ro, ri = RC + RW / 2, RC - RW / 2
    return P(ro, G0), P(ri, G0 - VA)  # outer tip (lower), inner V point (higher)


def ring_beam():
    """ring and beam as one outline (single metal): the outer edge runs into the beam's lower edge,
    the ring's inner edge meets the beam's upper edge in a sharp V, as in the sketch."""
    ro, ri = RC + RW / 2, RC - RW / 2
    tip, vpt = joint()
    return arc(ro, G1, G0 + 360) + [LB, LT] + arc(ri, G0 + 360 - VA, G1)


LAMP_Y = -50


def lantern():
    cx, cy, w, h, r = -3, -55, 17, 11, 3.5
    pts = []
    for x, y, a0 in [
        (cx + w / 2 - r, cy - h / 2 + r, -90),
        (cx + w / 2 - r, cy + h / 2 - r, 0),
        (cx - w / 2 + r, cy + h / 2 - r, 90),
        (cx - w / 2 + r, cy - h / 2 + r, 180),
    ]:
        for i in range(7):
            a = math.radians(a0 + 15 * i)
            pts.append((x + r * math.cos(a), y + r * math.sin(a)))
    return pts


TL_TOP = (-10, -49)
TL_BOT = (-26, 34)  # tower left edge
TR_TOP = (4, -49)
TR_BOT = P(RC, G1)  # tower right edge runs down to the ring


def edge(a, b, w0, w1):
    dx, dy = b[0] - a[0], b[1] - a[1]
    L = math.hypot(dx, dy)
    nx, ny = -dy / L, dx / L
    return [
        (a[0] + nx * w0 / 2, a[1] + ny * w0 / 2),
        (b[0] + nx * w1 / 2, b[1] + ny * w1 / 2),
        (b[0] - nx * w1 / 2, b[1] - ny * w1 / 2),
        (a[0] - nx * w0 / 2, a[1] - ny * w0 / 2),
    ]


def _ext(a, b, d):
    # extend segment a->b by d beyond b, so the disc clip (not the end cap) shapes where the edge meets the ring
    dx, dy = b[0] - a[0], b[1] - a[1]
    L = math.hypot(dx, dy)
    return (b[0] + dx / L * d, b[1] + dy / L * d)


def xl(y):  # left edge x at y
    u = (y - TL_TOP[1]) / (TL_BOT[1] - TL_TOP[1])
    return TL_TOP[0] + (TL_BOT[0] - TL_TOP[0]) * u


def xr(y):
    u = (y - TR_TOP[1]) / (TR_BOT[1] - TR_TOP[1])
    return TR_TOP[0] + (TR_BOT[0] - TR_TOP[0]) * u


def bands():
    out = []
    for y0, y1 in [(-35, -25), (-13, -2), (10, 22)]:
        out.append([(xl(y0), y0), (xr(y0) - 1.5, y0), (xr(y1) - 1.5, y1), (xl(y1), y1)])
    return out


def beam():
    tip, vpt = joint()
    return [LT, vpt, tip, LB]


def mound():
    pA = (-62, 50)
    pB = (30, 40)
    top = []
    for i in range(25):
        u = i / 24
        x = pA[0] + (pB[0] - pA[0]) * u
        y = 50 - 12 * math.sin(math.pi * u) + (pB[1] - 50) * u
        top.append((x, y))
    end = P(RC, G1)
    a1 = math.degrees(math.atan2(pA[1], pA[0]))
    return top + [end] + arc(RC, G1, a1, 40)[1:]


def parts(merged=False):
    """name -> list of polygons; 'light' parts are the beam and lantern."""
    if merged:
        return {
            "ring": [ring_beam()],
            "tower": [edge(TL_TOP, TL_BOT, 4, 5), edge(TR_TOP, _ext(TR_TOP, TR_BOT, 22), 5, 19)] + bands(),
            "mound": [mound()],
            "lantern": [lantern()],
        }
    return {
        "ring": [ring()],
        "tower": [edge(TL_TOP, TL_BOT, 4, 5), edge(TR_TOP, _ext(TR_TOP, TR_BOT, 22), 5, 19)] + bands(),
        "mound": [mound()],
        "lantern": [lantern()],
        "beam": [beam()],
    }


# ---- fused shape (solid.py) ----
# Build fused outlines: body (ring + hill + tower) as one shape clipped to the ring's outer circle,
# beam (+lantern) separately, or everything fused when one metal is used.
def shapes(merged):
    ps = parts(merged=False)
    disc = Point(0, 0).buffer(RC + RW / 2, resolution=128)
    body = unary_union([Polygon(p).buffer(0) for k in ("ring", "tower", "mound") for p in ps[k]]).intersection(disc)
    light = unary_union([Polygon(p).buffer(0) for k in ("beam", "lantern") for p in ps[k]])
    if merged:
        return {"body": clean(unary_union([body, light]))}
    body = body.difference(light)  # the beam owns its mitre; no overlap between metals
    return {"body": clean(body), "light": clean(light, 0.0, 0.5)}


def clean(g, close=0.6, round_=0.8):
    # close hairline gaps between pieces, then soften acute corners so the bevel cannot spike
    g = g.buffer(close, join_style="mitre").buffer(-close, join_style="mitre")
    g = g.buffer(-round_, join_style="round").buffer(round_, join_style="round")
    return g.simplify(0.05)


def polys(g):
    return [g] if g.geom_type == "Polygon" else list(g.geoms)


# ---- mesh ----
g = shapes(True)["body"]
S = 1.0 / (RC + RW / 2)  # outer ring radius -> 1
D = 5.0 * S  # extrusion depth


def ring_pts(coords, ccw):
    p = np.array(coords[:-1], float) * S
    p[:, 1] *= -1  # y up
    area = 0.5 * np.sum(p[:, 0] * np.roll(p[:, 1], -1) - np.roll(p[:, 0], -1) * p[:, 1])
    if (area > 0) != ccw:
        p = p[::-1]
    return p


def normals2d(p):
    nxt = np.roll(p, -1, 0)
    prv = np.roll(p, 1, 0)
    e1 = p - prv
    e1 /= np.linalg.norm(e1, axis=1)[:, None]
    e2 = nxt - p
    e2 /= np.linalg.norm(e2, axis=1)[:, None]
    n1 = np.stack([e1[:, 1], -e1[:, 0]], 1)
    n2 = np.stack([e2[:, 1], -e2[:, 0]], 1)
    m = n1 + n2
    m /= np.linalg.norm(m, axis=1)[:, None]
    return m, None


P, N, IDX = [], [], []


def add(v, n):
    P.append(v)
    N.append(n)
    return len(P) - 1


poly = polys(g)[0]
rings = [ring_pts(poly.exterior.coords, True)] + [ring_pts(h.coords, False) for h in poly.interiors]
# face: the outline itself at z = 0 (the bevel is under a pixel at 1x; the wall's top row carries its glint)
flat = np.concatenate(rings)
ends = np.cumsum([len(r) for r in rings]).astype(np.uint32)
tri = ec.triangulate_float64(flat, ends)
base = len(P)
for v in flat:
    add((v[0], v[1], 0.0), (0, 0, 1))
for t in tri.reshape(-1, 3):
    IDX.extend([base + int(t[0]), base + int(t[1]), base + int(t[2])])
nface = len(IDX)
for r in rings:
    n = len(r)
    m, k = normals2d(r)
    bn = np.concatenate([m * math.sqrt(0.5), np.full((n, 1), math.sqrt(0.5))], 1)
    sn = np.concatenate([m, np.zeros((n, 1))], 1)
    t0 = [add((r[i][0], r[i][1], 0.0), bn[i]) for i in range(n)]
    t1 = [add((r[i][0], r[i][1], -D), sn[i]) for i in range(n)]
    for i in range(n):
        j = (i + 1) % n
        IDX.extend([t0[i], t1[i], t1[j], t0[i], t1[j], t0[j]])

P = np.array(P, np.float32)
N = np.array(N, np.float32)
IDX = np.array(IDX, np.uint32).reshape(-1, 3)[:, ::-1].reshape(-1)  # Godot's front faces wind clockwise.

HEADER = """/**************************************************************************/
/*  boot_splash_mark.inc                                                  */
/**************************************************************************/
/*                         This file is part of:                          */
/*                                BERLENGA                                */
/*                          https://berlenga.dev                          */
/**************************************************************************/
/* Copyright (c) 2026-present Paulo Canilho and Berlenga contributors.    */
/*                                                                        */
/* This Source Code Form is subject to the terms of the Mozilla Public    */
/* License, v. 2.0. If a copy of the MPL was not distributed with this    */
/* file, You can obtain one at https://mozilla.org/MPL/2.0/.              */
/*                                                                        */
/* Portions Copyright (c) 2014-present Godot Engine contributors (see     */
/* AUTHORS.md) and (c) 2007-2014 Juan Linietsky, Ariel Manzur, under the  */
/* MIT license in LICENSE.txt.                                            */
/**************************************************************************/
"""
lines = [
    HEADER,
    "// Generated by misc/scripts/make_boot_splash_mark.py. Do not edit.",
    "// The boot splash mark: outer ring radius 1, face at z = 0 toward +z, depth %.4f." % D,
    "",
    "#pragma once",
    "",
    "#include <cstdint>",
    "",
    "static const int boot_splash_mark_vertex_count = %d;" % len(P),
    "static const float boot_splash_mark_vertices[] = {",
]
for v, n in zip(P, N):
    lines.append("\t%.5ff, %.5ff, %.5ff, %.5ff, %.5ff, %.5ff," % (v[0], v[1], v[2], n[0], n[1], n[2]))
lines += [
    "};",
    "",
    "static const int boot_splash_mark_index_count = %d;" % len(IDX),
    "static const uint16_t boot_splash_mark_indices[] = {",
]
for k in range(0, len(IDX), 12):
    lines.append("\t" + " ".join("%d," % x for x in IDX[k : k + 12]))
lines += ["};", ""]
out_path = sys.argv[1] if len(sys.argv) > 1 else "scene/main/boot_splash_mark.inc"
with open(out_path, "w") as f:
    f.write("\n".join(lines))
print("%s: %d vertices, %d triangles" % (out_path, len(P), len(IDX) // 3))
