#!/bin/bash
# one.sh DOWNLOADS OUT NAME PROJECT SETTINGS CHANGES: the Mobile renderer once, on a graphics card nothing has hung yet.
# SETTINGS: lines of override.cfg separated by ; CHANGES: perl expressions for main.tscn separated by |
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd); name=$3; p=$4
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../.." && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || exit 1
touch "$W/ed/_sc_"; G=$W/ed/Berlenga.app/Contents/MacOS/Godot
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
if [ "$name" = upstream ]; then # the engine this fork is based on, for comparison
	curl -sSL -o "$W/up.zip" "https://downloads.godotengine.org/?version=4.6&flavor=stable&slug=macos.universal.zip&platform=macos.universal" && mkdir "$W/up" && ditto -x -k "$W/up.zip" "$W/up"
	touch "$W/up/_sc_"; G=$W/up/Godot.app/Contents/MacOS/Godot; "$G" --version
fi
cp -R "$HERE/smoke" "$W/smoke"; cp -R "$REPO/docs/bench/phone_physx" "$W/physx"
echo "$5" | tr ';' '\n' > "$W/$p/override.cfg"
IFS='|' read -ra C <<< "$6"
for c in ${C[@]+"${C[@]}"}; do perl -pi -e "${c//@/|}" "$W/$p/main.tscn"; done
perl -e 'alarm shift; exec @ARGV or die' 300 "$G" --headless --path "$W/$p" --import > "$OUT/import.log" 2>&1
SMOKE_OUT="$OUT/$name.png" perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --path "$W/$p" --verbose --accurate-breadcrumbs \
	--rendering-driver vulkan --rendering-method mobile > "$OUT/$name.log" 2>&1; rc=$?
echo "$([ $rc = 0 ] && echo PASS || echo HANG) $name (exit code $rc)" | tee "$OUT/summary.txt"
grep -hE "METAL_SMOKE|PHONE_SCENE|CLUSTERS mobile|Last known breadcrumb|mvk-error" "$OUT/$name.log" | head -12 | cut -c1-260 | tee -a "$OUT/summary.txt"
exit 0
