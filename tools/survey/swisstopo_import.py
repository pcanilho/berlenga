#!/usr/bin/env python3
# Builds the engine's survey inputs for a real place from swisstopo's free geodata (docs/ideas/real-place-hero.md).
# Source: Federal Office of Topography swisstopo (free geodata, OGD terms: free use, source mandatory).
#
#   swisstopo_import.py --bbox E0,N0,E1,N1 --raw DIR --out DIR [--lake 372.0]
#
# Downloads what it lacks into --raw (swissALTI3D 0.5 m, SWISSIMAGE 10 cm, swissSURFACE3D lidar, swissTLM3D roads via
# the geo.admin.ch API) and writes into --out, for docs/bench/real_place:
#   heights.r32    float32 rows (north first), metres above the lake level, 0.5 m spacing, (W+1) x (H+1) samples
#   classes.png    8-bit class codes, 0.5 m texels (see CLASS_* below)
#   ortho.png      the photo at 0.5 m, for checks only (not drawn)
#   place.json     bbox, sizes, plant survey records, breaklines, markings, roads, provenance
# Needs numpy, scipy, scikit-image, tifffile, laspy[lazrs], Pillow.
import argparse
import json
import math
import os
import re
import urllib.request
import zipfile

import laspy
import numpy as np
import tifffile
from PIL import Image
from scipy import ndimage as ndi
from scipy.spatial import cKDTree
from skimage.measure import label, regionprops
from skimage.morphology import skeletonize

STAC = "https://data.geo.admin.ch/api/stac/v0.9/collections/"
API = "https://api3.geo.admin.ch/rest/services/api/MapServer/"
SP = 0.5  # metres per sample

# Species mixes per leaf type (deciduous, evergreen), as (TreeGenerator preset name, share).
SPECIES = {
    # Quais d'Ouchy: the city names "a long row of limes" and cedars and sequoias (lausanne.ch, Quais d'Ouchy). The
    # generator has no cedar or sequoia, so evergreens are left out.
    "ouchy": ([("lime", 1.0)], []),
    # Swiss Jura, stem numbers by main species (Swiss NFI, production region Jura, lfi.ch result tables; NFI1 is the
    # newest open table found with stems by species for the region). "Other broadleaves" (12%) go to the commonest
    # broadleaf, beech; pine is Scots pine, the Jura's pine.
    "jura": ([("beech", 31143 + 6027), ("sycamore maple", 5564), ("ash", 3992), ("oak", 3321)],
             [("norway spruce", 21669), ("silver fir", 17571), ("scots pine", 2711), ("larch", 343)],
             # Broadleaves within 25 m of the water: the lakeside softwood and alder-ash woods' trees (Delarze,
             # Gonseth, Eggenberg and Vust 2015, Lebensräume der Schweiz, 6.1.2 and 6.1.4), and the
             # birch that ground photos of the Lac de Joux shore show among them. No stem shares are published for
             # lake belts: equal shares.
             [("white willow", 1.0), ("black alder", 1.0), ("ash", 1.0), ("birch", 1.0)]),
}

# Class codes in classes.png (the bench maps them to TerrainMaterial3D targets).
CLASS_WATER = 1
CLASS_GRASS = 30  # left to the material's rules (soil + grass fields)
CLASS_ASPHALT = 50
CLASS_PAVING = 51
CLASS_GRAVEL = 52
CLASS_ROCK = 61  # rip-rap and boulders on the shore
CLASS_BUILDING = 70


def log(*a):
    print("[import]", *a, flush=True)


def fetch(url, path):
    if os.path.exists(path) and os.path.getsize(path) > 0:
        return path
    log("fetch", url)
    req = urllib.request.Request(url, headers={"User-Agent": "survey-import"})
    with urllib.request.urlopen(req, timeout=600) as r, open(path + ".part", "wb") as f:
        while True:
            b = r.read(1 << 20)
            if not b:
                break
            f.write(b)
    os.replace(path + ".part", path)
    return path


def stac_asset(coll, tile, want, raw):
    """The newest item of a collection for a 1 km tile (E-N in km), the asset whose name contains want."""
    e, n = tile
    # The tile's own square, a little inset (items over the lake can be footprints of their data, not the square).
    w0 = bbox_wgs84(e * 1000 + 50, n * 1000 + 50).split(",")
    w1 = bbox_wgs84(e * 1000 + 950, n * 1000 + 950).split(",")
    url = STAC + coll + "/items?limit=100&bbox=%s,%s,%s,%s" % (w0[0], w0[1], w1[2], w1[3])
    req = urllib.request.Request(url, headers={"User-Agent": "survey-import"})
    items = json.load(urllib.request.urlopen(req, timeout=60))["features"]
    items = [i for i in items if i["id"].endswith("%d-%d" % (e, n))]
    if not items:
        raise RuntimeError("no %s item for tile %d-%d" % (coll, e, n))
    items.sort(key=lambda i: i["id"])
    for k, a in items[-1]["assets"].items():
        if any(w in k for w in want.split("|")):
            return fetch(a["href"], os.path.join(raw, k))
    raise RuntimeError("no asset %s in %s" % (want, items[-1]["id"]))


def bbox_wgs84(e, n):
    # Approximate LV95 -> WGS84 (swisstopo's published formulas, accurate to about 1 m; only used to find tiles).
    y = (e - 2600000) / 1e6
    x = (n - 1200000) / 1e6
    lon = 2.6779094 + 4.728982 * y + 0.791484 * y * x + 0.1306 * y * x * x - 0.0436 * y ** 3
    lat = 16.9023892 + 3.238272 * x - 0.270978 * y * y - 0.002528 * x * x - 0.0447 * y * y * x - 0.0140 * x ** 3
    lon, lat = lon * 100 / 36, lat * 100 / 36
    return "%.5f,%.5f,%.5f,%.5f" % (lon - 1e-4, lat - 1e-4, lon + 1e-4, lat + 1e-4)


