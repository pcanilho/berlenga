#!/bin/bash
# pairs.sh DOWNLOADS OUT VARIANT: the PhysX scene without cluster culling (warms the virtual card up), then with it and VARIANT, three times.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd); v=$3
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../.." && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || exit 1
touch "$W/ed/_sc_"; G=$W/ed/Berlenga.app/Contents/MacOS/Godot
python3 "$HERE/patch.py" "$G" "$v" | tee "$OUT/summary.txt" && codesign --force --deep -s - "$W/ed/Berlenga.app" || exit 1
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
cp -R "$REPO/docs/bench/phone_physx" "$W/physx"
perl -e 'alarm shift; exec @ARGV or die' 300 "$G" --headless --path "$W/physx" --import > "$OUT/import.log" 2>&1
case $v in
api_checks) export MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=nslog MTL_DEBUG_LAYER_WARNING_MODE=nslog;;
shader_checks) export MTL_SHADER_VALIDATION=1 MTL_SHADER_VALIDATION_REPORT_TO_STDERR=1;;
esac
[ "$v" = no_heaps ] && export MVK_CONFIG_USE_MTLHEAP=0
for i in off1 off2 on1 on2 on3 on4; do
	case $i-$v in
	off*) printf '[rendering]\ngpu_driven/cluster_culling_mobile=false\n' > "$W/physx/override.cfg";;
	*-no_jobs) printf '[rendering]\ngpu_driven/cluster_culling_min_triangles=1000000\n' > "$W/physx/override.cfg";;
	*) rm -f "$W/physx/override.cfg";;
	esac
	BERLENGA_GPU_WAIT_REPORT_S=60 perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --path "$W/physx" --verbose --accurate-breadcrumbs \
		--rendering-driver vulkan --rendering-method mobile > "$OUT/$i.log" 2>&1; rc=$?
	echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $v $i (exit code $rc) $(grep -ho "Caused GPU [A-Za-z]* Error" "$OUT/$i.log" | sort | uniq -c | tr "\n" " ") $(grep -h "PHONE_PHYSX" "$OUT/$i.log" | tail -1 | cut -c1-90) $(grep -c "layer\|GPU Hang\|GPU Timeout" "$OUT/$i.log")" | tee -a "$OUT/summary.txt"
done
exit 0
