#!/bin/bash
# heaps.sh DOWNLOADS OUT: the finished v0.1.1 editor on this Mac, Mobile without Metal's heaps. About three minutes.
# It never runs what is known to hang (heaps on). At the first failure it tries once more without cluster culling, then stops:
# two graphics card timeouts at the very most.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../.." && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX"); S=$OUT/summary.txt; : > "$S"
say() { echo "$*" | tee -a "$S"; }
say "== $(sw_vers -productVersion) $(uname -m) $(system_profiler SPDisplaysDataType | grep -E 'Chipset Model|Metal' | tr -s ' ' | tr '\n' ';')"
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || { say "FAIL  unpack the editor"; exit 1; }
touch "$W/ed/_sc_"; APP=$W/ed/Berlenga.app; G=$APP/Contents/MacOS/$(defaults read "$APP/Contents/Info" CFBundleExecutable)
say "== $("$G" --version) $(defaults read "$APP/Contents/Info" CFBundleIdentifier)"
system_profiler SPDisplaysDataType | grep -q Paravirtual && export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
export MVK_CONFIG_USE_MTLHEAP=0
# one NAME SECONDS PATTERN command...
one() {
	local n=$1 t=$2 want=$3 rc; shift 3
	perl -e 'alarm shift; exec @ARGV or die' "$t" "$@" > "$OUT/$n.log" 2>&1; rc=$?
	if [ $rc = 0 ] && grep -qE "$want" "$OUT/$n.log" && ! grep -qE "mvk-error|GPU wait|handle_crash" "$OUT/$n.log"; then say "PASS  $n"; return 0; fi
	say "FAIL  $n (exit code $rc) $(grep -oE 'Caused GPU [A-Za-z]* Error|GPU wait' "$OUT/$n.log" | sort | uniq -c | tr '\n' ' ')"; return 1
}
end() {
	# The two test projects' own data is all that a self-contained editor leaves in the user's folders.
	for n in "Berlenga Mac check" phone_physx; do for d in Berlenga berlenga Godot; do
		q="$HOME/Library/Application Support/$d/app_userdata/$n"; if [ -d "$q" ]; then rm -r "$q"; fi
	done; done
	rm -r "$W"; say "== done"; exit "$1"; }
cp -R "$HERE/smoke" "$W/smoke"; cp -R "$REPO/docs/bench/phone_physx" "$W/physx"
for p in smoke physx; do one "import_$p" 200 . "$G" --headless --path "$W/$p" --import; done
M=(--rendering-driver vulkan --rendering-method mobile)
clusters_off() {
	printf '\n[rendering]\ngpu_driven/cluster_culling_mobile=false\n' >> "$W/$1/project.godot"
	SMOKE_OUT=$OUT/no_clusters.png one "no_clusters_$1" 150 'METAL_SMOKE|PHONE_SCENE physx.*PASS' "$G" --path "$W/$1" --verbose "${M[@]}" -- --out="$OUT/no_clusters_physx.png"
	end 1
}
for r in 1 2 3; do SMOKE_OUT=$OUT/mobile$r.png one "mobile$r" 150 METAL_SMOKE "$G" --path "$W/smoke" --verbose "${M[@]}" || clusters_off smoke; done
grep -h METAL_SMOKE "$OUT"/mobile*.log | tee -a "$S"
one physx 200 'PHONE_SCENE physx.*PASS' "$G" --path "$W/physx" --verbose "${M[@]}" -- --out="$OUT/physx.png" || clusters_off physx
one project_manager 120 . "$G" --project-manager --quit-after 200
end 0
