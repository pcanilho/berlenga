# Inline shadow rays (ray queries for visibility)

Optimisation survey item 16. Shadow rays of the path tracer as inline ray queries (`VK_KHR_ray_query`,
`GLSL_EXT_ray_query`) in the shader that shades the point, instead of a nested `traceRayEXT` whose any-hit
shader runs once per candidate. No visual change is allowed, and the old path stays one switch away.

## What the newest sources say

Newest first. Where no 2024-2026 source covers a point, the older one is named as background.

- **Microsoft, DXR 1.2 Shader Execution Reordering (26 Feb 2026).** The HitObject model separates traversal
  (any-hit and intersection included) from closest-hit and miss shading, and lets closest-hit or miss be
  invoked from hit information that came from elsewhere, such as a RayQuery. Its stated motivation: "simple
  visibility rays must unnecessarily execute hit shaders in order to access basic information about the hit".
  Visibility work belongs in traversal alone. <https://devblogs.microsoft.com/directx/shader-execution-reordering/>
- **Arm, Vulkanised 2026, "Mobile Ray Tracing Demystified" (Iago Calvo Lista).** Ray queries for work with
  few hit shaders, "such as AO and shadows"; the ray tracing pipeline for many-material work. Shadow rays with
  `TerminateOnFirstHit` (42.6 % faster Bistro shadows on Mali G1); tag opaque geometry and instances.
  <https://vulkan.org/user/pages/09.events/vulkanised-2026/Mobile-Ray-Tracing-Demystified-Iago-CalvoLista-Arm.pptx.pdf>
- **NVIDIA, Path tracing optimizations in Indiana Jones: opacity micromaps (2025).** Sun shadows 0.83 to 0.71 ms
  with 4-state micromaps on shadow rays; the share of samples running an any-hit fell from 17 % to 3 %. The
  any-hit is the cost to remove. <https://developer.nvidia.com/blog/path-tracing-optimizations-in-indiana-jones-opacity-micromaps-and-compaction-of-dynamic-blass>
- **NVIDIA, Indiana Jones: SER and live state reductions (May 2025).** Live state across `traceRay` is spilled
  to memory; cutting it was one of their two big wins. A nested shadow `traceRayEXT` from a closest-hit keeps the
  whole shading state live across it. <https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/>
- **AMD, RDNA Performance Guide (current).** Stop traversing after the first hit for opaque shadows; skip
  procedural and non-opaque primitives with explicit ray flags; avoid recursion (max depth 1); best performance
  from ray tracing in compute. <https://gpuopen.com/learn/rdna-performance-guide/>
- **NVIDIA OMM SDK integration guide (current).** Unknown micro-triangle states are "determined by the AHS or
  RayQuery object as usual": micromaps work the same for inline queries.
  <https://raw.githubusercontent.com/NVIDIA-RTX/OMM/main/docs/integration_guide.md>
- **NVIDIA, Best Practices for Using NVIDIA RTX Ray Tracing (updated 2023).** Inline ray tracing suits few
  shading models; minimise live state across trace calls; an any-hit "interrupts the hardware intersection
  search"; flag geometry opaque wherever possible; inline traces do not count toward the recursion depth.
  <https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/>
- **NVIDIA, UE5.4 Raytracing Guideline (July 2024).** Masked materials cost because the any-hit interrupts
  traversal; keep non-opaque area small; OMM on the NvRTX branch.
  <https://dlss.download.nvidia.com/uebinarypackages/Documentation/UE5+Raytracing+Guideline+v5.4.pdf>
- Background (older, no newer measurement found): **Tellusim, Ray Tracing Performance Comparison (2021)**:
  pipeline and ray query within a few percent on RTX 30, ray query 46-65 % faster on RDNA 2.
  <https://tellusim.com/rt-perf/>

Named technique: **inline visibility rays**: a `rayQueryEXT` with `TerminateOnFirstHit`, candidates resolved in
the calling shader (alpha test and transmittance inline), no any-hit, no miss, no payload.

## What the fork had

- `lights_trace_shadow_ray()` (raytracing_lights_inc.glsl), called from the closest-hit for every light sample,
  traces `traceRayEXT` (or `hitObjectTraceRayEXT` with SER) with `TerminateOnFirstHit | SkipClosestHit |
  NoOpaque`. Every candidate, opaque ones included, launches the any-hit; the miss shader copies the
  accumulated transmittance. The closest-hit's state is saved and the payload swapped around the call
  (recursion depth 2).
- An approximate inline path behind `rendering/pathtracing/use_simple_shadows` (off):
  `ray_query_shadow_transmittance()`, shared with the volumetric fog. It differed from the any-hit: custom
  shaders' alpha from a `hint_alpha` texture (or none), triplanar and nearest-filtered alpha read as plain UV1,
  procedural primitives skipped (light leaked through), and its premultiplied-alpha test compared an unshifted
  blend class, so it never matched.

## Design

- `raytracing_shadow_inline_inc.glsl`: `rt_inline_shadow_transmittance()` decides every candidate exactly as
  hit group 0's any-hit decides it for a shadow ray: StandardMaterial3D alpha through
  `material_uv_channel_from_world_base_lod()` (UV1 transform, triplanar with the candidate's own
  world-to-object transform, nearest filter, base level as the any-hit reads), the instance fade, transparent
  coverage `(1 - a) * mix(1, tint, a)`, premultiplied tint, transmission and back lighting through
  `rt_material_shadow_transmittance()`, a medium's Beer-Lambert absorption on its back faces. Same thresholds
  (0.5, 1/255, 0.999, 1e-3) and the same flags (`NoOpaque | TerminateOnFirstHit`): an opaque candidate ends
  the query on its first return, where the pipeline launched an any-hit shader.
- **Pipeline fallback.** A candidate whose answer only a pipeline shader has stops the query, and the ray is
  traced as before: a non-opaque candidate of a custom shader's hit group (instance SBT offset not 0: its
  fragment() decides alpha, its own scissor threshold, TRANSMISSION or BACKLIGHT), or a procedural primitive
  (its intersection shader). The image cannot change; only those rays pay twice.
