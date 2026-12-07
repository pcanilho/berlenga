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

## Risks and what the PC A/B decides

- The inline loop is compiled into every closest-hit (each custom hit group too): more code, possibly more
  registers. The 4090 Nsight trace of 22 Nov showed the closest-hit latency-bound at 76 % register file; if
  occupancy drops, the A/B shows it.
- Forests: TreeGenerator leaf shaders are custom hit groups with alpha scissor, so their shadow rays fall back
  until the `rt_opacity_albedo` render mode (Mega Geometry branch) lands. With it, those hit groups' alpha is
  BaseMaterial3D's own and can be decided inline: add them to the inline set then.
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

## Next steps (not built)

1. Custom hit groups with `rt_opacity_albedo` decided inline (after the Mega Geometry branch merges).
2. Opaque traversal: mark transmissive, back-lit, transparent and faded surfaces non-opaque in the BLAS and TLAS
   and drop `NoOpaque` from shadow rays, so opaque micro-triangles of 4-state micromaps skip the candidate
   return as well (Indiana Jones' shadow-ray gain). Touches camera rays (those surfaces would run the any-hit
   there), so it needs its own A/B.
3. Next event estimation moved out of the closest-hit into raygen, so no hit shader traces: recursion depth 1
   (AMD) and no live state across a nested trace (NVIDIA).
