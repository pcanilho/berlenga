#!/bin/bash
# validate.sh EDITOR OUT: scenes with clusters on Mobile under Metal's own API and shader checks, with argument buffers and without.
# GitHub's Macs only.
set -u
[ "${GITHUB_ACTIONS:-}" = true ] && [ "${RUNNER_ENVIRONMENT:-}" = github-hosted ] || exit 1
mkdir -p "$2"; OUT=$(cd "$2" && pwd); HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
cp "$1" "$W/Godot"; G=$W/Godot; chmod +x "$G"; touch "$W/_sc_"
# Metal's checks are switched on by the environment, which a hardened or restricted program ignores: a plain ad hoc signature.
codesign --force -s - "$G"
mkdir "$W/mvk" "$W/lib"; curl -sSL "https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-macos.tar" | tar -x -C "$W/mvk"
cp "$(find "$W/mvk" -name libMoltenVK.dylib | grep -i macos | head -1)" "$W/lib/"
cp -R "$HERE/one-sphere" "$W/p"
{ sw_vers; uname -m; system_profiler SPDisplaysDataType; } > "$OUT/machine.txt" 2>&1
perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/p" --import > "$OUT/import.log" 2>&1
run() { # run NAME CASE ENV...
	local n=$1 c=$2 rc; shift 2
	env DYLD_LIBRARY_PATH="$W/lib" DYLD_FALLBACK_LIBRARY_PATH="$W/lib" "$@" perl -e 'alarm shift; exec @ARGV or die' 170 "$G" --path "$W/p" --verbose --accurate-breadcrumbs \
		--rendering-driver vulkan --rendering-method mobile -- case="$c" 2>&1 | head -c 20000000 > "$OUT/$n.log"; rc=${PIPESTATUS[0]}
	grep -q "MoltenVK version" "$OUT/$n.log" || rc=99
	echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $n (exit code $rc) $(grep -o "Descriptor sets binding resources using.*" "$OUT/$n.log" | head -1) $(grep -ciE "validation enabled" "$OUT/$n.log") checks on, $(grep -ciE "invalid device|failed assertion|out of bounds|not resident|nil buffer" "$OUT/$n.log") complaints $(grep -o "CASE .*" "$OUT/$n.log")" | tee -a "$OUT/summary.txt"
}
A=MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS
API="METAL_DEVICE_WRAPPER_TYPE=1 MTL_DEBUG_LAYER=1 MTL_DEBUG_LAYER_ERROR_MODE=nslog MTL_DEBUG_LAYER_WARNING_MODE=nslog"
GPU="$API MTL_SHADER_VALIDATION=1 MTL_SHADER_VALIDATION_REPORT_TO_STDERR=1"
S=sphere_n8_shadow_box_sky
mkdir "$OUT/msl"
for a in 1 0; do
	run plain-arg$a $S $A=$a MVK_CONFIG_SHADER_DUMP_DIR="$W/dump$a"
	mkdir -p "$OUT/msl/$a"; for f in $(grep -rlE "cluster_vertices|visible_clusters|Gathered" "$W/dump$a" 2>/dev/null | head -20); do cp "$f" "$OUT/msl/$a/"; done
	run api-arg$a $S $A=$a $API
	run shader-arg$a $S $A=$a $GPU
	run shader-box-arg$a shadow_box $A=$a $GPU # no clusters: what the checks say without them
done
exit 0
