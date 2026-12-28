#!/bin/bash
# cold.sh EDITOR OUT NAME: one scene on Mobile, every launch without any shader or pipeline cache (the engine's and Metal's), one switch at
# a time. Every log line starts with its second. GitHub's Macs only: it empties the user's Metal cache.
set -u
[ "${GITHUB_ACTIONS:-}" = true ] && [ "${RUNNER_ENVIRONMENT:-}" = github-hosted ] || exit 1
mkdir -p "$2"; OUT=$(cd "$2" && pwd); HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
cp "$1" "$W/Godot"; G=$W/Godot; chmod +x "$G"; touch "$W/_sc_"; codesign --force -s - "$G"
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
mkdir "$W/mvk" "$W/lib"; curl -sSL "https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-macos.tar" | tar -x -C "$W/mvk"
cp "$(find "$W/mvk" -name libMoltenVK.dylib | grep -i macos | head -1)" "$W/lib/"
cp -R "$HERE/one-sphere" "$W/base"
perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/base" --import > "$OUT/import.log" 2>&1
C=$(getconf DARWIN_USER_CACHE_DIR); ls "$C" > "$OUT/caches.txt"
run() { # run ROUND SWITCH
	local n=$1-${2%%=*} rc
	rm -rf "$W/p" "$W/editor_data"; cp -R "$W/base" "$W/p"; rm -rf "$W/p/.godot/shader_cache"
	if [ "$2" != KEEP_METAL=1 ]; then find "$C" -maxdepth 2 \( -name "com.apple.metal*" -o -name "Godot*" \) -exec rm -rf {} + ; fi
	env DYLD_LIBRARY_PATH="$W/lib" DYLD_FALLBACK_LIBRARY_PATH="$W/lib" "$2" perl -e 'alarm shift; exec @ARGV or die' 150 "$G" --path "$W/p" --verbose --accurate-breadcrumbs \
		--rendering-driver vulkan --rendering-method mobile -- case=light_n8_shadow_box_sky 2>&1 | perl -ne 'BEGIN { $t = time; $| = 1 } printf "%3d %s", time - $t, $_' > "$OUT/$n.log"; rc=${PIPESTATUS[0]}
	grep -q "MoltenVK version" "$OUT/$n.log" || rc=99
	echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $n (exit code $rc) $(grep -o "Caused GPU [A-Za-z]* Error" "$OUT/$n.log" | sort | uniq -c | tr "\n" " ") $(grep -o "CASE .*" "$OUT/$n.log") last second $(tail -1 "$OUT/$n.log" | cut -c1-3)" | tee -a "$OUT/summary.txt"
}
case $3 in
	a) sets="NOTHING=1 MVK_CONFIG_VK_SEMAPHORE_SUPPORT_STYLE=0 MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=1";;
	b) sets="NOTHING=1 KEEP_METAL=1 MVK_CONFIG_VK_SEMAPHORE_SUPPORT_STYLE=3";;
esac
for r in 1 2 3; do for e in $sets; do run $r $e; done; done
exit 0
