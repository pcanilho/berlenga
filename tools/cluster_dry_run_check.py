#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Judges the logs of the cluster dry run smoke (tools/precheck.sh, BERLENGA_CLUSTER_DRY_RUN=1).

Usage: cluster_dry_run_check.py STILL_LOG SWAY_LOG

STILL_LOG: docs/bench/cluster_lod with --still --meshes=24 --fly, a 1 MB level pool, quantized positions, released mesh buffers and
BERLENGA_PAGE_CLAS_RECORDS_VERIFY=1. SWAY_LOG: the same bench without --still, on a 16 MB page pool. Prints one line of figures, then one
line per failed rule; exits 1 when any rule fails.
"""

import re
import sys


def rows(path, tag):
    with open(path, encoding="utf-8", errors="replace") as f:
        lines = [line for line in f if line.startswith(tag + " ")]
    return [{k: float(v) for k, v in re.findall(r"(\w+)=(-?[\d.]+)", line)} for line in lines]


def main():
    still, sway = sys.argv[1], sys.argv[2]
    levels = rows(still, "RT_STATIC_PAGES")
    pages = rows(still, "GEOMETRY_STREAMING")
    verify = rows(still, "PAGE_CLAS_RECORDS_VERIFY")
    buffers = rows(still, "MESH_BUFFER_STATS")
    hits = rows(sway, "GEOMETRY_HIT_STATS")
    sway_pages = rows(sway, "GEOMETRY_STREAMING")
    failed = []

    def rule(ok, text):
        if not ok:
            failed.append(text)

    last = levels[-1] if levels else {}
    rule(last.get("streamed", 0) == 24, "every rock mesh has levels built from pages (streamed=24)")
    rule(last.get("built_levels", 0) >= 16, "the levels are built after the flight (built_levels >= 16)")
    rule(last.get("held_levels", 0) >= 12, "persistent slots trace built levels, not full detail (held_levels >= 12)")
    rule(last.get("level_pool_evictions", 0) > 0, "the 1 MB level pool evicts")
    rule(pages and pages[-1].get("resident", 0) > 0, "pages are resident")
    rule(sway_pages and sway_pages[-1].get("evictions", 0) > 0, "the 16 MB page pool evicts")
    rule(buffers and buffers[-1].get("released", 0) > 0, "mesh buffers that only pages stand for are released")
    records = sum(v.get("records", 0) for v in verify)
    positions = sum(v.get("positions", 0) for v in verify)
    wrong = sum(v.get("record_mismatches", 0) + v.get("position_mismatches", 0) for v in verify)
    rule(records > 0 and positions > 0, "GPU-written CLAS records and positions were checked")
    rule(wrong == 0, "they match the host's (%d mismatches)" % wrong)
    rule(hits and hits[-1].get("registered", 0) > 0, "swaying copies register for hit streaming")
    print(
        "CLUSTER_DRY_RUN built_levels=%d held_levels=%d level_pool_evictions=%d page_evictions=%d records=%d positions=%d mismatches=%d registered=%d"
        % (
            last.get("built_levels", 0),
            last.get("held_levels", 0),
            last.get("level_pool_evictions", 0),
            sway_pages[-1].get("evictions", 0) if sway_pages else 0,
            records,
            positions,
            wrong,
            hits[-1].get("registered", 0) if hits else 0,
        )
    )
    for text in failed:
        print("CLUSTER_DRY_RUN FAIL: not true: " + text)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
