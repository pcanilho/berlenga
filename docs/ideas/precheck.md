# Compile gate before the PC (tools/precheck.sh)

GPU time on the PC is the scarcest resource we have. Three slots in two days were lost to compile failures the cloud
never saw:

| Date | Tree | Failure | Why the cloud missed it |
| --- | --- | --- | --- |
| 8 Dec | 90df980a | Every shadow callable failed at pipeline build: shared hit code used `gl_HitTEXT`, which callables do not have | Lavapipe compiles pipelines on first draw; the scenes it drew never built the callables |
| 8 Dec | 5d1efa12 | Windows build failed: unguarded `__builtin_clz`/`__builtin_ctz` (single-pass cascades) | Linux builds with GCC/Clang, which have them; no MSVC build before the freeze |
| 9 Dec | 68052089 | Meadow crash on the 4090: every mesh-shaded depth variant failed to compile (`out gl_ClipDistance` copied into the mesh stage) | Lavapipe has no mesh shaders, so the mesh group is never enabled or compiled |
| 8 Dec | (integration) | A clean merge moved a `#if` above another branch's `#endif`; every raster vertex shader failed | Found by hand; now a check |
| 8 Dec | d90f3908 (found 9 Dec by this gate) | `RT_FLAG_IR_PASSES` (ReSTIR) and `RT_FLAG_HYBRID_GI` (RT GI tier) both bit 19: the reuse passes' variant compiled and bound the GI tier's gather | Both branches compile alone; the merge is clean; only a run with both paths shows it |
| 9 Dec | integration (PC device loss) | A clean merge kept a bare hit group slot in the GPU TLAS record job after the bounce hit groups (PR 454) made every slot `RT_SBT_RAY_TYPES` records | Lavapipe ran it without faulting; the 4090 lost the device |
| 8 Dec | f94fa851, d90f3908 | Clean merges calling functions another head renamed or made static | Found by building; clang syntax pass on changed files now |

The common cause: the cloud only compiles what the scene on screen draws, with the device's features. The PC compiles
more (mesh shading, other ray tracing stages, other feature variants), and Windows compiles with MSVC.

## What the established engines do