- The shader's texture state (`rt_tex_*`, the shading hit's ray cone) is saved and restored around the query.
  `raytracing_material_eval_inc.glsl` is included before the lights in the closest-hit for this.
- **Switch.** `rendering/pathtracing/inline_shadow_rays` (default on, read every frame, picks the existing
  `RT_FLAG_RAY_QUERY_SHADOWS_ENABLED` variant, so no new pipeline permutations). `use_simple_shadows` is now
  its alias. Off: every shadow ray is traced, byte-identical to before.
- **Debug only:** `BERLENGA_RT_INLINE_SHADOWS_ONLY=1` (environment, read at startup) compiles the pipeline
  fallback out: no hit shader traces a shadow ray at all, and the rays that would fall back take the old
  approximate query. For isolating hangs in nested traces (issue 432); the image changes for custom shaders.
- The fog keeps `ray_query_shadow_transmittance()` (compute pass, no pipeline to fall back to, froxel-sized
  footprint); only its premultiplied-alpha compare is fixed.
- **AO.** The path tracer has no separate AO rays (raster SSAO stays raster-only). Every visibility ray the path
  tracer casts through `lights_trace_shadow_ray()` takes the inline path: NEE in the closest-hit, the emissive
  and light-reuse visibility checks. Raygen's own calls (indirect reuse, transparent light cache) keep tracing:
  raygen has no geometry tables bound there.

## Plants stay inline: shadow callables (7 Dec)

The 4090 bamboo rerun (fd7d944c) put PT trace at 54.4 ms traced, 64.4 ms inline and 45.6 ms with
`BERLENGA_RT_INLINE_SHADOWS_ONLY=1`. Inline itself is 9 ms faster. The fallback cost all of it and more: meadow
grass writes `BACKLIGHT`, so nearly every shadow ray met a custom hit group, stopped the query and was traced
again through the pipeline.

What shipped engines do, newest first:

- Unreal Engine 5.6/5.7 MegaLights (Narkowicz and Costa, SIGGRAPH 2025 Advances, "MegaLights: Stochastic Direct
  Lighting"): inline by default "since we get better performance on current generation of consoles". A hit on an
  instance that needs material evaluation traces a "continuation" ray with any-hit enabled. They name a
  fixed-function alpha mask as ideal for inline but "not really practical" because artists write alpha in
  material graphs. That continuation is what this fork did before.
- Arm, "Reducing ray traced shadow costs for foliage with OMM" (Oct 2026, Mali G2): opacity micromaps remove
  99.9 % of non-opaque triangle hits on alpha-tested foliage, +27 % fps. They help only alpha-tested cut-outs.
  Grass and bamboo here are modelled blades whose light let through (`BACKLIGHT` x albedo) varies per point, so
  a micromap's opaque or transparent state cannot hold it.
- Microsoft D3D12 OMM in Agility SDK 1.619 with SM 6.9 `RayQuery` OMM flags (Feb 2026); Vulkan has had
  `VK_EXT_opacity_micromap` with ray queries since 2022. Same limit: 1 bit of coverage, no colour.
- NVIDIA RTX Mega Geometry foliage (GDC 2026, The Witcher 4 demo): geometric foliage in partitioned TLASes, no
  alpha test at all. It fixes acceleration-structure cost, not per-candidate shading.

The grass blade's shadow tint is its whole `fragment()` (albedo through ripeness, fire, mud, salt, frost, snow
and wetness, then `BACKLIGHT = ALBEDO * back`). No flag, table or micromap can stand in for it. The candidate
needs the material's own code, and the only Vulkan way to run per-material code from inside a ray query loop is a
callable shader (`executeCallableEXT`, allowed in closest-hit shaders).

Built (PR 444):

- The renderer gained callable shaders: `RD::SHADER_STAGE_CALLABLE`, `#[callable]` sections in ShaderRD, callable
  groups in the ray tracing pipeline (each its own cached pipeline library, after the hit group libraries) and a
  callable shader binding table kept beside each hit SBT: callable record i belongs to the hit group of hit record
  i, so the candidate's instance SBT record offset is also its callable index.
- The any-hit's body moved to `raytracing_any_hit_body_inc.glsl`. The any-hit includes it as before, and the new
  `#[callable]` stage includes the same text with the hit built-ins read from its callable data
  (`RT_OBJECT_TO_WORLD`, `RT_HIT_T` and so on) and `ignoreIntersectionEXT` turned into a result. The two cannot
  decide differently.
- Each custom hit group with its own any-hit gets its own callable compiled from that template. Hit group 0, empty
  slots and custom shaders without an any-hit get the base shader's, which is hit group 0's any-hit, as the
  pipeline gives them.
- The inline loop calls the candidate's callable with the light let through so far, takes back the new value and
  confirms or continues. Only procedural primitives (and swept-sphere hair in a custom hit group) still fall back.
- Switch: `rendering/pathtracing/inline_shadow_callables` (restart, default on). Off gives the old fallback.
- The inline loop rounds the light let through to half floats after each candidate, as the traced ray's payload
  holds it between any-hits, so every 1e-3 threshold sees the same value.
- The callable data sits at location 1. At location 0 lavapipe let it alias the closest-hit's incoming payload
  and a few forest pixels went black.

Cloud parity (lavapipe, 640x360, 16 spp, 1 bounce). The inline mode is noisier run to run on lavapipe than the
traced one, so each pair is judged against two runs of the same mode:

| pair | differing px | max | PSNR | worst 32 px tile mean bias |
| --- | --- | --- | --- | --- |
| casters `--custom` (back-lit blade added): traced vs traced | 564 | 15/255 | 71.6 dB | 0.044/255 |
| casters `--custom`: inline+callables vs inline+callables | 1444 | 18/255 | 66.9 dB | 0.028/255 |
| casters `--custom`: traced vs inline+callables | 1326 | 18/255 | 67.2 dB | 0.042/255 |
| casters `--custom`: traced vs `BERLENGA_RT_INLINE_SHADOWS_ONLY=1` (no pipeline at all) | 1577 | 18/255 | 66.7 dB | 0.034/255 |
| forest `--custom` (4000 custom back-lit cut leaves): traced vs traced | 12109 | 52/255 | 56.4 dB | 0.116/255 |
| forest `--custom`: inline vs inline | 11557 | 89/255 | 55.5 dB | 0.168/255 |
| forest `--custom`: traced vs inline+callables | 14901 | 63/255 | 53.4 dB | 0.125/255 |

