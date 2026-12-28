#!/bin/bash
# hosted_cold.sh NEW OUT [ENV...]: GitHub's virtual Mac only, never a real one: Mobile's first launch on a Mac that never ran it.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd); shift 2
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
try cold mobile '' "$@"
try warm mobile '' "$@"
# What a Mobile editor hands to the project it starts: only our own values may be taken back.
cp -R "$HERE/env" "$W/env"
for v in "" "BERLENGA_MVK_MOBILE=1"; do
	for m in forward_plus mobile; do
		say "$m, both 0 inherited, ${v:-set by the user}: $(env $v MVK_CONFIG_USE_MTLHEAP=0 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0 "$G" --headless \
			--path "$W/env" --rendering-method $m 2>&1 | grep -oE 'MVK_ENV.*')"
	done
done
say "forward_plus, nothing set: $("$G" --headless --path "$W/env" --rendering-method forward_plus 2>&1 | grep -oE 'MVK_ENV.*')"
end 0