- **Godot 4.5+ shader baker** (2025, in this fork as `editor/export/shader_baker_export_plugin.cpp`): at export,
  walks every live `ShaderRD` version (`shaders_embedded_set`) plus the project's materials and compiles every
  *enabled* variant offline, with no draw. We reuse its walk, but compile every group and variant, enabled or not.
  [Godot docs: reducing stutter from shader compilations](https://docs.godotengine.org/en/stable/tutorials/performance/pipeline_compilations.html)
- **Unreal Engine 5** automated testing compiles shaders up front with the `CompileShadersTestBed` commandlet
  (global shaders plus chosen materials, `-TargetPlatform=...`) and then blocks on `FinishAllCompilation()` before
  rendering tests, so a compile error fails the test run, not a later frame.
  [Epic forum, "Reliable shader compilation for automated testing", 2025](https://forums.unrealengine.com/t/reliable-shader-compilation-for-automated-testing/2587612),
  [Debugging the shader compile process](https://dev.epicgames.com/documentation/unreal-engine/debugging-the-shader-compile-process-in-unreal-engine)
- **SPIR-V validation** (LunarG, Vulkanised 2026, "How to not be scared of SPIR-V"): three levels, standalone
  `spirv-val`, the validation layers at runtime, and GPU-AV. For offline checks run `spirv-val` with the right
  `--target-env`; the wrong environment is the most common mistake. Godot targets Vulkan 1.1 with SPIR-V 1.4
  (`RenderingShaderContainerFormatVulkan`), so `--target-env vulkan1.1spv1.4`.
  [slides](https://vulkan.org/user/pages/09.events/vulkanised-2026/1445-Spencer-Fricke-LunarG.pdf)
- **MSVC from Linux**: `clang-cl` accepts GCC built-ins like `__builtin_clz`, so it would not have caught 5d1efa12;
  only real MSVC does (msvc-wine runs it under Wine; a GitHub Windows runner is simpler and free for this public
  repo). [mstorsjo/msvc-wine](https://www.github.com/mstorsjo/msvc-wine)

## What the gate does

`tools/precheck.sh` (about a minute without `--godot`, ~10 min with the shader pass):

1. **Static** (seconds, also the pre-commit hooks): `check_shader_preprocessor.py` (`#if`/`#endif` pairing per stage
   section), `check_shader_allocations.py` (an `RT_FLAG_*` bit or `rt_params` slot taken by two names, or different in
   C++ and GLSL; a flag in the sample mode bits hit stages are specialized without, `RT_HIT_STAGE_FLAGS_MASK`, or hit stage
   code reading them), `check_gpu_records.py` (hit group offsets built without `RT_SBT_RAY_TYPES`; C++ structs whose
   `static_assert` size differs from the GLSL struct's std430 size), `check_rt_stage_builtins.py` (hit-only built-ins reachable from callables and the raygen's inline
   shadows), `check_msvc_builtins.py` (GCC/Clang-only `__builtin_` outside a GCC/Clang guard),
   `check_rng_order.py` (two random draws in one call's arguments or one operator's operands: C++ leaves their order to
   the compiler, so the same seed grew other plants on GCC and Clang; draw into locals first),
   `check_instance_matrix.py` (a module shader's `fragment()` or `light()` reading `MODEL_MATRIX`: in a MultiMesh it is the
   node's alone there, so each plant or rock is shaded as if never turned; take it in `vertex()` and pass a varying).
2. **clang syntax** on the C++ changed since the base, in single precision and with `-DREAL_T_IS_DOUBLE`
   (`precheck_clang.py`, flags from `compile_commands.json`).
3. **Every shader variant** (`BERLENGA_SHADER_CHECK=N`, engine side in `ShaderRD::check_all_variants()`): after N
   drawn frames of a bench project on lavapipe, every variant of every live `ShaderRD` version, including disabled
   groups (mesh shading) and every ray tracing stage, is built exactly as `_compile_variant()` builds it, compiled
   with glslang and passed through the driver's container (SPIR-V reflection: sets, bindings, push constants). No
   device objects are created. Identical sources compile once. Failures print `SHADER_CHECK FAIL <shader> variant
   <n> group <g> [defines]` with the glslang error, and the sources go to `<out>/spv/<project>/failed/`.
4. **spirv-val** on every distinct SPIR-V module from step 3.

CI (`.github/workflows/precheck.yml`) runs all of it, plus Windows, Web and Android builds, on pushes to main, to batch
branches (`claude/main-batch-*`) and to the PC integration branch. A pull request runs only step 1; its other jobs show
as skipped, which is not a pass. `pc-jobs/refresh_integration.sh` runs the gate before a tree is frozen.

Before main moves, the full check must have passed on the commit it moves to, or on the batch branch that holds it. To
start it on a branch (it shows on the branch's pull request, and a newer push to the branch cancels it):

```
gh api -X POST repos/pcanilho/berlenga/actions/workflows/precheck.yml/dispatches -f ref=<branch>
```

A branch cut before 24 Dec runs its own older workflow file, which tests main unless told otherwise: there, also pass
`-f 'inputs[ref]=<branch>'`.

Or on one commit, kept whatever is pushed later: `-f ref=main -f 'inputs[ref]=<full commit id>'`.

Why: GitHub runs about 20 of our jobs at once. On 24 Dec 11 of them were shader jobs of single pull requests, two to
three hours each, and the batch and the PC builds waited behind them. The split into a quick check per change and a full
one per batch is the usual one for a long gate, as in GitHub's merge queue and Chromium's commit queue.

## GPU lifetime check (14 Dec)

PR 503's acceleration structure scratch trim queued the old scratch on the current frame's dispose list before
`_begin_frame()` ran `_free_pending_resources(frame)`, so it was freed at once while the previous frame was still in
flight. Every 4090 path traced launch of run 1 lost the device; lavapipe never showed it, because each submit completes
before the next. A gate cannot catch this by drawing on lavapipe, so the engine checks the ordering itself:
`swap_buffers()` records how many resources the next frame's dispose lists hold when the frame index advances, and
`_begin_frame()` compares that count just before the frame's pending frees. A higher count means something queued a
resource in that window and prints `RD lifetime: N resource(s) were queued ...` (at most 8 times). This is the same
rule Vulkan's frames-in-flight model sets (a resource is destroyed only after the last submission that used it has
signalled its fence), checked at the one place the ring makes it easy to break. It costs eleven list sizes per frame.

`BERLENGA_RD_LIFETIME_SELFTEST=1` queues a 256-byte buffer in that window on frame 8, so the line must appear; the
precheck fails on any launch log with the line, and `run_batch.ps1` stops a PC launch on it. It does not see a
resource freed directly (`free_rid`, which already defers through the dispose lists) nor a host-side write into a
buffer still in flight; those stay review items.

Run 2 on the 4090 (valley VA, 14 Dec) printed the line on frame 113 for 36 resources: a real violation in the engine,
not in a lever. `_stall_for_frame()` runs the async download callbacks (`buffer_get_data_async`,
`texture_get_data_async`) after the frame's fence wait, inside the window, and a callback may free the RIDs it read back
(the sky panorama readback frees its texture, for one). Those frees went on the current frame's lists and were destroyed a few
lines later, while the frame submitted just before could still use them. Upstream Godot has the same ordering; it only
shows when a callback frees something the last frame also drew with. Fix: every dispose goes through
`_dispose_frame()`, which inside the window names the frame just submitted, so the resource is freed once that frame's
fence has signalled (the standard frames-in-flight rule: destroy after the last submission that used it). The check
stays, for any code that pushes on `frames[frame]` directly; the self-test also queues one buffer through
`_dispose_frame()` in the window and must still report exactly one resource.

## Known gaps

- Variant *text* that depends on device features the cloud lacks (SER, linear swept spheres, compute derivatives on
  the sky) is generated with the cloud's answers, so code under those `#define`s is only compiled on the PC. Next
  step: a device profile (`BERLENGA_SHADER_CHECK_PROFILE=rtx4090`) that answers `has_feature()` as the 4090 does
  during a check-only launch that never draws.
- Driver-side pipeline failures (NVIDIA register limits, ray tracing pipeline linking) need the driver; the PC
  smoke launch of BATCH-RULES.md stays.
- Push-constant size mismatches between C++ and GLSL show only at bind time; the lavapipe smoke still covers them.
- The check waits for pipeline builds already running (`get_rendering_not_ready_reasons()` pipeline/RT shader
  compile bits, up to 10 minutes) before it starts: run alongside a worker-thread path tracer build it aborted the
  process (cloth_pt on lavapipe, 9 Dec).
- Benches that live on a feature branch (rt_gi, mesh_shading, shadow_rays) show as SKIP on trees without them;
  the integration tree has them all.
- Lavapipe from Mesa 26.0 and 26.1 crashes the path tracer (SIGSEGV in JIT code, then the crash handler's
  `propagate_notification()` thread error on /root): llvmpipe takes a divergent storage buffer descriptor from lane 0
  when a branch runs with no invocation active, and lane 0's descriptor is null there. The light visibility memory's
  list claim (`lights_vis_list_slot()`) hits it with any positional light, so the shadow_rays bench crashed on main
  (13 Dec, Mesa 26.0.8 at /opt/lavapipe). Fixed upstream in Mesa 26.2 (gallivm 63b89856, "don't deref a NULL buffer
  descriptor with an empty exec mask"). The precheck refuses those versions and takes the distribution's lavapipe
  (Mesa 25.2 on Ubuntu 24.04) or `PRECHECK_ICD`.

## Memory gate (14 Dec)

Video memory overran the 4090 three times in a week, each found only on the PC: Mega Geometry copies (41 GB, 7 Dec),
ray proxies on by default (9 Dec, ~16 GB to 23.7 GB peak), and captured merged MultiMesh BLASes on the cluster stack
(14 Dec: 700 -> 1922 entries, 19 GB, 26.8 GB total). Lessons alone did not stop it, so it is a gate now.

Practice elsewhere: Unreal's Low-Level Memory Tracker tags every allocation by system, and memreport and CSV captures
of those tags are what budgets are checked against in automated runs; budgets per system, not one total.

- tools/vram_gate.py reads RD_MEMORY_REPORT blocks (and the "RD memory categories" line when the build prints it):
  FAIL when a category grows in 3 samples in a row by more than 64 MB after the scene settles (a cache with no bound),
  FAIL when the projected total passes the budget (21 GB on the 4090: render buffers scaled by pixels, acceleration
  structures by a driver factor), and the per-category meadow budget of docs/ideas/vram-budget.md as WARN until the
  memory work reaches it (--category-budgets fail then).
- precheck "memory" stage: one lavapipe launch of the grass bench path traced at 160x90 for 120 frames (~12 min). It
  catches growth in the code paths that scene runs, not scene-scale totals: the meadow PT on lavapipe is too slow
  (20 min without a first sample at 640x360) and Mesa's null-hardware layer is Intel-only (crashes on lavapipe).
- Scene-scale totals are judged where the memory is: each scene's first launch of a new build on the PC is a short
  memory smoke, judged live by the runner with the same rules, and every launch aborts on an OutOfVRAM line or a
  total over budget (pc-jobs/BATCH-RULES.md).

## Mobile renderer smoke (#613, 22 Dec)

Nothing drew with the Mobile renderer, so its breaks showed up only on a phone: `PREV_TIME` had no Mobile or
Compatibility name (every grass and plant shader failed), and the sky's radiance slice tripped the render graph (#597).
`docs/bench/mobile_smoke` draws one lit scene (sky, sun/omni/spot shadows, a decal, MultiMeshes meeting at a visibility
range, a `PREV_TIME` vertex shader) with Mobile and Forward+, shot by shot with volumetric fog, 4x MSAA, SSAO and SDFGI
(SDFGI under `GALLIVM_PERF=nopt`), and once with Compatibility. Any shader, uniform or render graph error fails it, and
`tools/mobile_smoke_compare.py` fails a Mobile still that is mostly black or under 26 dB against Forward+ (the shots
measure 28 to 37 dB; dropping the fog pass measured 21). Forward+ on the same build is the reference, so no images are
stored. Its first run also found Forward+ SDFGI missing set 1 binding 47. Left out: `Landscape3D` (the landscape bench
runs out of memory in a cloud container; a small terrain shot comes with #604's Mobile terrain work), and the iOS
compile on pull requests that touch Apple files (the `apple_check` job of release.yml waits for hosted Mac runners;
whether every such pull request should wait for one is a separate choice).
