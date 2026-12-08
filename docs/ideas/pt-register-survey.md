# Path tracer register, spill and stack survey (8 Dec 2026)

What every shader of the path tracer costs in registers, spills, scratch and ray tracing stack, measured in the
cloud without a GPU, so owners can see where live state piles up before a 4090 slot.

## Why it matters

Values live across a `traceRayEXT` or `executeCallableEXT` call are saved to the ray tracing stack and reloaded
after it. A big live state costs memory traffic at every call, and with shader execution reordering it also has to
move with the thread. NVIDIA's write-up on Indiana Jones and the Great Circle (2025, "Path tracing optimization in
Indiana Jones: SER and live state reductions") cut `TraceMain`'s spilled bytes from 222 to 84 and its time from 3.63
to 3.08 ms on an RTX 5080, mostly by shrinking what stays live across `traceRay` (fp16 where it holds, a loop made a
branch). Code size matters too: every inlined copy of a helper adds registers that stay allocated for the whole shader.

## Method

- Mesa's RADV builds a device for a named AMD family with no hardware (`RADV_FORCE_FAMILY=navi31`, RDNA3), and
  `RADV_DEBUG=shaderstats` prints each compiled stage's VGPRs, SGPRs, spilled registers, scratch and instructions.
- The engine's own SPIR-V is dumped while lavapipe runs a bench (`MESA_SPIRV_DUMP_PATH=DIR`).
  `tools/rt_shader_stats/classify.py DIR` lists the modules by stage in creation order.
- `tools/rt_shader_stats` builds one ray tracing pipeline from them: raygen, miss, one hit group, and that group's
  shadow callable. It prints each group's stack size (`vkGetRayTracingShaderGroupStackSizeKHR`). `comp FILE` builds
  one compute pipeline.
- RADV turns each stage into a function. Its "Intersection Shader" is the traversal shader with the pipeline's
  any-hit code inlined. NVIDIA allocates registers differently, so read the numbers relative to each other: code
  size and live state move the same way on both.
- Build: integration `claude/project-thread-5rqhmq` at 6418ed84. That includes shadow callables, opaque traversal
  and the single shadow site (cd13f994).
- Scenes:
  - Grass bench meadow, `--terrain-material`: TerrainMaterial3D, two grass wind shaders, GrassField3D's blades.
  - The same with every light/indirect reuse setting on. The shaders are identical, because ReSTIR is switched per
    frame, not compiled out.
  - Shadow rays bench, `--scene=forest --custom`.
- Water hit groups are missing: the cloud build has no PhysX module, and water shaders live in it.

## Results, worst first

Ray tracing stages (one pipeline each: raygen + miss + that hit group). "Traversal" is RADV's intersection
function, which carries every any-hit inlined.

| Shader | Instructions | Spilled VGPRs | Spilled SGPRs | Scratch (B) | Stack (B) | Owner |
| --- | --- | --- | --- | --- | --- | --- |
| Raygen, meadow | 322 k | 19.5 k | 2.0 k | 74 240 | 1024 | path tracer core (ReSTIR, media, light cache all inlined) |
| Raygen, forest | 305 k | 18.2 k | 1.7 k | 74 752 | 1024 | same |
| Closest hit, TerrainMaterial3D | 311 k | 28.1 k | 3.9 k | 77 312 | 1248 | terrain / VT |
| Traversal with TerrainMaterial3D's any-hit | 133 k | 3.7 k | 13 | 20 224 | | fixed below |
| Shadow callable, TerrainMaterial3D | 126 k | 2.3 k | 0 | 9 728 | | fixed below |
| Closest hit, base (StandardMaterial3D), meadow | 216 k | 15.1 k | 1.2 k | 83 712 | 1312 | path tracer core |
| Closest hit, base, forest | 196 k | 13.3 k | 1.0 k | 67 840 | 1248 | path tracer core |
| Closest hit, grass wind shader A / B | 104 k / 107 k | 8.3 k / 8.8 k | 1.1 k | 75 264 | 1232 | vegetation |
| Closest hit, GrassField3D blades | 104 k | 7.6 k | 1.2 k | 77 312 | 1248 | vegetation |
| Closest hit, forest custom leaf | 67 k | 4.9 k | 0.7 k | 62 976 | 1200 | bench shader |
| Traversal with grass any-hits | 15-16 k | 0.5-0.6 k | 6 | 15 616-16 128 | | vegetation (alpha cut, needed) |
| Shadow callables, grass | 11-13 k | 0-139 | 0 | 0-5 632 | | vegetation |
| Miss | 0.6 k | 0 | 0 | 0 | | |

