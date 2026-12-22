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
import argparse, json, math, os, re, sys, urllib.request, zipfile
import numpy as np
import tifffile, laspy
from PIL import Image
from scipy import ndimage as ndi
from skimage.morphology import skeletonize
from skimage.measure import label, regionprops

STAC = "https://data.geo.admin.ch/api/stac/v0.9/collections/"
API = "https://api3.geo.admin.ch/rest/services/api/MapServer/"
SP = 0.5  # metres per sample

# Class codes in classes.png (the bench maps them to TerrainMaterial3D targets).
CLASS_WATER = 1
CLASS_GRASS = 30  # left to the material's rules (soil + grass fields)
CLASS_ASPHALT = 50
CLASS_PAVING = 51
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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bbox", required=True)
    ap.add_argument("--raw", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--lake", type=float, default=372.0, help="height of the engine's 0 (lake level, m)")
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
    for t in tiles:
        z = stac_asset("ch.swisstopo.swisssurface3d", t, ".las|.laz", a.raw)
        las_path = z
        if z.endswith(".zip"):
            las_path = os.path.join(a.raw, "%d_%d.las" % t)
        if z.endswith(".zip") and not os.path.exists(las_path):
            with zipfile.ZipFile(z) as zf:
                zf.extract(zf.namelist()[0], a.raw)
                os.replace(os.path.join(a.raw, zf.namelist()[0]), las_path)
        l = laspy.read(las_path)
        x, y, zz, c = np.asarray(l.x), np.asarray(l.y), np.asarray(l.z), np.asarray(l.classification)
        m = (x >= b[0]) & (x < b[2]) & (y >= b[1]) & (y < b[3])
        x, y, zz, c = x[m], y[m], zz[m], c[m]
        ix = np.clip(((x - b[0]) / SP).astype(int), 0, W - 1)
        iy = np.clip(((b[3] - y) / SP).astype(int), 0, H - 1)
        log("lidar", os.path.basename(las_path), "classes", dict(zip(*[v.tolist() for v in np.unique(c, return_counts=True)])))
        v = c == 3
        np.maximum.at(veg, (iy[v], ix[v]), zz[v].astype(np.float32))
        k = c == 6
        bld[iy[k], ix[k]] = True
    # The lake's surface: swissALTI3D holds lakes as one flat level (the lidar's own water returns scatter below it, as
    # the laser enters the water), so take the commonest height of the low ground.
    low = dtm[dtm < a.lake + 1.0]
    if low.size > 100:
        v, n = np.unique(np.round(low, 2), return_counts=True)
        water_level = float(v[np.argmax(n)]) - a.lake
    else:
        water_level = 0.0
    log("water level", round(water_level, 3), "m above --lake")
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
    gray = photo.astype(np.int16)
    sat = gray.max(axis=2) - gray.min(axis=2)
    lum = gray.mean(axis=2)
    asph = (sat < 28) & (lum < 150)
    white = (gray.min(axis=2) > 175) & (sat < 40)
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
                        if not (asph[py, px] or white[py, px]):
                            break
                        run = o
                    hw.append(run)
                if min(hw) > 0.5:
                    widths.append(sum(hw))
        rd["width"] = float(np.median(widths)) if len(widths) >= 5 else None
        if rd["width"] is None:
            continue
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
    cls = np.full((H, W), CLASS_PAVING, np.uint8)
    cls[green & ~canopy] = CLASS_GRASS
    cls[road_mask] = CLASS_ASPHALT
    # Under the canopy the photo shows leaves: take the nearest class seen from above.
    hidden = canopy & ~road_mask
    if hidden.any():
        idx = ndi.distance_transform_edt(hidden, return_distances=False, return_indices=True)
        cls[hidden] = cls[idx[0][hidden], idx[1][hidden]]
    shore = ndi.binary_dilation(water, iterations=8) & ~water & (slope > 0.45) & ~road_mask
    cls[shore] = CLASS_ROCK
    cls[bld] = CLASS_BUILDING
    cls[water] = CLASS_WATER
    Image.fromarray(cls).save(os.path.join(a.out, "classes.png"))

    # Plant survey: tree tops as local maxima of the canopy height model in a window that grows with height (lidR's
    # lmf with a variable window), sized by Popescu and Wynne's (2004) crown width for deciduous trees,
    # cw = 3.09632 + 0.00895 h^2 m; 2 m minimum height (lidR's default hmin).
    sm = ndi.gaussian_filter(chm, 1.0)
    trees = []
    cand = np.argwhere((sm > 2.0) & (sm == ndi.maximum_filter(sm, size=5)))
    for (iy, ix) in cand:
        h = float(chm[iy, ix])
        r = max(1, int((3.09632 + 0.00895 * h * h) * 0.5 / SP))
        y0, y1, x0, x1 = max(0, iy - r), min(H, iy + r + 1), max(0, ix - r), min(W, ix + r + 1)
        yy_, xx_ = np.ogrid[y0 - iy:y1 - iy, x0 - ix:x1 - ix]
        if sm[iy, ix] < sm[y0:y1, x0:x1][yy_ * yy_ + xx_ * xx_ <= r * r].max():
            continue
        # Crown radius: mean distance, over 8 directions, to where the canopy falls below half the top.
        rads = []
        for ang in range(8):
            dx, dy = math.cos(ang * math.pi / 4), math.sin(ang * math.pi / 4)
            d = 0.0
            while d < 15.0:
                px, py = int(ix + dx * d / SP), int(iy + dy * d / SP)
                if not (0 <= px < W and 0 <= py < H) or chm[py, px] < 0.5 * h:
                    break
                d += SP
            rads.append(d)
        trees.append({"x": float(b[0] + (ix + 0.5) * SP), "y": float(b[3] - (iy + 0.5) * SP), "height": round(h, 2),
                      "crown": round(float(np.mean(rads)), 2)})
    log("trees", len(trees))

    # Breaklines: where the ground steps by more than 0.8 m within one sample (walls, quay edges), traced as chains
    # of step pixels; top and foot heights read a metre either side.
    gy, gx = np.gradient(dtm, SP)
    step = (np.hypot(gx, gy) * SP > 0.8 * 0.5) & ~bld
    step = ndi.binary_opening(step, iterations=1) | step
    sk = skeletonize(step)
    lab = label(sk, connectivity=2)
    lines = []
    for rp in regionprops(lab):
        if rp.area * SP < 10.0:
            continue
        pts = rp.coords  # (row, col)
        # Order along the principal axis, then thin to about one point per 2 m.
        c = pts - pts.mean(axis=0)
        u = np.linalg.svd(c, full_matrices=False)[2][0]
        order = np.argsort(c @ u)
        pts = pts[order][:: max(1, int(2.0 / SP))]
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
        lines.append(out)
    log("breaklines", len(lines))

    # Road paint: white and yellow components on and beside the carriageway in the 10 cm photo. Each component is
    # thinned to its centre line (the longest path of its skeleton, so zigzags and bends keep their shape) and its
    # width is its area over that length.
    marks = []
    rm10 = np.repeat(np.repeat(road_mask, 5, axis=0), 5, axis=1)
    # Paint lies on the carriageway: its edge lines at most half a metre past the measured edge. Wider than 0.6 m is
    # not a line (Swiss lines are 0.10-0.30 m, zebra bars 0.5 m: VSS SN 640 850), and a mark shorter than a metre is
    # a pale stone or a pedestrian, not paint.
    near = ndi.binary_dilation(rm10, iterations=5)
    # Yellow paint reads pale in the photo (about 190, 189, 141): red and green alike, blue well below.
    yellow = ((gray[..., 0] > 150) & (gray[..., 1] > 150) & (np.abs(gray[..., 0] - gray[..., 1]) < 30)
              & (gray[..., 1] - gray[..., 2] > 35))
    for paint, mask in ((0, white & near), (1, yellow & near)):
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
        "bbox": b, "spacing": SP, "lake": a.lake, "water_level": round(water_level, 3), "samples": [W + 1, H + 1], "texels": [W, H],
        "classes": {"water": CLASS_WATER, "grass": CLASS_GRASS, "asphalt": CLASS_ASPHALT, "paving": CLASS_PAVING,
                    "rock": CLASS_ROCK, "building": CLASS_BUILDING},
        "trees": trees, "breaklines": lines, "markings": marks,
        "roads": [{"name": r["name"], "type": r["type"], "width": r.get("width"), "points": r["points"]} for r in roads],
    }, open(os.path.join(a.out, "place.json"), "w"))
    log("done", a.out)


if __name__ == "__main__":
    main()
