#!/usr/bin/env python3
"""The buildings of a place imported by swisstopo_import.py: swissBUILDINGS3D 2.0 (roof shapes, eaves and walls).

  python3 tools/survey/swisstopo_buildings.py --place DATA --bbox 2506000,1164000,2515000,1172000 --raw RAW --lake 1004

writes DATA/buildings.f32: float32 triangles, 7 per vertex: east, height over --lake and south from the place's centre,
then linear r, g, b and 1 on a roof, 0 on a wall. Roofs take their building's median colour in the 2 m aerial photo.
Walls are not seen from the air: they get one pale render (an assumption), so keep buildings in the distance.

Data: Federal Office of Topography swisstopo.
"""
import argparse
import json
import os
import zipfile

import numpy as np
import tifffile

import swisstopo_import as si

WALL = 0.55  # linear reflectance of light render


def sheets(b, raw):
    """The newest DXF of each 1:5000 sheet over LV95 bbox b."""
    lo, hi = si.bbox_wgs84(b[0], b[1]).split(","), si.bbox_wgs84(b[2], b[3]).split(",")
    url = si.STAC + "ch.swisstopo.swissbuildings3d_2/items?limit=100&bbox=%s,%s,%s,%s" % (lo[0], lo[1], hi[2], hi[3])
    found = {}
    while url:
        page = json.load(si.urllib.request.urlopen(url, timeout=60))
        for it in page["features"]:
            for k, v in it["assets"].items():
                if k.endswith(".dxf.zip"):
                    sheet = it["id"].split("_")[-1]
                    found[sheet] = max(found.get(sheet, ("", "")), (k, v["href"]))
        url = next((ln["href"] for ln in page.get("links", []) if ln["rel"] == "next"), None)
    return [si.fetch(href, os.path.join(raw, k)) for k, href in found.values()]


def polyfaces(path):
    """(layer, points, faces) of each polyface mesh in a zipped DXF: the format's group codes come in pairs of lines."""
    with zipfile.ZipFile(path) as z:
        t = z.read(z.namelist()[0]).decode("latin1").splitlines()
    layer, pts, faces, on = "", [], [], False
    i = 0
    n = len(t) - 1
    while i < n:
        if t[i].strip() != "0":
            i += 2
            continue
        kind = t[i + 1].strip()
        i += 2
        g = {}
        while i < n and t[i].strip() != "0":
            g[t[i].strip()] = t[i + 1].strip()
            i += 2
        if kind == "POLYLINE":
            on = bool(int(g.get("70", "0")) & 64)
            layer, pts, faces = g.get("8", ""), [], []
        elif kind == "VERTEX" and on:
            if int(g.get("70", "0")) & 64:
                pts.append((float(g["10"]), float(g["20"]), float(g["30"])))
            else:
                # A negative index only marks a hidden edge.
                faces.append([abs(int(g[c])) - 1 for c in ("71", "72", "73", "74") if int(g.get(c, "0")) != 0])
        elif kind == "SEQEND" and on:
            yield layer, np.array(pts), faces
            on = False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--place", required=True)
    ap.add_argument("--bbox", required=True, help="E0,N0,E1,N1 in LV95")
    ap.add_argument("--raw", required=True)
    ap.add_argument("--lake", type=float, required=True)
    a = ap.parse_args()
    b = [float(v) for v in a.bbox.split(",")]
    pb = json.load(open(os.path.join(a.place, "place.json")))["bbox"]
    ce, cn = 0.5 * (pb[0] + pb[2]), 0.5 * (pb[1] + pb[3])
    photos = {}

    def roof_colour(e, n):
        t = (int(e // 1000), int(n // 1000))
        if t not in photos:
            try:
                photos[t] = tifffile.imread(si.stac_asset("ch.swisstopo.swissimage-dop10", t, "_2_", a.raw))
            except RuntimeError:
                photos[t] = None
        p = photos[t]
        if p is None:
            return None
        return p[min(int(((t[1] + 1) * 1000 - n) / 2), 499), min(int((e - t[0] * 1000) / 2), 499), :3]

    out = []
    count = 0
    layers = {}
    for path in sheets(b, a.raw):
        for layer, pts, faces in polyfaces(path):
            if len(pts) < 4:
                continue
            c = pts.mean(axis=0)
            if not (b[0] <= c[0] < b[2] and b[1] <= c[1] < b[3]):
                continue
            tris, roofs, px = [], [], []
            for f in faces:
                for k in range(1, len(f) - 1):
                    p = pts[[f[0], f[k], f[k + 1]]]
                    nrm = np.cross(p[1] - p[0], p[2] - p[0])
                    ln = float(np.linalg.norm(nrm))
                    if ln < 1e-6:
                        continue
                    roof = abs(nrm[2]) / ln > 0.17 and p[:, 2].mean() > pts[:, 2].min() + 1.0
                    tris.append(p)
                    roofs.append(roof)
                    if roof:
                        col = roof_colour(*p.mean(axis=0)[:2])
                        if col is not None:
                            px.append(col)
            if not tris:
                continue
            srgb = np.median(np.array(px), axis=0) / 255.0 if px else np.full(3, 0.45)
            lin = np.where(srgb <= 0.04045, srgb / 12.92, ((srgb + 0.055) / 1.055) ** 2.4)
            for p, roof in zip(tris, roofs):
                col = lin if roof else np.full(3, WALL)
                for v in p:
                    out.append((v[0] - ce, v[2] - a.lake, cn - v[1], *col, float(roof)))
            count += 1
            layers[layer] = layers.get(layer, 0) + 1
    np.array(out, "<f4").tofile(os.path.join(a.place, "buildings.f32"))
    si.log("buildings", count, layers, "triangles", len(out) // 3)


if __name__ == "__main__":
    main()
