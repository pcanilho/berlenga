#!/bin/bash
# calls.sh DOWNLOADS OUT ORDER: small scenes, a process a case. calls_*: each kind of indirect call (indirect/), one_*: cluster culling with few
# parts (one-sphere/), env_N: its scenes that hang, one switch at a time, up_VERSION: the same with the upstream engine. *_b: from the last to the first, *_stats: what the culling drew is read back.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || exit 1
touch "$W/ed/_sc_"; G=$W/ed/Berlenga.app/Contents/MacOS/Godot
codesign --force --deep -s - "$W/ed/Berlenga.app"
case $3 in up_*) # the engine this fork is based on, for comparison: up_VERSION
	V=${3#up_} # 4.6-stable
	curl -sSL -o "$W/up.zip" "https://github.com/godotengine/godot-builds/releases/download/$V/Godot_v${V}_macos.universal.zip"
	mkdir "$W/up" && ditto -x -k "$W/up.zip" "$W/up" || exit 1
	touch "$W/up/_sc_"; G=$W/up/Godot.app/Contents/MacOS/Godot; "$G" --version;;
esac
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
case $3 in one_*|env_*|up_*) SCENE=one-sphere;; *) SCENE=indirect;; esac
cp -R "$HERE/$SCENE" "$W/p"
perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/p" --import > "$OUT/import.log" 2>&1
cases="direct_cpu_all indirect_cpu indirect_cpu_vert indirect_cpu_inst indirect_cpu_ssbo indirect_cpu_push indirect_cpu_all indirect_gpu_gathered_two_all indirect_cpu_zero_all"
[ $SCENE = one-sphere ] && cases="light mm mmi light_n8 light_box light_sky light_shadow_box light_n8_box sphere"
first=${cases%% *}
case $3 in *_stats) export BERLENGA_MM_CULL_STATS=1;; esac
[ "${3%_b}" != "$3" ] && cases=$(echo $cases | tr ' ' '\n' | tail -r)
echo "$3" > "$OUT/summary.txt"
sets="-"
case $3 in
	env_1) sets="RD_PASS_OVERLAP=0 RD_FULL_BARRIERS=1 -";;
	env_2) sets="RD_ENGINE_ORDER=0 RD_PARALLEL_RECORDING=0 -";;
	env_3) sets="MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=1 MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=1 -";;
	env_4) sets="BERLENGA_MVK_KEEP_MSL32_FENCES=1 NO_CRUMBS=1 -";;
esac
case $3 in up_*) cases="light_sky sphere light light_shadow_box"; first=light;; env_*) cases="light_sky sphere light"; first=light;; esac
for r in warm1 warm2 1 2; do
	for c in $([ "${r#warm}" = "$r" ] && echo $cases || echo $first); do for e in $([ "${r#warm}" = "$r" ] && echo $sets || echo -); do
		L="$OUT/$c-$r$([ "$e" = - ] || echo "-${e%%=*}").log"; crumbs=--accurate-breadcrumbs; [ "$e" = NO_CRUMBS=1 ] && crumbs=
		env $([ "$e" = - ] || echo "$e") BERLENGA_GPU_WAIT_REPORT_S=60 perl -e 'alarm shift; exec @ARGV or die' 45 "$G" --path "$W/p" --verbose $crumbs --rendering-driver vulkan --rendering-method mobile -- case=$c > "$L" 2>&1; rc=$?
		echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $r $c $e (exit code $rc) $(grep -ho "Caused GPU [A-Za-z]* Error" "$L" | sort | uniq -c | tr "\n" " ") $(grep -h "^CASE" "$L") $(grep -h "^CLUSTERS mobile" "$L" | tail -1)" | tee -a "$OUT/summary.txt"
	done; done
done
exit 0
