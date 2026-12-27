#!/bin/bash
# The Mobile renderer hangs the graphics card on an Intel Mac: the same two scenes with one thing changed each time.
#   why_mobile.sh DOWNLOADS OUT
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../.." && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
S=$OUT/summary.txt; : > "$S"
say() { echo "$*" | tee -a "$S"; }
limit() { local t=$1; shift; perl -e 'alarm shift; exec @ARGV or die' "$t" "$@"; }
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || exit 1
touch "$W/ed/_sc_"; G=$W/ed/Berlenga.app/Contents/MacOS/Godot
if system_profiler SPDisplaysDataType | grep -q Paravirtual; then
	export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0; say "== virtual graphics card: argument buffers off"
fi
cp -R "$HERE/smoke" "$W/smoke"; cp -R "$REPO/docs/bench/phone_physx" "$W/physx"
for p in smoke physx; do limit 300 "$G" --headless --path "$W/$p" --import > "$OUT/import_$p.log" 2>&1; done

# try NAME PROJECT SETTINGS [ENV...]: SETTINGS are lines of override.cfg, separated by ;
try() {
	local name=$1 p=$2 settings=$3 t0=$SECONDS rc; shift 3
	echo "$settings" | tr ';' '\n' > "$W/$p/override.cfg"
	env SMOKE_OUT="$OUT/$name.png" "$@" perl -e 'alarm shift; exec @ARGV or die' 150 "$G" --path "$W/$p" --verbose --accurate-breadcrumbs \
		--rendering-driver vulkan --rendering-method mobile $([ "$p" = physx ] && echo "-- --out=$OUT/$name.png") > "$OUT/$name.log" 2>&1; rc=$?
	say "$([ $rc = 0 ] && echo PASS || echo HANG)  $name (exit code $rc, $((SECONDS - t0)) s)"
	grep -hE "METAL_SMOKE|PHONE_SCENE|PHONE_PHYSX|CLUSTERS mobile" "$OUT/$name.log" | tail -4 | cut -c1-260 | sed 's/^/      /' | tee -a "$S"
	grep -m1 -h "Last known breadcrumb" "$OUT/$name.log" | sed 's/^/      /' | tee -a "$S"
	rm "$W/$p/override.cfg"
}
GD='[rendering];gpu_driven/cluster_culling_mobile=false'
ALL="$GD;gpu_driven/multimesh_culling_mobile=false;gpu_driven/occlusion_culling_mobile=false"
try as_it_is smoke ''
try no_cluster_culling smoke "$GD"
try no_gpu_culling smoke "$ALL"
try cluster_counts smoke '' BERLENGA_MM_CULL_STATS=1
try full_barriers smoke '' RD_FULL_BARRIERS=1
try no_argument_buffers smoke '' MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
try no_cached_shadows smoke '[rendering];lights_and_shadows/mobile/cached_shadows=false'
try one_recording_thread smoke '' RD_PARALLEL_RECORDING=0
sed -i '' 's/ssao_enabled = true/ssao_enabled = false/' "$W/smoke/main.tscn"
try no_ssao smoke ''
sed -i '' 's/shadow_enabled = true/shadow_enabled = false/' "$W/smoke/main.tscn"
try no_ssao_no_shadow smoke ''
try no_ssao_no_shadow_no_culling smoke "$ALL"
try physx_no_cluster_culling physx "$GD"
try physx_no_gpu_culling physx "$ALL"
rm -r "$W"
exit 0
