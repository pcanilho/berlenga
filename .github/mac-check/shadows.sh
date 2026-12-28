#!/bin/bash
# shadows.sh DOWNLOADS OUT: which part of the Mobile renderer draws broken shadows on an Intel Mac. The finished v0.1.1 editor, the
# same scene with one thing changed each time, about four minutes. Metal's heaps stay off in every launch (with them on it hangs),
# and the first graphics card timeout ends the run.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX"); S=$OUT/summary.txt; : > "$S"
say() { echo "$*" | tee -a "$S"; }
say "== $(sw_vers -productVersion) $(uname -m) $(system_profiler SPDisplaysDataType | grep -E 'Chipset Model|Metal' | tr -s ' ' | tr '\n' ';')"
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || { say "FAIL  unpack the editor"; exit 1; }
touch "$W/ed/_sc_"; APP=$W/ed/Berlenga.app; G=$APP/Contents/MacOS/$(defaults read "$APP/Contents/Info" CFBundleExecutable)
export MVK_CONFIG_USE_MTLHEAP=0
end() {
	for d in Berlenga berlenga Godot; do
		q="$HOME/Library/Application Support/$d/app_userdata/Berlenga Mac check"; if [ -d "$q" ]; then rm -r "$q"; fi
	done
	rm -r "$W"; say "== done"; exit "$1"; }
cp -R "$HERE/smoke" "$W/smoke"
perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/smoke" --import > "$OUT/import.log" 2>&1
# try NAME METHOD SETTINGS [ENV...]: SETTINGS are lines of override.cfg, separated by ;
try() {
	local n=$1 method=$2 settings=$3 rc t0=$SECONDS; shift 3
	echo "$settings" | tr ';' '\n' > "$W/smoke/override.cfg"
	env SMOKE_OUT="$OUT/$n.png" "$@" perl -e 'alarm shift; exec @ARGV or die' 150 "$G" --path "$W/smoke" --verbose \
		--rendering-driver vulkan --rendering-method "$method" > "$OUT/$n.log" 2>&1; rc=$?
	say "$([ $rc = 0 ] && echo DONE || echo FAIL)  $n (exit code $rc, $((SECONDS - t0)) s) $(grep -ohE 'fps=.*' "$OUT/$n.log")"
	# 142: our own time limit, which a hung card can reach without a word in the log.
	if [ $rc = 142 ] || grep -qE "GPU wait|Caused GPU|mvk-error" "$OUT/$n.log"; then say "== graphics card timeout, stopping"; end 1; fi
}
R='[rendering]'
try as_it_is mobile ''
try no_argument_buffers mobile '' MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
try no_screen_space_shadows mobile '' BERLENGA_SCREEN_SPACE_SHADOWS=0
try no_cached_shadows mobile "$R;lights_and_shadows/mobile/cached_shadows=false"
try no_cached_no_screen_space mobile "$R;lights_and_shadows/mobile/cached_shadows=false" BERLENGA_SCREEN_SPACE_SHADOWS=0
try cached_copied mobile "$R;lights_and_shadows/mobile/cached_shadow_restore=1" BERLENGA_SCREEN_SPACE_SHADOWS=0
try no_cluster_culling mobile "$R;gpu_driven/cluster_culling_mobile=false"
try no_gpu_culling mobile "$R;gpu_driven/cluster_culling_mobile=false;gpu_driven/multimesh_culling_mobile=false;gpu_driven/occlusion_culling_mobile=false"
try no_pass_overlap mobile '' RD_PASS_OVERLAP=0
try full_barriers mobile '' RD_FULL_BARRIERS=1
try forward_plus forward_plus ''
end 0