def tiles_for(b):
    return [(e, n) for e in range(int(b[0] // 1000), int((b[2] - 1e-6) // 1000) + 1)
            for n in range(int(b[1] // 1000), int((b[3] - 1e-6) // 1000) + 1)]


def lake_bed(b, lake, raw, W, H):
    """The lake bed over bbox b at SP (north row first), from swissBATHY3D's ESRI ASCII grid tiles; NaN off the data."""
    item = "swissbathy3d_" + lake
    z = os.path.join(raw, item + ".zip")
    if not os.path.exists(z):
        j = json.load(urllib.request.urlopen(STAC + "ch.swisstopo.swissbathy3d/items/" + item, timeout=60))
        fetch([v["href"] for k, v in j["assets"].items() if "esriasciigrid" in k][0], z)
    bed = np.full((H, W), np.nan, np.float32)
    ce = b[0] + (np.arange(W) + 0.5) * SP
    cn = b[3] - (np.arange(H) + 0.5) * SP
    with zipfile.ZipFile(z) as zf:
        names = zf.namelist()
        for (te, tn) in tiles_for(b):
            nm = [x for x in names if x.endswith("_%d_%d.asc" % (te, tn))]
            if not nm:
                continue
            with zf.open(nm[0]) as f:
                hdr = {}
                for _ in range(6):
                    k, v = f.readline().decode().split()
                    hdr[k.lower()] = float(v)
                g = np.loadtxt(f, dtype=np.float32)
            g[g == hdr["nodata_value"]] = np.nan
            cs, x0, y1 = hdr["cellsize"], hdr["xllcorner"], hdr["yllcorner"] + hdr["nrows"] * hdr["cellsize"]
            cols = (ce - x0) / cs - 0.5
            rows = (y1 - cn) / cs - 0.5
            ic = (ce >= x0) & (ce < x0 + hdr["ncols"] * cs)
            ir = (cn < y1) & (cn >= y1 - hdr["nrows"] * cs)
            rr, cc = np.meshgrid(rows[ir], cols[ic], indexing="ij")
            sub = ndi.map_coordinates(g, [rr, cc], order=1, mode="nearest", cval=np.nan)
            blk = bed[np.ix_(ir, ic)]
            bed[np.ix_(ir, ic)] = np.where(np.isfinite(sub), sub, blk)
    return bed


def read_window(path, r0, r1, c0, c1):
    """Rows r0:r1, cols c0:c1 of a tiled GeoTIFF's first page, decoding only the tiles it touches (national rasters)."""
    with tifffile.TiffFile(path) as tf:
        p = tf.pages[0]
        th, tw = p.tilelength, p.tilewidth
        nx = (p.imagewidth + tw - 1) // tw
        out = np.full((r1 - r0, c1 - c0), p.nodata, p.dtype)
        fh = tf.filehandle
        for ty in range(r0 // th, (r1 - 1) // th + 1):
            for tx in range(c0 // tw, (c1 - 1) // tw + 1):
                i = ty * nx + tx
                if p.databytecounts[i] == 0:
                    continue  # a sparse file leaves out tiles with no data
                fh.seek(p.dataoffsets[i])
                tile = p.decode(fh.read(p.databytecounts[i]), i)[0].reshape(th, tw)
                y0, x0 = ty * th, tx * tw
                ys, ye, xs, xe = max(r0, y0), min(r1, y0 + th), max(c0, x0), min(c1, x0 + tw)
                out[ys - r0:ye - r0, xs - c0:xe - c0] = tile[ys - y0:ye - y0, xs - x0:xe - x0]
        return out


def deciduous_share(b, raw):
    """FOEN's forest mix rate (NFI): the share of deciduous crowns per 10 m cell, nationwide, from Sentinel-1/2
    (data.geo.admin.ch, ch.bafu.landesforstinventar-waldmischungsgrad). Over bbox b: (array 0-1 or NaN, origin E, N)."""
    coll = "ch.bafu.landesforstinventar-waldmischungsgrad"
    path = os.path.join(raw, "landesforstinventar-waldmischungsgrad_2056.tif")
    if not os.path.exists(path):
        j = json.load(urllib.request.urlopen(STAC + coll + "/items", timeout=60))
        fetch(list(j["features"][0]["assets"].values())[0]["href"], path)
    with tifffile.TiffFile(path) as tf:
        tags = tf.pages[0].tags
        e0, n0 = tags["ModelTiepointTag"].value[3:5]
        cs = tags["ModelPixelScaleTag"].value[0]
    c0, c1 = int((b[0] - e0) // cs) - 3, int((b[2] - e0) // cs) + 4
    r0, r1 = int((n0 - b[3]) // cs) - 3, int((n0 - b[1]) // cs) + 4
    w = read_window(path, r0, r1, c0, c1).astype(np.float32)
    w[w < 0] = np.nan
    return w / 100.0, e0 + c0 * cs, n0 - r0 * cs, cs


def mosaic(b, tiles, read, res, chans=None):
    """A raster over bbox b at res metres from 1 km tiles; read(tile) gives the tile's array (north row first)."""
    w = int(round((b[2] - b[0]) / res))
    h = int(round((b[3] - b[1]) / res))
    out = np.zeros((h, w) + ((chans,) if chans else ()), np.float32 if not chans else np.uint8)
    for t in tiles:
        a = read(t)
        te, tn = t[0] * 1000, t[1] * 1000 + 1000  # tile's west and north edges
        x0 = int(round((max(b[0], te) - b[0]) / res))
        x1 = int(round((min(b[2], te + 1000) - b[0]) / res))
        y0 = int(round((b[3] - min(b[3], tn)) / res))
        y1 = int(round((b[3] - max(b[1], tn - 1000)) / res))
        ax = int(round((b[0] + x0 * res - te) / res))
        ay = int(round((tn - (b[3] - y0 * res)) / res))
        out[y0:y1, x0:x1] = a[ay:ay + (y1 - y0), ax:ax + (x1 - x0)]
    return out


def api_lines(layer, b):
    url = (API + "identify?geometryType=esriGeometryEnvelope&geometry=%f,%f,%f,%f&imageDisplay=1000,1000,96"
           "&mapExtent=%f,%f,%f,%f&tolerance=0&layers=all:%s&sr=2056&geometryFormat=geojson&returnGeometry=true"
           % (b[0], b[1], b[2], b[3], b[0], b[1], b[2], b[3], layer))
    req = urllib.request.Request(url, headers={"User-Agent": "survey-import"})
    return json.load(urllib.request.urlopen(req, timeout=60))["results"]


def road_type_name(fid, b):
    url = (API + "ch.swisstopo.swisstlm3d-strassen/%s/htmlPopup?lang=en&mapExtent=%f,%f,%f,%f&imageDisplay=500,500,96"
           % (fid, b[0], b[1], b[2], b[3]))
    req = urllib.request.Request(url, headers={"User-Agent": "survey-import"})
    t = " ".join(re.sub("<[^>]*>", " ", urllib.request.urlopen(req, timeout=60).read().decode()).split())
    m = re.search("Type (.*?) Surfacing", t)
    return m.group(1) if m else None


def longest_path(skel):
    """The longest shortest path through a skeleton's pixels (two breadth-first sweeps), as (row, col) pairs."""
    pts = {tuple(p) for p in np.argwhere(skel)}
    if not pts:
        return []

    def bfs(start):
        prev = {start: None}
        q = [start]
        for cur in q:
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nb = (cur[0] + dy, cur[1] + dx)
                    if nb in pts and nb not in prev:
                        prev[nb] = cur
                        q.append(nb)
        return q[-1], prev
    far, _ = bfs(next(iter(pts)))
    end, prev = bfs(far)
    path = []
    while end is not None:
        path.append(end)
        end = prev[end]
    return path


def simplify(pts, tol):
    """Douglas-Peucker."""
    if len(pts) < 3:
        return pts
    a, b = np.array(pts[0]), np.array(pts[-1])
    d = b - a
    n = math.hypot(*d) or 1.0
    dist = [abs(d[0] * (p[1] - a[1]) - d[1] * (p[0] - a[0])) / n for p in pts]
    k = int(np.argmax(dist))
    if dist[k] <= tol:
        return [pts[0], pts[-1]]
    return simplify(pts[:k + 1], tol)[:-1] + simplify(pts[k:], tol)


def crown_radii(chm, tops, h):
    """Crown radius (m) of each tree top (row, col) in a canopy height model at SP, by Silva et al. 2016 (Can. J. Remote
    Sens. 42:554, lidR's silva2016 with its defaults): each canopy cell goes to its nearest top, no farther than 0.6 of
    that tree's height and no lower than 0.3 of it; the radius is that of a circle of the crown's area. In a closed
    stand a crown therefore ends where its neighbour's begins."""
    if len(tops) == 0:
        return np.zeros(0)
    cells = np.argwhere(chm > 0.6)  # 0.3 of the 2 m detection floor
    d, i = cKDTree(tops).query(cells, distance_upper_bound=0.6 * float(h.max()) / SP, workers=2)
    ok = np.isfinite(d)
    cells, d, i = cells[ok], d[ok], i[ok]
    ok = (d * SP <= 0.6 * h[i]) & (chm[cells[:, 0], cells[:, 1]] >= 0.3 * h[i])
    return np.sqrt(np.maximum(np.bincount(i[ok], minlength=len(tops)), 1) * SP * SP / math.pi)


def is_wall(line, dtm, b):
    # Whether a chain of steep samples is a wall. As walls are mapped from lidar in terraced land (edges on a terrain
    # model with the ground's own slope taken out, then sorted by shape: Iglseder et al. 2026, Landscape Ecology 41),
    # read across the line at its points, uphill to downhill:
    #   the step left once the slope of the ground 1 to 3 m off is taken out is at least 0.6 m (an even slope has none);
    #   the drop over 1 m is over 0.62 of the drop over 2 m (an even bank has 0.5, a face in one sample 1.0);
    #   the top runs smooth, within 0.28 m of a cubic over 20 m of the line, in the middle of all such stretches (a
    #   rock band's edge is ragged; over a whole long wall the ground's own rise and fall would count too).
    # The three limits are set on Lac de Joux against the 1:10,000 national map, which draws its cliffs.
    e, n = np.array([q["x"] for q in line]), np.array([q["y"] for q in line])
    up = np.array([q["up"] for q in line])

    def at(off):
        rows, cols = (b[3] - (n + up[:, 1] * off)) / SP - 0.5, ((e + up[:, 0] * off) - b[0]) / SP - 0.5
        return ndi.map_coordinates(dtm, [rows, cols], order=1, mode="nearest")
    top, foot = at(1.0), at(-1.0)
    own_slope = (at(3.0) - top) / 2.0 + (foot - at(-3.0)) / 2.0
    step = np.median(top - foot - own_slope)
    sharp = np.median((at(0.5) - at(-0.5)) / np.maximum(top - foot, 0.01))
    m = min(11, len(line))  # points 2 m apart
    i = np.arange(m)
    runs = [top[k:k + m] for k in range(len(top) - m + 1)]
    ragged = np.median([np.std(r - np.polyval(np.polyfit(i, r, min(3, m - 1)), i)) for r in runs])
    return step > 0.6 and sharp > 0.62 and ragged < 0.28


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bbox", required=True)
    ap.add_argument("--raw", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--lake", type=float, default=372.0, help="height of the engine's 0 (lake level, m)")
    ap.add_argument("--species", default="jura", choices=sorted(SPECIES), help="species mix for the surveyed trees")
    ap.add_argument("--mix", action="store_true", help="use FOEN's 10 m forest mix rate for stand leaf type")
    ap.add_argument("--bathy", default="", help="swissBATHY3D lake for the lake bed (e.g. lacleman); swissALTI3D "
                    "holds lakes as flat surfaces")
    ap.add_argument("--shingle", action="store_true", help="the lake has shingle beaches: gravel bed to 1 m deep")
    a = ap.parse_args()
    b = [float(v) for v in a.bbox.split(",")]
    os.makedirs(a.raw, exist_ok=True)
    os.makedirs(a.out, exist_ok=True)
    tiles = tiles_for(b)
    log("tiles", tiles)

    # Heights: swissALTI3D 0.5 m, cell centred; the engine's grid takes samples at the cell corners, so the extra row
    # and column repeat the edge.
    dtm = mosaic(b, tiles, lambda t: tifffile.imread(stac_asset("ch.swisstopo.swissalti3d", t, "_0.5_", a.raw)), SP)
    H, W = dtm.shape
    # The lake's surface: swissALTI3D holds lakes as one flat level (the lidar's own water returns scatter below it, as
    # the laser enters the water), so take the commonest height of the low ground.
    low = dtm[dtm < a.lake + 1.0]
    if low.size > 100:
        v, n = np.unique(np.round(low, 2), return_counts=True)
        water_level = float(v[np.argmax(n)]) - a.lake
    else:
        water_level = 0.0
    log("water level", round(water_level, 3), "m above --lake")
    if a.bathy:
        # The lake bed under the flat surface: swissBATHY3D (2 m, LN02 like swissALTI3D), sampled bilinearly.
        bed = lake_bed(b, a.bathy, a.raw, W, H)
        surf = a.lake + water_level
        lake = (np.abs(dtm - surf) < 0.03) & np.isfinite(bed) & (bed < surf - 0.05)
        dtm = np.where(lake, bed, dtm).astype(np.float32)
        log("lake bed", int(lake.sum()), "cells, deepest", round(float(surf - dtm.min()), 1), "m")
    grid = np.pad(dtm, ((0, 1), (0, 1)), mode="edge") - a.lake
    grid.astype("<f4").tofile(os.path.join(a.out, "heights.r32"))
    log("heights", W + 1, H + 1, "range", float(grid.min()), float(grid.max()))

    # The photo: 10 cm, and averaged to 0.5 m for classes.
    def ortho_tile(t):
        return tifffile.imread(stac_asset("ch.swisstopo.swissimage-dop10", t, "_0.1_", a.raw))[..., :3]
    photo = mosaic(b, tiles, ortho_tile, 0.1, 3)
    small = photo.reshape(H, 5, W, 5, 3).mean(axis=(1, 3))
    Image.fromarray(small.astype(np.uint8)).save(os.path.join(a.out, "ortho.png"))

    # Lidar: swissSURFACE3D classes 2 ground, 3 vegetation, 6 building, 17 bridge.
    veg = np.full((H, W), -1e9, np.float32)
    bld = np.zeros((H, W), bool)
    # Last returns per cell, on the ground and in vegetation: swissSURFACE3D flies leaf-off (early spring), when a bare
    # broadleaf crown lets most pulses through to the ground and an evergreen one stops them. The leaf-off penetration
    # split of deciduous and evergreen crowns: Kim, McGaughey, Andersen and Schreuder 2009 (Remote Sens. Environ.
    # 113:1575); Reitberger et al. 2008 for single trees.
    last_g = np.zeros((H, W), np.int32)
    last_v = np.zeros((H, W), np.int32)
    flown = []
    for t in tiles:
        z = stac_asset("ch.swisstopo.swisssurface3d", t, ".las|.laz", a.raw)
        las_path = z
        if z.endswith(".zip"):
            las_path = os.path.join(a.raw, "%d_%d.las" % t)
        if z.endswith(".zip") and not os.path.exists(las_path):
            with zipfile.ZipFile(z) as zf:
                zf.extract(zf.namelist()[0], a.raw)
                os.replace(os.path.join(a.raw, zf.namelist()[0]), las_path)
        las = laspy.read(las_path)
        x, y, zz, c = np.asarray(las.x), np.asarray(las.y), np.asarray(las.z), np.asarray(las.classification)
        m = (x >= b[0]) & (x < b[2]) & (y >= b[1]) & (y < b[3])
        x, y, zz, c = x[m], y[m], zz[m], c[m]
        ix = np.clip(((x - b[0]) / SP).astype(int), 0, W - 1)
        iy = np.clip(((b[3] - y) / SP).astype(int), 0, H - 1)
        cls_n = dict(zip(*[v.tolist() for v in np.unique(c, return_counts=True)]))
        log("lidar", os.path.basename(las_path), "classes", cls_n)
        v = c == 3
        np.maximum.at(veg, (iy[v], ix[v]), zz[v].astype(np.float32))
        k = c == 6
        bld[iy[k], ix[k]] = True
        last = np.asarray(las.return_number)[m] == np.asarray(las.number_of_returns)[m]
        np.add.at(last_g, (iy[last & (c == 2)], ix[last & (c == 2)]), 1)
        np.add.at(last_v, (iy[last & (c == 3)], ix[last & (c == 3)]), 1)
        if hasattr(las, "gps_time") and m.any():
            flown.append(float(np.median(np.asarray(las.gps_time)[m])))
    chm = np.where(veg > -1e8, veg - dtm, 0.0).astype(np.float32)
    chm = np.maximum(chm, 0.0)

    # Roads: swissTLM3D axes; each carriageway's width measured on the photo (dark, low-saturation ground across the
    # axis), since the TLM's road classes are width bands, not widths.
    # Only carriageways: the TLM types named "<w>m Road" (its popups give the names), not paths or tracks, which the
    # class map leaves to the photo.
    roads = []
    types = {}
    for r in api_lines("ch.swisstopo.swisstlm3d-strassen", b):
        if r["properties"].get("belagsart") != 100:  # hard surface only
            continue
        k = r["properties"].get("objektart")
        if k not in types:
            types[k] = road_type_name(r["featureId"], b)
        mm = re.match(r"(\d+)m Road", types[k] or "")
        if not mm or int(mm.group(1)) < 6:  # 4 m and narrower "roads" here are promenades and park drives
            continue
        for line in r["geometry"]["coordinates"]:
            roads.append({"name": r["properties"].get("strassenname", ""), "type": types[k], "points": line})
    def road_px(py, px):
        # Asphalt (unsaturated, not bright) or white paint (unsaturated, bright) at one 10 cm pixel.
        v = photo[py, px].astype(np.int16)
        sat_, lo, lum_ = int(v.max() - v.min()), int(v.min()), float(v.mean())
        return (sat_ < 28 and lum_ < 150) or (lo > 175 and sat_ < 40)
    road_mask = np.zeros((H, W), bool)
    for rd in roads:
        widths = []
        pts = np.array(rd["points"])
        for i in range(len(pts) - 1):
            p, q = pts[i, :2], pts[i + 1, :2]
            d = q - p
            L = float(np.hypot(*d))
            if L < 1e-3:
                continue
            t_ = d / L
            nrm = np.array([-t_[1], t_[0]])
            for s in np.arange(0.0, L, 2.0):
                c0 = p + t_ * s
                hw = []
                for sgn in (1, -1):
                    run = 0.0
                    for o in np.arange(0.1, 9.0, 0.1):
                        e_, n_ = c0 + nrm * o * sgn
                        px, py = int((e_ - b[0]) / 0.1), int((b[3] - n_) / 0.1)
                        if not (0 <= px < photo.shape[1] and 0 <= py < photo.shape[0]):
                            break
                        if not road_px(py, px):
                            break
                        run = o
                    hw.append(run)
                if min(hw) > 0.5:
                    widths.append(sum(hw))
        # The photo's measure where it agrees with the TLM width class (shadows, verges and parked cars throw it), else
        # the class's own width.
        nominal = float(re.match(r"(\d+)m", rd["type"]).group(1))
        meas = float(np.median(widths)) if len(widths) >= 5 else 0.0
        rd["width"] = meas if 0.7 * nominal <= meas <= 1.5 * nominal else nominal
        # Rasterise the carriageway at 0.5 m.
        yy, xx = np.mgrid[0:H, 0:W]
        ce = b[0] + (xx + 0.5) * SP
        cn = b[3] - (yy + 0.5) * SP
        for i in range(len(pts) - 1):
            p, q = pts[i, :2], pts[i + 1, :2]
            d = q - p
            L2 = float(d @ d)
            if L2 < 1e-6:
                continue
            tt = np.clip(((ce - p[0]) * d[0] + (cn - p[1]) * d[1]) / L2, 0, 1)
            dist = np.hypot(ce - (p[0] + tt * d[0]), cn - (p[1] + tt * d[1]))
            road_mask |= dist <= rd["width"] * 0.5
    log("roads", [(r["name"], r.get("width")) for r in roads])

    # Classes at 0.5 m.
    sg = small.astype(np.float32)
    exg = 2 * sg[..., 1] - sg[..., 0] - sg[..., 2]
    green = exg > 18
    water = (dtm - a.lake) < water_level + 0.15
    slope = np.hypot(*np.gradient(dtm, SP))
    canopy = chm > 1.5
    # Open ground that is not green: grey and unsaturated is sealed or gravel (paving within 30 m of a building, gravel
    # farther out: yards against tracks); anything else (stubble, bare soil, dry grass) is left to the material's
    # rules like grass.
    mx, mn = sg.max(axis=2), sg.min(axis=2)
    grey = ((mx - mn) < 0.12 * (mx + 1)) & (sg.mean(axis=2) > 80)
    near_bld = ndi.binary_dilation(bld, iterations=60)
    cls = np.full((H, W), CLASS_GRASS, np.uint8)
    cls[grey & ~green & ~canopy] = CLASS_GRAVEL
    cls[grey & ~green & ~canopy & near_bld] = CLASS_PAVING
    cls[road_mask] = CLASS_ASPHALT
    # Under the canopy the photo shows leaves: take the nearest class seen from above.
    # (Not from the road: a roadside crown would spread asphalt under itself.)
    hidden = canopy & ~road_mask
    if hidden.any():
        idx = ndi.distance_transform_edt(hidden | (cls == CLASS_ASPHALT), return_distances=False, return_indices=True)
        cls[hidden] = cls[idx[0][hidden], idx[1][hidden]]
    shore = ndi.binary_dilation(water, iterations=8) & ~water & (slope > 0.45) & ~road_mask
    cls[shore] = CLASS_ROCK
    cls[bld] = CLASS_BUILDING
    cls[water] = CLASS_WATER
    if a.shingle:
        # The lit bed by the shore, to 1 m deep, is the beach's own shingle (deeper stays the lake's fine sediment).
        cls[water & (dtm - a.lake > water_level - 1.0)] = CLASS_GRAVEL
    Image.fromarray(cls).save(os.path.join(a.out, "classes.png"))

    # Hay meadows mown when the photo was flown: open grass-class ground of straw colour (the cut sward cures;
    # GrassField3D.hay_meadows draws stubble and the cut grass), in fields of at least 0.2 ha. The mower
    # runs along a field's long axis. The photo shows the cut grass raked into rows (windrows): day 3 of the hay
    # sequence GrassField3D models.
    hay = []
    # Straw-coloured: red at least level with green (green sward has green well above red: excess green 55 on the
    # Joux meadow against 12-21 on its cut fields), and light.
    straw = (sg[..., 0] >= sg[..., 1] - 4) & (exg < 35) & (sg.mean(axis=2) > 110)
    cut = ndi.binary_opening((cls == CLASS_GRASS) & straw & ~canopy & ~water, iterations=3)
    cut = ndi.binary_closing(cut, iterations=4)
    lab = label(cut, connectivity=1)
    from skimage.measure import approximate_polygon, find_contours
    for rp in regionprops(lab):
        if rp.area * SP * SP < 2000:
            continue
        cont = max(find_contours(np.pad(lab == rp.label, 1).astype(np.uint8), 0.5), key=len)
        poly = approximate_polygon(cont, tolerance=2.0)[:-1]  # closed: the last point repeats the first
        pts = [(c - 1, r - 1) for (r, c) in poly]
        th = rp.orientation  # the long axis from the row axis: (row, col) = (cos, sin)
        hay.append({"polygon": [[b[0] + (x + 0.5) * SP, b[3] - (y + 0.5) * SP] for (x, y) in pts],
                    "axis": [math.sin(th), -math.cos(th)], "days": 3})
    log("hay meadows", len(hay), [round(r.area * SP * SP) for r in regionprops(lab) if r.area * SP * SP >= 2000])

    # Plant survey: tree tops as local maxima of the canopy height model in a window that grows with height (lidR's
    # lmf with a variable window), sized by Popescu and Wynne's (2004) crown width for deciduous trees,
    # cw = 3.09632 + 0.00895 h^2 m; 2 m minimum height (lidR's default hmin).
    sm = ndi.gaussian_filter(chm, 1.0)
    trees = []
    cand = np.argwhere((sm > 2.0) & (sm == ndi.maximum_filter(sm, size=5)))
    for (iy, ix) in cand:
        h = float(chm[iy, ix])
        if h < 2.0:
            continue  # smoothed canopy over a gap: no tree top here
        r = max(1, int((3.09632 + 0.00895 * h * h) * 0.5 / SP))
        y0, y1, x0, x1 = max(0, iy - r), min(H, iy + r + 1), max(0, ix - r), min(W, ix + r + 1)
        yy_, xx_ = np.ogrid[y0 - iy:y1 - iy, x0 - ix:x1 - ix]
        if sm[iy, ix] < sm[y0:y1, x0:x1][yy_ * yy_ + xx_ * xx_ <= r * r].max():
            continue
        trees.append({"x": float(b[0] + (ix + 0.5) * SP), "y": float(b[3] - (iy + 0.5) * SP), "height": round(h, 2)})
    tops = np.array([[(b[3] - t["y"]) / SP - 0.5, (t["x"] - b[0]) / SP - 0.5] for t in trees])
    for t, r in zip(trees, crown_radii(chm, tops, np.array([t["height"] for t in trees]))):
        t["crown"] = round(float(r), 2)
    # Leaf type per tree, from two signals:
    # - the summer photo (SWISSIMAGE is flown leaf-on): the sunlit half of the inner crown, as excess green
    #   (2G - R - B, Woebbecke et al. 1995). Broadleaf crowns read bright yellow-green, conifers dark blue-green
    #   (Waser et al. 2017 map Swiss leaf type wall to wall from the same aerial imagery);
    # - leaf-off lidar penetration, when the lidar was flown leaf-off (December to April): the share of last returns
    #   reaching the ground under the inner half of the crown, high under a bare broadleaf crown and low under an
    #   evergreen one (Kim, McGaughey, Andersen and Schreuder 2009, Remote Sens. Environ. 113:1575).
    # Deciduous (0) at excess green 60 or more; else the leaf-off lidar if it was flown leaf-off (60% ground or more:
    # deciduous, under 30%: evergreen); else unknown (2) until the stand mix below decides.
    month = 0
    if flown:
        import datetime
        t = datetime.datetime(1980, 1, 6) + datetime.timedelta(seconds=float(np.median(flown)) + 1e9 - 18)
        month = t.month
        log("lidar flown about", t.date().isoformat(), "(adjusted GPS time)")
    leaf_off = month in (12, 1, 2, 3, 4)
    yy, xx = np.mgrid[0:H, 0:W]
    pf = photo
    for tr in trees:
        cx, cy = (tr["x"] - b[0]) / SP - 0.5, (b[3] - tr["y"]) / SP - 0.5
        r = max(2.0, 0.5 * tr["crown"] / SP)
        x0, x1, y0, y1 = int(max(0, cx - r)), int(min(W, cx + r + 1)), int(max(0, cy - r)), int(min(H, cy + r + 1))
        d = (xx[y0:y1, x0:x1] - cx) ** 2 + (yy[y0:y1, x0:x1] - cy) ** 2 <= r * r
        g, v = int(last_g[y0:y1, x0:x1][d].sum()), int(last_v[y0:y1, x0:x1][d].sum())
        pen = g / max(1, g + v)
        px = pf[int(y0 * 5):int(y1 * 5), int(x0 * 5):int(x1 * 5)].reshape(-1, 3).astype(np.float32)
        exg, gch = 0.0, 0.0
        if len(px):
            lum = px.sum(axis=1)
            lit = px[lum >= np.median(lum)].mean(axis=0)
            exg = float(2 * lit[1] - lit[0] - lit[2])
            gch = float(lit[1] / max(1.0, lit.sum()))  # green chromaticity: the colour, whatever the light
        tr["leaf_off_ground"] = round(pen, 2)
        tr["excess_green"] = round(exg, 1)
        tr["green_chroma"] = round(gch, 4)
        if exg >= 60 and gch >= 0.40:
            tr["leaf"] = 0  # bright broadleaf green: no conifer reads like this in the summer photo
        elif leaf_off and (pen >= 0.6 or pen < 0.3):
            tr["leaf"] = 0 if pen >= 0.6 else 1
        else:
            tr["leaf"] = 2
    # In forest, FOEN's 10 m deciduous share gives each stand its mix (Sentinel time series, so it sees the leaves
    # fall); within each 50 m block the crowns of highest green chromaticity (G / (R + G + B), which a sunlit edge does
    # not raise as it raises excess green) take the deciduous places. Single trees and narrow belts the 10 m map blurs
    # keep the photo's call. Trees in a stand grow stand-grown forms, the rest open-grown.
    if a.mix:
        share, me, mn, mcs = deciduous_share(b, a.raw)
        blocks = {}
        for tr in trees:
            i, j = int((mn - tr["y"]) // mcs), int((tr["x"] - me) // mcs)
            p = share[max(0, i - 1):i + 2, max(0, j - 1):j + 2]
            p = p[np.isfinite(p)]
            if p.size < 5:
                continue  # not a stand on the map
            tr["stand_deciduous"] = round(float(p.mean()), 2)
            tr["stand"] = True
            blocks.setdefault((int(tr["x"] // 50), int(tr["y"] // 50)), []).append(tr)
        for blk in blocks.values():
            n_dec = int(round(sum(t["stand_deciduous"] for t in blk)))
            blk.sort(key=lambda t: -t["green_chroma"])
            for k, t in enumerate(blk):
                if t["excess_green"] >= 60 and t["green_chroma"] >= 0.40:
                    t["leaf"] = 0
                else:
                    t["leaf"] = 0 if k < n_dec else 1
    # Still unsure (outside the stands, no leaf-off lidar): green chromaticity alone, split at 0.384, midway between
    # the lakeside broadleaf belt (median 0.395) and the Joux spruce-fir forest (median 0.373) in the 2023 photo.
    for tr in trees:
        if tr["leaf"] == 2 and "green_chroma" in tr:
            tr["leaf"] = 0 if tr["green_chroma"] >= 0.384 else 1
    log("trees", len(trees), "deciduous", sum(t["leaf"] == 0 for t in trees), "evergreen",
        sum(t["leaf"] == 1 for t in trees))
    # Species within a leaf type: from the place's own source where it names them, else drawn by the region's
    # forest-inventory shares (a fixed hash of the position, so reruns agree). Unknown leaf type gets none.
    mix = SPECIES[a.species]
    shore = ndi.distance_transform_edt(~water) * SP
    for tr in trees:
        if tr["leaf"] == 2 or not mix[tr["leaf"]]:
            tr["species"] = ""
            continue
        m = mix[tr["leaf"]]
        i, j = min(int((b[3] - tr["y"]) / SP), H - 1), min(int((tr["x"] - b[0]) / SP), W - 1)
        if tr["leaf"] == 0 and len(mix) > 2 and mix[2] and shore[i, j] < 25.0:
            m = mix[2]  # the lakeside belt
        names, shares = zip(*m)
        u = ((int(tr["x"] * 2) * 73856093) ^ (int(tr["y"] * 2) * 19349663)) % 100000 / 100000.0
        tr["species"] = names[int(np.searchsorted(np.cumsum(shares) / sum(shares), u, side="right"))]
    log("species", {k: sum(t["species"] == k for t in trees) for k in sorted({t["species"] for t in trees})})

    # Breaklines: walls and quay edges. Candidates are chains of samples steeper than 0.8 (39 degrees), with top and
    # foot heights read a metre either side; is_wall() then keeps the walls and drops slopes, banks and cliffs.
    gy, gx = np.gradient(dtm, SP)
    # Not at buildings (swissALTI3D cuts them out, leaving steps at their footprints) and not on the lake bed.
    land = (dtm - a.lake) > water_level + 0.3
    step = ((np.hypot(gx, gy) * SP > 0.8 * 0.5) & ~ndi.binary_dilation(bld, iterations=6)
            & ndi.binary_erosion(land, iterations=2))
    step = ndi.binary_opening(step, iterations=1) | step
    sk = skeletonize(step)
    lab = label(sk, connectivity=2)
    lines = []
    natural = 0
    for rp in regionprops(lab):
        if rp.area * SP < 10.0:
            continue
        # The skeleton's longest path (a wall's run, not its spurs), thinned to about one point per 2 m.
        y0, x0 = rp.bbox[:2]
        path = longest_path(rp.image)
        if len(path) * SP < 10.0:
            continue
        pts = [(y0 + r, x0 + c) for (r, c) in path][:: max(1, int(2.0 / SP))]
        out = []
        for (iy, ix) in pts:
            nx, ny = gx[iy, ix], -gy[iy, ix]  # uphill in (E, N)
            ln = math.hypot(nx, ny) or 1.0
            nx, ny = nx / ln, ny / ln
            e_, n_ = b[0] + (ix + 0.5) * SP, b[3] - (iy + 0.5) * SP

            def hat(e2, n2):
                px, py = int((e2 - b[0]) / SP), int((b[3] - n2) / SP)
                return float(dtm[min(max(py, 0), H - 1), min(max(px, 0), W - 1)] - a.lake)
            out.append({"x": e_, "y": n_, "top": hat(e_ + nx, n_ + ny), "bottom": hat(e_ - nx, n_ - ny),
                        "up": [float(nx), float(ny)]})
        if len(out) >= 3 and is_wall(out, dtm, b):
            lines.append(out)
        else:
            natural += 1
    log("breaklines", len(lines), "steep but no wall", natural)

    # Road paint: white and yellow components on and beside the carriageway in the 10 cm photo. Each component is
    # thinned to its centre line (the longest path of its skeleton, so zigzags and bends keep their shape) and its
    # width is its area over that length.
    marks = []
    rm10 = np.repeat(np.repeat(road_mask, 5, axis=0), 5, axis=1)
    # Paint lies on the carriageway: its edge lines at most half a metre past the measured edge. Wider than 0.6 m is
    # not a line (Swiss lines are 0.10-0.30 m, zebra bars 0.5 m: VSS SN 640 850), and a mark shorter than a metre is
    # a pale stone or a pedestrian, not paint.
    near = ndi.binary_dilation(rm10, iterations=5)

    def paint_masks(r0, r1):
        """White and yellow paint over 10 cm rows r0:r1 (worked in strips: a 2 km box's photo is 1.3 GB)."""
        g = photo[r0:r1].astype(np.int16)
        sat = g.max(axis=2) - g.min(axis=2)
        # Yellow paint reads pale in the photo (about 190, 189, 141): red and green alike, blue well below.
        yellow = ((g[..., 0] > 150) & (g[..., 1] > 150) & (np.abs(g[..., 0] - g[..., 1]) < 30)
                  & (g[..., 1] - g[..., 2] > 35))
        # White paint by contrast with the surface around it (a light, aged asphalt can be as bright as fresh paint
        # elsewhere): at least 20 above the 2.5 m mean, unsaturated and not dark,
        lum = g.mean(axis=2).astype(np.float32)
        bg = ndi.uniform_filter(lum, size=25)
        white = (lum - bg > 20) & (sat < 35) & (g.min(axis=2) > 140)
        # on the asphalt itself (grey asphalt on both sides of the stroke within 0.6 m, so a pale verge or kerb along
        # the edge, bright beside grass, is not taken for a line),
        asph10 = ndi.binary_closing((sat < 30) & (lum > 90) & ~white, iterations=2)
        white &= ndi.uniform_filter(asph10.astype(np.float32), size=13) > 0.6
        # and clear of vegetation by 0.8 m (light verge gravel runs along the grass; Swiss rural edge lines sit
        # 0.25-0.5 m in from the asphalt edge, VSS SN 640 850, so most stay).
        veg10 = (2 * g[..., 1] - g[..., 0] - g[..., 2]) > 20
        white &= ~ndi.binary_dilation(veg10, iterations=8)
        return white, yellow

    STRIP, PAD = 2000, 60
    paint_white = np.zeros(near.shape, bool)
    yellow = np.zeros(near.shape, bool)
    for r0 in range(0, near.shape[0], STRIP):
        r1 = min(near.shape[0], r0 + STRIP)
        if not near[r0:r1].any():
            continue
        a0, a1 = max(0, r0 - PAD), min(near.shape[0], r1 + PAD)
        wm, ym = paint_masks(a0, a1)
        paint_white[r0:r1] = wm[r0 - a0:r1 - a0]
        yellow[r0:r1] = ym[r0 - a0:r1 - a0]
    for paint, mask in ((0, paint_white & near), (1, yellow & near)):
        lab = label(ndi.binary_closing(mask, iterations=1), connectivity=2)
        for rp in regionprops(lab):
            if rp.area < 25:
                continue
            y0, x0, y1, x1 = rp.bbox
            sub = rp.image
            skel = skeletonize(sub)
            path = longest_path(skel)
            if len(path) < 4:
                continue
            length = sum(math.hypot(path[k + 1][0] - path[k][0], path[k + 1][1] - path[k][1])
                         for k in range(len(path) - 1)) * 0.1
            width = rp.area * 0.01 / max(length, 0.1)
            if width < 0.08 or width > 0.6 or length < 1.0:
                continue
            pts = simplify([(x0 + c + 0.5, y0 + r + 0.5) for (r, c) in path], 1.0)
            marks.append({"points": [[b[0] + x * 0.1, b[3] - y * 0.1] for (x, y) in pts],
                          "width": round(float(width), 3), "paint": paint})
    log("markings", len(marks))

    json.dump({
        "source": "Federal Office of Topography swisstopo (swissALTI3D, SWISSIMAGE 10 cm, swissSURFACE3D, swissTLM3D)",
        "bbox": b, "spacing": SP, "lake": a.lake, "water_level": round(water_level, 3),
        "samples": [W + 1, H + 1], "texels": [W, H],
        "classes": {"water": CLASS_WATER, "grass": CLASS_GRASS, "asphalt": CLASS_ASPHALT, "paving": CLASS_PAVING,
                    "gravel": CLASS_GRAVEL,
                    "rock": CLASS_ROCK, "building": CLASS_BUILDING},
        "trees": trees, "breaklines": lines, "markings": marks, "hay_meadows": hay,
        "sward": "lawn" if a.species == "ouchy" else "meadow",
        "roads": [{"name": r["name"], "type": r["type"], "width": r.get("width"), "points": r["points"]}
                  for r in roads],
    }, open(os.path.join(a.out, "place.json"), "w"))
    log("done", a.out)


if __name__ == "__main__":
    main()
