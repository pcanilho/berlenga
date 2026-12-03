#!/bin/bash
# The docs terrain hero (1920x1080 raster), as rendered in the cloud (software Vulkan, about 14.4 GB at peak).
# Usage: GODOT=/path/to/godot bash docs/bench/landscape/hero_terrain.sh [out.png] [extra flags...]
# Needs the art (fetch_art.sh). On a machine with a GPU, drop VK_ICD_FILENAMES and xvfb-run.
cd "$(dirname "$0")"
OUT=$(realpath -m "${1:-hero_terrain.png}"); shift
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES-/usr/share/vulkan/icd.d/lvp_icd.json}
exec xvfb-run -a "${GODOT:-godot}" --path . --resolution 1920x1080 -- \
	--taa --tiles=0 --layout=valley --weather=clear --snow=none \
	--trees=none --month=7 --cloud-cover=0.25 --weather-props=wave_clouds:false --fov=60 \
	--time=10.5 --cam=-110,-45,-900 --look=-300,160,-1900 \
	--stone-scans=0 --ground-scans=rock,soil,cured --rocks-area=150 \
	--heath-plants=0 --scrub-plants=0 --marsh-plants=0 --near-needle-range=0 \
	--forest-radius=300 --far-bake=0 --bark-scans=0 --pollen=0 --sky-params=cloud_contrail_traffic:0 \
	--raster --frames=48 "$@" --out="$OUT"
