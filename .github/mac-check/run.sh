#!/bin/bash
# Checks a finished macOS editor and export template on this Mac: every renderer, PhysX, the project manager, an
# export and the exported app. Nothing is compiled.
#   run.sh DOWNLOADS OUT     DOWNLOADS holds berlenga-macos-universal-*.zip and templates/macos.zip
# Results: OUT/summary.txt (a line a check), OUT/*.log and OUT/*.png.
# The editor keeps its data beside itself (self-contained mode), so nothing is left in the user's folders but the two
# test projects' own data, removed at the end.
set -u
DL=$(cd "$1" && pwd); mkdir -p "$2"; OUT=$(cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$(cd "$HERE/../.." && pwd)
W=$(mktemp -d "${TMPDIR:-/tmp}/berlenga-check.XXXXXX")
S=$OUT/summary.txt; : > "$S"
FAILED=0; VM=0; T0=$SECONDS
say() { echo "$*" | tee -a "$S"; }
result() { say "$1  $2"; [ "$1" = FAIL ] && FAILED=1; return 0; }
limit() { local t=$1; shift; perl -e 'alarm shift; exec @ARGV or die' "$t" "$@"; } # macOS has no timeout(1)
BAD='^(SCRIPT |USER )?ERROR|mvk-error|Program crashed|handle_crash'

# check NAME SECONDS PATTERN command...: exit code 0, PATTERN in the log (or - for none), no error line.
check() {
	local name=$1 t=$2 want=$3 rc errors; shift 3
	local t0=$SECONDS
	limit "$t" "$@" > "$OUT/$name.log" 2>&1; rc=$?
	local took=$((SECONDS - t0))
	errors=$(grep -cE "$BAD" "$OUT/$name.log")
	if [ $rc -eq 0 ] && [ "$errors" -eq 0 ] && { [ "$want" = - ] || grep -qE "$want" "$OUT/$name.log"; }; then
		result PASS "$name ($took s)"
	else
		result FAIL "$name (exit code $rc, $errors error lines, $took s)"
		grep -E "$BAD" "$OUT/$name.log" | cut -c1-200 | sort | uniq -c | sort -rn | head -5 | tee -a "$S"
	fi
	grep -hE "METAL_SMOKE|PHONE_SCENE" "$OUT/$name.log" | sed 's/^/      /' | tee -a "$S"
}

say "== $(sw_vers -productName) $(sw_vers -productVersion), $(uname -m), $(sysctl -n machdep.cpu.brand_string)"
say "== $(system_profiler SPDisplaysDataType | grep -E 'Chipset Model|Metal' | tr -s ' ' | tr '\n' ';')"

ditto -x -k "$DL"/berlenga-macos-universal-*.zip "$W/ed" || { result FAIL "unpack the editor"; exit 1; }
touch "$W/ed/_sc_"
APP=$W/ed/Berlenga.app; G=$APP/Contents/MacOS/Godot
# GitHub's Macs have a virtual graphics card on which MoltenVK's argument buffers abort; a real Mac runs as players do.
if system_profiler SPDisplaysDataType | grep -q Paravirtual; then
	VM=1; export MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0; say "== virtual graphics card: argument buffers off"
fi
say "== $("$G" --version), $(lipo -archs "$G")"
check editor_signature 60 - codesign --verify --deep --strict --verbose=2 "$APP"

cp -R "$HERE/smoke" "$W/smoke"; cp -R "$REPO/docs/bench/phone_physx" "$W/physx"
check import_smoke 300 - "$G" --headless --path "$W/smoke" --import
check import_physx 300 - "$G" --headless --path "$W/physx" --import
check project_manager 180 - "$G" --project-manager --quit-after 300
check editor_open 300 - "$G" --editor --path "$W/smoke" --quit-after 400
check editor_reopen 300 - "$G" --editor --path "$W/smoke" --quit-after 400

# The first start on a real card compiles every shader; OpenGL never gets there on the virtual one.
run() { local name=$1 t=600; shift; [ $VM = 1 ] && t=90; SMOKE_OUT=$OUT/$name.png check "$name" $t 'METAL_SMOKE' "$G" --path "$W/smoke" --verbose "$@"; }
run forward_plus_first --rendering-driver vulkan --rendering-method forward_plus
run forward_plus_again --rendering-driver vulkan --rendering-method forward_plus
run mobile --rendering-driver vulkan --rendering-method mobile
run compatibility --rendering-driver opengl3 --rendering-method gl_compatibility
# One sitting has to say why, too: if Forward+ fails, the same scene with one thing changed each time.
if [ $VM = 0 ] && ! [ -s "$OUT/forward_plus_again.png" ] || grep -qE "^FAIL  forward_plus" "$S"; then
	try() { local name=$1; shift; SMOKE_OUT=$OUT/$name.png limit 300 "$@" > "$OUT/$name.log" 2>&1
		say "INFO  $name: exit code $?, $(grep -cE "$BAD" "$OUT/$name.log") error lines, picture $([ -s "$OUT/$name.png" ] && echo yes || echo no)"; }
	FP=("$G" --path "$W/smoke" --verbose --rendering-driver vulkan --rendering-method forward_plus)
	try why_no_argument_buffers env MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0 "${FP[@]}"
	try why_metal_log env MVK_CONFIG_LOG_LEVEL=4 MVK_CONFIG_DEBUG=1 "${FP[@]}"
	try why_validation env "${FP[@]}" --gpu-validation
fi
if [ "$(uname -m)" = x86_64 ]; then
	# Control for issue 626: with the rewrite of the memory barriers off, the old compile errors should come back.
	BERLENGA_MVK_KEEP_MSL32_FENCES=1 SMOKE_OUT=$OUT/control_old_fences.png limit 300 "$G" --path "$W/smoke" --verbose \
		--rendering-driver vulkan --rendering-method forward_plus > "$OUT/control_old_fences.log" 2>&1
	say "INFO  control, barriers as before: $(grep -c 'AIR builtin' "$OUT/control_old_fences.log") compile errors"
fi
check physx_editor 300 'PHONE_SCENE physx.*PASS' "$G" --path "$W/physx" --rendering-driver vulkan --rendering-method mobile -- --out="$OUT/physx_editor.png"

# Export templates, where the template manager puts them.
V=$("$G" --version | sed -E 's/^([0-9.]+\.[a-z]+[0-9]*)\..*/\1/')
T=$W/ed/editor_data/export_templates/$V
mkdir -p "$T"; cp "$DL/templates/macos.zip" "$T/"; echo "$V" > "$T/version.txt"; say "== export templates for $V"
for p in smoke physx; do
	cat > "$W/$p/export_presets.cfg" <<P
[preset.0]
name="macOS"
platform="macOS"
runnable=true
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""

[preset.0.options]
export/distribution_type=1
binary_format/architecture="universal"
application/bundle_identifier="dev.berlenga.check.$p"
codesign/codesign=1
notarization/notarization=0
shader_baker/enabled=false
P
	check "export_$p" 600 - "$G" --headless --path "$W/$p" --export-release macOS "$W/$p.app"
	X=$(find "$W/$p.app/Contents/MacOS" -type f -perm +111 2>/dev/null | head -1)
	if [ -z "$X" ]; then result FAIL "exported $p has no program"; continue; fi
	check "signature_$p" 60 - codesign --verify --deep --strict --verbose=2 "$W/$p.app"
	if [ $p = smoke ]; then
		SMOKE_OUT=$OUT/exported_forward_plus.png check exported_forward_plus 300 METAL_SMOKE "$X" --verbose --rendering-driver vulkan --rendering-method forward_plus
		SMOKE_OUT=$OUT/exported_compatibility.png check exported_compatibility $([ $VM = 1 ] && echo 90 || echo 300) METAL_SMOKE "$X" --rendering-driver opengl3 --rendering-method gl_compatibility
	else
		check exported_physx 300 'PHONE_SCENE physx.*PASS' "$X" --rendering-driver vulkan --rendering-method mobile -- --out="$OUT/physx_exported.png"
	fi
done

# What a player sees after a download in the browser (the app is signed ad hoc, not notarised).
say "INFO  Gatekeeper: $(spctl --assess --type execute -v "$APP" 2>&1 | tr '\n' ' ')"
for n in "Berlenga Mac check" phone_physx; do
	for d in Berlenga berlenga Godot; do
		q="$HOME/Library/Application Support/$d/app_userdata/$n"
		if [ -d "$q" ]; then rm -r "$q"; fi
	done
done
rm -r "$W"
say "== $(grep -c '^PASS' "$S") passed, $(grep -c '^FAIL' "$S") failed, $(((SECONDS - T0) / 60)) minutes"
exit $FAILED
