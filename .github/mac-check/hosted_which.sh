#!/bin/bash
# hosted_which.sh NEW OLD OUT: GitHub's virtual Mac only, never a real one: which of the two settings, or which engine, hangs Mobile there.
set -u
DL=$(cd "$1" && pwd); OLD=$(cd "$2" && pwd); mkdir -p "$3"; OUT=$(cd "$3" && pwd)
system_profiler SPDisplaysDataType | grep -q Paravirtual || exit 1
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX"); S=$OUT/summary.txt; : > "$S"
say() { echo "$*" | tee -a "$S"; }
say "== $(sw_vers -productVersion) $(uname -m) $(system_profiler SPDisplaysDataType | grep -E 'Chipset Model|Metal' | tr -s ' ' | tr '\n' ';')"
ditto -x -k "$DL"/berlenga-macos-*.zip "$W/ed" || { say "FAIL  unpack the editor"; exit 1; }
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
	say "   $(grep -c "Caused GPU" "$OUT/$n.log") card errors; $(grep -ohE "Descriptor sets binding.*" "$OUT/$n.log" | head -1)"
}
all() { # NAME
	for r in 1 2; do
		try "$1_off_off$r" mobile '' MVK_CONFIG_USE_MTLHEAP=0 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
		try "$1_on_on$r" mobile '' MVK_CONFIG_USE_MTLHEAP=1 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=1
	done
	try "$1_heap_off" mobile '' MVK_CONFIG_USE_MTLHEAP=0 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=1
	try "$1_arguments_off" mobile '' MVK_CONFIG_USE_MTLHEAP=1 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
}
all new
ditto -x -k "$OLD"/berlenga-macos-*.zip "$W/old" || { say "FAIL  unpack the old editor"; end 1; }
touch "$W/old/_sc_"; APP=$W/old/Berlenga.app; G=$APP/Contents/MacOS/$(defaults read "$APP/Contents/Info" CFBundleExecutable)
all old
end 0
