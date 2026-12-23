#!/usr/bin/env python3
"""The far ground round a place imported by swisstopo_import.py: a coarser terrain and its trees, out to the skyline.

A view over open ground or water shows kilometres past the 0.5 m box. This imports that surround at 2 m from the same
federal open data, and finds its trees in a canopy height model made of two rasters (swissSURFACE3D Raster minus
swissALTI3D) instead of the full point cloud, which would be hundreds of megabytes per square kilometre:

  python3 tools/survey/swisstopo_backdrop.py --place DATA --bbox 2506000,1164000,2515000,1172000 --raw RAW

writes into DATA:
  backdrop.json      bbox, spacing, samples, the trees (as in place.json) and the area with no data
  backdrop.r32       heights over --lake (float32, north row first), sunk under the place's own box
  backdrop_cls.png   surface classes at 2 m (place.json "classes")

Data: Federal Office of Topography swisstopo; forest mix rate: Federal Office for the Environment FOEN / NFI.
"""
import argparse
import json
import math
import os

import numpy as np
import scipy.ndimage as ndi
import tifffile
from PIL import Image

import swisstopo_import as si

R = 2.0  # the backdrop's spacing, m
PAD = 40  # half-metre cells read past a tile's edge, so crowns on it are found once and whole
SINK = 2.0  # how far the backdrop lies under the place's own ground, m
RAMP = 40.0  # the band inside the box's edge over which it sinks, m


class Tiles:
    """1 km rasters read on demand, the last few kept."""

    def __init__(self, raw):
        self.raw, self.kept = raw, {}

    def get(self, coll, want, t):
        k = (coll, want, t)
        if k not in self.kept:
            if len(self.kept) > 24:
                self.kept.pop(next(iter(self.kept)))
            try:
                a = tifffile.imread(si.stac_asset(coll, t, want, self.raw))
            except RuntimeError:
                a = None  # past the border: no data
            if a is not None and a.ndim == 2:
                a = a.astype(np.float32)
                a[a < 0] = np.nan
            self.kept[k] = a
        return self.kept[k]


def padded(tiles, coll, want, t, n):
    """Tile t (n cells a side) with PAD cells of its neighbours round it; NaN where there is no data."""
    out = np.full((n + 2 * PAD, n + 2 * PAD), np.nan, np.float32)
    for dn in (-1, 0, 1):
        for de in (-1, 0, 1):
            a = tiles.get(coll, want, (t[0] + de, t[1] + dn))
            if a is None:
                continue
            r0, c0 = PAD - dn * n, PAD + de * n  # where the neighbour's first cell falls
            ys, ye, xs, xe = max(0, r0), min(n + 2 * PAD, r0 + n), max(0, c0), min(n + 2 * PAD, c0 + n)
            out[ys:ye, xs:xe] = a[ys - r0:ye - r0, xs - c0:xe - c0]
    return out


