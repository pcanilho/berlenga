#!/bin/bash
# versions.sh EDITOR OUT: the scenes of one-sphere/ on Mobile with each MoltenVK version, a process a case.
set -u
mkdir -p "$2"; OUT=$(cd "$2" && pwd); HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
cp "$1" "$W/Godot"; G=$W/Godot; chmod +x "$G"; touch "$W/_sc_"; codesign --force -s - "$G"
export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0
cp -R "$HERE/one-sphere" "$W/p"
for v in 1.2.9 1.3.0 1.4.0 1.4.1 1.4.2; do
	mkdir "$W/$v"; curl -sSL "https://github.com/KhronosGroup/MoltenVK/releases/download/v$v/MoltenVK-macos.tar" | tar -x -C "$W/$v"
	mkdir "$W/lib$v"; cp "$(find "$W/$v" -name libMoltenVK.dylib | grep -i macos | head -1)" "$W/lib$v/libMoltenVK.dylib"
done
run() { # run LOG VERSION CASE [ENV]
	env DYLD_LIBRARY_PATH="$W/lib$2" DYLD_FALLBACK_LIBRARY_PATH="$W/lib$2" ${4:-A=1} perl -e 'alarm shift; exec @ARGV or die' 45 "$G" --path "$W/p" --verbose --accurate-breadcrumbs --rendering-driver vulkan --rendering-method mobile -- case=$3 > "$OUT/$1.log" 2>&1; rc=$?
	grep -q "MoltenVK version" "$OUT/$1.log" || rc=99 # not on Vulkan at all
	echo "$([ $rc = 0 ] && echo PASS || echo FAIL) $1 (exit code $rc) $(grep -ho "Caused GPU [A-Za-z]* Error" "$OUT/$1.log" | sort | uniq -c | tr "\n" " ") $(grep -h "^CASE" "$OUT/$1.log") $(grep -ho "MoltenVK version [0-9.]*" "$OUT/$1.log" | head -1)" | tee -a "$OUT/summary.txt"
}
perl -e 'alarm shift; exec @ARGV or die' 200 "$G" --headless --path "$W/p" --import > "$OUT/import.log" 2>&1
run warm1 1.2.9 light; run warm2 1.4.2 light
for r in 1 2; do for c in light_sky sphere light; do
	for v in 1.2.9 1.3.0 1.4.0 1.4.1 1.4.2; do run $c-$v-$r $v $c; done
	run $c-1.4.2-lower-$r 1.4.2 $c TEST_MVK_LOWER=1; run $c-1.4.2-noheap-$r 1.4.2 $c MVK_CONFIG_USE_MTLHEAP=0
done; done
exit 0