The no-pipeline mode was 28.9 dB before (the old approximation on custom shaders); with callables it matches
traced, which shows the custom casters are decided inline. Forest pixels more than 30/255 apart: 2 traced vs
traced, 9 inline vs inline, 12 traced vs inline (single pixels at leaf edges, where ray query and pipeline hit
attributes differ in the last bits, as for hit group 0's own cut-outs). Lavapipe frame time on the forest:
traced 4.90 s, inline+callables 4.90 s, inline with the fallback 5.54 s (lavapipe timing only shows the
fallback's second trace, not 4090 costs).

## Risks and what the PC A/B decides

- The inline loop is compiled into every closest-hit (each custom hit group too): more code, possibly more
  registers. The 4090 Nsight trace of 22 Nov showed the closest-hit latency-bound at 76 % register file; if
  occupancy drops, the A/B shows it.
- Forests and meadows: custom leaf and grass shaders run as shadow callables. A callable costs about what an
  any-hit does; what is saved is the second traversal. Callables spill the caller's live registers around the
  call, so the A/B must compare inline+callables, inline with `inline_shadow_callables` off, and traced.
- `NO_DUPLICATE_ANY_HIT` holds for the any-hit; for ray-query candidates the Vulkan spec ties it to the same
  geometry flag. The bench compares a transparent stack pixel by pixel.

## Proof

- Cloud (lavapipe): `docs/bench/shadow_rays` (every caster kind, sun and omni) inline vs traced, pixel
  comparison; `--custom` adds the custom-shader casters that take the fallback. Lavapipe is not bit-repeatable
  run to run here, so each pair is judged against two runs of the same mode (640x360, 16 spp, 1 bounce):

  | pair | differing px | max | PSNR | worst 32 px tile mean bias |
  | --- | --- | --- | --- | --- |
  | traced vs traced (same build, two runs) | 643 | 16/255 | 69.3 dB | 0.024/255 |
  | inline vs inline | 829 | 14/255 | 70.8 dB | 0.027/255 |
  | traced vs inline | 1110 | 15/255 | 68.6 dB | 0.027/255 |
  | traced vs inline (second runs) | 1098 | 16/255 | 68.0 dB | 0.041/255 |
  | `--custom`: traced vs inline (fallback) | 1424 | 16/255 | 65.9 dB | 0.040/255 |
  | `--custom`: traced vs `BERLENGA_RT_INLINE_SHADOWS_ONLY=1` | 10031 | 219/255 | 28.9 dB | 54.4/255 |

  Inline matches traced within the renderer's own run-to-run noise. The last row is the old approximation on
  custom shaders (what `use_simple_shadows` drew before): the fallback is what keeps them exact.
- PC (4090): A/B pairs in `/mnt/project-files/fork/pc-jobs/next-batch-rayquery.md`, judged by
  `tools/perf_gate.py`.

## Opaque shadow traversal (8 Dec)

Newest source: NVIDIA, "Real-Time Path Tracing in Games: Best Practices for Performance and Scalability" (June
2026, NVIDIA-RTX/Whitepapers pt_performance_whitepaper): shadow and visibility rays should use minimal opacity
handling and skip closest-hit shading; separate opaque, alpha-tested and blended content; ask of every any-hit
whether the content can be opaque, split or converted to OMM. Arm's GPU Best Practices (ray tracing chapter) says
the same for mobile: flag geometry opaque wherever possible so traversal never returns it. Older background: Will
Usher, "Faster Shadow Rays on RTX" (2019).

What the fork did: shadow rays (traced and inline) used `NoOpaque`, because the opaque geometry flag only meant "not
alpha scissor": glass, back-lit, blended and faded surfaces carried it so camera rays skip their any-hit, yet shadow
rays must filter through them. So every shadow candidate, 9 in 10 of them plain opaque, came back to the any-hit or
the query loop to be accepted, and opacity micromaps' opaque states were turned back into "run the any-hit" on
shadow rays.

Built (setting `rendering/pathtracing/opaque_shadow_traversal`, restart, on):
- `_rt_geometry_opaque()` (render_raytracing.cpp): the geometry flag and the instance's force-opaque flag only for a
  surface that lets no light through: not alpha scissor, transparent, instance fade, transmissive, back-lit or a
  custom shader's transmitted shadow (the flags the any-hit reads).
- Shadow rays drop `NoOpaque` (`RT_SHADOW_OPACITY_RAY_FLAGS`, traced and inline, and the shadow queries of the
  lights' include); hardware accepts opaque geometry in traversal and ends the ray. The volumetric fog's queries
  keep `NoOpaque` (no define there).
- Every other ray accepts the surfaces that lost the flag at once in the any-hit (`!alpha_scissor &&
  !is_shadow_ray`), exactly as the flag did. Cost: those rays now launch an any-hit on glass, blended and back-lit
  unscissored surfaces; the A/B shows whether that matters.
- Opacity micromaps now pay off on shadow rays too (their opaque micro-triangles end the ray in traversal). A
  custom shader with a transmitted shadow bakes its opaque states as unknown-opaque.

Lavapipe, on vs off (640x360, 16 spp): casters `--custom` 69.1 dB traced / 75.6 dB inline, 0 px over 30;
forest `--custom` 56.1 / 53.2 dB, equal means. Same-mode run-to-run noise is 55-71 dB, so the image is unchanged.

## rt_opacity_albedo shaders without a callable (8 Dec)

A custom shader with `render_mode rt_opacity_albedo` (its cut-out is BaseMaterial3D's, texture_albedo.a * albedo.a
at UV1 against alpha_scissor_threshold) whose only discard is the camera cut-out, that bounds no medium and is no
swept-sphere or procedural shader gets `RT_MaterialData::shadow_opacity.albedo` (the struct grew 176 -> 192 bytes,
std430 rounds to vec4 alignment) and its threshold as fp16. The inline loop then runs hit group 0's alpha test
against that threshold instead of the shader's callable. Its back light does not matter here: a scissored surface
casts a plain shadow in the any-hit too. Bench `--scene=forest --albedo-opacity`: traced (the shader's any-hit) vs
inline 54.4 dB, equal means (noise 55-56 dB); a debug build forcing the threshold to 2 removed every leaf shadow, so
the path is taken.

## NEE out of the closest-hit: what the newest sources do (8 Dec)

- NVIDIA RTXPT (NVIDIA-RTX/RTXPT main, 2026; the reference behind the June 2026 PT best-practices whitepaper): the
  raygen traces the scatter ray (a ray query, then SER `HitObject` reorder and invoke), and the material's hit shader
  runs `PathTracer::HandleHit` (PathTracerHandleHit.hlsli), which does next event estimation there
  (PathTracerNEE.hlsli). Visibility is `Bridge::traceVisibilityRay`: an inline `RayQuery` with
  `ACCEPT_FIRST_HIT_AND_END_SEARCH`, opacity micromaps allowed and no forced non-opaque flag, non-opaque candidates
  alpha-tested in the loop, procedural primitives skipped. That is this branch's design: NEE stays in the hit shader
  and no hit shader traces.
- The whitepaper's "closest-hit returns a compact surface record, raygen integrates" is advice for material LOD and
  specialization by ray class; RTXPT itself does not move NEE out of the hit shader.
- What moving NEE out would still buy here: the hit shader never traces, so the pipeline could drop to recursion
  depth 1 and a smaller stack. With inline shadows and callables, a hit shader only traces for procedural primitives
  and swept spheres in custom hit groups; no newer source shows a measurable gain from depth 1 alone.

Decision: not built. It would rewrite the integrator (material evaluation, ReSTIR, the radiance cache and the bounce
material LOD all sit in the hit shading) for a gain the newest reference does not take. Revisit if the 4090 A/B shows
the closest-hit occupancy-bound by the inline loop (Nsight: live registers around the query).

## No shadow ray for a light sample with nothing to shadow (8 Dec)

pbrt-v4 (`PathIntegrator::SampleLd`, src/pbrt/cpu/integrators.cpp) evaluates the BSDF for the light sample first
and calls `Unoccluded()` only when `f` is non-zero; RTXPT's `ProcessLightSample` (PathTracerNEE.hlsli) skips
invalid samples. The fork traced the shadow ray first and evaluated the BRDF after, so a lamp behind the surface or
outside the material's lobe still cost a ray. Now (setting `rendering/pathtracing/shadow_ray_skip_unlit`, restart,
on) `lights_evaluate_positional` and `lights_evaluate_directional` build the unshadowed contribution first and
return 0 without a ray when it is exactly 0; the visibility memory records it as blocked, as it did for a zero
contribution, so light selection is unchanged. Bench `--lamps=N` adds N lamps among the casters, half at 5 cm. Lavapipe
on vs off: casters 68.6 dB, forest with 32 lamps 39.9 dB against 40.4 dB for two runs of the same mode, equal means.

## The raygen's own shadow rays inline (8 Dec)

RTXPT traces every visibility ray as a ray query, wherever it is cast. Here the raygen still traced its own: the light
samples of haze (every path segment when WeatherMap3D publishes `weather_haze_medium`), water and simulated gas
in-scattering, the transparent pass's light cache and light leaving subsurface scattering (`RT_LIGHTS_TRACE_SHADOWS_ONLY`).
A traced ray from the raygen spills its large live state around the call. Now (setting
`rendering/pathtracing/raygen_inline_shadows`, restart, on, with `inline_shadow_rays`) the raygen includes the hit
helpers and material evaluation and uses the same inline loop and callables; the hit built-ins the helpers name are
stubbed, since the loop passes its candidate's own. Bench `--haze`. Lavapipe casters `--custom --haze`, raygen inline
on vs off: 60.1 dB, 0 px over 30, equal means; GPU time 2470 -> 2344 ms there (CPU device, indicative only).

## Register pressure measured without a GPU: one shadow-ray site (8 Dec)

Values live across a `traceRayEXT` or `executeCallableEXT` call are spilled to the ray tracing stack and reloaded
after it; NVIDIA's Indiana Jones write-up (2025, "Path tracing optimization in Indiana Jones: SER and live state
reductions") halved `TraceMain`'s spilled bytes and gained 0.55 ms that way. To see what the shadow work does to that
before a 4090 slot: Mesa's RADV builds a device for a named AMD family with no hardware (`RADV_FORCE_FAMILY=navi31`)
and prints each stage's registers, spills and scratch (`RADV_DEBUG=shaderstats`); `tools/rt_shader_stats` compiles
the engine's own SPIR-V (dumped on lavapipe with `MESA_SPIRV_DUMP_PATH`) into one pipeline and adds each group's
stack size (`vkGetRayTracingShaderGroupStackSizeKHR`). RDNA3 figures; NVIDIA allocates differently, but code size and
values live across calls move the same way. Forest bench, `--scene=forest --custom`, base closest hit:

| build / settings | closest hit instructions | spilled VGPRs | stack (B) | raygen instructions |
| --- | --- | --- | --- | --- |
| traced shadows | 200 k | 11.8 k | 912 | 276 k |
| inline, no callables | 239 k | 16.4 k | 944 | 552 k (raygen inline) |
| inline + callables | 379 k | 29.1 k | 1168 | 959 k (raygen inline) |
| inline + callables, raygen inline off | 378 k | 29.0 k | 1168 | 276 k |
| traced, one site | 141 k | 9.6 k | 992 | |
| inline, no callables, one site | 159 k | 11.9 k | 1024 | |
| inline + callables, one site | 195 k | 13.6 k | 1248 | |

The cause: the shadow query (the ray query loop with the candidates' alpha tests, the callable and the pipeline
fallback) is one function in SPIR-V, but the driver inlines it into every caller: in the closest hit the four light
paths (single-group and per-group NEE, directional and positional) and the emissive sample, in the raygen six media
and light-cache sites. Each callable site is also a split point with its own spills.

Fix (`rendering/pathtracing/shadow_single_site`, restart, on): in the closest hit the light samples queue their
ray (origin, direction, length, mask, light opacity, the contribution if lit with 1 / pdf, the visibility scale and the
visibility-memory cell) and `shade_local_surface()` traces the queue (at most 3) in one loop, `rt_shadow_resolve()`.
Same rays and arithmetic; only the order of random numbers changes. The queue costs 80 B of stack. Lavapipe, on vs
off: casters `--custom` 63.7 dB, forest `--custom` 53.3 dB (same-mode 55-56), forest `--lamps=32` 39.4 dB (same-mode
40.4), means equal to 0.01. The raygen is not funnelled; `raygen_inline_shadows` is now OFF by default (3.5x the
raygen's code) until the 4090 shows it pays.

## Shadow rays at the end of the closest hit (8 Dec)

With one site, the shadow rays were still traced in the middle of the hit: `shade_local_surface()` resolved the queue
before the next ray was sampled, so the whole surface (HitData, MaterialResult, MaterialProperties, N, V) stayed live
across the shadow callable and every candidate's traversal. The Indiana Jones write-up's rule is to shrink what is live
across a call; the cheapest way here is to make the call last.

`rendering/pathtracing/shadow_resolve_at_end` (restart, on, needs `shadow_single_site`): `shade_local_surface()` leaves
the queue, the hit records the factor its light takes on the way into the path's radiance (throughput, and the peel
layer's alpha and sign), samples the next ray and writes the reuse records, then traces the queue and adds the result
with that factor just before packing the payload. Only the path state is live across the call. Same rays; only the
order of random numbers changes.

RADV null device (navi31), forest `--custom`, same build, switch off -> on:

| group | instructions | spilled VGPRs | scratch (B) | stack (B) |
| --- | --- | --- | --- | --- |
| base closest hit | 195.6 k -> 158.5 k | 13 326 -> 11 512 | 67 840 -> 36 096 | 1248 -> 928 |
| custom leaf closest hit | 67.4 k -> 55.0 k | 4851 -> 3455 | 62 976 -> 31 744 | 1200 -> 928 |

Raygen, any-hits and callables unchanged (same SPIR-V). Lavapipe parity, on vs off (on vs on again): forest `--custom`
53.9 dB (53.1), casters `--custom` 65.6 dB (64.2), casters `--lamps=8` 62.9 dB (62.8); means equal to 0.003.

Follow-up (8 Dec): the path state now goes into the payload before the queue is traced, and only the radiance and the
random state stay live across the shadow callable; the queue's light is added to the payload's radiance after (same
clamp and fp16 rounding, so the values are the same by construction). No switch: it is part of `shadow_resolve_at_end`.
RADV, same build with and without it:

| closest hit | instructions | spilled VGPRs | stack (B) |
| --- | --- | --- | --- |
| forest base | 155.8 k -> 154.7 k | 11 168 -> 11 009 | 928 -> 880 |
| custom leaf | 54.3 k -> 53.4 k | 3556 -> 3477 | 928 -> 880 |
| meadow terrain | 281.5 k -> 282.4 k | 25 982 -> 26 050 | 928 -> 880 |

Scratch moves by under 1 KB. With the callable taken out of the hit the stack would be 704 B: what is left across it is
the inline loop's own state. Lavapipe: terrain (grass bench `--terrain-material`) 98.7 dB; casters `--custom` 58.0 dB
(58.0 run to run); forest `--custom` 43.8-45.4 dB against 44.6 run to run, means equal.

The 176 B between that and the 704 B the hit needs without the callable is the callable's own data (164 B, held in
the caller's stack across the call), not the shadow queue or the loop: resolving one request instead of three
changes nothing. `rendering/pathtracing/shadow_call_compact` (restart, on) leaves out the inverse transform (the
callable inverts the instance's 3x4 transform itself, 48 more instructions where the shader reads it, none where it
does not) and returns the result in the flags word: 112 B. RADV, forest `--custom`, switch off -> on: base closest hit
stack 880 -> 816 B, custom leaf 880 -> 816 B, instructions and spills flat. Lavapipe, on vs off (on vs on again):
casters `--custom` 55.2-57.3 dB (57.0), forest `--custom` 43.8 dB (44.6), means equal.

## RTX 4090 meadow, 8 Dec: inline loses, default off

Frozen build 40c39c52 (whole 8 Dec package up to `shadow_resolve_at_end`), bamboo meadow PT at 0.75, same launch,
clean pair: inline 110.4 ms median vs traced 99.5. The whole gap is the PT trace pass: 72.2 vs 61.3 ms (GPU profile,
28 and 27 frames); sky, cages and DLSS equal. A second pair after a memory-state drift read 149.8 vs 91.3 (trace 103.1
vs 53.7): inline is the more sensitive to it.

Why: the meadow's casters are alpha-tested custom shaders (grass, bamboo leaves). Inline, every such candidate returns
from traversal to the closest hit, which then runs the shader's any-hit as a callable: the hit's live state (816 B
stack on RADV after the 8 Dec cuts, against 624 B for the traced variant, which saves it once per ray) goes around
each callable, per candidate. Traced, the any-hit runs from the traversal with only the payload live. NVIDIA's best
practices say the same: non-opaque candidates interrupt the hardware search, and a ray query's state costs
registers in the calling shader; the June 2026 PT whitepaper's remedy for foliage any-hit cost is OMM and a compact
alpha test, or opaque where it does not show. The 7 Dec rerun agrees: with custom shaders approximated (no
callable) inline traced 45.6 ms against 54.4.

Default now off (traced). Inline comes back when foliage tests its alpha without a callable (render_mode
rt_opacity_albedo in the grass and leaf shaders, hit group 0's test inline) and OMM is on, then re-measured.

## RTX 4090 meadow, 9 Dec: the gap grew, and why it stays

Integration a8a59ab5 (main with the minimal plant and grass any-hit pass, 8efa8349), meadow PT at 0.75, same launch:
traced 56.97 ms median, PT trace 33.26; inline 73.75, trace 50.51. All +17 ms is in the trace pass, and it grew from
+11 ms on 40c39c52 while the traced trace pass fell from 61.3 to 33.3 ms.

Counted on lavapipe (debug counters in the inline loop, forest `--custom`, 480x270): every candidate that comes back
to the loop is a custom leaf and costs one callable (27.2 M calls for 27.2 M candidates over 16 frames, 30.4 M queries;
62% of queries make at least one call). The number of shader invocations is the same as the traced any-hits: inline
does not run more alpha tests, each one costs more. Traced, the any-hit is launched by traversal with the payload and
the hit attributes live. Inline, each candidate first returns from `rayQueryProceedEXT` into the closest hit, which
then makes a callable round trip with the ray query's traversal state live around it. That is two hand-offs a
candidate instead of one. The 8 Dec any-hit cut made the work inside each test smaller for both paths, which leaves
the fixed cost a candidate as most of what remains, so the relative gap widened.

The grass cannot leave the callable. Its shadow is `BACKLIGHT = ALBEDO * back`, and ALBEDO is built in fragment() from
the blade's varyings and the fire, mud, salt, frost, snow and wetness fields. No `rt_opacity_albedo`-style
material-data test can stand for it, and OMM does not help a back-lit blade, which lets light through instead of
cutting it out. In the meadow almost every sun ray crosses grass or bamboo leaves, so any inline variant, including a
retrace through the pipeline on the first custom candidate, pays at least the traced cost.

Sources: NVIDIA, "Best Practices for Using NVIDIA RTX Ray Tracing (Updated)": a ray query's state sits in the caller's
registers, and per-hit divergent code is slow inline, so prefer DispatchRays for several shading models. Epic,
"MegaLights in Unreal Engine" (5.8 docs): alpha-masked materials need `r.MegaLights.HardwareRayTracing.EvaluateMaterialMode 1`
(the ray tracing pipeline), with a warned cost. Arm, "Reducing ray traced shadow costs for foliage with OMM" (Oct 2026):
the ray-query path does not evaluate materials, and OMM cut non-opaque hits from 8.6 M to 0.01 M on the pipeline path.
No 2025-2026 source runs foliage material any-hits from inside a ray query loop.

Decision: shadow rays stay on the pipeline (inline default off, as 8 Dec). The levers for foliage shadow cost are on
the traced path: OMM for cut-out leaves (Mega Geometry branch) and a minimal any-hit for back-lit plants (8efa8349,
done). Inline is kept for scenes whose non-opaque casters are hit group 0 or rt_opacity_albedo only.

## Next steps (not built)

0. Built (8 Dec): `RT_FLAG_SCENE_NO_SHADOW_FALLBACK` (RT_FLAGS bit 20, scene feature elision), setting
   `rendering/pathtracing/shadow_fallback_elision` (per frame, on). Set while no procedural instance exists (a counter
   on their RT state), swept spheres are off and the shadow callables are on: the inline query then answers every
   shadow ray and the traced fallback leaves the hit shaders. RADV, forest `--custom`: base closest hit 154.5 k ->
   147.6 k instructions, custom leaf 53.3 k -> 46.0 k, spills flat, stack 816 -> 832 B (the callable site still sets
   it; register allocation moved). Lavapipe on vs off: forest 45.2 dB, casters 61.3 dB (floors 44.6, 57.0).

1. If the PC A/B shows callables or the inline loop raising closest-hit register pressure: a pipeline with
   recursion depth 1 and an explicit stack size where no procedural or swept-sphere caster is in the scene.

## Automatic mode (13 Dec 2026, PT gap lever 5)

The 4090 lines say the inline loss is the callable per custom cut-out candidate (grass BACKLIGHT from fragment() state),
and that inline without any callable is faster than traced (fd7d944c bamboo inline_only 45.6 vs traced 54.4 ms PT trace,
an upper bound). RTXPT traces all visibility inline; NVIDIA's RTX best practices put inline queries first where no
any-hit is needed. So rendering/pathtracing/inline_shadow_rays_auto (default on, per frame) goes inline only in the frames
where no custom material traced in the last 30 frames needs its own shadow any-hit, and no procedural or swept-sphere
geometry exists; otherwise the rays stay traced. The window stops the choice flipping (each flip is a pipeline
variant). render_mode rt_opacity_albedo materials (TreeGenerator leaf cards) now set shadow_opacity.albedo, so they are
decided by hit group 0's alpha test in the query and do not count. The meadow (grass BACKLIGHT) stays traced; scenes
with only standard materials and albedo-cut leaves go inline. The log prints "Path tracing: shadow rays inline|traced".

Lavapipe 480x270 4 spp, shadow_rays bench: forest --albedo-opacity auto picks inline, traced vs auto 58.7 dB (7 pixels in
130k differ by more than 10/255, on cut edges), auto vs inline 94 dB; forest --custom auto stays traced (identical);
casters auto picks inline, 88 dB vs traced. Bench --shadow-rays=auto. The 4090 decides on the deer wood (TreeGenerator
leaves) and the plain casters/forest timings.

## Backlit grass inline: gathered candidates, one call per hit group (13 Dec 2026)

The meadow keeps automatic mode on traced rays because the grass's shadow is its BACKLIGHT and ALBEDO from
fragment() state (fire, mud, salt, frost, snow, wetness): only the shader can decide a candidate, so each one went to
its callable from inside the ray query loop. On the 4090 that cost two hand-offs per candidate with the query's state
and the hit shader's state kept across each call (9 Dec section above).

What others do, newest first:
- Wald 2026, "Ordered Front-to-back Any-Hit Traversal in RTX" (arXiv 2605.16697): gathering several hits per
  traversal and processing them afterwards behaves as prefetching and wins once rays meet many candidates.
- NVIDIA path tracing best practices (2026): RayQuery suits shadow rays; keep live state across calls small; keep
  any-hit work light. Nothing on callables inside a query loop.
- Assassin's Creed Shadows (SIGGRAPH 2025 Advances): alpha-tested vegetation was the costliest part; they replaced it
  with opaque triangles scaled by average opacity (half the cost, slightly biased) and keep vertex-animated grass out
  of the BVH. Not taken: Paulo's rule is no visual loss, and our grass is traced.
- NVIDIA patent US 12,333,642 (2025): shadow-map lookups stand in for alpha-tested casters. Not taken (an
  approximation, and a raster dependency in the path tracer).

Built (setting `rendering/pathtracing/inline_shadow_call_batch`, restart, int, default 2; 0 = the old per-candidate
calls): the query gathers up to N custom hit group candidates while it traverses (transform, t, primitive, barycentrics,
facing, SBT record) and calls nothing inside the loop. After the walk, a ray that an opaque caster blocked calls
nothing at all; otherwise each hit group's callable is called once for all of its gathered candidates (a bit mask in
the callable data), and the callable runs the same any-hit body on each in turn. Transmittance multiplies, so the
order does not change the shadow. A batch that fills up is decided at once in the loop and gathering starts again, so
the result stays exact and needs no pipeline fallback (shadow_fallback_elision may have compiled it out).

Cloud (lavapipe 480x270): traced vs inline at batch 0, 2 and 4 identical (max diff 0) on the shadow_rays casters
`--custom` (back-lit blade, own any-hit), forest `--custom`, and the grass bench with grass (GrassField3D, BACKLIGHT).
RADV navi31 stats, casters `--custom`, base closest hit: batch 0 52.7k instructions, scratch 32 KB, stack 848 B;
batch 2 62.3k, 62 KB, 960 B (the pipeline's largest stack stays the raygen's 992 B); batch 4 63.3k, 62 KB, 1120 B.
RADV's ray query is software traversal, so its scratch does not carry over to NVIDIA; the stack and the number of
calls do. The 4090 decides (pc-jobs/next-batch-inline-batch.md): if inline at batch 2 or 4 beats traced on the
meadow, automatic mode should stop counting backlit materials as a reason to trace.

## Automatic mode with batched calls (14 Dec 2026)

The piece the batch section left for after the 4090: `rendering/pathtracing/inline_shadow_rays_auto_batched`
(per frame, default off). With it on, automatic mode also goes inline in frames where custom shaders need their own
shadow any-hit (the meadow's backlit grass and bamboo), as long as the shadow callables are built
(`inline_shadow_callables`) and the call batch is above 0. Procedural primitives and swept spheres still keep the rays
traced, and the first frames (no traced frame counted yet) still wait. Nothing new is decided in the shaders: the
inline query with batched calls is the path the batch section proved exact, so only the choice of path moves.
Default off: the 4090 meadow decides (pc-jobs/next-batch-inline-batch.md, I4), with the same pass rule as I1-I3.

## Lavapipe crash with shadow callables (21 Dec)

The trees bench stands (`--stands --plot=0 --far=400 --spp=1`, with or without `--wind`) segfault on lavapipe (Mesa
25.2.8) on the first traced frame after the pipeline rebuild adds the materials' hit groups. The fault is in
llvmpipe's generated code, a local array read at a negative index. It needs a custom material's any-hit run as a shadow
callable from inside the ray query loop (`executeCallableEXT` in `rt_inline_shadow_transmittance()`): with
`rendering/pathtracing/inline_shadow_callables=false` the same run renders and exits, and the Vulkan validation layers
report nothing on that path. Lavapipe 25.2 keeps outgoing callable and ray payloads in the same variable mode as
locals, so across its stage-as-function calls a payload and the caller's locals can land on the same memory. Mesa
reworked exactly that on 6 Nov 2026 (MR 44523, "nir: Use a separate mode for outgoing ray payloads"; lavapipe now lowers
`nir_var_shader_call_data_out` into each stage's frame). It is in Mesa main (27.0-devel), not yet in a release, and
not yet run here on a fixed lavapipe. Not an engine fault: GPUs are unaffected.

In the cloud, run PT benches that hit custom-material casters through callables with
`rendering/pathtracing/inline_shadow_callables=false` (an `override.cfg` beside the project). The image does not
change: candidates of custom hit groups are then traced through the pipeline (see the header of
`raytracing_shadow_inline_inc.glsl`). Drop it once the cloud image ships a Mesa with MR 44523.

The same validation run found one engine spec violation, now fixed: an empty hit group (no shaders: pending slots, the
sentinel) was built as a pipeline library with no stages (VUID-VkRayTracingPipelineCreateInfoKHR-pLibraryInfo-07999).
Empty hit groups are now the link's own groups, and `raytracing_pipeline_get_shader_group_handles()` maps the caller's
group order onto the link's. Trees bench with callables off: validation clean, frame byte-identical to main.

## Leaves whose light the material tells (28 Dec 2026)

Inline rays lost in the meadow for one reason: only a blade's or a leaf's shader knew how much light it lets through, so
each candidate was handed to its callable. On the RTX 4090 (7 Dec) the bamboo meadow's trace took 54.4 ms traced, 64.4 ms
inline with that hand-off, and 45.6 ms inline without any. Since 24 Dec the material tells that light
(`thin_shadow_light_by_material`, thin-shadow-casters.md) and no shader runs at a leaf. The reason is gone, but the walk
from leaf to leaf was still traced through the pipeline, and automatic mode still counted every leaf against going inline.

What others do, newest first:
- **NVIDIA, "Real-Time Path Tracing in Games: Best Practices" (June 2026)**: visibility rays with minimal opacity handling;
  keep the state across trace calls small. **RTXPT** traces all visibility inline.
- **NVIDIA's RTX Mega Geometry forest** (HPG 2026): opaque leaves, no any-hit, at most one light ray a hit.
- **Assassin's Creed Shadows** (SIGGRAPH 2025): leaves fully opaque to its cheapest rays, scaled by their mean cover.
- **Microsoft, Shader Execution Reordering** (Feb 2026): simple visibility rays should not invoke hit shaders to read basic
  hit information.

Built (`rendering/pathtracing/inline_shadow_rays_auto_thin_casters`, on, read every frame):

- `lights_trace_thin_walk()` asks each step of its walk as a ray query (`rt_inline_shadow_query()`) while shadow rays are
  inline: thin casters stay opaque, so the hardware ends the first query at a leaf, and the shader reads that leaf's light from
  its material. Same draws, same order, same answer as the traced walk.
- The sky's visibility ray goes inline with them, under the any-hit's rules for it: else its trace alone would keep the
  pipeline's ray, and the state saved round it, in every hit shader.
- Automatic mode no longer counts a thin caster whose material tells its light. When no other material needs its own shader,
  `RT_FLAG_SCENE_NO_SHADOW_FALLBACK` leaves both the callables and the traced ray out of the hit shaders. A material that does
  need one switches the frame after it is first traced back to traced rays; in that one frame it casts a solid shadow.
- With neither left, no hit shader starts a ray, so the pipeline is built for one level of recursion instead of two and
  without callables; the driver sizes its stack by both. NVIDIA's best practices ask for the lowest depth that works.
  RADV (navi31, offline, `docs/bench/shadow_rays --scene=forest --custom --solid-blade --thin=0.1 --tells`), traced to inline:
  the blade's closest hit keeps 304 bytes of stack instead of 736, and the callable's 496 become 36. The instruction count
  rises there (38,976 to 62,571 for the ray generation shader and the hit together), because RADV writes the traversal out in
  software at each query; NVIDIA's hardware does that part, so only the 4090 can tell.
- An opaque custom material that fades in or out by distance is the one candidate left for the query then: it takes the
  fade's cover without the leaf's tint (the traced ray tints it a little).
- More kinds of leaf tell their light, as one unanswered material keeps the whole scene traced (counted in the bamboo
  meadow: 22 of 208 were left, all of them leaves blowing loose in the wind):
  - a BaseMaterial3D coloured by its vertices with a hit group of its own: the trees' cones, catkins and petals, loose leaves;
  - one with an albedo texture, which counts by its mean: the texture's last mipmap, read where the ray stops. In a field of
    textured cards the picture's mean stays within 0.2 % of the one with the material's shader (`docs/bench/shadow_rays
    --scene=forest --leaf-material --told=0|1`). Mipmaps averaged in sRGB, as `Image.generate_mipmaps()` does, make it darker
    where the texture has strong contrast (a checker of two saturated colours: 1.5 %);
  - brighter ones than a quarter of the light, pale leaves of trees (beech, bright autumn crowns) among them, that
    thin-shadow-casters.md left out because a small share of filtering rays made them noisy, which no longer applies.
- GrassField3D's simple sward (the far shell and the stand-ins rays meet for far blades) was a cut-out everywhere, for the
  bare patches of dry or frozen ground, and that alone kept the bamboo meadow traced after all 208 leaves told their light. Its
  shader has the cut now only where ground can be bare (`WorldContracts::ground_can_be_bare()`: the climate's rain, July at the
  sward's highest point, a frost map shown). Elsewhere the bare share is exactly 0, so the picture is the same.
- A blended or refracting surface asks its shader even if it is back-lit: its light is not all its shadow
  (`CustomShaderEntry::whole_surface`). Taken as told, a field of half transparent leaves came out 12 % darker; asking
  again it differs in 0 pixels from the traced picture (`--leaf-material --half`).
- Still asking their shader: cut-out leaves, water spray, and a BaseMaterial3D with a backlight texture (the simple crowns of
  far trees, climbers' leaves).

`PERF_FEATURES` prints `rt_inline_shadows`; the log says how many materials still need their own shader and how many tell.

Pictures, inline against traced, lavapipe, 480x270, `pathtracing/radiance_cache=false`: a field of blades and one of textured
leaves differ in 0 of 129,600 pixels. With the radiance cache on, inline against traced differs in 85 pixels and traced
against traced in 61, so the cache makes that difference.

Measured on the RTX 4090 before this change (28 Dec 2026, editor of v0.1.1, bamboo meadow, 1920x1080 to 2560x1440, the trace's
own time a frame, median of 50, spread 0.1 to 0.2 ms, each pair in one launch):

| | ms |
|---|---|
| As shipped | 12.25 |
| `thin_shadow_light_by_material` off (a tenth of the rays run the leaves' shaders) | 11.50 |
| The walk's code present, nearly every ray stops at its first leaf | 11.33 |
| The same without the walk's code | 10.24, 10.41, 10.50, 10.47 |
| The same, asked by an inline query (sky ray still traced) | 9.88, 10.08 |
| No shadow rays from surfaces for the sun | 7.96, 7.82 |
| No sun | 5.91 |

- The sun costs 6.3 ms: its shadow rays 4.3, the rest of its light 2.0.
- The traced walk costs 1.0 ms by its code alone, whatever the rays do: a trace inside a loop, with the hit's state kept
  round it. That makes `thin_shadow_light_by_material` 0.75 ms slower than the shaders it replaced, in this scene.
- The valley the same day (the card at its base clock, so read the pairs only), `thin_shadow_light_by_material` on and off in
  turn: a slope with plants 33.94, 34.48 and 33.27, 33.00, so the walk costs 1 ms of 34 there too; the high view 34.97, 35.06
  and 35.25, 35.04, no difference. No scene has shown a gain from the traced walk.
- An inline query alone wins 0.45 ms. We had set 1 ms as the mark for building this, and that mark was missed. What it does to the
  1.0 ms of the walk is not known, since no row had the walk as a query. So the 4090 decides between three: walk inline, walk
  traced, no walk (`thin_shadow_light_by_material` off). The fastest becomes the default.

Measured with it (28 Dec 2026, RTX 4090 at 2,775 MHz, same meadow and size, the trace's own time a frame, median, in turn in one
launch; the leaves' own shaders in a launch of their own right after):

| | ms |
|---|---|
| The walk as a query (this change) | 9.31, 9.39 |
| The leaves' own shaders, traced | 10.36, 10.34 |
| The walk, traced | 10.86, 11.18 |

- The query wins 1.6 ms over the traced walk and 1.0 ms over the shaders, so it stays on. The 1.0 ms the walk cost was the
  trace inside the loop, not the loop.
- The slope of the valley still traces: some twenty of its materials ask their shader for the light.
- Without the haze's scattered light the same trace takes 7.63 and 7.67 ms against 9.47 and 9.38: 1.75 ms. See "Above everything"
  in docs/ideas/pt-light-ray-cost.md.
