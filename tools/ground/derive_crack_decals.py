#!/usr/bin/env python3
# Crack decals cut from a scanned asphalt (docs/ideas/ground-decals.md): CC0 crack decals are scarce, but scanned
# asphalt with real cracks is not (Poly Haven Asphalt 02, CC0). A crack is where the surface is both lower than its
# surroundings (displacement under its 10 px blur) and darker (colour under its blur); long connected runs of that are
# cracks, the aggregate's speckle is not. Each long crack is cut out as its own decal: the scan's colour with the
# crack mask as alpha, its normal map and roughness (ORM), cropped to the crack with a margin.
#
#   python3 tools/ground/derive_crack_decals.py --diff asphalt_02_diff_2k.png --disp asphalt_02_disp_2k.png \
#       --normal asphalt_02_nor_gl_2k.png --rough asphalt_02_rough_2k.png --out DIR [--metres 3.0]
#
# Writes DIR/crack_NN_albedo.png, _normal.png, _orm.png and DIR/cracks.csv (name, length and width in metres, the
# scan's metres per side from --metres). Needs numpy, scipy, Pillow.
import argparse
import os

import numpy as np
from PIL import Image
from scipy import ndimage


def load(path, mode):
    return np.asarray(Image.open(path).convert(mode), dtype=np.float32) / 255.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--diff", required=True)
    ap.add_argument("--disp", required=True)
    ap.add_argument("--normal", required=True)
    ap.add_argument("--rough", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--metres", type=float, default=3.0, help="the scan's side in metres (Asphalt 02: 3 m)")
    ap.add_argument("--min-length", type=float, default=0.09, help="shortest crack kept, share of the side")
    ap.add_argument("--margin", type=int, default=24, help="pixels around each crack")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)

    colour = load(a.diff, "RGB")
    lum = colour.mean(axis=2)
    disp = load(a.disp, "L")
    normal = load(a.normal, "RGB")
    rough = load(a.rough, "L")
    n = disp.shape[0]

    low = np.clip((ndimage.gaussian_filter(disp, 10) - disp - 0.03) / 0.08, 0, 1)
    dark = np.clip((ndimage.gaussian_filter(lum, 10) - lum - 0.04) / 0.10, 0, 1)
    crack = ndimage.grey_closing(low * dark, size=(7, 7))
    labels, count = ndimage.label(crack > 0.15)
    rows = []
    for i, box in enumerate(ndimage.find_objects(labels)):
        h = box[0].stop - box[0].start
        w = box[1].stop - box[1].start
        if max(h, w) < a.min_length * n:
            continue
        mask = (labels == i + 1).astype(np.float32) * crack
        mask = ndimage.gaussian_filter(np.clip(mask * 2.0, 0, 1), 1.2)
        y0 = max(box[0].start - a.margin, 0)
        y1 = min(box[0].stop + a.margin, n)
        x0 = max(box[1].start - a.margin, 0)
        x1 = min(box[1].stop + a.margin, n)
        # Cracks run along the decal's X (the road's length) whatever their heading in the scan.
        tall = (y1 - y0) > (x1 - x0)
        def cut(img):
            c = img[y0:y1, x0:x1]
            return np.rot90(c, 1) if tall else c
        rgba = np.dstack([cut(colour), cut(mask)])
        nor = cut(normal)
        if tall:
            # Rotating the image a quarter turn rotates the tangent frame: (x, y) -> (-y, x) in the map's [-1, 1].
            v = nor * 2.0 - 1.0
            nor = np.dstack([-v[..., 1], v[..., 0], v[..., 2]]) * 0.5 + 0.5
        orm = np.dstack([np.ones_like(cut(rough)), cut(rough), np.zeros_like(cut(rough))])
        name = "crack_%02d" % len(rows)
        Image.fromarray((np.clip(rgba, 0, 1) * 255).astype(np.uint8), "RGBA").save(os.path.join(a.out, name + "_albedo.png"))
        Image.fromarray((np.clip(nor, 0, 1) * 255).astype(np.uint8), "RGB").save(os.path.join(a.out, name + "_normal.png"))
        Image.fromarray((np.clip(orm, 0, 1) * 255).astype(np.uint8), "RGB").save(os.path.join(a.out, name + "_orm.png"))
        hh, ww = rgba.shape[:2]
        rows.append((name, ww / n * a.metres, hh / n * a.metres))
    with open(os.path.join(a.out, "cracks.csv"), "w") as f:
        f.write("name,length_m,width_m\n")
        for r in rows:
            f.write("%s,%.3f,%.3f\n" % r)
    print("%d cracks" % len(rows))


if __name__ == "__main__":
    main()