Compute passes (199 distinct compute shaders in the meadow run). All are light except two:

| Shader | VGPRs | Spilled VGPRs | Scratch (B) | Instructions | Owner |
| --- | --- | --- | --- | --- | --- |
| raytracing_dice.glsl, MODE_EMIT (tessellated displacement, off by default) | 256 | 4 | 79 360 | 8.5 k | Mega Geometry (fix in progress) |
| multimesh_cull.glsl (identified by sets 0-2 and 64-wide groups) | 48 | 0 | 19 456 | 0.9 k | GPU-driven plants |
| tet_cage_transforms.glsl, for reference | 48 | 0 | 0 | | cage LOD |
| next worst: 180 VGPRs, no scratch | | | | | |

## Findings

1. **The ground ran an any-hit on every ray. Fixed behind `ignore_raster_only_discards`.**
   - TerrainMaterial3D guards its camera cut-out with `!IN_SHADOW_PASS && !IN_BAKE_PASS && ...`. The exact-text
     test that recognises BaseMaterial3D's cut-out (`MaterialStorage::shader_discards_only_for_camera_cutout`) does
     not match that form. Its side-page bake also discards inside `if (IN_BAKE_PASS && ...)`.
   - So the path tracer took the ground for alpha-tested. Its hit group got its own any-hit (the whole material:
     133 k instructions in traversal) and its own shadow callable (126 k). With opaque traversal, an alpha-tested
     surface is non-opaque, so every ray that met the ground ran that any-hit, and every inline shadow ray called
     the callable.
   - Neither discard can fire in the path tracer: IN_BAKE_PASS is renamed `false` there, and the raygen does the
     camera cut-out by starting camera rays past the cut.
   - `SceneShaderRaytracing::_discards_only_raster_passes()` now accepts discards under an `if` whose condition is a
     conjunction with `IN_BAKE_PASS` or a `camera_cutout_discard(` call. Setting
     `rendering/pathtracing/ignore_raster_only_discards` (restart, on).
   - With it, the ground uses the base any-hit and callable (3 k and 2.4 k instructions), and its geometry is opaque,
     so neither runs. Dump verified: TerrainMaterial3D's hit group carries no own any-hit or callable.
