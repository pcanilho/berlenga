#!/bin/bash
# versions.sh EDITOR OUT: the scenes of one-sphere/ on Mobile with each MoltenVK version, a process a case.
set -u
mkdir -p "$2"; OUT=$(cd "$2" && pwd); HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
cp "$1" "$W/Godot"; G=$W/Godot; chmod +x "$G"; touch "$W/_sc_"; codesign --force -s - "$G"
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
cp -R "$HERE/one-sphere" "$W/p"; cp -R "$HERE/smoke" "$W/smoke"; cp -R "$HERE/smoke" "$W/smoke_noclusters"
printf "[rendering]\n
gpu_driven/cluster_culling_mobile=false" > "$W/smoke_noclusters/override.cfg"
for v in 1.4.2; do
	mkdir "$W/$v"; curl -sSL "https://github.com/KhronosGroup/MoltenVK/releases/download/v$v/MoltenVK-macos.tar" | tar -x -C "$W/$v"
	mkdir "$W/lib$v"; cp "$(find "$W/$v" -name libMoltenVK.dylib | grep -i macos | head -1)" "$W/lib$v/libMoltenVK.dylib"
done
run() { # run LOG VERSION CASE [ENV]
	env DYLD_LIBRARY_PATH="$W/lib$2" DYLD_FALLBACK_LIBRARY_PATH="$W/lib$2" ${4:-A=1} perl -e 'alarm shift; exec @ARGV or die' ${LIMIT:-45} "$G" --path "$W/${P:-p}" --verbose --accurate-breadcrumbs --rendering-driver vulkan --rendering-method mobile -- case=$3 > "$OUT/$1.log" 2>&1; rc=$?
	grep -q "MoltenVK version" "$OUT/$1.log" || rc=99 # not on Vulkan at all
	echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $1 (exit code $rc) $(grep -ho "Caused GPU [A-Za-z]* Error" "$OUT/$1.log" | sort | uniq -c | tr "\n" " ") $(grep -hE "^CASE|^METAL_SMOKE" "$OUT/$1.log") $(grep -ho "MoltenVK version [0-9.]*" "$OUT/$1.log" | head -1)" | tee -a "$OUT/summary.txt"
}
for p in p smoke smoke_noclusters; do perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/$p" --import > "$OUT/import_$p.log" 2>&1; done
export SMOKE_OUT
LIMIT=150; run warm 1.4.2 light_n8_shadow_box_sky
for r in 1 2 3; do
	for c in light_sky sphere light_n8_shadow_box_sky sphere_n8_shadow_box_sky mmi_shadow_sky; do SMOKE_OUT= ; LIMIT=60; run $c-$r 1.4.2 $c; done
	for p in smoke smoke_noclusters; do P=$p; LIMIT=120; SMOKE_OUT=$OUT/$p-$r.png; run $p-$r 1.4.2 none; done; P=p
done
LIMIT=60; run sphere-kept 1.4.2 sphere BERLENGA_MVK_KEEP_MSL32_FENCES=1
exit 0
