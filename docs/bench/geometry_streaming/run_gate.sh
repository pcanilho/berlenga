#!/bin/bash
# Geometry streaming gate (docs/ideas/geometry-streaming-pool.md "Streaming gate"): runs main.gd six times: with a
# pool big enough for both fields ("big"), with a quarter of what one field needs ("quarter"), and with the big pool at
# the pixel error the quarter run scaled to ("scaled"). Measures the frames to settle after the 1.5 km teleport,
# compares the stills and prints
#   RESULT page_overflows=.. scaled_differing_px=.. ids_differing_px=.. hidden_differing_px=.. hidden_clusters=.. settle_frames=.. quarter_settle_frames=.. min_crop_db=..
#          quarter_scale=.. pool_mb=.. quarter_pool_mb=.. need_pages=..
# Pass: page_overflows=0 (every group fits its page), ids_differing_px=0 (the big run with a prepass that writes
# triangle IDs: the same stills) hidden_differing_px=0 with hidden_clusters above 0 (the depth pyramid hides
# only what does not show) and scaled_differing_px=0 (a short pool costs exactly its quality scaling, nothing else). min_crop_db (worst 256 px crop, quarter vs big) is that scaling's visual cost, reported.
# Usage: run_gate.sh GODOT_BINARY [OUT_DIR] [extra bench args]. Needs a display (Xvfb); on lavapipe the mesh stage
# runs through rendering/mesh_shading/cpu_devices (set below). About 15 minutes on lavapipe.
set -u
B=$1; OUT=${2:-/tmp/gs_gate}; shift; shift || true
SRC=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$OUT"
P="$OUT/project"; rm -rf "$P"; mkdir -p "$P"; cp "$SRC/project.godot" "$SRC/main.gd" "$SRC/main.tscn" "$P/"
timeout 900 "$B" --path "$P" --import > "$OUT/import.log" 2>&1
run() { # name pool_mb pixel_error [bench args]
	local name=$1 pool=$2 error=$3; shift 3
	cat > "$P/override.cfg" <<CFG
[rendering]
streaming/geometry_streaming=true
streaming/raster_pages=true
streaming/raster_pixel_error=$error
streaming/geometry_pool_mb=$pool
streaming/geometry_page_cache=""
mesh_shading/meshlets=true
mesh_shading/cpu_devices=true
mesh_shading/occlusion_culling=${OCCLUSION:-true}
CFG
	BERLENGA_GEOMETRY_STREAMING_STATS=1 timeout 2400 "$B" --path "$P" --resolution 1280x720 -- --out="$OUT/$name" "$@" > "$OUT/$name.log" 2>&1
	echo "$name exit=$?"
}
run big 256 1.0 "$@"
# One field's need: the most pages resident before the teleport with the big pool.
need=$(awk '/GS_TELEPORT/{exit} /^GEOMETRY_STREAMING/{for(i=1;i<=NF;i++) if($i ~ /^resident=/){split($i,a,"="); if(a[2]>m)m=a[2]}} END{print m+0}' "$OUT/big.log")
quarter=$(( (need * 128 / 1024 + 3) / 4 )); [ "$quarter" -lt 1 ] && quarter=1
run quarter "$quarter" 1.0 "$@"
# The quarter pool scales the pixel error until the view fits (85/70% water marks); with a pool that holds everything
# and that same error the stills must be byte-identical: the pool may only cost what its quality scaling says. The stats
# line prints the scale with 8 decimals, enough for the float to read back exactly (3.333 instead of the 1/0.3 cap cut
# finer on the 4090: 1959 differing pixels on build A10).
qscale=$(grep "^GEOMETRY_STREAMING" "$OUT/quarter.log" | tail -1 | sed -n 's/.*scale=\([0-9.]*\).*/\1/p')
run scaled 256 "${qscale:-1.0}" "$@"
# The prepass writing triangle IDs draws the same pages (else the colour pass's depth test EQUAL leaves holes).
BERLENGA_VIS_STATS=1 run ids 256 1.0 "$@"
# Rocks behind a wall, streamed and other copies, a camera that jumps aside every frame: what the depth pyramid hides may
# not show (hidden_differing_px=0, hidden_clusters above 0).
run hidden 256 1.0 --wall=1 --copies=1 --step=0.6 "$@"
OCCLUSION=false run shown 256 1.0 --wall=1 --copies=1 --step=0.6 "$@"
python3 - "$OUT" "$need" "$quarter" <<'PY'
import sys, re, numpy as np
from PIL import Image
out, need, quarter = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
def settle(log):
    after, lines = False, []
    for l in open(log, errors='replace'):
        if l.startswith('GS_TELEPORT'): after = True; continue
        if after and l.startswith('GEOMETRY_STREAMING'):
            d = dict(kv.split('=') for kv in l.split()[1:])
            lines.append((int(d['loads']), int(d['waiting']), int(d['reads']), float(d['scale'])))
    # Frames until loads stop for good with nothing waiting or reading.
    for i in range(len(lines)):
        if all(x[0] == lines[i][0] and x[1] == 0 and x[2] == 0 for x in lines[i:]):
            return i, (lines[-1][3] if lines else 1.0)
    return -1, (lines[-1][3] if lines else 1.0)