2. **The raygen is the largest shader:** 322 k instructions, 19.5 k spilled VGPRs and 74 KB scratch. It inlines
   the whole path loop with ReSTIR DI/GI reservoirs, media, the light cache and the radiance cache. Per Indiana Jones:
   list what stays live across its `traceRayEXT` calls and shrink it (fp16 throughput and radiance, packed
   direction, 16-bit counters), and check for loops that always run once. Owner: path tracer core / ReSTIR.
   `raygen_inline_shadows` (off since cd13f994) would triple it.
   Follow-up (8 Dec, meadow raygen with the engine's real flags 0x40006, RADV):
   - `raygen_single_volume_light` (branch claude/raygen-single-volume-light-1796735938, 59eb600f): the gas, haze and
     water light samples share one call site; 316 k -> 269 k instructions, 17.3 k -> 13.2 k spills. Haze parity on
     the weather bench shafts view: on, on again and off are the same image at 1 spp.
   - The 928 B stack is not set by one trace. Taking out the light sample's shadow traces gives 784 B, the medium
     probe 848 B, the main bounce trace 912 B: about 900 B is live across every trace in the path loop, so only
     smaller loop state lowers it.
   - The largest block is the radiance cache's training records (4 keys, 4 fp32 radiances, 4 fp16 throughputs):
     96 B of stack, 5 k spills, 30 k instructions. Constant-index arrays (a shift register as SHaRC keeps them)
     change nothing on RADV. SHaRC itself keeps no radiance per record: it adds each hit's light into every earlier
     record's cell at once (SharcUpdateHit). That would save 48 B but trades one write per record for one per hit
     and record, with the clamp and the dithered rounding per part, so the cache changes. Not built.
   - Haze free flight before the trace (as `medium_free_flight_first` does for water) would skip the surface the haze
     replaces. With 40 km dry visibility at 95% humidity (sigma about 2.8e-4 per metre) a 100 m bounce segment
     scatters under 3% of the time: not worth the change.
   - The reuse passes, the light cache and ReSTIR fold away under the specialization constants: flags 0x0, 0x6,
     0x40002, 0x40004 and 0x40006 all give 928 B.
3. **TerrainMaterial3D's closest hit is the largest hit shader:** 311 k instructions, 28 k spills, twice the base
   material. The biplanar layers and the VT and side-page paths are all inlined. Candidates: a cheaper bounce path
   (the RAY_PATH_FOOTPRINT bounce LOD already fades the detail; past the first diffuse bounce the layers could
   collapse to the VT page or the mean colour), and fewer texture paths live at once. Owner: terrain VT.
   Follow-up (8 Dec, meadow `--terrain-material`, RADV):
   - `shadow_resolve_at_end` takes the surface and material out of what is live across the shadow callable: terrain
     closest hit 311 k -> 289 k instructions, 28.1 k -> 26.2 k spills, scratch 77 -> 39 KB, stack 1248 -> 928 B.
     Parity 88.9 dB. Nothing else in the terrain hit is live across a call.
   - What is left is register pressure inside the material itself, not live state. Taking out the per-pixel layer
     blend (the path a pixel takes when no VT page serves it) drops the hit from 20.9 k to 12.1 k spills (figures on
     a SPIR-V round trip through spirv-cross, which reads about 20% lower than the engine's own module). It shares
     one register allocation with the VT path, so a pixel that reads its page pays for the blend's registers too.
   - Tried and dropped: a varyings-only copy of vertex() for captured hits (the relief and wind displacement whose
     result the capture puts back). Captured-only it saves 10% of instructions and 2.1 k spills, but captured-ness
     is per surface at run time, so both copies stay in the shader and it grew (289 k -> 304 k). It pays only with
     the captured state known per hit group, which is a hit-group layout change.
4. **The displacement dicer's emit pass uses 256 VGPRs and 79 KB scratch per wave.** That is
   `raytracing_dice.glsl` in MODE_EMIT (tessellated displacement, off by default). The Mega Geometry thread is
   fixing it. The first version of this survey named the tet cage shader: the dump has no shader names and both
   have the same binding count. `tet_cage_transforms.glsl` uses 48 VGPRs and no scratch.
5. **The stack is 1.0-1.3 KB per thread everywhere.** The deepest groups are the base closest hit (1312 B in the
   meadow) and the terrain (1248 B). The single shadow site added 80 B; the shadow queue could pack to about 52 B
   if the 4090 shows stack pressure. `shadow_resolve_at_end` (8 Dec) traces the queue after the next ray is sampled,
   so the surface and material are no longer live across the shadow callable: forest base closest hit stack 1248 ->
   928 B, scratch 68 -> 36 KB (docs/ideas/inline-shadow-rays.md).
   Packing the payload before the queue is traced (8 Dec) takes every closest hit from 928 to 880 B. The shadow
   callable inside the inline loop sets that figure: without it the hit needs 704 B.
   `shadow_call_compact` (8 Dec) shrinks the callable's data from 164 to 112 B: 880 -> 816 B.

Parity (lavapipe, grass bench `--terrain-material`, GRASS_DIAG=nofog,nograss, `--fixed-fps 30`, 4 spp): switch on vs off
61.7 dB, 1 px over 30, means equal; on vs on again 61.7 dB (the noise floor). With grass the stills differ run to run
(wind, BLAS budget), so they are no test.

## How to repeat

```
MESA_SPIRV_DUMP_PATH=/tmp/sv/NAME godot --path docs/bench/grass -- --terrain-material --spp=2 --frames=6
python3 tools/rt_shader_stats/classify.py /tmp/sv/NAME        # find rgen, miss and each group's chit/ahit/call
gcc -O1 -o /tmp/rt_shader_stats tools/rt_shader_stats/rt_shader_stats.c thirdparty/spirv-reflect/spirv_reflect.c \
	-Ithirdparty/vulkan/include -Ithirdparty/spirv-reflect -Ithirdparty/spirv-headers/include/spirv/unified1 -ldl
tools/rt_shader_stats/run.sh /tmp/sv/NAME rgen R.spirv miss M.spirv hit C.spirv A.spirv call K.spirv
tools/rt_shader_stats/run.sh /tmp/sv/NAME comp X.spirv
```
The grass bench needs PhysXRiver3D through `ClassDB.instantiate` in a /tmp copy when the build has no PhysX.
