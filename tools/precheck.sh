#!/usr/bin/env bash
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
# One gate for the compile failures that otherwise first show up on the PC (docs/ideas/precheck.md).
# Run it on every tree before it is frozen for a GPU batch, and before pushing engine C++ or shaders.
#
#   tools/precheck.sh [--quick] [--base REV] [--godot BIN] [--projects "DIR ..."] [--out DIR]
#
#   static   (seconds)  shader #if/#endif pairing per stage section, RT_FLAG bits and rt_params slots taken twice
#                       or different in C++ and GLSL, hit group offsets built without RT_SBT_RAY_TYPES, C++ structs
#                       whose asserted size differs from the GLSL struct's std430 size, hit-only built-ins reachable
#                       from callables and the raygen inline shadows, GCC/Clang-only __builtin_ calls MSVC would compile,
#                       random draws whose order C++ leaves to the compiler (another plant on another compiler),
#                       speed-ups that are on by default and name no counter that would show them working
#   clang    (minutes)  clang -fsyntax-only on the C++ files changed since --base (default: merge base with
#                       origin/main), once in single and once with -DREAL_T_IS_DOUBLE (double-precision builds)
#   shaders  (minutes)  needs a built editor (--godot, default bin/godot.linuxbsd.editor.x86_64): for each project,
#                       draws a few frames on lavapipe, then compiles EVERY variant of every live shader version,
#                       including the groups this device never enables (mesh shading) and the ray tracing stages
#                       (raygen, hit groups, miss, callables), through glslang and SPIR-V reflection
#                       (BERLENGA_SHADER_CHECK), then runs spirv-val --target-env vulkan1.1spv1.4 on all of it
#   smoke    (minutes)  one lavapipe launch of docs/bench/rt_gi: the RT GI tier and a path traced shot with ReSTIR
#                       light and indirect reuse on (the reuse passes' own variant), failing on a crash, a script error,
#                       a failed pipeline or a shader/uniform set error in the log (--no-smoke skips it); then one
#                       launch of docs/bench/geometry_streaming with the streaming self-tests (residency, CLAS pool,
#                       GPU page CLAS records), failing on any error they report; then two of docs/bench/cluster_lod
#                       with BERLENGA_CLUSTER_DRY_RUN=1 (path traced pages, hit streaming, quantized positions and
#                       both pools, without the cluster extension; tools/cluster_dry_run_check.py) and one of docs/bench/cages
#                       with released mesh buffers; then one launch of docs/bench/xr_smoke: a stereo multiview frame (Native mobile XR interface), failing
#                       on any uniform set or texture type error; then docs/bench/mobile_smoke with the Mobile renderer,
#                       Forward+ and Compatibility (sky, sun/omni/spot shadows, decal, MultiMesh ranges, a PREV_TIME
#                       shader, far cascades, fog, a fog volume, MSAA, SSAO, SSAO behind glass, SDFGI), failing on any shader, uniform or render graph error, and on a
#                       Mobile still that is mostly black or far from the Forward+ one (tools/mobile_smoke_compare.py);
#                       then docs/bench/mobile_parity (hair, strands, impostors, see-through cards before
#                       the sky, and that weather haze keeps its thickness without volumetric fog), Mobile against Forward+;
#                       then docs/bench/material_parity: every material feature and light option, Mobile against Forward+;
#                       then docs/bench/crowds (states.tscn): animated MultiMeshes changed while on screen, on the three
#                       renderers; then docs/bench/raster_switches: twelve scenes drawn with each raster speed-up they could upset off
#                       and on must match (tools/raster_switches.py);
#                       then docs/bench/displaced_lod: surfaces a material raises keep every triangle under the cluster
#                       LOD and the raster pages; then docs/bench/dice: a displaced MultiMesh diced from coarse copies
#                       matches dense ones, and far relief is neither drawn nor diced (tools/dice_fade_gate.py); then
#                       docs/bench/leaf_cover: the depth prepass and the colour passes cover the same leaves; then
#                       docs/bench/material_switches on the three renderers: every StandardMaterial3D switch flipped,
#                       failing on any shader error; then docs/bench/copy_levels: small copies of a big mesh draw the
#                       levels their size calls for (tools/copy_levels.py); then docs/bench/pairing: moving objects are paired with the lights, probes
#                       and decals brute force finds; then docs/bench/pending_hit_groups: a hand-written shader's surface
#                       keeps its look while its path tracing hit group compiles; then docs/bench/pipeline_precompile: a
#                       first launch builds the project's pipeline list at start-up; then docs/bench/grass headless with
#                       --render-thread separate: tools/server_sync_check.py fails when a settled frame waits for the
#                       rendering server; then docs/bench/color_split: two materials sharing an instance's pixels and
#                       region gates each draw the pixels they should
#   memory   (~12 min)  one lavapipe launch of docs/bench/grass path traced (wind, 160x90, 120 frames) with
#                       RD_MEMORY_REPORT; tools/vram_gate.py fails when any memory category grows in 3 samples in a row
#                       (a cache with no bound) and warns on the per-category meadow budget (docs/ideas/vram-budget.md).
#                       Scene-scale totals are judged on the PC's memory smoke launch (pc-jobs/BATCH-RULES.md).
#                       The same launch prints BERLENGA_TLAS_CPU_STATS: tools/tlas_cpu_gate.py fails when the settled
#                       scene's rows rebuilt, instances written or MultiMeshes not kept per frame pass
#                       tools/tlas_cpu_budget.json (per-frame CPU rebuilds, docs/ideas/persistent-instances.md stage C).
#                       --no-memory skips it
#   tests    (~10 min)  the bench test suites that guard engine modules: docs/bench/vegetation --test on lavapipe (its
#                       queries, streaming, LOD and draw blocks need a renderer), docs/bench/grass --test headless,
#                       docs/bench/plant_jump --test headless (plants after a camera jump, the same as placed in one go, 20 s),
#                       docs/bench/mist --test headless (when the ground mist forms and clears),
#                       docs/bench/links --test and docs/bench/snow --test headless (the world's systems through
#                       their contracts; snow), docs/bench/ground's puddles, buried stones and trails on lavapipe,
#                       docs/bench/landscape_edits/edits_test.gd headless (run-time ground edits, ~1 min) and
#                       docs/bench/landscape_edits/follow_test.gd headless (snow, weather, ground, rivers follow an edit),
#                       docs/bench/landscape_edits/patch_tiles_test.gd (the ground patch's fine tiles, no cracks),
#                       docs/bench/landscape_edits/relief_walk_test.gd headless (the relief maps round a walking camera),
#                       docs/bench/landscape_edits/kept_meshes_test.gd headless (kept ground meshes are not built twice),
#                       docs/bench/landscape_edits/plain_source_test.gd headless (the landscape builds from a script's heights),
#                       docs/bench/landscape_edits/quality_test.gd headless (the ground's triangles per quality level, 3 s),
#                       docs/bench/ground/walk_cells_test.gd headless (the ground patch under a walking player),
#                       docs/bench/snow/recess_test.gd headless (snow keeps up with the cliff kit),
#                       docs/bench/weather/storm_base.gd headless (clouds round a new storm do not jump to its base, 20 s),
#                       docs/bench/weather/held_textures.gd (the sky's cloud textures live as long as it reads them, 1 min),
#                       docs/bench/displaced_varyings/copies_test.gd (what a MultiMesh's copies hand to fragment(), path
#                       traced against raster, 3 min),
#                       docs/bench/hlod/test.gd headless (far stand-ins keep shadows off and instance colours);
#                       docs/bench/cloth_touch/touch_test.gd headless (cloth stops on what a few of its points reach),
#                       docs/bench/cloth_touch/stop_test.gd headless (cloth stopped between two steps is drawn there),
#                       docs/bench/cloth_touch/late_test.gd headless (cloth taken in a step late stays on its anchor),
#                       docs/bench/leaf_steps/step_test.gd headless (12,000 leaves in a gale, and how single ones fall),
#                       docs/bench/river/reach_test.gd headless (rivers know where their water is, 5 s),
#                       docs/bench/water_surface/varyings_test.gd on lavapipe (the sea's shaders within a phone's limit),
#                       docs/bench/water_surface/settled_test.gd on lavapipe (the sea's shader with settled values as constants, 2 min),
#                       docs/bench/trees --storm --snow-test, --glaze-test and --avalanche-test on lavapipe (~2 min);
#                       fails on a non-zero exit, a FAIL result line, a missing result line or a crash (--no-tests skips it);
#                       fails at once when the binary has no PhysX module (build with physx_sdk) and stops a launch at
#                       the first script parse/load error instead of idling to the timeout
#   lifetime (seconds)  any launch above that printed "RD lifetime:" (a GPU resource freed while frames in flight use it)
#   --projects "DIR|ARGS ..."  bench projects for the shader pass (ARGS after the project's "--", | for spaces)
#   --quick  static + clang only (the pre-commit hook)
#   PRECHECK_ICD=FILE  the lavapipe ICD json to draw with (default: the distribution's, else /opt/lavapipe; Mesa 26.0
#            and 26.1 are refused, their llvmpipe crashes the path tracer)
#   --no-clang, --no-shaders, --smoke-part N  parts of the full check, to run it on several machines at once
#   --keep-spv  keep every SPIR-V module in --out (default: only the invalid ones and failed sources, ~200 MB less)
#   Bench projects are put back as they were after each launch (project.godot rewrites, new .uid files).
#
# Exit status 1 when any check fails; the summary at the end names each one.
set -uo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
QUICK=0; CLANG=1; SHADERS=1; SMOKE_PART=""; SMOKE=1; MEMORY=1; TESTS=1; KEEP_SPV=0; BASE=""; GODOT="$ROOT/bin/godot.linuxbsd.editor.x86_64"; OUT="${TMPDIR:-/tmp}/precheck"
# Bench projects whose live materials the shader pass compiles; DIR|ARGS passes ARGS to the project.
PROJECTS="docs/bench/mesh_shading docs/bench/rt_gi|--shots=pt docs/bench/shadow_rays|--custom docs/bench/shadow_rays|--scene=forest|--custom docs/bench/materials docs/bench/ground_shader docs/bench/grass docs/bench/cloth_pt docs/bench/compute_raster docs/bench/water_surface"
FRAMES=${PRECHECK_FRAMES:-3}
while [ $# -gt 0 ]; do
	case $1 in
		--quick) QUICK=1 ;;
		--no-clang) CLANG=0 ;;
		--no-shaders) SHADERS=0 ;;
		--smoke-part) SMOKE_PART=$2; shift ;;
		--no-smoke) SMOKE=0 ;;
		--no-memory) MEMORY=0 ;;
		--no-tests) TESTS=0 ;;
		--keep-spv) KEEP_SPV=1 ;;
		--base) BASE=$2; shift ;;
		--godot) GODOT=$2; shift ;;
		--projects) PROJECTS=$2; shift ;;
		--out) OUT=$2; shift ;;
		-h|--help) sed -n "3,40p" "$0"; exit 0 ;;
		*) echo "precheck: unknown option $1"; exit 2 ;;
	esac
	shift
done
mkdir -p "$OUT"
declare -a RESULTS=(); FAILED=0
# Whether this run draws a smoke test of part $1 (--smoke-part): 1 to 4, about as long each, one machine a part.
smoke_part() { [ -z "$SMOKE_PART" ] || [ "$SMOKE_PART" = "$1" ]; }
# Said at once too: a run stopped by its time limit never gets to the summary.
result() { printf 'RESULT %-6s %s\n' "$1" "$2"; RESULTS+=("$(printf '%-6s %s' "$1" "$2")"); [ "$1" = PASS ] || [ "$1" = SKIP ] || FAILED=1; }