s_big, _ = settle(f'{out}/big.log')
s_q, scale_q = settle(f'{out}/quarter.log')
worst = 99.0
for still in ('a', 'b'):
    a = np.asarray(Image.open(f'{out}/big_{still}.png').convert('RGB')).astype(np.float64)
    b = np.asarray(Image.open(f'{out}/quarter_{still}.png').convert('RGB')).astype(np.float64)
    for y in range(0, a.shape[0], 256):
        for x in range(0, a.shape[1], 256):
            mse = ((a[y:y+256, x:x+256] - b[y:y+256, x:x+256]) ** 2).mean()
            worst = min(worst, 99.0 if mse == 0 else 10 * np.log10(255.0 ** 2 / mse))
# Pages the hierarchy build could not lay out (a group over 128 KB loses its surface's pages).
overflows = sum(len(re.findall(r'more than a \d+-byte page', open(f'{out}/{n}.log', errors='replace').read())) for n in ('big', 'quarter', 'scaled'))
scaled_px = 0
ids_px = 0
for still in ('a', 'b'):
    ids = np.asarray(Image.open(f'{out}/ids_{still}.png').convert('RGB')).astype(np.int32)
    big = np.asarray(Image.open(f'{out}/big_{still}.png').convert('RGB')).astype(np.int32)
    ids_px += int((np.abs(ids - big).sum(axis=2) > 0).sum())
    q = np.asarray(Image.open(f'{out}/quarter_{still}.png').convert('RGB')).astype(np.int32)
    c = np.asarray(Image.open(f'{out}/scaled_{still}.png').convert('RGB')).astype(np.int32)
    scaled_px += int((np.abs(q - c).sum(axis=2) > 0).sum())
hidden_px = 0
for still in ('a', 'b'):
    h = np.asarray(Image.open(f'{out}/hidden_{still}.png').convert('RGB')).astype(np.int32)
    s = np.asarray(Image.open(f'{out}/shown_{still}.png').convert('RGB')).astype(np.int32)
    hidden_px += int((np.abs(h - s).sum(axis=2) > 0).sum())
hidden = [int(n) for n in re.findall(r'^GS_FEATURES .* hidden=(\d+)', open(f'{out}/hidden.log', errors='replace').read(), re.M)]
print(f'RESULT page_overflows={overflows} scaled_differing_px={scaled_px} ids_differing_px={ids_px} hidden_differing_px={hidden_px} hidden_clusters={min(hidden, default=0)} settle_frames={s_big} quarter_settle_frames={s_q} min_crop_db={worst:.1f} quarter_scale={scale_q:.3f} pool_mb=256 quarter_pool_mb={quarter} need_pages={need}')
PY
grep -hE "^ERROR|SCRIPT ERROR" "$OUT/big.log" "$OUT/quarter.log" "$OUT/scaled.log" "$OUT/ids.log" "$OUT/hidden.log" "$OUT/shown.log" | grep -v "status < 0" | sort | uniq -c | head -5
