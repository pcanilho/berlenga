#!/bin/bash
# ssao.sh NEW OLD OUT: does ambient occlusion show with MSAA in the Mobile renderer on Metal (Apple silicon)? The editor with the
# depth resolve, the one before it, and a control without any occlusion.
set -u
NEW=$(cd "$1" && pwd); OLD=$(cd "$2" && pwd); mkdir -p "$3"; OUT=$(cd "$3" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd); W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX"); S=$OUT/summary.txt; : > "$S"
say() { echo "$*" | tee -a "$S"; }
say "== $(sw_vers -productVersion) $(uname -m) $(system_profiler SPDisplaysDataType | grep -E 'Chipset Model|Metal' | tr -s ' ' | tr '\n' ';')"
P=ssao
run() { # NAME EDITOR METHOD [ENV...]: the project $P
	local n=$1 app=$W/$2/Berlenga.app method=$3 rc; shift 3
	[ -d "$app" ] || app=$(dirname "$app")/$(ls "$(dirname "$app")" | grep '\.app$' | head -1)
	local g=$app/Contents/MacOS/$(defaults read "$app/Contents/Info" CFBundleExecutable)
	mkdir -p "$OUT/$n"
	[ -d "$W/$P/.godot" ] || perl -e 'alarm shift; exec @ARGV or die' 150 "$g" --headless --path "$W/$P" --import > "$OUT/import.log" 2>&1
	env SSAO_OUT="$OUT/$n" "$@" perl -e 'alarm shift; exec @ARGV or die' 150 "$g" --path "$W/$P" --verbose --resolution 640x360 \
		--rendering-driver metal --rendering-method "$method" > "$OUT/$n.log" 2>&1; rc=$?
	say "-- $n (exit code $rc)"; grep -E "^GRAPHICS|^UPSCALE|MetalFX|^SSAO_RESULT|^Ambient|crease|MSAA  |ERROR|WARNING.*(SSAO|MSAA|occlusion)" "$OUT/$n.log" | head -20 | tee -a "$S"
}
for e in new old; do
	d=$NEW; [ $e = old ] && d=$OLD
	ditto -x -k "$d"/berlenga-macos-universal-*.zip "$W/$e" || say "FAIL  unpack $e"
	touch "$W/$e/_sc_"
done
cp -R "$HERE/ssao" "$HERE/upscale" "$W/"
run new_mobile new mobile
run old_mobile old mobile
run new_control new mobile SSAO_CONTROL=1
run new_forward_plus new forward_plus
P=upscale
run upscale new forward_plus
rm -r "$W"; say "== done"
