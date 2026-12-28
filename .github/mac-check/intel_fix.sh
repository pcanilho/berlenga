#!/bin/bash
# intel_fix.sh DOWNLOADS OUT: the finished v0.1.1 editor on an Intel Mac: Forward+ as it ships, then all of it with MoltenVK's heaps
# and argument buffers off. About four minutes. Mobile never runs with the settings that hang it, and the first graphics card
# timeout ends the run.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX"); S=$OUT/summary.txt; : > "$S"
say() { echo "$*" | tee -a "$S"; }
say "== $(sw_vers -productVersion) $(uname -m) $(system_profiler SPDisplaysDataType | grep -E 'Chipset Model|Metal' | tr -s ' ' | tr '\n' ';')"
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || { say "FAIL  unpack the editor"; exit 1; }
touch "$W/ed/_sc_"; APP=$W/ed/Berlenga.app; G=$APP/Contents/MacOS/$(defaults read "$APP/Contents/Info" CFBundleExecutable)
end() {
	for d in Berlenga berlenga Godot; do
		for n in "Berlenga Mac check" phone_physx; do
			q="$HOME/Library/Application Support/$d/app_userdata/$n"; if [ -d "$q" ]; then rm -r "$q"; fi
		done
	done
	rm -r "$W"; say "== done"; exit "$1"; }
cp -R "$HERE/smoke" "$W/smoke"; cp -R "$HERE/../../docs/bench/phone_physx" "$W/physx"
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
FIX=(MVK_CONFIG_USE_MTLHEAP=0 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0)
try forward_plus_shipped1 forward_plus ''
try forward_plus_shipped2 forward_plus ''
try mobile_fixed1 mobile '' "${FIX[@]}"
try mobile_fixed2 mobile '' "${FIX[@]}"
try forward_plus_fixed1 forward_plus '' "${FIX[@]}"
try forward_plus_fixed2 forward_plus '' "${FIX[@]}"
perl -e 'alarm shift; exec @ARGV or die' 100 "$G" --headless --path "$W/physx" --import > "$OUT/import_physx.log" 2>&1
env "${FIX[@]}" perl -e 'alarm shift; exec @ARGV or die' 150 "$G" --path "$W/physx" --verbose --rendering-driver vulkan \
	--rendering-method mobile -- --out="$OUT/physx_fixed.png" > "$OUT/physx_fixed.log" 2>&1
say "physx_fixed (exit code $?) $(grep -ohE 'PHONE_SCENE.*' "$OUT/physx_fixed.log")"
end 0