# The lavapipe the launches draw with: PRECHECK_ICD when set, else the distribution's (mesa-vulkan-drivers), else
# /opt/lavapipe. Mesa 26.0 and 26.1 are skipped: their llvmpipe reads a null buffer descriptor where a shader touches a
# storage buffer in a branch no invocation takes (lane 0's descriptor, empty exec mask) and crashes with SIGSEGV in
# JIT code; the path tracer's light visibility memory does that with any positional light (shadow_rays bench, 13 Dec).
# Fixed in Mesa 26.2 by gallivm commit 63b89856 ("don't deref a NULL buffer descriptor with an empty exec mask").
lavapipe_mesa() {
	local lib
	lib=$(sed -n 's/.*"library_path": *"\([^"]*\)".*/\1/p' "$1" | head -n1)
	case $lib in /*) ;; *) lib=$(ldconfig -p 2>/dev/null | awk -v l="$lib" '$1 == l { print $NF; exit }') ;; esac
	[ -f "$lib" ] && grep -aoE -m1 'Mesa [0-9]+\.[0-9]+\.[0-9]+' "$lib" | head -n1
}
pick_lavapipe() {
	ICD=""; ICD_MESA=""; ICD_WHY=""
	local c v
	for c in ${PRECHECK_ICD:-} /usr/share/vulkan/icd.d/lvp_icd*.json /opt/lavapipe/lvp_icd.json; do
		[ -f "$c" ] || continue
		v=$(lavapipe_mesa "$c")
		case $v in
			"Mesa 26.0."* | "Mesa 26.1."*) ICD_WHY="${ICD_WHY:+$ICD_WHY; }$c is $v, whose llvmpipe crashes the path tracer (fixed in 26.2): apt-get install mesa-vulkan-drivers, or PRECHECK_ICD=<Mesa 25.x or >= 26.2 lvp_icd.json>" ;;
			*) ICD=$c; ICD_MESA=${v:-Mesa version unknown}; return ;;
		esac
	done
}

# Launching a bench (import, first run) rewrites its project.godot and adds .uid files: put the tree back as it was,
# so a refresh checkout after the gate is never blocked. Only files the launch changed are touched.
bench_snapshot() { git status --porcelain --untracked-files=all -- "$1" | sort > "$OUT/.bench_before"; }
bench_restore() {
	git status --porcelain --untracked-files=all -- "$1" | sort | comm -13 "$OUT/.bench_before" - | while read -r st f; do
		if [ "$st" = "??" ]; then rm -f -- "$f"; else git checkout -q -- "$f" 2>/dev/null; fi
	done
}

# Fail fast (Paulo 16 Dec: "we don't [want] to wait an hour just for an error that happened in the first minutes"):
# every lavapipe launch runs under launch_watched, which stops it at once when its log shows a line its verdict would
# fail on, and after SILENCE s with no new log output (a hang), instead of idling to its hard limit.
# launch_watched LIMIT SILENCE LOG KILL_RE EXCLUDE_RE cmd... ; rc 124 = hard limit, 125 = a KILL_RE line, 126 = silent.
# A path tracing hit group that fails to compile (A12 22 Dec: recorded hit groups from another build) fails a launch too.
FATAL_RE='Program crashed|Segmentation fault|Aborted|double free|Parse Error|Failed to load script|Failed parse script|Could not find type|Could not find base class|compiled, [1-9][0-9]* failed\)|invalid hit shader binding table range|references a BLAS that is not valid'
launch_watched() {
	local limit=$1 silence=$2 log=$3 kill_re=$4 excl=$5; shift 5
	timeout -k 10 "$limit" "$@" >"$log" 2>&1 & local pid=$!
	local size=0 quiet=0 now hit
	while kill -0 $pid 2>/dev/null; do
		sleep 5
		hit=$(grep -E "$kill_re" "$log" 2>/dev/null | { if [ -n "$excl" ]; then grep -vE "$excl"; else cat; fi; } | head -n1)
		if [ -n "$hit" ]; then
			echo "precheck: stopped at the first failing line: $hit" | tee -a "$log"
			pkill -TERM -P $pid 2>/dev/null; kill -TERM $pid 2>/dev/null; wait $pid 2>/dev/null; return 125
		fi
		now=$(stat -c %s "$log" 2>/dev/null || echo 0)
		if [ "$now" -ne "$size" ]; then size=$now; quiet=0; else quiet=$((quiet + 5)); fi
		if [ $quiet -ge "$silence" ]; then
			echo "precheck: stopped after $silence s with no new output (hang)" | tee -a "$log"
			pkill -TERM -P $pid 2>/dev/null; kill -TERM $pid 2>/dev/null; wait $pid 2>/dev/null; return 126
		fi
	done
	wait $pid
}

echo "== static checks"
for c in check_shader_preprocessor.py check_shader_allocations.py check_gpu_records.py check_rt_stage_builtins.py check_msvc_builtins.py check_rng_order.py check_instance_matrix.py check_module_defines.py; do
	if python3 "tools/$c" "$ROOT"; then result PASS "$c"; else result FAIL "$c"; fi
done
if python3 tools/perf_reach.py static "$ROOT"; then result PASS "perf_reach.py"; else result FAIL "perf_reach.py (tools/perf_reach.json)"; fi

echo "== clang -fsyntax-only, single and double precision"
if [ -z "$BASE" ]; then BASE=$(git merge-base HEAD origin/main 2>/dev/null || git rev-parse HEAD~1); fi
CHANGED=$( { git diff --name-only --diff-filter=ACMR "$BASE" -- '*.cpp' '*.h' '*.hpp' '*.inc'; git diff --name-only --diff-filter=ACMR -- '*.cpp' '*.h'; } \
	| sort -u | grep -vE '^(thirdparty|tests|platform/(windows|macos|ios|visionos|android|web))/|^drivers/(metal|apple|d3d12|coreaudio|coremidi|wasapi|winmidi)/' || true)
if [ $CLANG = 0 ]; then
	result SKIP "clang syntax (--no-clang)"
elif ! command -v clang++ >/dev/null; then
	result SKIP "clang syntax (clang++ not installed)"
elif [ -z "$CHANGED" ]; then
	result PASS "clang syntax (no C++ changed since ${BASE:0:10})"
else
	if [ ! -f compile_commands.json ]; then
		echo "generating compile_commands.json (scons compiledb_gen_only)"
		scons platform=linuxbsd target=editor compiledb=yes compiledb_gen_only=yes ${PHYSX_SCONS_ARGS:-} >"$OUT/compiledb.log" 2>&1 || true
	fi
	# Generated shader headers (*.glsl.gen.h) the changed files include: a tree that was never built has none, and a
	# new shader has none until scons runs its GLSL builder. Generate just those (-k: one that has no builder in this
	# configuration does not stop the rest); a file whose header still cannot be made is skipped, not failed.
	need_gen() { # file -> the .glsl.gen.h paths it includes that do not exist
		grep -hoE '#include "[^"]+\.glsl\.gen\.h"' "$1" 2>/dev/null | sed 's/#include "//; s/"$//' | while read -r inc; do
			for c in "$(dirname "$1")/$inc" "$inc"; do [ -f "$c" ] && continue 2; done
			g=$(git ls-files -- "$(dirname "$1")/${inc%.gen.h}" "${inc%.gen.h}" | head -n1)
			echo "${g:-$(dirname "$1")/${inc%.gen.h}}.gen.h"
		done
	}
	GEN=$(for f in $CHANGED; do need_gen "$f"; done | sort -u)
	if [ -n "$GEN" ]; then
		echo "generating $(echo "$GEN" | wc -l) shader header(s): $(echo $GEN)"
		scons -k platform=linuxbsd target=editor ${PHYSX_SCONS_ARGS:-} $GEN >"$OUT/genheaders.log" 2>&1 || true
		NOGEN=""
		for f in $CHANGED; do [ -z "$(need_gen "$f")" ] || NOGEN="$NOGEN $f"; done
		for f in $NOGEN; do result SKIP "clang syntax $f (its generated shader header could not be built; see $OUT/genheaders.log)"; done
		CHANGED=$(for f in $CHANGED; do case " $NOGEN " in *" $f "*) ;; *) echo "$f" ;; esac; done)
	fi
	if [ -z "$CHANGED" ]; then
		:
	elif [ ! -f compile_commands.json ]; then
		result FAIL "clang syntax (no compile_commands.json; see $OUT/compiledb.log)"
	else
		python3 tools/precheck_clang.py compile_commands.json "$OUT/clang" $CHANGED && result PASS "clang syntax float + double ($(echo "$CHANGED" | wc -l) files)" \
			|| result FAIL "clang syntax float + double (see $OUT/clang/*.log)"
	fi
fi

if [ $QUICK = 0 ]; then
	echo "== every shader variant (BERLENGA_SHADER_CHECK on lavapipe)"
	pick_lavapipe
	if [ ! -x "$GODOT" ]; then
		result FAIL "shader variants (no editor build at $GODOT; build it or pass --godot)"
	elif [ -z "$ICD" ]; then
		result FAIL "shader variants (${ICD_WHY:-lavapipe missing: apt-get install mesa-vulkan-drivers})"
	else
		echo "lavapipe: $ICD ($ICD_MESA)"
		if [ $SHADERS = 0 ]; then
			# The launches below expect the projects imported, which the shader pass does.
			for entry in $PROJECTS; do
				p=${entry%%|*}
				[ -f "$p/project.godot" ] && [ ! -d "$p/.godot/imported" ] || continue
				bench_snapshot "$p"
				launch_watched 900 300 "$OUT/$(basename "$p").import.log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path "$p" --import
				bench_restore "$p"
			done
			result SKIP "shader variants (--no-shaders)"
			PROJECTS=""
		fi
		# spirv-val as new as our glslang (a distribution's lags it and rejects newer capabilities).
		SPIRV_VAL=$(tools/precheck_spirv_tools.sh 2>"$OUT/spirv_tools.log") || SPIRV_VAL=""
		[ -n "$SPIRV_VAL" ] || result FAIL "spirv-val (could not build SPIRV-Tools; see $OUT/spirv_tools.log)"
		for entry in $PROJECTS; do
			p=${entry%%|*}; args=""; [ "$p" = "$entry" ] || args=${entry#*|}; args=${args//|/ }
			name=$(basename "$p")$(echo "$args" | tr -c 'a-zA-Z0-9\n' '_' | sed 's/^_*/_/;s/_*$//;s/^_$//')
			# Benches that live on a feature branch until it merges (rt_gi, mesh_shading, shadow_rays) are skipped here.
			if [ ! -f "$p/project.godot" ]; then result SKIP "shader variants $name (no $p on this tree)"; continue; fi
			dump="$OUT/spv/$name"; rm -rf "$dump"; mkdir -p "$dump"
			# The project's own import pass first, so the check sees its materials (no-op when already imported).
			bench_snapshot "$p"
			[ -d "$p/.godot/imported" ] || launch_watched 900 300 "$OUT/$name.import.log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path "$p" --import
			launch_watched 1800 900 "$OUT/$name.log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD BERLENGA_PEEL_SHADE_TWICE=0 BERLENGA_SHADER_CHECK=$FRAMES BERLENGA_SHADER_CHECK_DUMP="$dump" BERLENGA_COMPUTE_RASTER=1 \
				xvfb-run -a "$GODOT" --path "$p" --rendering-driver vulkan --resolution 320x180 --fixed-fps 30 -- $args
			rc=$?
			bench_restore "$p"
			grep -E '^SHADER_CHECK' "$OUT/$name.log" | head -60
			if ! grep -q '^SHADER_CHECK: .* failure' "$OUT/$name.log"; then
				result FAIL "shader variants $name (no SHADER_CHECK summary, rc=$rc; see $OUT/$name.log)"
			elif [ $rc -ne 0 ]; then
				result FAIL "shader variants $name ($(grep -m1 -oE '[0-9]+ failure' "$OUT/$name.log" | tail -n1)s; sources in $dump/failed)"
			else
				result PASS "shader variants $name ($(grep -m1 -oE '[0-9]+ variants, [0-9]+ more from the path tracer; [0-9]+ distinct stage sources' "$OUT/$name.log"))"
			fi
			if [ -n "$SPIRV_VAL" ] && [ -f "$dump/index.tsv" ]; then
				n=$(ls "$dump"/*.spv 2>/dev/null | wc -l)
				ls "$dump"/*.spv 2>/dev/null | xargs -P "$(nproc)" -I{} sh -c '"$0" --target-env vulkan1.1spv1.4 "$1" >/dev/null 2>"$1.val" || echo "$1"' "$SPIRV_VAL" {} > "$dump/val_failed.txt"
				bad=$(wc -l < "$dump/val_failed.txt")
				if [ "$bad" -eq 0 ]; then result PASS "spirv-val $name ($n modules)"; else
					python3 tools/precheck_spirv_summary.py "$dump"
					result FAIL "spirv-val $name ($bad of $n modules invalid)"
				fi
			fi
			# A colour shader that writes a buffer without early depth tests shades every hidden layer (the ground's page
			# feedback, 23 Dec): no picture or validation layer shows it.
			if [ -f "$dump/index.tsv" ]; then
				if early=$(python3 tools/early_depth_gate.py "$dump" 2>&1); then
					result PASS "early depth tests $name ($(echo "$early" | tail -n1))"
				else
					echo "$early"; result FAIL "early depth tests $name ($(echo "$early" | tail -n1))"
				fi
			fi
			# Keep only what explains a failure (the SPIR-V of a full run is ~200 MB): invalid modules, their .val
			# and the failed sources. --keep-spv keeps everything.
			if [ $KEEP_SPV = 0 ]; then
				if [ -f "$dump/val_failed.txt" ]; then
					find "$dump" -maxdepth 1 -name '*.spv' -print | grep -vxF -f "$dump/val_failed.txt" | xargs -r rm -f
				else
					rm -f "$dump"/*.spv
				fi
				find "$dump" -maxdepth 1 -name '*.spv.val' -empty -delete
			fi
		done
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && [ ! -f docs/bench/rt_gi/project.godot ]; then
	result SKIP "smoke rt_gi tier + ReSTIR pt (no docs/bench/rt_gi on this tree)"
elif [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 1 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ]; then
	echo "== smoke: rt_gi tier + path traced shot with ReSTIR reuse on (lavapipe)"
	# A crash, a script error, a pipeline or shader that failed, a uniform set the pipeline does not accept.
	BAD='SCRIPT ERROR|Error compiling|PT_PIPELINE failed|SHADER_CHECK FAIL|Unable to retrieve SPIR-V|Failed to compile|Uniform set|is not compatible|was not provided|Validation Error|Program crashed|Segmentation fault|Aborted|RD lifetime:|ERROR: .*(pipeline|shader|uniform|binding)'
	bench_snapshot docs/bench/rt_gi
	launch_watched 2400 900 "$OUT/smoke_rtgi.log" "$BAD" 'OpTypeForwardPointer' env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/rt_gi --rendering-driver vulkan --fixed-fps 30 -- \
		--res=320x180 --frames=6 --pt-spp=1 --pt-frames=2 --wait-max=1500 --out="$OUT/smoke_rtgi.png" \
		--shots="tier,pt:pathtracing/indirect_reuse=true;pathtracing/light_reuse=true"
	rc=$?
	bench_restore docs/bench/rt_gi
	hits=$(grep -E "$BAD" "$OUT/smoke_rtgi.log" | grep -v 'OpTypeForwardPointer' | sort | uniq -c | sort -rn | head -12)
	if [ $rc -ne 0 ] || [ -n "$hits" ]; then
		echo "$hits"; result FAIL "smoke rt_gi tier + ReSTIR pt (rc=$rc; see $OUT/smoke_rtgi.log)"
	else
		result PASS "smoke rt_gi tier + ReSTIR pt ($(ls "$OUT"/smoke_rtgi_*.png 2>/dev/null | wc -l) stills)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/geometry_streaming/project.godot ]; then
	echo "== smoke: geometry streaming device self-tests (lavapipe)"
	# The streaming pool's GPU passes checked against their host references (docs/ideas/geometry-streaming-pool.md):
	# residency words and page loads, the CLAS pool allocator, GPU-written page CLAS records vs the driver's encoding.
	# And a resting buffer read by a list, then written in the same frame (docs/ideas/settled-buffers.md).
	VK_ICD_FILENAMES=$ICD BERLENGA_GEOMETRY_STREAMING_SELFTEST=1 BERLENGA_CLAS_POOL_SELFTEST=1 BERLENGA_PAGE_CLAS_RECORDS_SELFTEST=1 BERLENGA_SETTLED_READS_SELFTEST=1 \
		timeout 600 xvfb-run -a "$GODOT" --path docs/bench/geometry_streaming --rendering-driver vulkan --quit-after 3 -- --frames=1 \
		>"$OUT/smoke_streaming_selftests.log" 2>&1
	rc=$?
	lines=$(grep -E '^(GEOMETRY_STREAMING|CLAS_POOL|PAGE_CLAS_RECORDS|SETTLED_READS)_SELFTEST' "$OUT/smoke_streaming_selftests.log")
	bad=$(echo "$lines" | grep -vE 'skipped' | grep -E 'errors=[1-9]|mismatches=[1-9]|bad_words=[1-9]|order_violations=[1-9]|settled_then_written=0|FAIL')
	count=$(echo "$lines" | grep -c SELFTEST)
	if [ $rc -ne 0 ] || [ -n "$bad" ] || [ "$count" -lt 5 ]; then
		echo "$lines"; result FAIL "smoke streaming self-tests (rc=$rc, $count of 5 reported; see $OUT/smoke_streaming_selftests.log)"
	else
		result PASS "smoke streaming self-tests ($count reported, 0 errors)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/cluster_lod/project.godot ]; then
	echo "== smoke: path traced pages and hit streaming, cluster builds planned but not run (lavapipe)"
	# Everything around the cluster builds runs without VK_NV_cluster_acceleration_structure: page requests, GPU-written
	# CLAS records, level pool, persistent slots (docs/ideas/geometry-streaming-pool.md "Dry run"). The pixel error is
	# scaled down so 160x90 picks the levels a full-size view would. The pictures prove nothing: cluster-traced rocks are missing.
	BAD='SCRIPT ERROR|Program crashed|Segmentation fault|Aborted|Validation Error|RD lifetime:|read_quantized_positions|Acceleration structure build failed'
	# The still run streams its pages from page files (the default), the swaying one from system memory.
	for run in "still|0|--still --frames=400 --fly=300" "sway|16|--frames=130"; do
		pool=${run#*|}; pool=${pool%%|*}
		d="$OUT/cluster_dry_${run%%|*}"
		page_cache=""; [ "${run%%|*}" = still ] && page_cache="$(realpath -m "$d")/pages"
		rm -rf "$d"; cp -r docs/bench/cluster_lod "$d"
		cat > "$d/override.cfg" <<-CFG
			[rendering]
			pathtracing/cluster_acceleration_structures=true
			pathtracing/cluster_lod=true
			pathtracing/cluster_lod_static=true
			pathtracing/cluster_lod_pixel_error=0.02
			streaming/geometry_streaming=true
			streaming/path_traced_pages=true
			streaming/hit_streaming=true
			streaming/gpu_page_clas_records=true
			streaming/quantized_positions=true
			streaming/geometry_pool_mb=$pool
			streaming/level_blas_pool_mb=1
			streaming/release_mesh_buffers=true
			streaming/geometry_page_cache="$page_cache"
		CFG
		launch_watched 900 300 "$OUT/smoke_cluster_dry_${run%%|*}.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD BERLENGA_CLUSTER_DRY_RUN=1 BERLENGA_PAGE_CLAS_RECORDS_VERIFY=1 \
			BERLENGA_GEOMETRY_STREAMING_STATS=60 xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path "$d" --rendering-driver vulkan --resolution 160x90 --fixed-fps 30 -- \
			--rocks=24 --segments=256 --meshes=24 ${run##*|} --out="$OUT/smoke_cluster_dry_${run%%|*}.png" &
		if [ "${run%%|*}" = still ]; then still_pid=$!; else sway_pid=$!; fi
	done
	wait $still_pid; rc_still=$?
	wait $sway_pid; rc_sway=$?
	verdict=$(python3 tools/cluster_dry_run_check.py "$OUT/smoke_cluster_dry_still.log" "$OUT/smoke_cluster_dry_sway.log"); rc=$?
	hits=$(grep -hE "$BAD" "$OUT"/smoke_cluster_dry_*.log | sort | uniq -c | sort -rn | head -8)
	echo "$verdict"
	page_files=$(ls "$OUT"/cluster_dry_still/pages/*.begf 2>/dev/null | wc -l); echo "page files written: $page_files"
	if [ $rc_still -ne 0 ] || [ $rc_sway -ne 0 ] || [ $rc -ne 0 ] || [ "$page_files" -ne 24 ] || [ -n "$hits" ]; then
		echo "$hits"; result FAIL "smoke cluster dry run (rc=$rc_still/$rc_sway; see $OUT/smoke_cluster_dry_*.log)"
	else
		result PASS "smoke cluster dry run (path traced pages, hit streaming, both pools)"
	fi

	echo "== smoke: tet cages nobody traces for a while, with released mesh buffers (lavapipe)"
	# The cages' piece meshes were streamed, so 60 undrawn frames later their buffers went, and the cages' BLASes with them.
	d="$OUT/cages_released"
	rm -rf "$d"; cp -r docs/bench/cages "$d"
	cat > "$d/override.cfg" <<-CFG
		[rendering]
		streaming/geometry_streaming=true
		streaming/raster_pages=true
		streaming/geometry_pool_mb=64
		streaming/geometry_page_cache=""
		streaming/release_mesh_buffers=true
	CFG
	BAD='SCRIPT ERROR|Program crashed|Segmentation fault|Aborted|BLAS that is not valid|Acceleration structure build failed'
	launch_watched 400 200 "$OUT/smoke_cages_released.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD RD_BLAS_COMPACTION_MOVE_ALL=1 \
		xvfb-run -a "$GODOT" --path "$d" --audio-driver Dummy --rendering-driver vulkan --fixed-fps 30 --resolution 320x180 -- \
		--mode=cage --frames=190 --away=70 --mm=60 --loose=10; rc=$?
	if [ $rc -eq 0 ] && grep -q "^CAGE_BENCH" "$OUT/smoke_cages_released.log"; then
		result PASS "smoke cages with released mesh buffers"
	else
		result FAIL "smoke cages with released mesh buffers (rc=$rc; see $OUT/smoke_cages_released.log)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 2 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/grass/project.godot ] && [ -f docs/bench/trees/project.godot ]; then
	echo "== smoke: GPU-culled MultiMesh raster shadows, every shadow append on a new instance buffer (lavapipe)"
	# 15 Dec crashes (JIT segfaults in the vertex stage, on lavapipe and the leaves thread's meadow): a shadow append that
	# outgrew the instance buffer filled the earlier cascades' elements again under the current view (new cull jobs and
	# commands) while single-pass cascades kept their first instance data, so draws read cull lists nobody wrote; and
	# instance uniforms (tree parts) read the instance index with a culled record's fade in its top byte.
	# BERLENGA_INSTANCE_APPEND_REMAP=1 maps a new buffer on every append, so the first case runs every frame.
	BAD='SCRIPT ERROR|Program crashed|Segmentation fault|Aborted|Validation Error|RD lifetime:'
	for shot in "grass|--bamboo-shot --weather --wind=0,0 --day=200 --frames=3 --raster" "trees|--stands --plot=0 --inside --raster"; do
		p=docs/bench/${shot%%|*}; name=smoke_mmshadow_${shot%%|*}
		bench_snapshot "$p"
		launch_watched 3000 600 "$OUT/$name.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD BERLENGA_INSTANCE_APPEND_REMAP=1 xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path "$p" --rendering-driver vulkan \
			--resolution 320x180 --fixed-fps 30 -- ${shot#*|} --out="$OUT/$name.png"
		rc=$?
		bench_restore "$p"
		hits=$(grep -E "$BAD" "$OUT/$name.log" | sort | uniq -c | sort -rn | head -8)
		if [ $rc -ne 0 ] || [ -n "$hits" ] || [ ! -f "$OUT/$name.png" ]; then
			echo "$hits"; result FAIL "smoke MultiMesh shadows ${shot%%|*} (rc=$rc; see $OUT/$name.log)"
		else
			result PASS "smoke MultiMesh shadows ${shot%%|*} (appends remapped)"
		fi
	done
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/shadow_receivers/project.godot ]; then
	echo "== smoke: sun shadow casters nobody sees the shadow of, left out on both renderers (lavapipe)"
	# The same frames with them and without, the camera walking and turning: past the 0.25 m that a kept cascade allows for at
	# least, and in fog, which reads the shadows in the air.
	BAD='SCRIPT ERROR|Program crashed|Segmentation fault|Aborted|Validation Error|RD lifetime:|Error compiling|^FAIL'
	bench_snapshot docs/bench/shadow_receivers
	for shot in "mobile|--speed=0.4 --turn=3" "mobile|--fog --sun=12" "forward_plus|--turn=1"; do
		args=${shot#*|}; name=smoke_shadow_receivers_${shot%%|*}$(echo "$args" | tr -dc 'a-z')
		launch_watched 600 300 "$OUT/$name.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path docs/bench/shadow_receivers --rendering-driver vulkan \
			--rendering-method ${shot%%|*} --resolution 320x180 --fixed-fps 30 -- --frames=24 $args
		rc=$?
		if [ $rc -ne 0 ] || ! grep -q '^PASS' "$OUT/$name.log"; then
			grep -E "$BAD|SHADOW_RECEIVERS" "$OUT/$name.log" | head -8; result FAIL "smoke shadow receivers $shot (rc=$rc; see $OUT/$name.log)"
		else
			result PASS "smoke shadow receivers $shot"
		fi
	done
	bench_restore docs/bench/shadow_receivers
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/shadow_cache/project.godot ]; then
	echo "== smoke: a second view leaves the main view's kept sun shadows alone, on both renderers (lavapipe)"
	# As many shadow objects drawn with a second view of the same world beside it, and with a reflection probe, as without.
	BAD='SCRIPT ERROR|Program crashed|Segmentation fault|Aborted|Validation Error|RD lifetime:|Error compiling'
	bench_snapshot docs/bench/shadow_cache
	for method in mobile forward_plus; do
		alone=
		for beside in none same probe; do
			name=smoke_shadow_views_${method}_$beside
			args=; [ $beside = none ] || args=--beside=$beside
			launch_watched 600 300 "$OUT/$name.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path docs/bench/shadow_cache --rendering-driver vulkan \
				--rendering-method $method --fixed-fps 30 -- --res=320x180 --size=1024 --frames=125 --shots= --casters=1000 --plants=100 $args
			rc=$?
			drawn=$(grep '^SHADOWS' "$OUT/$name.log" | cut -d' ' -f2)
			[ $beside = none ] && alone=$drawn
			if [ $rc -ne 0 ] || [ -z "$drawn" ] || [ "$drawn" != "$alone" ]; then
				grep -E "$BAD" "$OUT/$name.log" | head -8; result FAIL "smoke shadow views $method $beside ($drawn, alone $alone, rc=$rc; see $OUT/$name.log)"
			else
				result PASS "smoke shadow views $method $beside ($drawn)"
			fi
		done
		# Two suns, of which the second view sees one and draws its cascades anew on each frame: each view's lie elsewhere in its
		# atlas, and the main view must read its kept ones where they were drawn. The same picture, not only as many objects.
		for beside in none same; do
			name=smoke_shadow_views_${method}_two_suns_$beside
			args=; [ $beside = none ] || args="--beside=$beside --beside-jump=1"
			rm -f "$OUT/${name}_124.png"
			launch_watched 600 300 "$OUT/$name.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path docs/bench/shadow_cache --rendering-driver vulkan \
				--rendering-method $method --fixed-fps 30 -- --res=320x180 --size=1024 --frames=125 --shots=124 --out="$OUT/$name" --casters=1000 --plants=100 \
				--mover-to=0 --turn=0.02 --speed=0.02 --second-sun=1 $args
			rc=$?
			if [ $rc -ne 0 ] || [ ! -f "$OUT/${name}_124.png" ]; then
				grep -E "$BAD" "$OUT/$name.log" | head -8; result FAIL "smoke shadow views $method, two suns, $beside (rc=$rc; see $OUT/$name.log)"
			elif ! cmp -s "$OUT/smoke_shadow_views_${method}_two_suns_none_124.png" "$OUT/${name}_124.png"; then
				result FAIL "smoke shadow views $method, two suns: the second view changes the main view's picture (see $OUT/${name}_124.png)"
			else
				result PASS "smoke shadow views $method, two suns, $beside"
			fi
		done
		# What goes places is drawn into the kept cascades on every frame: the same picture as with every cascade drawn on each.
		# (Without Forward+'s merged pass, whose rounding of a cascade's texels depends on which cascades share it.)
		for kept in true false; do
			name=smoke_shadow_kept_${method}_$kept
			rm -f "$OUT/${name}_123.png"
			launch_watched 600 300 "$OUT/$name.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path docs/bench/shadow_cache --rendering-driver vulkan \
				--rendering-method $method --fixed-fps 60 -- --res=320x180 --size=1024 --frames=124 --shots=123 --out="$OUT/$name" --casters=1000 --plants=0 --movers=60 \
				--speed=0 --turn=0 --sun-turn=0 --set=single_pass_cascades:false,far_cascades_every_other_frame:$kept
			rc=$?
			if [ $rc -ne 0 ] || [ ! -f "$OUT/${name}_123.png" ]; then
				grep -E "$BAD" "$OUT/$name.log" | head -8; result FAIL "smoke moving casters in kept shadows $method $kept (rc=$rc; see $OUT/$name.log)"
			elif ! cmp -s "$OUT/smoke_shadow_kept_${method}_true_123.png" "$OUT/${name}_123.png"; then
				result FAIL "smoke moving casters in kept shadows $method: not as with every cascade drawn (see $OUT/${name}_123.png)"
			else
				result PASS "smoke moving casters in kept shadows $method $kept"
			fi
		done
	done
	bench_restore docs/bench/shadow_cache
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/water_visible/project.godot ]; then
	echo "== smoke: under water with the second refraction layer (lavapipe)"
	# 24 Dec: the raster view from under water crashed in lavapipe, and nothing drew it. The setting is on by default; it is
	# written out so that this draws the layer whatever the default becomes.
	BAD='SCRIPT ERROR|Program crashed|Segmentation fault|Aborted|Validation Error|RD lifetime:|Error compiling|Uniform set|was not provided'
	d="$OUT/under_water"
	rm -rf "$d"; cp -r docs/bench/water_visible "$d"
	printf '[rendering]\ntransparency/refraction_second_layer=true\n' > "$d/override.cfg"
	launch_watched 1200 600 "$OUT/smoke_under_water.log" "$BAD" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path "$d" --rendering-driver vulkan \
		--resolution 320x180 --fixed-fps 30 -- --under --shown=2 --out="$OUT/smoke_under_water.png"
	rc=$?
	hits=$(grep -E "$BAD" "$OUT/smoke_under_water.log" | sort | uniq -c | sort -rn | head -8)
	if [ $rc -ne 0 ] || [ -n "$hits" ] || [ ! -f "$OUT/smoke_under_water.png" ]; then
		echo "$hits"; result FAIL "smoke under water (rc=$rc; see $OUT/smoke_under_water.log)"
	else
		result PASS "smoke under water (second refraction layer)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/water_visible/lips.gd ]; then
	echo "== smoke: a sea at rest while surf breaks far away (lavapipe)"
	# 24 Dec: the distance to the breaking lips was taken to a box round the whole sea, so an unseen sea never rested.
	p=docs/bench/water_visible
	bench_snapshot "$p"
	for m in "--at=25 --near" "--at=900" "--at=150 --glance" "--at=150 --read"; do
		log="$OUT/smoke_lips_$(echo "$m" | tr -cd 'a-z0-9').log"
		launch_watched 300 200 "$log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 480x270x24" "$GODOT" --path "$p" --rendering-driver vulkan \
			--resolution 480x270 --fixed-fps 60 --script lips.gd -- $m --out="$OUT/smoke_lips.png"
		rc=$?
		if [ $rc -eq 0 ] && grep -q "LIPS_RESULT: PASS" "$log"; then
			result PASS "smoke sea at rest, $m"
		else
			grep "\[lips\]\|ERROR" "$log" | head -5
			result FAIL "smoke sea at rest, $m (rc=$rc; see $log)"
		fi
	done
	bench_restore "$p"
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/instance_bones/project.godot ]; then
	echo "== smoke: GPU-culled MultiMesh with instance bones against skinned meshes (lavapipe)"
	# 15 Dec: the cull tested each bone record of a rigged MultiMesh (TreeWind3D trees) as an instance and listed
	# record indices, so the draw skinned trees past the last one (bones x too many) and lost the kept ones. The camera
	# stands past the first two rows, so the kept stems start at a later instance; 8.9 dB before the fix.
	p=docs/bench/instance_bones
	bench_snapshot "$p"
	for m in skeleton bones; do
		launch_watched 600 300 "$OUT/smoke_ibones_$m.log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a -s "-screen 0 320x180x24" "$GODOT" --path "$p" --rendering-driver vulkan \
			--resolution 320x180 -- --mode=$m --grid=6 --raster --cam-z=-3 --out="$OUT/smoke_ibones_$m.png" \
			$([ $m = bones ] && echo --check-ref="$OUT/smoke_ibones_skeleton.png")
		rc=$?
		[ $rc -ne 0 ] && break
	done
	bench_restore "$p"
	if [ $rc -ne 0 ] || ! grep -q '^IB_MATCH .* PASS' "$OUT/smoke_ibones_bones.log"; then
		grep '^IB_MATCH' "$OUT/smoke_ibones_bones.log"; result FAIL "smoke MultiMesh instance bones cull (rc=$rc; see $OUT/smoke_ibones_bones.log)"
	else
		result PASS "smoke MultiMesh instance bones cull ($(grep -o 'psnr=[0-9.]*' "$OUT/smoke_ibones_bones.log") vs skinned)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/xr_smoke/project.godot ]; then
	echo "== smoke: XR stereo multiview frame (Native mobile interface, lavapipe)"
	# 15 Dec: the multiview path logged uniform set and texture type errors every frame (render pass set validated
	# against a non-multiview shader, single-layer defaults, the blit's set made for the wrong mode) and nothing ran it.
	BAD_XR='SCRIPT ERROR|XR_SMOKE FAIL|Error compiling|Failed to compile|Uniform set|is not compatible|was not provided|Validation Error|Program crashed|Segmentation fault|Aborted|needs to have the same|never supplied|ERROR: .*(pipeline|shader|uniform|binding|texture)'
	# 23 Dec: Mobile's lit shader hadn't compiled under multiview since its volumetric fog; only Forward+ ran here.
	# 24 Dec: Compatibility too, whose materials read a black screen in VR.
	for method in forward_plus mobile gl_compatibility; do
		driver=vulkan
		[ $method = gl_compatibility ] && driver=opengl3
		log="$OUT/smoke_xr_$method.log"
		bench_snapshot docs/bench/xr_smoke
		launch_watched 900 300 "$log" "$BAD_XR" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/xr_smoke \
			--rendering-driver $driver --rendering-method $method --resolution 320x180 -- --frames=6 --out="$OUT/smoke_xr_$method"
		rc=$?
		bench_restore docs/bench/xr_smoke
		hits=$(grep -E "$BAD_XR" "$log" | sort | uniq -c | sort -rn | head -12)
		if [ $rc -ne 0 ] || [ -n "$hits" ] || ! grep -q '^XR_SMOKE done' "$log"; then
			echo "$hits"; result FAIL "smoke XR multiview $method (rc=$rc; see $log)"
		else
			result PASS "smoke XR multiview $method ($(ls "$OUT"/smoke_xr_${method}_*.png 2>/dev/null | wc -l) stills, no uniform/texture errors)"
		fi
	done
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/xr_smoke/project.godot ]; then
	echo "== smoke: dynamic resolution in VR (Mobile, both views, a part against views of that size)"
	bench_snapshot docs/bench/xr_smoke
	x_fail=""; cmp_out=""
	for up in "" gsr; do
		for run in part native; do
			log="$OUT/smoke_xr_dynres_$run$up.log"
			size=320x176; [ "$run$up" = native ] && size=240x132 # The views' own size without an upscaler.
			launch_watched 900 300 "$log" "$BAD_XR|DYNRES (held|off)" "" env VK_ICD_FILENAMES=$ICD $([ $run = part ] && echo BERLENGA_DYNRES_FORCE=0.75) xvfb-run -a "$GODOT" \
				--path docs/bench/xr_smoke --rendering-driver vulkan --rendering-method mobile --resolution $size -- \
				--frames=6 --$run=0.75 ${up:+--$up} --out="$OUT/smoke_xr_dynres_$run$up"
			rc=$?
			if [ $rc -ne 0 ] || grep -qE "$BAD_XR" "$log" || ! grep -q '^XR_SMOKE done' "$log"; then
				x_fail="$x_fail $run$up(rc=$rc)"
			fi
		done
		grep -q 'DYNRES forced scale' "$OUT/smoke_xr_dynres_part$up.log" || x_fail="$x_fail never_scaled$up"
		cmp_out="$cmp_out
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_xr_dynres_part$up" "$OUT/smoke_xr_dynres_native$up" noglow glow ssao glass smaa dof skin --min-psnr 38)"
	done
	bench_restore docs/bench/xr_smoke
	echo "$cmp_out"
	echo "$cmp_out" | grep -q ' FAIL' && x_fail="$x_fail stills"
	if [ -n "$x_fail" ]; then
		result FAIL "smoke dynamic resolution in VR:$x_fail (see $OUT/smoke_xr_dynres_*.log)"
	else
		result PASS "smoke dynamic resolution in VR (14 stills against views of that size)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/dynres_effects/project.godot ]; then
	echo "== smoke: dynamic resolution with the engine's own compositor effects (Mobile, a part against buffers of that size)"
	# (gas is run by hand: lavapipe's 16-bit floats are off here, see docs/bench/dynres_effects/main.gd)
	bench_snapshot docs/bench/dynres_effects
	e_fail=""
	for run in part native full; do
		log="$OUT/smoke_dynres_effects_$run.log"
		case $run in
			part) e_args="--part=0.75 --shots=none,dirt,flare,shafts,fluid" ;;
			native) e_args="--native=0.75 --shots=none,dirt,flare,shafts,fluid" ;;
			full) e_args="--native=1.0 --shots=none,dirt,flare" ;;
		esac
		launch_watched 900 300 "$log" "$BAD_XR|DYNRES (held|off)" "" env VK_ICD_FILENAMES=$ICD $([ $run = part ] && echo BERLENGA_DYNRES_FORCE=0.75) xvfb-run -a "$GODOT" \
			--path docs/bench/dynres_effects --rendering-driver vulkan --rendering-method mobile --resolution 400x224 --fixed-fps 30 -- \
			$e_args --frames=20 --out="$OUT/smoke_dynres_effects_$run"
		rc=$?
		if grep -q "PhysX.*not declared\|Identifier \"PhysX" "$log"; then
			e_fail=skip; break
		fi
		if [ $rc -ne 0 ] || grep -qE "$BAD_XR" "$log" || ! grep -q '^DYNRES_EFFECTS done' "$log"; then
			e_fail="$e_fail $run(rc=$rc)"
		fi
	done
	bench_restore docs/bench/dynres_effects
	if [ "$e_fail" = skip ]; then
		result SKIP "smoke dynamic resolution with compositor effects (this build has no PhysX module)"
	else
		# The flare blurs in quarters of the full size, so it must match the full picture: the smaller buffers' own flare is
		# wider (27.9 dB from it). The fluid's particles land a little differently each run.
		cmp_out="$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_dynres_effects_part" "$OUT/smoke_dynres_effects_native" none shafts dirt --min-psnr 42)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_dynres_effects_part" "$OUT/smoke_dynres_effects_native" fluid --min-psnr 30)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_dynres_effects_part" "$OUT/smoke_dynres_effects_full" flare --min-psnr 32)"
		echo "$cmp_out"
		echo "$cmp_out" | grep -q ' FAIL' && e_fail="$e_fail stills"
		if [ -n "$e_fail" ]; then
			result FAIL "smoke dynamic resolution with compositor effects:$e_fail (see $OUT/smoke_dynres_effects_*.log)"
		else
			result PASS "smoke dynamic resolution with compositor effects (4 stills against buffers of that size, the flare against the full size)"
		fi
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 3 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/mobile_smoke/project.godot ]; then
	echo "== smoke: Mobile renderer stills against Forward+, Compatibility errors (lavapipe, #613)"
	# Nothing else drew with the Mobile renderer, so its breaks showed up only on a phone (PREV_TIME left unnamed, the
	# sky's radiance slice in one draw list, #597). Forward+ on the same build is the reference: no stored images.
	BAD_M='SCRIPT ERROR|Error compiling|undeclared identifier|failed to compile|Uniform set|is not compatible|was not provided|never supplied|Validation Error|Program crashed|Segmentation fault|Aborted|have itself as a dependency|ERROR: .*(pipeline|shader|uniform|binding|framebuffer)'
	bench_snapshot docs/bench/mobile_smoke
	m_fail=""
	# SDFGI in its own launch: llvmpipe's optimiser darkens the Mobile SDFGI sun shadow, GALLIVM_PERF=nopt draws it right.
	for run in "mobile|lit,far,fog,mist,msaa,ssao,glass,cutout,hole,fading,skin,wire,ranges,near,formsnear,farform,formsfar,smoke,smokelocal,skyfog,dof,lens,night,canvas,layer,glow|" "mobile|sdfgi,skygi|nopt" "forward_plus|lit,far,fog,mist,msaa,ssao,glass,cutout,hole,fading,skin,wire,ranges,near,formsnear,farform,formsfar,smoke,smokelocal,skyfog,dof,lens,night,canvas,layer,glow|" "forward_plus|sdfgi,skygi|nopt" "gl_compatibility|lit|"; do
		IFS='|' read -r method shots perf <<<"$run"
		name=smoke_mobile_${method}_${shots%%,*}
		driver=vulkan; [ "$method" = gl_compatibility ] && driver=opengl3
		launch_watched 900 300 "$OUT/$name.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD ${perf:+GALLIVM_PERF=$perf} xvfb-run -a "$GODOT" --path docs/bench/mobile_smoke \
			--rendering-driver $driver --rendering-method $method --resolution 320x180 --fixed-fps 30 -- --shots=$shots --out="$OUT/smoke_mobile_$method"
		rc=$?
		hits=$(grep -E "$BAD_M" "$OUT/$name.log" | sort | uniq -c | sort -rn | head -12)
		if [ $rc -ne 0 ] || [ -n "$hits" ] || ! grep -q '^MOBILE_SMOKE done' "$OUT/$name.log"; then
			echo "$hits"; m_fail="$m_fail $method:$shots(rc=$rc)"
		fi
	done
	# Dynamic resolution: the render size's part against buffers of that size, with the features that read whole buffers.
	for part in part native; do
		launch_watched 900 300 "$OUT/smoke_mobile_dynres_$part.log" "$BAD_M|DYNRES held" "" env VK_ICD_FILENAMES=$ICD $([ $part = part ] && echo BERLENGA_DYNRES_FORCE=0.75) xvfb-run -a "$GODOT" \
			--path docs/bench/mobile_smoke --rendering-driver vulkan --rendering-method mobile --resolution 400x224 --fixed-fps 30 -- \
			--shots=msaa,ssao,cutout,glow,screen,fxaa,smaa,dof,effect,lens,night,skin --$part=0.75 --out="$OUT/smoke_mobile_dynres_$part"
		rc=$?
		if [ $rc -ne 0 ] || ! grep -q '^MOBILE_SMOKE done' "$OUT/smoke_mobile_dynres_$part.log"; then
			m_fail="$m_fail dynres_$part(rc=$rc)"
		fi
	done
	# Without kept shadow layers a lamp whose casters are all still must draw them again too when the camera changes forms.
	launch_watched 900 300 "$OUT/smoke_mobile_uncached.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/mobile_smoke \
		--rendering-driver vulkan --rendering-method mobile --resolution 320x180 --fixed-fps 30 -- --shots=near,formsnear,farform,formsfar --uncached --out="$OUT/smoke_mobile_uncached"
	rc=$?
	if [ $rc -ne 0 ] || ! grep -q '^MOBILE_SMOKE done' "$OUT/smoke_mobile_uncached.log"; then
		m_fail="$m_fail uncached(rc=$rc)"
	fi
	# A compositor effect that doesn't say it supports dynamic resolution must hold the frame at the full size, and say so.
	launch_watched 900 300 "$OUT/smoke_mobile_dynres_undeclared.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD BERLENGA_DYNRES_FORCE=0.75 xvfb-run -a "$GODOT" \
		--path docs/bench/mobile_smoke --rendering-driver vulkan --rendering-method mobile --resolution 400x224 --fixed-fps 30 -- \
		--shots=effect --part=0.75 --undeclared --out="$OUT/smoke_mobile_dynres_undeclared"
	grep -q 'DYNRES held.*supports_dynamic_resolution' "$OUT/smoke_mobile_dynres_undeclared.log" || m_fail="$m_fail dynres_undeclared"
	# A material that arrives while SSAO is on, and the casters of the lights' first kept shadow layers, have their
	# pipelines compiled ahead, not at their first draw.
	[ "$(grep -c 'pipelines compiled at draw time: 0$' "$OUT/smoke_mobile_mobile_lit.log")" = 2 ] || m_fail="$m_fail late_pipelines"
	grep -q 'DYNRES forced scale' "$OUT/smoke_mobile_dynres_part.log" || m_fail="$m_fail dynres_never_scaled"
	# The editor on an empty project: its grid draws after the sky, so the sky's radiance slice is bound before the whole map.
	mkdir -p "$OUT/smoke_editor"
	printf 'config_version=5\n[application]\nconfig/name="Empty"\n[rendering]\nrenderer/rendering_method="mobile"\n' >"$OUT/smoke_editor/project.godot"
	launch_watched 600 300 "$OUT/smoke_mobile_editor.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --editor --path "$OUT/smoke_editor" \
		--rendering-driver vulkan --rendering-method mobile --quit-after 150
	rc=$?
	if [ $rc -ne 0 ] || grep -qE "$BAD_M" "$OUT/smoke_mobile_editor.log"; then
		m_fail="$m_fail editor(rc=$rc)"
	fi
	bench_restore docs/bench/mobile_smoke
	# Page requests come from what is seen: a draw that writes them is depth tested late, so a hidden surface runs too.
	bench_snapshot docs/bench/phone_ground
	launch_watched 900 300 "$OUT/smoke_mobile_pages.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD PAGE_FEEDBACK_DEBUG=1 xvfb-run -a "$GODOT" --path docs/bench/phone_ground \
		--rendering-driver vulkan --rendering-method mobile --resolution 320x180 --fixed-fps 30 -- --cache=8 --hidden --out="$OUT/smoke_mobile_pages"
	rc=$?
	bench_restore docs/bench/phone_ground
	asked=$(grep 'read back' "$OUT/smoke_mobile_pages.log" | tail -n1)
	if [ $rc -ne 0 ] || ! grep -q '800000000000005:' <<<"$asked" || grep -q '800000000000007:' <<<"$asked"; then
		m_fail="$m_fail page_requests(rc=$rc)"
	fi
	# Downloads larger than the staging memory: each byte back.
	launch_watched 300 120 "$OUT/smoke_large_downloads.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/large_downloads --rendering-driver vulkan -s main.gd
	rc=$?
	if [ $rc -ne 0 ] || ! grep -q 'LARGE_DOWNLOADS PASS' "$OUT/smoke_large_downloads.log"; then
		m_fail="$m_fail large_downloads(rc=$rc)"
	fi
	# Buffers read back in the middle of a frame: each byte, and only unwritten ones beside the frame.
	launch_watched 300 120 "$OUT/smoke_buffer_reads.log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/buffer_reads --rendering-driver vulkan -s main.gd
	rc=$?
	if [ $rc -ne 0 ] || ! grep -q 'BUFFER_READS PASS' "$OUT/smoke_buffer_reads.log"; then
		m_fail="$m_fail buffer_reads(rc=$rc)"
	fi
	cmp_out=$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_mobile" "$OUT/smoke_mobile_forward_plus" lit fog mist msaa ssao glass sdfgi skygi glow --min-psnr 26)
	# Shots where the two agree closely (42 dB and up). Before their fixes: far shadows gone 32 dB, lamps' kept shadows
	# without the boxes that had been out of range 30, a stencil written by the depth prepass 27, smoke shadows moved 22,
	# fog with half the sky's light 21, the sky read back twice as bright 15, no lens falloff 11, daylight colours at night 26,
	# lamps' kept shadows of a plant's near and far forms together 23, a sky layer's alpha doubled 12, depth of field softening what is in focus 33.
	cmp_out="$cmp_out
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_mobile" "$OUT/smoke_mobile_forward_plus" far cutout hole fading skin ranges skyfog skybake dof lens night canvas layer --min-psnr 38)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_mobile" "$OUT/smoke_mobile_mobile" smoke=smokelocal --min-psnr 30)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_mobile" "$OUT/smoke_mobile_mobile" formsnear=near formsfar=farform --min-psnr 36)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_forward_plus" "$OUT/smoke_mobile_forward_plus" formsnear=near formsfar=farform --min-psnr 36)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_uncached" "$OUT/smoke_mobile_uncached" formsnear=near formsfar=farform --min-psnr 36)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_mobile" "$OUT/smoke_mobile_forward_plus" wire smoke --min-psnr 28)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_dynres_part" "$OUT/smoke_mobile_dynres_native" msaa ssao cutout screen fxaa smaa dof effect lens night skin --min-psnr 38)
$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_mobile_dynres_part" "$OUT/smoke_mobile_dynres_native" glow --min-psnr 30)"
	echo "$cmp_out"
	echo "$cmp_out" | grep -q ' FAIL' && m_fail="$m_fail stills"
	if [ -n "$m_fail" ]; then
		result FAIL "smoke Mobile renderer:$m_fail (see $OUT/smoke_mobile_*.log)"
	else
		result PASS "smoke Mobile renderer (27 stills against Forward+ or their own reference, 12 at dynamic resolution, Compatibility drew, the editor opened, no shader or graph errors)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/sky_light/project.godot ]; then
	echo "== smoke: light from the sky and from reflection probes (Mobile against Forward+)"
	BAD_L='SCRIPT ERROR|Error compiling|undeclared identifier|failed to compile|Uniform set|is not compatible|was not provided|never supplied|Validation Error|Program crashed|Segmentation fault|Aborted|have itself as a dependency|ERROR: .*(pipeline|shader|uniform|binding|framebuffer|octmap)'
	bench_snapshot docs/bench/sky_light
	l_fail=""
	for method in mobile forward_plus; do
		log="$OUT/smoke_sky_light_$method.log"
		launch_watched 900 300 "$log" "$BAD_L" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/sky_light \
			--rendering-driver vulkan --rendering-method $method --resolution 480x270 --fixed-fps 30 -- --out="$OUT/smoke_sky_light_$method"
		rc=$?
		if [ $rc -ne 0 ] || grep -qE "$BAD_L" "$log" || ! grep -q '^SKY_LIGHT done' "$log"; then
			l_fail="$l_fail $method(rc=$rc)"
		fi
	done
	bench_restore docs/bench/sky_light
	# Every shot agrees at 41 dB or more. With 10-bit maps that end at 2: sun 23, eye 20, probe 12; a sky layer's alpha in two
	# bits 22; fog and clear coat with half the sky's light 24 and 30; rough metal without its second bounce 31 to 35.
	cmp_out="$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_sky_light_mobile" "$OUT/smoke_sky_light_forward_plus" sun soft eye coat fog gold probe layer layer4 --min-psnr 38)"
	echo "$cmp_out"
	echo "$cmp_out" | grep -q ' FAIL' && l_fail="$l_fail stills"
	if [ -n "$l_fail" ]; then
		result FAIL "smoke light from the sky and reflection probes:$l_fail (see $OUT/smoke_sky_light_*.log)"
	else
		result PASS "smoke light from the sky and reflection probes (9 stills against Forward+)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/sky_fog/project.godot ]; then
	echo "== smoke: fog over a sky drawn in several passes (Forward+, Mobile)"
	# 24 Dec: each of the sky's passes laid the fog over its part, so a sky with a half and a quarter resolution pass (the
	# weather's) lay behind three times the haze. The bench holds one pass, three passes and the fog's own arithmetic together.
	bench_snapshot docs/bench/sky_fog
	g_fail=""
	for method in forward_plus mobile; do
		log="$OUT/smoke_sky_fog_$method.log"
		launch_watched 300 120 "$log" "SCRIPT ERROR|Error compiling|Program crashed" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/sky_fog \
			--rendering-driver vulkan --rendering-method $method --resolution 160x90 --fixed-fps 30 --quit-after 1000
		rc=$?
		grep '^SKY_FOG' "$log"
		if [ $rc -ne 0 ] || ! grep -q '^SKY_FOG PASS' "$log"; then
			g_fail="$g_fail $method(rc=$rc)"
		fi
	done
	bench_restore docs/bench/sky_fog
	if [ -n "$g_fail" ]; then
		result FAIL "smoke fog over the sky:$g_fail (see $OUT/smoke_sky_fog_*.log)"
	else
		result PASS "smoke fog over the sky (once, in one pass and in three)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/async_sky/project.godot ]; then
	echo "== smoke: clouds after a jump of the camera (Forward+, Mobile, path traced)"
	# 24 Dec: a cut, a respawn or a bench's next viewpoint kept the clouds' history of the place before. Torn edges stood in the
	# sky for a second, and Forward+ showed black 8x8 blocks where the ground had hidden the sky (it skips what is hidden).
	# Each launch jumps 600 m under clouds that stand still. Its first frame there must look like the settled sky of a camera
	# that was there from the start.
	BAD_J='SCRIPT ERROR|Error compiling|undeclared identifier|Uniform set|Validation Error|Program crashed|Segmentation fault|Aborted|ERROR: .*(pipeline|shader|uniform|binding|framebuffer)'
	bench_snapshot docs/bench/async_sky
	j_fail=""
	# Measured at the jump, without and with the cure: Forward+ 24 and 38 dB, Mobile 30 and 38, path traced 30 and 34.
	for run in "forward_plus|forward_plus|250|36|--res=640x360" "mobile|mobile|100|35|--res=640x360" "path_traced|forward_plus|40|32|--res=320x180 --pt"; do
		IFS='|' read -r name method at least bench_args <<<"$run"
		for jump in "$at" 0; do
			log="$OUT/smoke_sky_jump_${name}_$jump.log"
			# shellcheck disable=SC2086 # the bench's arguments
			launch_watched 600 300 "$log" "$BAD_J" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/async_sky --rendering-driver vulkan \
				--rendering-method $method --fixed-fps 30 -- --segments --wall --still --density=0.02 --time-scale=0 --jump=$jump --jump-by=600 \
				--shots=$at --frames=$((at + 2)) --out="$OUT/smoke_sky_jump_${name}_$jump.png" $bench_args
			rc=$?
			if [ $rc -ne 0 ] || grep -qE "$BAD_J" "$log"; then
				j_fail="$j_fail $name(rc=$rc)"
			fi
		done
		cmp_out="$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_sky_jump_${name}_$at" "$OUT/smoke_sky_jump_${name}_0" "$at" --min-psnr "$least")"
		echo "$name: $cmp_out"
		echo "$cmp_out" | grep -q ' PASS' && ! echo "$cmp_out" | grep -q ' FAIL' || j_fail="$j_fail $name(still)"
	done
	# A fast weather clock carries the clouds 200 m a frame, a jump on every frame: 39 dB from the settled sky of clouds that
	# stand where these are by then. A history that followed them there was torn: 28 to 29.
	at=100
	for stand in "" "--drift-at=$at"; do
		log="$OUT/smoke_sky_drift${stand:+_at}.log"
		# shellcheck disable=SC2086 # the bench's arguments
		launch_watched 600 300 "$log" "$BAD_J" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/async_sky --rendering-driver vulkan \
			--rendering-method mobile --fixed-fps 30 -- --segments --still --density=0.02 --time-scale=0 --drift=200 $stand \
			--shots=$at --frames=$((at + 2)) --out="$OUT/smoke_sky_drift${stand:+_at}.png" --res=640x360
		rc=$?
		if [ $rc -ne 0 ] || grep -qE "$BAD_J" "$log"; then
			j_fail="$j_fail drift(rc=$rc)"
		fi
	done
	cmp_out="$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_sky_drift" "$OUT/smoke_sky_drift_at" "$at" --min-psnr 34)"
	echo "drift: $cmp_out"
	echo "$cmp_out" | grep -q ' PASS' && ! echo "$cmp_out" | grep -q ' FAIL' || j_fail="$j_fail drift(still)"
	bench_restore docs/bench/async_sky
	if [ -n "$j_fail" ]; then
		result FAIL "smoke clouds after a jump:$j_fail (see $OUT/smoke_sky_jump_*.log)"
	else
		result PASS "smoke clouds after a jump (Forward+, Mobile and path traced look settled in the first frame)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/material_parity/project.godot ]; then
	echo "== smoke: every material feature and light option (Mobile against Forward+)"
	BAD_M='SCRIPT ERROR|Error compiling|undeclared identifier|compilation error|failed to compile|Uniform set|is not compatible|was not provided|never supplied|Validation Error|Program crashed|Segmentation fault|Aborted|have itself as a dependency|ERROR: .*(pipeline|shader|uniform|binding|framebuffer)'
	bench_snapshot docs/bench/material_parity
	m_fail=""
	for method in mobile forward_plus; do
		log="$OUT/smoke_material_parity_$method.log"
		launch_watched 900 300 "$log" "$BAD_M" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/material_parity \
			--rendering-driver vulkan --rendering-method $method --resolution 480x270 --fixed-fps 30 -- --out="$OUT/smoke_material_parity_$method"
		rc=$?
		if [ $rc -ne 0 ] || grep -qE "$BAD_M" "$log" || ! grep -q '^MATERIALS done' "$log"; then
			m_fail="$m_fail $method(rc=$rc)"
		fi
	done
	bench_restore docs/bench/material_parity
	# Every shot agrees at 41 dB or more. Before: transmit and skin 18 (their shader did not compile on Mobile), aniso 34
	# (metal brushed across bent the sky's reflection the wrong way), clouds 23 (full sun past the cloud shadow map).
	cmp_out="$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_material_parity_mobile" "$OUT/smoke_material_parity_forward_plus" base aniso rim backlight coat normal height detail burley wrap toon triplanar ao emission vertex_lit transmit skin soft area projector sun_projector decal proximity clouds refraction alpha hash shadow_only fog height_fog adjust agx glow blur blur_skin blur_msaa blur_screen blur_fog --min-psnr 38)"
	echo "$cmp_out"
	echo "$cmp_out" | grep -q ' FAIL' && m_fail="$m_fail stills"
	if [ -n "$m_fail" ]; then
		result FAIL "smoke materials and light options:$m_fail (see $OUT/smoke_material_parity_*.log)"
	else
		result PASS "smoke materials and light options (38 stills against Forward+)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/pipeline_formats/project.godot ]; then
	echo "== smoke: Mobile builds a world's pipelines only for its own views (lavapipe)"
	# 24 Dec: the boot splash's transparent view and a 96 pixel helper texture made a game build every surface's
	# pipelines three times over before its first frame.
	bench_snapshot docs/bench/pipeline_formats
	log="$OUT/smoke_pipeline_formats.log"
	launch_watched 300 120 "$log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/pipeline_formats \
		--rendering-driver vulkan --rendering-method mobile --resolution 160x90 --fixed-fps 30
	# Again with MSAA on the screen only: its small views differ from it in samples as well.
	printf '[rendering]\n\nanti_aliasing/quality/msaa_3d=2\n' > docs/bench/pipeline_formats/override.cfg
	launch_watched 300 120 "$log.msaa" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/pipeline_formats \
		--rendering-driver vulkan --rendering-method mobile --resolution 160x90 --fixed-fps 30
	cat "$log.msaa" >> "$log"
	grep '^PIPELINE_FORMATS' "$log"
	bench_restore docs/bench/pipeline_formats
	if [ "$(grep -c '^PIPELINE_FORMATS done failed=0' "$log")" = 2 ] && ! grep -qE 'SCRIPT ERROR|failed to compile' "$log"; then
		result PASS "smoke pipelines per world (Mobile)"
	else
		result FAIL "smoke pipelines per world (Mobile) (see $log)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 2 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/mobile_parity/project.godot ]; then
	echo "== smoke: hair, strands, HLOD impostors, see-through cards and weather haze, Mobile against Forward+ (lavapipe)"
	bench_snapshot docs/bench/mobile_parity
	p_fail=""
	# clear: 23 Dec, Forward+ shaded see-through surfaces with the screen-space sun shadow of what is behind them (19.7 dB;
	# 49.8 fixed). haze: Mobile without volumetric fog lost most of the rain haze; the bench checks the amount itself, and
	# the pictures differ (Forward+ lights the air), so the still only has to be near.
	# plants, grass: 24 Dec, their wind from the instance state pass; the same picture with it off, where every vertex works
	# it out itself, and the pass has to have run. grass also holds --fixed-fps to one start: a launch that began a frame
	# later drew the wind 1/30 s on, 36 dB from the others (docs/ideas/boot-splash-progress.md, Fixed rate).
	# planted: 24 Dec, the leaves of trees, shrubs and bamboo planted by a field are their mesh's parts under a MultiMesh,
	# which Mobile left out: bare branches. focus: the same with the sky out of focus, which Mobile blurred over every thin
	# thing in front of it (23.5 dB).
	for subject in hair:38 strands:32 impostor:38 clear:38 haze:20 plants:36 grass:34 planted:31 focus:28; do
		name=${subject%%:*}
		for method in mobile forward_plus; do
			log="$OUT/smoke_parity_${method}_$name.log"
			launch_watched 600 300 "$log" "$FATAL_RE" "" env BERLENGA_INSTANCE_STATE_STATS=1 VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/mobile_parity \
				--rendering-driver vulkan --rendering-method $method --resolution 320x180 --fixed-fps 30 -- --subject=$name --out="$OUT/smoke_parity_${method}_$name.png"
			rc=$?
			if [ $rc -ne 0 ] || grep -qE 'SCRIPT ERROR|failed to compile' "$log" || ! grep -q '^MOBILE_PARITY done err=0' "$log"; then
				p_fail="$p_fail $method:$name(rc=$rc)"
			fi
		done
		cmp_out=$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_parity_mobile" "$OUT/smoke_parity_forward_plus" $name --min-psnr ${subject##*:})
		echo "$cmp_out"
		echo "$cmp_out" | grep -q ' PASS' || p_fail="$p_fail still_$name"
	done
	for run in plants:45 grass:45 planted:33; do
		name=${run%%:*}
		log="$OUT/smoke_parity_nostate_$name.log"
		launch_watched 600 300 "$log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/mobile_parity \
			--rendering-driver vulkan --rendering-method mobile --resolution 320x180 --fixed-fps 30 -- --subject=$name --no-state --out="$OUT/smoke_parity_nostate_$name.png"
		cmp_out=$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_parity_mobile" "$OUT/smoke_parity_nostate" $name --min-psnr ${run##*:})
		echo "$cmp_out"
		echo "$cmp_out" | grep -q ' PASS' || p_fail="$p_fail state_off_$name"
		grep -q '^INSTANCE_STATE jobs=[1-9]' "$OUT/smoke_parity_mobile_$name.log" || p_fail="$p_fail no_state_$name"
	done
	# Path traced grass, its blades' colour kept from the instance state against worked out in vertex(). 24 Dec: a merge
	# kept no bitten share from the state, so every path traced blade lost its dark base (27 dB); raster doesn't read it.
	for run in state vertex; do
		log="$OUT/smoke_parity_pt_${run}_grass.log"
		off=""; [ $run = vertex ] && off=--no-blade-state
		launch_watched 900 300 "$log" "$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/mobile_parity \
			--rendering-driver vulkan --rendering-method forward_plus --resolution 160x90 --fixed-fps 30 -- --subject=grass --path-traced --frames=8 $off --out="$OUT/smoke_parity_pt_${run}_grass.png" &
	done
	wait
	cmp_out=$(python3 tools/mobile_smoke_compare.py "$OUT/smoke_parity_pt_state" "$OUT/smoke_parity_pt_vertex" grass --min-psnr 45)
	echo "$cmp_out"
	echo "$cmp_out" | grep -q ' PASS' || p_fail="$p_fail path_traced_grass"
	bench_restore docs/bench/mobile_parity
	if [ -n "$p_fail" ]; then
		result FAIL "smoke Mobile parity:$p_fail (see $OUT/smoke_parity_*.log)"
	else
		result PASS "smoke Mobile parity (hair, strands, impostors, see-through cards, haze, plants, planted trees, also before a blurred sky, and grass as on Forward+; path traced grass the same from the state and without)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/crowds/states.tscn ]; then
	echo "== smoke: animated crowds changed while on screen, on the three renderers (lavapipe)"
	# 23 Dec: a figure with eight weights a vertex drew nothing on Forward+ and Mobile, and a playing crowd's lamp shadows
	# stood still on Compatibility. Each case compares a crowd with its end state built afresh, or with skeletons.
	BAD_C='SCRIPT ERROR|CROWD_STATE .* FAIL|Error compiling|failed to compile|Uniform set|Validation Error|Program crashed|Segmentation fault|Aborted|^ERROR:'
	bench_snapshot docs/bench/crowds
	c_fail=""
	for method in mobile forward_plus gl_compatibility; do
		log="$OUT/smoke_crowds_$method.log"
		driver=vulkan; [ "$method" = gl_compatibility ] && driver=opengl3
		launch_watched 900 300 "$log" "$BAD_C" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --audio-driver Dummy --path docs/bench/crowds \
			--rendering-driver $driver --rendering-method $method --resolution 480x270 --fixed-fps 30 states.tscn
		rc=$?
		hits=$(grep -E "$BAD_C" "$log" | sort | uniq -c | sort -rn | head -12)
		if [ $rc -ne 0 ] || [ -n "$hits" ] || ! grep -q '^CROWD_STATES done' "$log"; then
			echo "$hits"; c_fail="$c_fail $method(rc=$rc)"
		fi
	done
	bench_restore docs/bench/crowds
	if [ -n "$c_fail" ]; then
		result FAIL "smoke animated crowds:$c_fail (see $OUT/smoke_crowds_*.log)"
	else
		result PASS "smoke animated crowds ($(grep -c 'CROWD_STATE .* PASS' "$OUT/smoke_crowds_mobile.log") cases on each of the three renderers)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 3 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/raster_switches/project.godot ]; then
	echo "== smoke: raster speed-ups leave the picture alone, on against off (lavapipe)"
	# 23 Dec: kept sun shadows outlived a changed material, mesh or camera distance; the GPU culls and the visibility
	# resolve cut what a material moves out of its box; contact shadows covered open ground in an orthographic view; the
	# grass blades no cull had thinned were widened all the same; the camera cut-out's globals, set every frame, redrew
	# the kept shadow of all it cuts; no lamp reached the last pixel row of some picture heights; leaves lit from behind
	# got a contact shadow from themselves. 24 Dec: no scene here lacked ambient occlusion, so the prepass form of a view
	# that reads no normals was never drawn (no_ao); no single mesh shared its material with MultiMeshes the resolve took,
	# which were then shaded as that mesh (shared). Each scene is drawn with its switches off and on.
	r_fail=""
	# A runner's own Python has neither (the pictures are compared with them).
	python3 -c "import numpy, PIL" 2>/dev/null || python3 -m pip install --quiet numpy==2.5.5 pillow==13.0.0
	for run in "changes|sun_cache|45|--changes --shots=116,124,132,140,148,156,164,172,180,188" "cutout|sun_cache|60|--cutout --shots=100,130" "edges|clusters|60|--edges --shots=20" \
		"lifted|clusters,multimesh_culling,occlusion|50|--lifted --shots=20" "bare|contact_shadows|60|--bare --shots=20" "backlit|contact_shadows|60|--backlit --shots=20" \
		"cases|visibility_resolve,resolve_and_software,prepass_compute_raster|60|--cases --shots=20" "displaced|visibility_resolve,visibility_resolve_multimesh,prepass_compute_raster|50|--displaced --shots=20" \
		"shared|visibility_resolve,visibility_resolve_multimesh,prepass_compute_raster|50|--shared --shots=20" \
		"blades|shadow_thinning,multimesh_culling|50|--blades=small --shots=20" \
		"no_ao|visibility_resolve_multimesh,prepass_compute_raster|60|--no-ao --taa --shots=20"; do
		IFS='|' read -r name switches least bench_args <<<"$run"
		# shellcheck disable=SC2086 # the bench's arguments
		if ! VK_ICD_FILENAMES=$ICD python3 tools/raster_switches.py --godot "$GODOT" --out "$OUT/raster_$name" --jobs 2 --timeout 600 \
			--only "$switches" --min "$least" -- $bench_args; then
			r_fail="$r_fail $name"
		fi
	done
	# 24 Dec (4090): the visibility resolve needs triangle IDs, so it turned the valley's plain depth prepass into the one that
	# writes normals. Nothing read them, yet the terrain's whole material ran for them, layer over layer: 48 ms a frame. Here a
	# ground with a long fragment() and no effect that reads normals: 13 times the plain depth pass's time then, 2.6 now.
	if ! VK_ICD_FILENAMES=$ICD python3 tools/raster_switches.py --godot "$GODOT" --out "$OUT/raster_ids_only" --jobs 1 --timeout 600 --resolution 320x180 \
		--only visibility_resolve_multimesh,visibility_resolve --min 50 --most-depth-time 6 -- --no-ao --costly-ground --shots=20; then
		r_fail="$r_fail ids_only"
	fi
	if [ -n "$r_fail" ]; then
		result FAIL "smoke raster speed-ups:$r_fail (see $OUT/raster_*/)"
	else
		result PASS "smoke raster speed-ups (12 scenes the same with each speed-up on and off, no colour work in a depth pass)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 1 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/persistent_mm/project.godot ]; then
	echo "== smoke: persistent MultiMesh slots, on against off (lavapipe)"
	# 23 Dec: slots that held tet cage jobs alone never queued them again, so every caged copy left the path tracer after
	# the first frame; and an edited material never reached a kept slot. Each scene's still must match slots off exactly.
	# 23 Dec (4090): kept GPU record jobs lost their BLAS addresses when compaction moved a BLAS, with an error a job.
	# Lavapipe moves none by itself (no BLAS gets smaller): RD_BLAS_COMPACTION_MOVE_ALL forces it. Any error fails.
	# 23 Dec: mesh parts under MultiMesh records keep slots (parts), and a mesh edited in place (mixed) or a cage that lands
	# (cages) writes only its own slots again. A pause in path tracing (cages) freed the cages of slots just kept, and
	# a cage that went left the other kept slots reading its place in the shared tables: crashes.
	# Mesh instances that only moved have their slots moved in place (moving).
	# lods: mesh instances with levels of detail keep slots until the camera takes them past a switch. A level too long kept
	# barely shows at this size, so the run with slots compares every kept slot with a fresh one (RT_PERSISTENT_MISMATCH).
	# shaped: mesh instances whose vertex() makes their shape keep slots while they keep their capture; the same check.
	# parts also holds a plant traced as one BLAS (merge_plant_parts, on) against an instance a part (off): exactly, and
	# resting and swaying plants must both have been.
	# rest: grass tiles at rest, each as one BLAS against an instance a blade (grass_patches). A blade edge may round to the
	# other side of a ray; more than that is a fault, and so is a run that made no patch.
	# walk: the same tiles with blades that turn to the camera, which walks past them. 23 Dec: every step replaced every
	# tile's records, so a grass field went back to an instance a blade whenever the player moved. From "walking" to
	# "walked" no tile may, and patches must be baked anew.
	# 24 Dec (4090, the valley at a player's height): copies without colours or custom data read a word of the record
	# table nobody writes, once a tet cage was animated in the same frame (bare). The table is filled with garbage first.
	# fall: copies that move every frame, as falling leaves, entered by the GPU record pass (on) against one by one (off).
	# Picture and motion vectors must be the same to the bit, and none may be left to the CPU.
	# near: a grove whose nearest plants are captured one by one keeps its slot while they stay the nearest. 24 Dec: it was
	# written again every frame.
	# A launch each, PMM_AT_ONCE at a time: each takes up to 2 GB. 24 Dec: with all of them at once GitHub shut the runner
	# (16 GB) down here, after 100 minutes and without a word on why.
	# So the lowest free memory is printed as it falls: a runner that dies can't print it at the end.
	PMM_AT_ONCE=3
	BAD_PMM="^ERROR:|SCRIPT ERROR|SHADER ERROR|RT_PERSISTENT_MISMATCH|$FATAL_RE"
	bench_snapshot docs/bench/persistent_mm
	timeout 600 xvfb-run -a "$GODOT" --headless --path docs/bench/persistent_mm --import > "$OUT/smoke_persistent_import.log" 2>&1
	pmm_args() { # scene, off or on
		case $1 in
			rest | walk | cut | views) echo "--scene=$1 --patches=$2" ;;
			kept) echo "--scene=rest --keep=$2" ;; # What a blade's record keeps for its hits.
			parts) echo "--scene=parts --slots=$2 --plants=$2" ;;
			fall) echo "--scene=moving --fall --motion --groups=16 --gpu-records=$2" ;;
			streamed) echo "--scene=stream --slots=$2" ;; # Every slot written again and compared, which spoils the counts of stream.
			*) echo "--scene=$1 --slots=$2" ;;
		esac
	}
	( low=999999
		while sleep 1; do
			free_mb=$(awk '/^MemAvailable/ {print int($2 / 1024)}' /proc/meminfo)
			[ "$free_mb" -lt $((low - 500)) ] && low=$free_mb && echo "memory left: $low MB"
		done ) &
	memory_pid=$!
	disown $memory_pid # Not one of the launches counted and waited for below.
	p_fail=""
	for slots in off on; do
		for scene in mixed cages bare near parts lods shaped moving fall rest kept walk cut views stream streamed; do
			while [ "$(jobs -rp | wc -l)" -ge $PMM_AT_ONCE ]; do wait -n; done
			validate=0; [[ $scene =~ ^(lods|shaped|streamed)$ ]] && [ $slots = on ] && validate=1
			compare=""; [ $slots = on ] && compare="--compare=$OUT/smoke_persistent_${scene}_off.png"
			timeout 900 env VK_ICD_FILENAMES=$ICD RD_BLAS_COMPACTION_MOVE_ALL=1 BERLENGA_RT_FILL_RECORD_TABLE=1 BERLENGA_PERSISTENT_VALIDATE=$validate BERLENGA_CAGE_JOBS_VALIDATE=1 BERLENGA_TLAS_CPU_STATS=10 RT_MEM_STATS=20 xvfb-run -a "$GODOT" --path docs/bench/persistent_mm --audio-driver Dummy --rendering-driver vulkan --fixed-fps 30 --resolution 160x90 -- \
				$(pmm_args $scene $slots) --out="$OUT/smoke_persistent_${scene}_$slots.png" $compare > "$OUT/smoke_persistent_${scene}_$slots.log" 2>&1 &
		done
		wait
	done
	kill $memory_pid
	bench_restore docs/bench/persistent_mm
	for scene in mixed cages bare near parts lods shaped moving fall rest kept walk cut views stream streamed; do
		grep -hE "$BAD_PMM" "$OUT/smoke_persistent_${scene}_off.log" "$OUT/smoke_persistent_${scene}_on.log" | sort | uniq -c | sort -rn | head -4 | grep . && p_fail="$p_fail $scene:errors"
		line=$(grep -E '^PERSISTENT_MM .*differing_pixels=' "$OUT/smoke_persistent_${scene}_on.log")
		echo "${line:-$scene: no comparison}"
		if [ $scene = walk ]; then
			walked=$(sed -n '/^PERSISTENT_MM walking/,/^PERSISTENT_MM walked/p' "$OUT/smoke_persistent_walk_on.log" | grep '^RT_GRASS_PATCHES')
			if ! echo "$walked" | grep -qE 'baked [1-9]' || echo "$walked" | grep -qvE 'tiles [1-9][0-9]* with [0-9]+ blades as one instance each, tiles 0 with 0 blades'; then
				echo "$walked" | head -3; p_fail="$p_fail walk:blade by blade"
			fi
		fi
		if [ $scene = views ]; then
			# At most two bakes a tile: one that compacts it once the views have stood still, never one for the other view.
			baked=$(sed -n '/^PERSISTENT_MM watching/,/^PERSISTENT_MM watched/p' "$OUT/smoke_persistent_views_on.log" | grep -oE 'patches baked [1-9]' | wc -l)
			[ "$baked" -le 2 ] || p_fail="$p_fail views:baked for each view in turn"
		fi
		if [ $scene = near ] && { ! grep -qE '^RT_COPY_SPLIT .* split [1-9]' "$OUT/smoke_persistent_near_on.log" || ! grep '^RT_TLAS_CPU ' "$OUT/smoke_persistent_near_on.log" | tail -1 | grep -qE 'slot_kept=[1-9].* slot_written=0 frame_rows=0 '; }; then
			p_fail="$p_fail near:its plants written again each frame"
		fi
		if [ $scene = parts ] && ! grep -qE '^RT_PLANT_BLAS a frame: [1-9][0-9]* entries \([1-9]' "$OUT/smoke_persistent_parts_on.log"; then
			p_fail="$p_fail parts:no plant as one BLAS"
		fi
		if [ $scene = fall ] && ! grep '^RT_TLAS_ROWS persistent=' "$OUT/smoke_persistent_fall_on.log" | tail -1 | grep -qE 'cpu_copies_by_reason other=0 .*moving=0 '; then
			p_fail="$p_fail fall:copies entered by the CPU"
		fi
		if [ $scene = stream ]; then
			# Plots come and go each frame: the slots take places given up, and send the record jobs that changed, not all.
			sent=$(grep -oE 'rt_mm_jobs_kept=[0-9]+ rt_mm_jobs_sent=[0-9]+ ' "$OUT/smoke_persistent_stream_on.log" | tail -1)
			echo "$sent" | awk -F'[= ]' '{ ok = $2 > 0 && $4 > 0 && $4 * 4 < $2 } END { exit !ok }' || p_fail="$p_fail stream:all record jobs sent again"
			grep -qE '^PERSISTENT_MM stream .*rt_slot_entries_reused=[1-9]' "$OUT/smoke_persistent_stream_on.log" || p_fail="$p_fail stream:no freed place used again"
		fi
		if [[ $scene =~ ^(rest|walk|cut|views)$ ]]; then
			px=$(echo "$line" | grep -oE '[0-9]+$')
			[ -n "$px" ] && [ "$px" -le 16 ] && grep -qE '^RT_GRASS_PATCHES a frame: tiles [1-9]' "$OUT/smoke_persistent_${scene}_on.log" && continue
		fi
		if [[ $scene =~ ^stream(ed)?$ ]]; then
			# The structure's entries lie in another order with slots than without, probably why one pixel of 28,800 rounds one step apart
			# in Mesa 25's lavapipe, also on builds before the freed places were used again (28 Dec).
			px=$(echo "$line" | grep -oE '[0-9]+$')
			[ -n "$px" ] && [ "$px" -le 4 ] && grep -qE '^PERSISTENT_MM stream largest_step=[01]$' "$OUT/smoke_persistent_${scene}_on.log" && continue
		fi
		echo "$line" | grep -q 'differing_pixels=0$' || p_fail="$p_fail $scene:$(echo "${line:-no still}" | grep -oE 'differing_pixels=[0-9]+|no still')"
	done
	if [ -n "$p_fail" ]; then
		result FAIL "smoke persistent MultiMesh slots:$p_fail (see $OUT/smoke_persistent_*.log)"
	else
		result PASS "smoke persistent MultiMesh slots (merged, expanded, captured and tet-caged copies, both in one MultiMesh, copies without instance data, mesh parts, meshes with levels of detail, captured meshes, moved instances and BLASes: slots on = off, 0 px; moving copies from the GPU = from the CPU, motion vectors too; grass tiles as one BLAS = blade by blade, kept while the camera walks, redone after a cut, shared by two views; plots that come and go each frame: freed places used again; no errors)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/plant_pose/project.godot ]; then
	echo "== smoke: a plant that changes from its capture to its cage (lavapipe)"
	# 24 Dec: a bamboo 8 m away jumped by 5 px on the frame it changed over.
	bench_snapshot docs/bench/plant_pose
	timeout 900 env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/plant_pose --audio-driver Dummy --rendering-driver vulkan --fixed-fps 30 -- --changeover=picture --frames=8 > "$OUT/smoke_plant_changeover.log" 2>&1
	bench_restore docs/bench/plant_pose
	grep '^POSE changeover' "$OUT/smoke_plant_changeover.log"
	if grep -q '^POSE PASS' "$OUT/smoke_plant_changeover.log" && ! grep -qE "^ERROR:|SCRIPT ERROR|SHADER ERROR|$FATAL_RE" "$OUT/smoke_plant_changeover.log"; then
		result PASS "smoke plant changeover (it eases onto its cage in even steps)"
	else
		result FAIL "smoke plant changeover (see $OUT/smoke_plant_changeover.log)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/terrain_shader_smoke/project.godot ]; then
	echo "== smoke: terrain ground shader with every overlay scan and surface slot (lavapipe)"
	# 21 Dec: tm_ov_snow's call missed the scans' new relief argument; any terrain with a snow scan failed to compile, and
	# only the 4090 prep found it. Every overlay's function is now generated and called here.
	BAD_TM='SCRIPT ERROR|SHADER ERROR|Shader compilation failed|Program crashed|Segmentation fault|Aborted'
	launch_watched 600 300 "$OUT/smoke_terrain_shader.log" "$BAD_TM" "" env GALLIVM_PERF=nopt VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/terrain_shader_smoke --rendering-driver vulkan --resolution 64x64 -- --frames=5
	rc=$?
	hits=$(grep -E "$BAD_TM" "$OUT/smoke_terrain_shader.log" | sort | uniq -c | sort -rn | head -8)
	if [ $rc -ne 0 ] || [ -n "$hits" ] || ! grep -q '^TERRAIN_SHADER_SMOKE done' "$OUT/smoke_terrain_shader.log"; then
		echo "$hits"; result FAIL "smoke terrain shader overlays (rc=$rc; see $OUT/smoke_terrain_shader.log)"
	else
		result PASS "smoke terrain shader overlays (every overlay scan compiles)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/color_split/project.godot ]; then
	echo "== smoke: two materials sharing an instance's pixels, and region gates (lavapipe)"
	BAD_CS='SCRIPT ERROR|SHADER ERROR|Shader compilation failed|Program crashed|Segmentation fault|Aborted'
	cs_fail=""
	for extra in "" "--stencil" "--diced"; do
		log="$OUT/smoke_color_split$extra.log"
		launch_watched 300 200 "$log" "$BAD_CS" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/color_split --rendering-driver vulkan --resolution 160x80 -- $extra
		rc=$?
		if [ $rc -ne 0 ] || grep -qE "$BAD_CS" "$log" || ! grep -q '^COLOR_SPLIT done wrong=0' "$log"; then
			grep -E "$BAD_CS|WRONG" "$log" | head -8; cs_fail="$cs_fail color_split$extra(rc=$rc)"
		fi
	done
	if [ -n "$cs_fail" ]; then
		result FAIL "smoke color split and region gates:$cs_fail (see $OUT/smoke_color_split*.log)"
	else
		result PASS "smoke color split and region gates (each pixel drawn by its own material)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/normals_after_depth/project.godot ]; then
	echo "== smoke: normals drawn with the depth or after it (lavapipe)"
	BAD_ND='SCRIPT ERROR|SHADER ERROR|Shader compilation failed|Program crashed|Segmentation fault|Aborted'
	nd_fail=""
	for extra in "" "--msaa" "--ssao"; do
		log="$OUT/smoke_normals_after_depth$extra.log"
		launch_watched 300 200 "$log" "$BAD_ND" "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/normals_after_depth --rendering-driver vulkan --resolution 320x180 -- $extra
		rc=$?
		if [ $rc -ne 0 ] || grep -qE "$BAD_ND" "$log" || ! grep -qE '^(NORMALS_AFTER_DEPTH|SSAO_NORMALS) done same=true' "$log"; then
			grep -E "$BAD_ND|NORMALS_AFTER_DEPTH|SSAO_NORMALS" "$log" | head -8; nd_fail="$nd_fail normals_after_depth$extra(rc=$rc)"
		fi
	done
	if [ -n "$nd_fail" ]; then
		result FAIL "smoke normals after depth:$nd_fail (see $OUT/smoke_normals_after_depth*.log)"
	else
		result PASS "smoke normals after depth (same normals and picture as with the depth; ambient occlusion alone draws none)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/displaced_lod/project.godot ]; then
	echo "== smoke: displaced surfaces under the cluster LOD and the raster pages (lavapipe)"
	# The project settings turn mesh stages on for the CPU device. GALLIVM_PERF=nopt: whole draws and cluster draws then
	# rasterize alike to the bit.
	bench_snapshot docs/bench/displaced_lod
	launch_watched 600 300 "$OUT/smoke_displaced_lod.log" 'SCRIPT ERROR|SHADER ERROR|Program crashed|Segmentation fault|Aborted' "" env VK_ICD_FILENAMES=$ICD GALLIVM_PERF=nopt xvfb-run -a "$GODOT" --path docs/bench/displaced_lod \
		--rendering-driver vulkan --fixed-fps 30 --resolution 640x180
	rc=$?
	bench_restore docs/bench/displaced_lod
	if [ $rc -ne 0 ] || ! grep -q '^DISPLACED_LOD done PASS' "$OUT/smoke_displaced_lod.log"; then
		grep '^displaced_lod' "$OUT/smoke_displaced_lod.log"
		result FAIL "smoke displaced LOD (rc=$rc; see $OUT/smoke_displaced_lod.log)"
	else
		result PASS "smoke displaced LOD (raised surfaces whole, by clusters and from pages)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/leaf_cover/project.godot ]; then
	echo "== smoke: leaves drawn alike by the depth prepass and the colour passes (lavapipe)"
	bench_snapshot docs/bench/leaf_cover
	launch_watched 1200 600 "$OUT/smoke_leaf_cover.log" 'SCRIPT ERROR|SHADER ERROR|Program crashed|Segmentation fault|Aborted' "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/leaf_cover \
		--rendering-driver vulkan --fixed-fps 30 --resolution 320x320
	rc=$?
	bench_restore docs/bench/leaf_cover
	grep '^leaf_cover' "$OUT/smoke_leaf_cover.log"
	if [ $rc -ne 0 ] || ! grep -q '^LEAF_COVER done PASS' "$OUT/smoke_leaf_cover.log"; then
		result FAIL "smoke leaf cover (rc=$rc; see $OUT/smoke_leaf_cover.log)"
	else
		result PASS "smoke leaf cover (no sky through needles and leaflets, near and far)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/dice/project.godot ]; then
	echo "== smoke: diced copies of a displaced MultiMesh against dense ones (lavapipe)"
	# 144 copies, past the count the GPU cull takes: 23 Dec, the cull's list was read by record and most copies vanished.
	bench_snapshot docs/bench/dice
	d_rc=0
	for d in "coarse|--coarse" "dense|--sub=63"; do
		launch_watched 600 300 "$OUT/smoke_dice_${d%%|*}.log" 'SCRIPT ERROR|SHADER ERROR|Program crashed|Segmentation fault|Aborted' "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/dice \
			--rendering-driver vulkan --audio-driver Dummy --fixed-fps 30 --resolution 480x270 -- --mm=12 --spacing --frames=30 "${d#*|}" --out="$OUT/dice_${d%%|*}_mm.png" || d_rc=$?
	done
	bench_restore docs/bench/dice
	if [ $d_rc -eq 0 ] && python3 tools/mobile_smoke_compare.py "$OUT/dice_coarse" "$OUT/dice_dense" mm --min-psnr 28; then
		result PASS "smoke diced copies (coarse copies diced match dense ones)"
	else
		result FAIL "smoke diced copies (rc=$d_rc; see $OUT/smoke_dice_*.log, $OUT/dice_*_mm.png)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 3 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/dice/project.godot ]; then
	echo "== smoke: displacement fade, raster and path traced (lavapipe)"
	# Dicing ground whose relief spans under a pixel cost the valley frame time for nothing seen (23 Dec).
	bench_snapshot docs/bench/dice
	f_fail=""
	for d in raster pt; do
		log="$OUT/smoke_dice_fade_$d.log"
		launch_watched 900 300 "$log" 'SCRIPT ERROR|SHADER ERROR|Program crashed|Segmentation fault|Aborted' "" env VK_ICD_FILENAMES=$ICD BERLENGA_DICE_RATE_STATS=1 xvfb-run -a "$GODOT" --path docs/bench/dice \
			--rendering-driver vulkan --audio-driver Dummy --fixed-fps 30 --resolution 640x360 -- --coarse --row=30 --bound --height=0.1 --eye=1.7 --fade-check --frames=40 $([ $d = pt ] && echo --pt) --out="$OUT/dice_fade_$d.png"
		rc=$?
		# Path traced stills carry noise: on against off is judged by on against on again there.
		if [ $rc -ne 0 ] || ! python3 tools/dice_fade_gate.py "$OUT/dice_fade_$d" "$log" $([ $d = pt ] && echo --noisy); then
			f_fail="$f_fail $d(rc=$rc)"
		fi
		# An eye nearer to the ground than the relief is high, once inside the raised surface (23 Dec).
		log="$OUT/smoke_dice_over_$d.log"
		launch_watched 600 300 "$log" 'SCRIPT ERROR|SHADER ERROR|Program crashed|Segmentation fault|Aborted' "" env VK_ICD_FILENAMES=$ICD xvfb-run -a "$GODOT" --path docs/bench/dice \
			--rendering-driver vulkan --audio-driver Dummy --fixed-fps 30 --resolution 480x270 -- --coarse --bound --over=0.15 --frames=24 $([ $d = pt ] && echo --pt) --out="$OUT/dice_over_$d.png"
		rc=$?
		if [ $rc -ne 0 ] || ! grep -q OVER_CHECK "$log"; then
			f_fail="$f_fail over_$d(rc=$rc)"
		fi
	done
	bench_restore docs/bench/dice
	if [ -n "$f_fail" ]; then
		result FAIL "smoke displacement fade$f_fail (see $OUT/smoke_dice_{fade,over}_*.log, $OUT/dice_{fade,over}_*.png)"
	else
		result PASS "smoke displacement fade (far relief is not diced, near relief unchanged, the eye stays out of it)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/material_switches/project.godot ]; then
	echo "== smoke: every StandardMaterial3D switch on Forward+, Mobile and Compatibility (lavapipe)"
	BAD_S='SCRIPT ERROR|SHADER ERROR|Shader compilation failed|Error compiling|failed to compile|Program crashed|Segmentation fault|Aborted|ERROR: .*(pipeline|shader|uniform)'
	bench_snapshot docs/bench/material_switches
	s_fail=""
	for method in forward_plus mobile gl_compatibility; do
		driver=vulkan; [ "$method" = gl_compatibility ] && driver=opengl3
		log="$OUT/smoke_switches_$method.log"
		# Compatibility also compiles each material's motion vector stages, which only an XR runtime asks for (#692).
		launch_watched 600 300 "$log" "$BAD_S" "" env VK_ICD_FILENAMES=$ICD BERLENGA_GLES3_CHECK_MOTION_VECTORS=1 xvfb-run -a "$GODOT" --path docs/bench/material_switches \
			--rendering-driver $driver --rendering-method $method --resolution 160x90
		rc=$?
		hits=$(grep -E "$BAD_S" "$log" | sort | uniq -c | sort -rn | head -8)
		if [ $rc -ne 0 ] || [ -n "$hits" ] || ! grep -q '^MATERIAL_SWITCHES done' "$log"; then
			echo "$hits"; echo "last built: $(grep '^switch ' "$log" | tail -n1)"; s_fail="$s_fail $method(rc=$rc)"
		fi
	done
	bench_restore docs/bench/material_switches
	if [ -n "$s_fail" ]; then
		result FAIL "smoke material switches:$s_fail (see $OUT/smoke_switches_*.log)"
	else
		result PASS "smoke material switches ($(grep -o 'switches=[0-9]*' "$OUT/smoke_switches_forward_plus.log") on 3 renderers)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/copy_levels/project.godot ]; then
	echo "== smoke: small copies of a big mesh take their own levels of detail (lavapipe)"
	bench_snapshot docs/bench/copy_levels
	c_fail=""
	for size in built scaled; do
		log="$OUT/smoke_copy_levels_$size.log"
		launch_watched 600 300 "$log" "^ERROR:|SCRIPT ERROR|SHADER ERROR|$FATAL_RE" "" env VK_ICD_FILENAMES=$ICD BERLENGA_MM_CULL_STATS=1 xvfb-run -a "$GODOT" \
			--path docs/bench/copy_levels --audio-driver Dummy --rendering-driver vulkan --fixed-fps 30 --resolution 640x360 -- --$size
		rc=$?
		{ [ $rc -eq 0 ] && grep -q '^COPY_LEVELS done' "$log"; } || c_fail="$c_fail $size(rc=$rc)"
	done
	bench_restore docs/bench/copy_levels
	[ -z "$c_fail" ] && { python3 tools/copy_levels.py "$OUT/smoke_copy_levels_built.log" "$OUT/smoke_copy_levels_scaled.log" || c_fail=" more triangles"; }
	if [ -n "$c_fail" ]; then
		result FAIL "smoke copy levels:$c_fail (see $OUT/smoke_copy_levels_*.log)"
	else
		result PASS "smoke copy levels (small copies of a big mesh draw what the same stones built small do)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 4 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/pairing/project.godot ]; then
	echo "== smoke: moving objects paired with lights, probes and decals, against brute force (lavapipe)"
	# BERLENGA_PAIR_VALIDATE prints PAIR_MISMATCH for a pair missed or kept too long.
	BAD_PAIR="^ERROR:|SCRIPT ERROR|SHADER ERROR|$FATAL_RE"
	bench_snapshot docs/bench/pairing
	g_fail=""
	for method in forward_plus mobile; do
		log="$OUT/smoke_pairing_$method.log"
		launch_watched 600 300 "$log" "$BAD_PAIR" "" env VK_ICD_FILENAMES=$ICD BERLENGA_PAIR_VALIDATE=1 xvfb-run -a "$GODOT" --path docs/bench/pairing \
			--audio-driver Dummy --rendering-driver vulkan --rendering-method $method --fixed-fps 30 --resolution 64x36
		rc=$?
		grep -E "$BAD_PAIR" "$log" | sort | uniq -c | sort -rn | head -4
		{ [ $rc -eq 0 ] && grep -q '^PAIRING done' "$log" && grep -q '^PAIR_VALIDATE' "$log"; } || g_fail="$g_fail $method(rc=$rc)"
	done
	bench_restore docs/bench/pairing
	if [ -n "$g_fail" ]; then
		result FAIL "smoke pairing:$g_fail (see $OUT/smoke_pairing_*.log)"
	else
		result PASS "smoke pairing (every pair as brute force finds it, on 2 renderers)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 3 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/pending_hit_groups/project.godot ]; then
	echo "== smoke: surfaces whose path tracing hit group is still compiling (lavapipe)"
	# 23 Dec (4090): a coat with a shader of its own was plain white in a still taken while its hit group was linking.
	BAD_P="^ERROR:|SCRIPT ERROR|SHADER ERROR|$FATAL_RE"
	bench_snapshot docs/bench/pending_hit_groups
	h_fail=""
	# Then: fog switched off asks for another pipeline, and the frames until it is built were drawn raster (54 s there).
	for run in own all fog; do
		log="$OUT/smoke_pending_hit_groups_$run.log"
		skip=""; args="--out=$OUT/smoke_pending_hit_groups.png"
		[ $run = all ] && skip=all && args="--compare=$OUT/smoke_pending_hit_groups.png"
		[ $run = fog ] && args="--fog"
		launch_watched 900 600 "$log" "$BAD_P" "" env VK_ICD_FILENAMES=$ICD BERLENGA_RT_SKIP_HIT_GROUPS=$skip xvfb-run -a "$GODOT" --path docs/bench/pending_hit_groups \
			--audio-driver Dummy --rendering-driver vulkan --fixed-fps 30 --resolution 320x64 -- "$args"
		rc=$?
		grep '^pending_hit_groups' "$log"
		{ [ $rc -eq 0 ] && grep -q '^PENDING_HIT_GROUPS done PASS' "$log"; } || h_fail="$h_fail $run(rc=$rc)"
		[ $run = own ] || grep -q '^pending_hit_groups' "$log" || h_fail="$h_fail $run:nothing_compared"
	done
	bench_restore docs/bench/pending_hit_groups
	if [ -n "$h_fail" ]; then
		result FAIL "smoke pending hit groups:$h_fail (see $OUT/smoke_pending_hit_groups_*.log)"
	else
		result PASS "smoke pending hit groups (the stand-in keeps each surface's look, and tracing goes on when fog goes)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 2 && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/pipeline_precompile/project.godot ]; then
	echo "== smoke: a first launch builds the project's path tracing pipeline list at start-up (lavapipe)"
	BAD_L="^ERROR:|SCRIPT ERROR|SHADER ERROR|$FATAL_RE"
	bench_snapshot docs/bench/pipeline_precompile
	l_fail=""
	rm -rf "$OUT/pipeline_list"; mkdir -p "$OUT/pipeline_list"
	for run in record age first; do
		log="$OUT/smoke_pipeline_list_$run.log"
		engine_arg="--verbose"; args="--list-check"; want='^PRECOMPILE_LIST built_at_start=1 .* PASS'
		[ $run = record ] && engine_arg="--record-pathtracing-pipelines" && args="--frames=12" && want="^PT_PIPELINE recorded to .* [1-9][0-9]* variants, 2 materials"
		[ $run = age ] && args="--list-age" && want='^PRECOMPILE_LIST aged'
		# A user folder of its own for each launch: nothing recorded by the one before.
		launch_watched 900 600 "$log" "$BAD_L" "" env VK_ICD_FILENAMES=$ICD XDG_DATA_HOME="$OUT/pipeline_list/$run" xvfb-run -a "$GODOT" --path docs/bench/pipeline_precompile \
			--audio-driver Dummy --rendering-driver vulkan --resolution 160x90 $engine_arg -- --cpu=1 --materials=2 "--list=$OUT/pipeline_list/list.bin" $args
		rc=$?
		{ [ $rc -eq 0 ] && grep -qE "$want" "$log"; } || l_fail="$l_fail $run(rc=$rc)"
	done
	grep -E '^PRECOMPILE_LIST|^PT_PIPELINE project list' "$OUT/smoke_pipeline_list_first.log"
	grep -q '2 materials built at start-up, 1 no longer compile' "$OUT/smoke_pipeline_list_first.log" || l_fail="$l_fail first:outdated_shader"
	bench_restore docs/bench/pipeline_precompile
	if [ -n "$l_fail" ]; then
		result FAIL "smoke pipeline list:$l_fail (see $OUT/smoke_pipeline_list_*.log)"
	else
		result PASS "smoke pipeline list (recorded, aged, then all built before the scene needs it)"
	fi
fi

if [ $QUICK = 0 ] && [ $SMOKE = 1 ] && smoke_part 1 && [ -x "$GODOT" ] && [ -f docs/bench/grass/project.godot ]; then
	echo "== smoke: no settled frame of the meadow reads back from a rendering server on its own thread (headless)"
	# 23 Dec: 320 material_get_param() calls a frame made --render-thread separate 13 times slower than the default model.
	bench_snapshot docs/bench/grass
	# The scene runs until it is stopped: the time limit is its normal end.
	launch_watched 180 170 "$OUT/smoke_server_sync.log" "$FATAL_RE" "" env BERLENGA_SERVER_SYNC_STATS=60 "$GODOT" --headless --render-thread separate --path docs/bench/grass \
		-- --bamboo-shot --weather --wind=7,0 --day=200 --cell-table --sky-vis --realtime=0.75 --raster
	rc=$?
	bench_restore docs/bench/grass
	verdict=$(python3 tools/server_sync_check.py "$OUT/smoke_server_sync.log"); src=$?
	echo "$verdict"
	if [ $src -eq 0 ] && { [ $rc -eq 0 ] || [ $rc -eq 124 ]; }; then
		result PASS "smoke server read-backs"
	else
		result FAIL "smoke server read-backs (rc=$rc; see $OUT/smoke_server_sync.log)"
	fi
fi

if [ $QUICK = 0 ] && [ $MEMORY = 1 ] && [ -x "$GODOT" ] && [ -n "${ICD:-}" ] && [ -f docs/bench/grass/project.godot ]; then
	echo "== memory: grass path traced with RD_MEMORY_REPORT (lavapipe), growth gate"
	# Repeat failures on the 4090 (7 Dec Mega copies 41 GB, 9 Dec ray proxies, 14 Dec captured merges 700 -> 1922):
	# any category still growing after the scene settles is a cache with no bound.
	# The shot waits for every pending surface (first captures, tet cages: about 80 frames since 15 Dec, 580 before the
	# cage upload budget), then runs to --frames: 240 frames sampled every 10 give ~20 samples of the settled scene.
	# A lavapipe frame takes ~2.8 s, start-up ~250 s: ~15 min (13-24 min on CI runners). A loaded runner can take twice
	# that on the first frames (16 Dec: two timeouts, both green on a re-run), so a timeout fails only when the scene never
	# settled (pending surfaces left) or too few settled samples came: otherwise the samples taken are judged as usual.
	bench_snapshot docs/bench/grass
	# Silence 1200 s: the first PT frames took up to 521 s each on a loaded runner (16 Dec), silent while they draw.
	launch_watched 1800 1200 "$OUT/memory_grass.log" "$FATAL_RE|RD lifetime:" "" env VK_ICD_FILENAMES=$ICD RD_MEMORY_REPORT=10 RT_MEM_STATS=20 BERLENGA_TLAS_CPU_STATS=20 xvfb-run -a "$GODOT" --path docs/bench/grass --rendering-driver vulkan \
		--fixed-fps 30 --resolution 160x90 -- --wind=7,0 --spp=1 --frames=240 --out="$OUT/memory_grass.png"
	rc=$?
	bench_restore docs/bench/grass
	python3 tools/vram_gate.py "$OUT/memory_grass.log" --settle-samples 2 > "$OUT/memory_grass.gate" 2>&1
	grc=$?
	cat "$OUT/memory_grass.gate"
	# Settled samples: RD memory reports after the first RT_MEM_STATS line with no pending surface.
	settled=$(awk '/pending_surfaces=0([^0-9]|$)/{s=1} s && /^RD memory categories/{n++} END{print n+0}' "$OUT/memory_grass.log")
	last_pending=$(grep -oE 'pending_surfaces=[0-9]+' "$OUT/memory_grass.log" | tail -1)
	if [ $rc -eq 124 ] && { [ "$last_pending" != "pending_surfaces=0" ] || [ "$settled" -lt 8 ]; }; then
		result FAIL "memory grass PT (timed out at 1800 s, ${last_pending:-no RT_MEM_STATS}, $settled settled samples; see $OUT/memory_grass.log)"
	elif [ $rc -eq 124 ] && [ $grc -ne 0 ]; then
		result FAIL "memory grass PT (slow runner, stopped at 1800 s after $settled settled samples; $(grep -m1 -E 'FAIL|NO SAMPLES' "$OUT/memory_grass.gate"))"
	elif [ $rc -eq 124 ]; then
		result PASS "memory grass PT ($(grep -m1 -oE 'projected peak [0-9]+ MB' "$OUT/memory_grass.gate"), no category growing; slow runner, stopped at 1800 s after $settled settled samples)"
	elif [ $rc -ne 0 ]; then
		result FAIL "memory grass PT (rc=$rc; see $OUT/memory_grass.log)"
	elif [ $grc -ne 0 ]; then
		result FAIL "memory grass PT ($(grep -m1 -E 'FAIL|NO SAMPLES' "$OUT/memory_grass.gate"))"
	else
		result PASS "memory grass PT ($(grep -m1 -oE 'projected peak [0-9]+ MB' "$OUT/memory_grass.gate"), no category growing)"
	fi
	# The same launch's TLAS fill (docs/ideas/persistent-instances.md, stage C): steady-state rows rebuilt, instances
	# written and MultiMeshes not kept per frame against tools/tlas_cpu_budget.json. The meadow's render thread was the
	# frame's bound three times (8 Nov, 22 Dec cages, 22 Dec MultiMeshes) because a kind fell back to per-frame work.
	python3 tools/tlas_cpu_gate.py "$OUT/memory_grass.log" > "$OUT/memory_grass.tlas_gate" 2>&1
	tgrc=$?
	cat "$OUT/memory_grass.tlas_gate"
	if [ $tgrc -eq 0 ]; then
		result PASS "TLAS fill grass PT ($(grep -m1 -oE 'frame_rows max [0-9]+ \(budget [0-9]+\)' "$OUT/memory_grass.tlas_gate"))"
	elif [ $rc -eq 124 ] && [ $tgrc -eq 2 ]; then
		result FAIL "TLAS fill grass PT (timed out before a settled sample; see $OUT/memory_grass.log)"
	else
		result FAIL "TLAS fill grass PT ($(grep -m1 -E 'FAIL|NO SAMPLES' "$OUT/memory_grass.tlas_gate"))"
	fi
fi

# Bench test suites (15 Dec): the vegetation suite went red on main without anyone seeing it, so it runs here.
# Each suite prints one "<NAME>_RESULT PASS|FAIL" line and exits non-zero on a failed check.
if [ $QUICK = 0 ] && [ $TESTS = 1 ] && [ -x "$GODOT" ]; then
	CRASH='Program crashed|Segmentation fault|Aborted|double free|SCRIPT ERROR'
	# A script that fails to parse leaves the main scene without its script and Godot idles until the timeout, so
	# the launch is watched and stopped at the first parse or load error.
	SCRIPT_FAIL='Parse Error|Failed to load script|Failed parse script|Could not find type|Could not find base class'
	run_watched() { # limit_s log cmd...  (timeout puts the command in its own process group and passes a TERM to all of it)
		local limit=$1 log=$2; shift 2
		timeout -k 10 "$limit" "$@" >"$log" 2>&1 & local pid=$!
		while kill -0 $pid 2>/dev/null; do
			if grep -qE "$SCRIPT_FAIL" "$log"; then kill -TERM $pid; wait $pid 2>/dev/null; return 125; fi
			sleep 2
		done
		wait $pid
	}
	# The benches use PhysX nodes (PhysXRiver3D and friends): a binary built without physx_sdk cannot parse them.
	probe="$OUT/.class_probe.gd"
	printf 'extends SceneTree\nfunc _init():\n\tprint("HAS_PHYSX ", ClassDB.class_exists("PhysXRiver3D"))\n\tquit()\n' >"$probe"
	HAS_PHYSX=$(timeout 120 "$GODOT" --headless --script "$probe" 2>/dev/null | grep -m1 '^HAS_PHYSX' | cut -d' ' -f2)
	# BENCH_TEST: the main scene's own arguments, where they are not --test. BENCH_ENGINE: the engine's, before them.
	run_suite() { # name tag project needs_renderer [SceneTree test script, instead of the main scene's --test] [another argument beside --test]
		local name=$1 tag=$2 proj=$3 gpu=$4 script=${5:-} rc log="$OUT/test_$1.log"
		[ -f "$proj/project.godot" ] || { result SKIP "tests $name (no $proj on this tree)"; return; }
		if [ "$gpu" = 1 ] && [ -z "${ICD:-}" ]; then result SKIP "tests $name (no lavapipe)"; return; fi
		if [ "$HAS_PHYSX" != true ]; then
			result FAIL "tests $name ($GODOT has no PhysX module: build with physx_sdk=..., modules/godot_physx/misc/build_physx.py)"
			return
		fi
		echo "== tests: $name"
		bench_snapshot "$proj"
		if [ "$gpu" = 1 ] && [ -n "$script" ]; then
			run_watched 2400 "$log" env VK_ICD_FILENAMES="$ICD" xvfb-run -a "$GODOT" ${BENCH_ENGINE:-} --rendering-driver vulkan --resolution 64x64 --path "$proj" --script "$script"
		elif [ "$gpu" = 1 ]; then
			run_watched 2400 "$log" env VK_ICD_FILENAMES="$ICD" xvfb-run -a "$GODOT" ${BENCH_ENGINE:-} --path "$proj" -- ${BENCH_TEST:---test}
		elif [ -n "$script" ]; then
			run_watched 1800 "$log" "$GODOT" --headless --path "$proj" --script "$script"
		else
			run_watched 1800 "$log" "$GODOT" --headless --path "$proj" -- --test ${6:+"$6"}
		fi
		rc=$?
		bench_restore "$proj"
		local line crash
		line=$(grep -m1 "^${tag}_RESULT" "$log")
		crash=$(grep -E "$CRASH|$SCRIPT_FAIL" "$log" | sort | uniq -c | sort -rn | head -6)
		if [ $rc -ne 0 ] || [ -z "$line" ] || [ "${line#*_RESULT }" != PASS ] || [ -n "$crash" ]; then
			grep -E 'FAIL' "$log" | head -20; echo "$crash"
			local why="rc=$rc"; [ $rc = 125 ] && why="stopped at a script parse/load error"; [ $rc = 124 ] && why="timed out"
			result FAIL "tests $name ($why, ${line:-no ${tag}_RESULT line}; see $log)"
		else
			result PASS "tests $name ($(grep -cE 'PASS' "$log") checks passed)"
		fi
	}
	# A shared texture published by several systems a frame once rebuilt every plant material each frame (22 Dec):
	# steady frames must rebuild none.
	BERLENGA_FRAME_CPU_STATS=20 run_suite material_updates MATERIALS docs/bench/material_updates 1
	if [ -f "$OUT/test_material_updates.log" ]; then
		if gate=$(python3 tools/material_updates_gate.py "$OUT/test_material_updates.log"); then result PASS "$gate"; else result FAIL "$gate"; fi
	fi
	# Large materials with a new value every frame, path traced: their buffers are written again after the frames in
	# flight (24 Dec).
	BENCH_TEST="--test --pt --wide --materials=40" run_suite material_updates_pt MATERIALS docs/bench/material_updates 1
	# A drawn material given another shader during play: no long frame, and no frame with a wrong picture.
	run_suite shader_replacement SHADERSWAP docs/bench/shader_replacement 1
	# Particles stay in the picture when a temporal upscaler starts (28 Dec).
	BENCH_ENGINE="--rendering-method mobile" run_suite particles_upscaler PARTUPSCALE docs/bench/particles_upscaler 1
	# A hidden node's liquid isn't drawn, nor do its passes run (29 Dec).
	BENCH_ENGINE="--rendering-method mobile" run_suite hidden_fluid HIDDENFLUID docs/bench/hidden_fluid 1
	# Coarser maps of the light gas blocks, and a fire's light with dual paraboloid shadows, keep the picture (29 Dec).
	BERLENGA_LAVAPIPE_FP16=1 BENCH_ENGINE="--rendering-method mobile --fixed-fps 30" run_suite gas_light_maps GASMAPS docs/bench/gas_light_maps 1
	# Blended surfaces at half resolution against the picture with every pixel shaded, and no pass without them (29 Dec).
	BENCH_ENGINE="--rendering-method mobile" run_suite half_resolution HALFRES docs/bench/half_resolution 1
	# Hair lit once per strand point against hair lit at every pixel, under each kind of light (29 Dec).
	BENCH_ENGINE="--rendering-method mobile" run_suite hair_point_light HAIRPOINT docs/bench/hair_point_light 1
	# Meshes made on 32 worker threads at once, whatever this machine has (a plant set loading from the world cache):
	# unlocked shared lists crashed a start on a many-core PC that four cores never showed (23 Dec).
	run_suite worker_meshes WORKERMESH docs/bench/worker_meshes 1
	run_suite vegetation VEG docs/bench/vegetation 1
	# Surveyed trees are drawn once where the streamed ones pass to the far ones, whoever moves (24 Dec).
	BENCH_TEST="--forest --test --res=160x90" run_suite survey_forest SURVEY_FOREST docs/bench/survey_terrain 1
	BENCH_TEST="--forest --test --no-tail --res=160x90" run_suite survey_forest_no_tail SURVEY_FOREST docs/bench/survey_terrain 1
	# Streamed tiles share the ground they are placed over: every one must hold what one placement of the field puts there.
	run_suite plant_jump PLANT_JUMP docs/bench/plant_jump 0
	run_suite grass GRASS docs/bench/grass 0
	# The world's systems through their contracts, and snow: both had a red check for days with nothing running them (27 Dec).
	run_suite links LINKS docs/bench/links 0
	run_suite snow SNOW docs/bench/snow 0
	# Water in ruts, buried stones and trails: the live water and the finer near ground need a renderer.
	# The trail check times which spot holds water first, and the water is read back once a drawn frame: on a slow machine
	# eight physics steps ran a frame, both spots were first seen wet at the same one, and it failed (27 Dec). One step a frame.
	for part in puddles buried trails; do
		steady=""
		[ $part = trails ] && steady="--fixed-fps 60"
		BENCH_ENGINE="$steady" BENCH_TEST="--test=$part" run_suite ground_$part GROUND docs/bench/ground 1
	done
	run_suite mist MIST docs/bench/mist 0
	# Trees under snow, ice and avalanches: a change to the branches' stiffness on 1 December left them nearly rigid under
	# snow, and nothing ran these until 23 December.
	for load in snow glaze avalanche; do
		BENCH_TEST="--raster --storm --$load-test" run_suite trees_$load STORM docs/bench/trees 1
	done
	run_suite landscape_edits EDITS docs/bench/landscape_edits 0 edits_test.gd
	run_suite landscape_follow FOLLOW docs/bench/landscape_edits 0 follow_test.gd
	run_suite patch_tiles PATCH_TILES docs/bench/landscape_edits 1 patch_tiles_test.gd
	run_suite relief_walk RELIEF_WALK docs/bench/landscape_edits 0 relief_walk_test.gd
	run_suite kept_meshes KEPT_MESHES docs/bench/landscape_edits 0 kept_meshes_test.gd
	run_suite plain_source PLAIN_SOURCE docs/bench/landscape_edits 0 plain_source_test.gd
	run_suite landscape_quality QUALITY docs/bench/landscape_edits 0 quality_test.gd
	run_suite ground_walk WALK_CELLS docs/bench/ground 0 walk_cells_test.gd
	# Snow keeps the cliff kit's recess and hears of its changes: one it misses stays wrong for good.
	run_suite snow_recess SNOW_RECESS docs/bench/snow 0 recess_test.gd
	# A cloud born over a ridge: the base of the clouds round it follows its growth, and does not jump to its own.
	run_suite storm_base STORM_BASE docs/bench/weather 0 storm_base.gd
	# A MultiMesh's copies hand fragment() the same things path traced as in raster, whatever their records hold: without
	# colours or custom data every copy ran vertex() in the node's space (24 Dec).
	run_suite copies_varyings COPIES docs/bench/displaced_varyings 1 copies_test.gd
	run_suite hlod HLOD docs/bench/hlod 0 test.gd
	# The sky reads its cloud textures until the next ones come: one freed before that is white, clouds all over (24 Dec).
	# The same run's cover maps go up from their worker: on the main thread each landed one was a step of 1.5 to 5 ms.
	BERLENGA_SLOW_TICK_MS=1 run_suite held_textures HELD_TEXTURES docs/bench/weather 1 held_textures.gd
	if [ -f "$OUT/test_held_textures.log" ]; then
		long_steps=$(grep -cE 'WEATHER SLOW STEP.*step_cover_map' "$OUT/test_held_textures.log")
		# 13 maps land in the run: 14 or 15 such steps when the main thread wrote them, 0 to 4 since (a busy machine).
		if [ "$long_steps" -le 7 ]; then
			result PASS "cloud cover map: $long_steps physics steps over 1 ms with it"
		else
			result FAIL "cloud cover map: $long_steps physics steps over 1 ms with it (at most 7): its upload is back on the main thread"
		fi
	fi
	# The sea and its breaking lips fit an Adreno phone, which passes 28 vectors from a vertex to a pixel (25 Dec: the lips
	# needed 29 on a Galaxy S25 and were not drawn).
	BERLENGA_MAX_SHADER_VARYINGS=28 run_suite water_varyings VARYINGS docs/bench/water_surface 1 varyings_test.gd
	# On phones the sea's uniforms that keep still become constants of a second shader: it must come, hold what the scene
	# rules out, and go when a value changes. The way back to the general shader is counted in the verbose log.
	BENCH_ENGINE=--verbose run_suite water_settled SETTLED docs/bench/water_surface 1 settled_test.gd
	# A frame's physics ticks take one GPU step of a boat's wake: the same wake as a step for each.
	run_suite wake_steps WAKE docs/bench/water_surface 1 wake_steps_test.gd
	# Cloth asks about its points in runs: a collider that only a few points reach must still stop them.
	run_suite cloth_touch TOUCH docs/bench/cloth_touch 0 touch_test.gd
	# Only a frame's last step writes the drawn cloth: one that stops before it must not keep an older picture.
	run_suite cloth_stop STOP docs/bench/cloth_touch 0 stop_test.gd
	# Phones take a cloth's step in when the next begins: a sail must still be drawn on its moving mast.
	run_suite cloth_late LATE docs/bench/cloth_touch 0 late_test.gd
	# Falling leaves fly four at a time: each still falls, leans and glides as one alone was measured to.
	run_suite leaf_steps LEAVES docs/bench/leaf_steps 0 step_test.gd
	# Rivers refuse places outside their reach unsearched: none of their own water among them.
	run_suite river_reach REACH docs/bench/river 0 reach_test.gd
	# Trees a storm broke grew whole again past the wind's range (23 Dec).
	run_suite storm STORM docs/bench/trees 0 "" --storm
fi

# GPU lifetime (14 Dec): RenderingDevice prints "RD lifetime:" when a resource is queued for disposal on a frame after
# it came round and before its pending frees (freed while the frames in flight still use it; PR 503's scratch trim).
# Lavapipe completes every submit, so the launch itself never fails: only the line shows it.
if [ $QUICK = 0 ] && ls "$OUT"/*.log >/dev/null 2>&1; then
	lt=$(grep -l 'RD lifetime:' "$OUT"/*.log 2>/dev/null | xargs -r -n1 basename | tr '\n' ' ')
	if [ -n "$lt" ]; then result FAIL "GPU lifetime (RD lifetime: in $lt)"; else result PASS "GPU lifetime (no RD lifetime: line in any launch)"; fi
fi

echo; echo "== precheck summary ($(git rev-parse --short HEAD))"
printf '%s\n' "${RESULTS[@]}"
exit $FAILED
