#!/bin/bash
# intel_1197.sh DOWNLOADS OUT: the editor with PR 1197 on an Intel Mac, with no variables set: Mobile, Forward+ and the PhysX scene.
# About four minutes. The first graphics card timeout ends the run.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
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
	# 142: our own time limit, which a hung card can reach without a word in the log.
	if [ $rc = 142 ] || grep -qE "GPU wait|Caused GPU|mvk-error" "$OUT/$n.log"; then say "== graphics card timeout, stopping"; end 1; fi
}
# What a Mobile editor hands to the project it starts, which may use Forward+ (PR 1197's marker).
INHERITED=(BERLENGA_MVK_MOBILE=1 MVK_CONFIG_USE_MTLHEAP=0 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0)
# Nothing is drawn in Mobile before this shows that the engine turned both off by itself.
cp -R "$HERE/env" "$W/env"
values() { # NAME METHOD WANTED [ENV...]
	local n=$1 method=$2 wanted=$3 got; shift 3
	got=$(env "$@" perl -e 'alarm shift; exec @ARGV or die' 100 "$G" --path "$W/env" --rendering-driver vulkan --rendering-method "$method" 2>&1 \
		| tee "$OUT/env_$n.log" | grep -oE 'MVK_ENV.*')
	say "$n: $got"
	case "$got" in "$wanted"*) ;; *) say "FAIL  $n: wanted $wanted"; [ "$method" = mobile ] && end 1;; esac
}
values env_mobile mobile 'MVK_ENV method=mobile heap=[0] argument_buffers=[0]'
try mobile1 mobile ''
try mobile2 mobile ''
try forward_plus1 forward_plus ''
values env_forward forward_plus 'MVK_ENV method=forward_plus heap=[] argument_buffers=[]' "${INHERITED[@]}"
try forward_plus_from_mobile_editor forward_plus '' "${INHERITED[@]}"
perl -e 'alarm shift; exec @ARGV or die' 100 "$G" --headless --path "$W/physx" --import > "$OUT/import_physx.log" 2>&1
perl -e 'alarm shift; exec @ARGV or die' 150 "$G" --path "$W/physx" --verbose --rendering-driver vulkan \
	--rendering-method mobile -- --out="$OUT/physx.png" > "$OUT/physx.log" 2>&1
say "physx (exit code $?) $(grep -ohE 'PHONE_SCENE.*' "$OUT/physx.log")"
end 0
