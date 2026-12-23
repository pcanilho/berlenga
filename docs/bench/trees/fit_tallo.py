#!/usr/bin/env python3
"""Height and crown radius on stem diameter by quantile regression, for TreeGenerator::_crown_fit (docs/ideas/trees.md 8o).

Data: Tallo v1.0.0, doi 10.5281/zenodo.6637599 (Jucker et al. 2022, CC BY 4.0). Needs numpy and scipy.
    fit_tallo.py Tallo.csv "Quercus ilex" "Pinus pinea" ...
Prints ln y = a + b ln d (y in m, d in cm) for trees of 5 cm and more, the database's own outliers left out.
"""

import csv
import math
import sys

import numpy as np
from scipy.optimize import linprog


def quantile_fit(x, y, q):
    if len(x) > 4000:
        i = np.random.default_rng(1).choice(len(x), 4000, False)
        x, y = x[i], y[i]
    design = np.c_[np.ones(len(x)), x]
    dual = linprog(-y, A_eq=design.T, b_eq=(1 - q) * design.sum(0), bounds=[(0, 1)] * len(x), method="highs")
    return -dual.eqlin.marginals


def number(text):
    return float(text) if text not in ("", "NA") else math.nan


rows = {name: [] for name in sys.argv[2:]}
with open(sys.argv[1], encoding="latin-1") as f:
    for r in csv.DictReader(f):
        if r["species"] in rows:
            h = number(r["height_m"]) if r["height_outlier"] != "Y" else math.nan
            c = number(r["crown_radius_m"]) if r["crown_radius_outlier"] != "Y" else math.nan
            rows[r["species"]].append((number(r["stem_diameter_cm"]), h, c))

for name, trees in rows.items():
    t = np.array(trees).reshape(-1, 3)
    for col, label, quantiles in ((1, "height", (0.05, 0.5, 0.95)), (2, "crown radius", (0.5, 0.95))):
        ok = np.isfinite(t[:, col]) & (t[:, col] > 0) & (t[:, 0] >= 5)
        if ok.sum() < 25:
            print(f"{name} {label}: only {ok.sum()} trees")
            continue
        for q in quantiles:
            a, b = quantile_fit(np.log(t[ok, 0]), np.log(t[ok, col]), q)
            print(f"{name} {label} n {ok.sum()} q {q}: {a:.4f} {b:.4f}, at 40 cm {math.exp(a + b * math.log(40)):.1f} m")