def crowns(chm, n):
    """Tree tops in the middle n x n cells of a padded canopy height model: (row, col, height, crown radius), by the
    same rule as swisstopo_import.py (a local maximum in Popescu and Wynne's 2004 height-dependent window)."""
    sm = ndi.gaussian_filter(chm, 1.0)
    cand = np.argwhere((sm > 2.0) & (sm == ndi.maximum_filter(sm, size=5)))
    cand = cand[((cand >= PAD) & (cand < PAD + n)).all(axis=1)]
    h = chm[cand[:, 0], cand[:, 1]]
    rad = np.maximum(1, ((3.09632 + 0.00895 * h * h) * 0.5 / si.SP).astype(int))
    rad = np.minimum(rad, PAD - 1)
    keep = np.zeros(len(cand), bool)
    for r in np.unique(rad):
        yy, xx = np.mgrid[-r:r + 1, -r:r + 1]
        m = rad == r
        # The disc's maximum at the candidates of this window size only.
        off = np.argwhere(yy * yy + xx * xx <= r * r) - r
        p = cand[m]
        top = np.full(len(p), -np.inf, np.float32)
        for dy, dx in off:
            np.maximum(top, sm[p[:, 0] + dy, p[:, 1] + dx], out=top)
        keep[m] = sm[p[:, 0], p[:, 1]] >= top
    cand, h = cand[keep], h[keep]
    # Crown radius: the mean distance, over 8 directions, to where the canopy falls below half the top.
    total = np.zeros(len(cand))
    for ang in range(8):
        dx, dy = math.cos(ang * math.pi / 4), math.sin(ang * math.pi / 4)
        d = np.zeros(len(cand))
        run = np.ones(len(cand), bool)
        for k in range(int(15.0 / si.SP)):
            py = np.clip((cand[:, 0] + dy * k).astype(int), 0, chm.shape[0] - 1)
            px = np.clip((cand[:, 1] + dx * k).astype(int), 0, chm.shape[1] - 1)
            run &= chm[py, px] >= 0.5 * h
            d[run] += si.SP
        total += d
    return cand - PAD, h, total / 8.0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--place", required=True, help="a swisstopo_import.py --out directory")
    ap.add_argument("--bbox", required=True, help="E0,N0,E1,N1 in LV95, on whole kilometres")
    ap.add_argument("--raw", required=True, help="download cache")
    ap.add_argument("--lake", type=float, required=True, help="height of the engine's 0, as given to the import")
    ap.add_argument("--species", default="jura", choices=sorted(si.SPECIES))
    ap.add_argument("--no-trees", action="store_true")
    a = ap.parse_args()
    b = [float(v) for v in a.bbox.split(",")]
    if any(v % 1000 for v in b):
        ap.error("--bbox must be on whole kilometres")
    os.makedirs(a.raw, exist_ok=True)
    place = json.load(open(os.path.join(a.place, "place.json")))
    pb = place["bbox"]
    H, W = int((b[3] - b[1]) / R), int((b[2] - b[0]) / R)
    tiles = Tiles(a.raw)
    dtm = np.full((H, W), np.nan, np.float32)
    photo = np.zeros((H, W, 3), np.uint8)
    n2 = int(1000 / R)
    for t in si.tiles_for(b):
        r0, c0 = int((b[3] - (t[1] + 1) * 1000) / R), int((t[0] * 1000 - b[0]) / R)
        g = tiles.get("ch.swisstopo.swissalti3d", "_2_", t)
        if g is None:
            continue
        dtm[r0:r0 + n2, c0:c0 + n2] = g
        p = tiles.get("ch.swisstopo.swissimage-dop10", "_2_", t)
        if p is not None:
            photo[r0:r0 + n2, c0:c0 + n2] = p[..., :3]
    void = ~np.isfinite(dtm)
    si.log("backdrop", W, "x", H, "at", R, "m;", "no data on", round(100 * float(void.mean()), 1), "%")

    # Trees, tile by tile.
    trees = []
    share, fe, fn, fcs = si.deciduous_share(b, a.raw)
    mix = si.SPECIES[a.species]
    if not a.no_trees:
        n = int(1000 / si.SP)
        for t in si.tiles_for(b):
            if tiles.get("ch.swisstopo.swissalti3d", "_0.5_", t) is None:
                continue
            chm = (padded(tiles, "ch.swisstopo.swisssurface3d-raster", "_0.5_", t, n)
                   - padded(tiles, "ch.swisstopo.swissalti3d", "_0.5_", t, n))
            chm = np.clip(np.nan_to_num(chm, nan=0.0), 0.0, 60.0)
            pos, h, cr = crowns(chm, n)
            e = t[0] * 1000 + (pos[:, 1] + 0.5) * si.SP
            nn = (t[1] + 1) * 1000 - (pos[:, 0] + 0.5) * si.SP
            # The place's own survey holds the trees in its box.
            out = ~((e >= pb[0]) & (e < pb[2]) & (nn >= pb[1]) & (nn < pb[3]))
            fr = np.clip(((fn - nn) / fcs).astype(int), 0, share.shape[0] - 1)
            fc = np.clip(((e - fe) / fcs).astype(int), 0, share.shape[1] - 1)
            sh = share[fr, fc]
            px = photo[((b[3] - nn) / R).astype(int), ((e - b[0]) / R).astype(int)].astype(np.float32)
            chroma = px[:, 1] / np.maximum(1.0, px.sum(axis=1))
            # The surface raster has no classes, so a roof is a tall thing too: outside the mapped forest keep only what
            # the photo shows green (neutral grey is 0.333; the import's trees have medians of 0.373 and 0.395).
            ok = out & (np.isfinite(sh) | (chroma >= 0.36))
            u = ((((e * 2).astype(np.int64) * 73856093) ^ ((nn * 2).astype(np.int64) * 19349663)) % 100000) / 100000.0
            v = ((((e * 2).astype(np.int64) * 83492791) ^ ((nn * 2).astype(np.int64) * 15485863)) % 100000) / 100000.0
            # Leaf type: the stand's deciduous share as a draw per tree; outside the forest, the colour (0.384 as in
            # the import).
            dec = np.where(np.isfinite(sh), v < np.nan_to_num(sh), chroma >= 0.384)
            for i in np.flatnonzero(ok):
                names, shares = zip(*mix[0 if dec[i] else 1])
                k = min(int(np.searchsorted(np.cumsum(shares) / sum(shares), u[i], side="right")), len(names) - 1)
                trees.append({"x": float(e[i]), "y": float(nn[i]), "height": round(float(h[i]), 1),
                              "crown": round(float(max(cr[i], 0.5)), 1), "species": names[k],
                              "stand": bool(np.isfinite(sh[i]))})
            si.log("tile", t, "trees", int(ok.sum()), "left out as not green", int((out & ~ok).sum()))
        si.log("trees", len(trees), {k: sum(t["species"] == k for t in trees) for k in sorted({t["species"] for t in trees})})

    # Classes: forest floor and meadow alike are left to the material's rules; water is the lake's flat level.
    codes = place["classes"]
    level = a.lake + float(place["water_level"])
    cls = np.full((H, W), int(codes["grass"]), np.uint8)
    cls[np.abs(np.nan_to_num(dtm) - level) < 0.05] = int(codes["water"])
    Image.fromarray(cls).save(os.path.join(a.place, "backdrop_cls.png"))

    # Heights on the grid's points. No data (over the border) continues the nearest ground, so no cliff shows there.
    if void.any():
        idx = ndi.distance_transform_edt(void, return_distances=False, return_indices=True)
        dtm = dtm[idx[0], idx[1]]
    # The lake is flat in swissALTI3D: sink it, or it would lie level with the water's surface.
    dtm = np.where(cls == int(codes["water"]), dtm - 5.0, dtm)
    # Under the place's box the finer ground is drawn: the backdrop sinks away inside the box's edge.
    ce, cn = b[0] + (np.arange(W) + 0.5) * R, b[3] - (np.arange(H) + 0.5) * R
    inx = np.minimum(ce - pb[0], pb[2] - ce)[None, :]
    iny = np.minimum(cn - pb[1], pb[3] - cn)[:, None]
    inside = np.minimum(inx, iny)
    deep = np.clip(inside / RAMP, 0.0, 1.0)
    low = ndi.minimum_filter(dtm, size=5)  # clear of the finer ground on steep slopes
    dtm = np.where(inside > 0, dtm + (low - SINK - dtm) * deep, dtm)
    if (cls == int(codes["water"])).any():
        bed = np.fromfile(os.path.join(a.place, "heights.r32"), "<f4").min() + a.lake
        under = (inside > 0) & (cls == int(codes["water"]))
        dtm = np.where(under, dtm + (min(bed, level) - 2.0 - dtm) * deep, dtm)  # below the surveyed lake bed
    grid = np.pad(dtm, ((0, 1), (0, 1)), mode="edge") - a.lake
    grid.astype("<f4").tofile(os.path.join(a.place, "backdrop.r32"))
    json.dump({"bbox": b, "spacing": R, "samples": [W + 1, H + 1], "trees": trees,
               "no_data_share": float(void.mean())}, open(os.path.join(a.place, "backdrop.json"), "w"))
    si.log("wrote backdrop in", a.place)


if __name__ == "__main__":
    main()
