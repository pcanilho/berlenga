#!/bin/bash
# calls.sh DOWNLOADS OUT ORDER: small scenes, a process a case. calls_*: each kind of indirect call (indirect/), one_*: cluster culling with few
# parts (one-sphere/). *_b: from the last to the first, *_stats: what the culling drew is read back.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || exit 1
touch "$W/ed/_sc_"; G=$W/ed/Berlenga.app/Contents/MacOS/Godot
codesign --force --deep -s - "$W/ed/Berlenga.app"
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
case $3 in one_*) SCENE=one-sphere;; *) SCENE=indirect;; esac
cp -R "$HERE/$SCENE" "$W/p"
perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/p" --import > "$OUT/import.log" 2>&1
cases="direct_cpu indirect_cpu indirect_gpu indirect_cpu_zero indirect_cpu_two indirect_cpu_gathered indirect_gpu_gathered_two cpu_dispatch gpu_dispatch gpu_dispatch0 direct_cpu_depth indirect_cpu_depth indirect_cpu_zero_depth indirect_gpu_gathered_dispatch_two_depth"
[ $SCENE = one-sphere ] && cases="light light_shadow light_n8_shadow_box_sky sphere sphere_sun sphere_offscreen sphere_shadow sphere_shadow_small sphere_box sphere_n8 sphere_n8_shadow_box_sky"
first=${cases%% *}
case $3 in *_stats) export BERLENGA_MM_CULL_STATS=1;; esac
[ "${3%_b}" != "$3" ] && cases=$(echo $cases | tr ' ' '\n' | tail -r)
echo "$3" > "$OUT/summary.txt"
for r in warm1 warm2 1 2; do
	for c in $([ "${r#warm}" = "$r" ] && echo $cases || echo $first); do
		BERLENGA_GPU_WAIT_REPORT_S=60 perl -e 'alarm shift; exec @ARGV or die' 90 "$G" --path "$W/p" --verbose --accurate-breadcrumbs --rendering-driver vulkan --rendering-method mobile -- case=$c > "$OUT/$c-$r.log" 2>&1; rc=$?
		echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $r $c (exit code $rc) $(grep -ho "Caused GPU [A-Za-z]* Error" "$OUT/$c-$r.log" | sort | uniq -c | tr "\n" " ") $(grep -h "^CASE" "$OUT/$c-$r.log") $(grep -h "^CLUSTERS mobile" "$OUT/$c-$r.log" | tail -1)" | tee -a "$OUT/summary.txt"
	done
done
exit 0
