# Raster plus selective ray tracing: the ray-traced GI tier

Design note, 8 Dec 2026, written before the code. The quality ladder has two ends today: full path tracing (Ultra)
and raster with screen-space effects (SSAO, SSIL, SSR) and baked or voxel GI. Shipped open-world games of 2025-2026 run
a third tier between them: **raster primary visibility and direct light, one ray-traced diffuse ray at quarter
resolution, and a world-space radiance cache or probe volume that ends those rays**. This note names that technique
from the newest sources, maps it onto what the fork already has, and sets the build order. Target: 60 fps on the 4090
with no visual loss against raster, and as close to the path-traced frame as the budget allows.

## Latest sources (newest first)

- **Call of Duty: Modern Warfare 4, "Variable Rate Ray Tracing"** (Olejnik, Activision Infinity Ward, SIGGRAPH 2026
  Advances). Each pixel asks for a fractional ray rate (its probability of being traced, thresholded with blue noise):
  more where history is invalid (disocclusion, temporal gradients from a low-resolution prepass), fewer once variance
  has settled, with a global balancer that holds an average rays-per-pixel budget (a 1.5 slider in the talk) and a
  centre-weighted ring priority. Earlier RT ran at quarter resolution (1440p down to 720p); VRRT pushes busy regions
  to 360p. RTGI is planned as "a hybrid RTGI-baked solution", 60 Hz quality and 120 Hz performance modes.
  https://advances.realtimerendering.com/s2026/index.html
- **EA SEED, "ORCA: Online Radiance Cache Acceleration"** (Greenberg, SIGGRAPH 2026 Advances): a radiance cache for
  path tracing that does not depend on temporal history. Slides are a 436 MB PPTX and were not read for this note;
  listed so the next revision of the cache (below, step 6) checks it first.
- **Assassin's Creed Shadows, "Ray Tracing the World of AC Shadows"** (Leblanc and Conte, Ubisoft, SIGGRAPH 2025
  Advances). The closest match to this tier, and the one the coordinator named.
  - Raster G-buffer and direct light. Secondary rays only, on a coarse BVH ("speed over precision": low LODs, no
    vertex animation or skinning, no moving vegetation, small geometry culled by solid angle).
  - Diffuse: **one cosine ray per pixel at quarter resolution**; full resolution was "not worth the 4x cost".
    Specular at half resolution. Screen-space march first: 13% skipped, 38% screen-only, 49% world-traced.
  - Hits: sun with the cascade shadow map, local lights, and the **irradiance probe volume** for the rest (five
    cascades of 16x16x8 probes, 2 to 32 m spacing, 512 m reach, 1k probe updates a frame). Misses read the radiance
    probes, else an 8x8 sky.
  - Output: **diffuse radiance as L1 SH in YCoCg** (Y with 4 coefficients, CoCg as L0), evaluated per pixel with the
    full-resolution normal after a depth- and normal-aware bilateral upsample. Hit distance kept for RTAO and the
    denoiser. Modular Snowdrop Denoiser (NRD-like spatial and temporal passes) costs almost half the pass.
  - Cost, diffuse at quarter resolution, RTX 4070 at 1440p: screen trace 0.27, world trace 0.55, lighting 0.97,
    denoise 0.86, total **2.65 ms**; probe update 0.97 ms (512 probes). PS5 total 7.12 ms.
  - Foliage: alpha-tested reference is the most expensive; shipped diffuse treats leaves as opaque triangles scaled by
    their average opacity (about 60% of reference cost). **GTAO runs after** to restore contact detail lost to
    filtering and to objects missing from the BVH.
  https://www.realtimerendering.com/advances/s2025/content/Advances%202025%20-%20Raytracing%20the%20world%20of%20Assassin's%20Creed%20Shadows.pdf
- **DOOM: The Dark Ages, "Fast as Hell: idTech8 Global Illumination"** (Sousa, id Software, SIGGRAPH 2025 Advances).
  Replaced baked lightmaps with runtime GI. **One cosine ray per pixel at 1/2 x 1/2 or 1/4 x 1/4 resolution**; the
  gather does no shading: screen-space cache, then a **world radiance cache (spatial hash, 25 cm cells with LOD,
  about 14 MB, about 20k entries updated a frame)**, then cascaded irradiance volumes (6 cascades of 16^3). Output is
  2-band SH per pixel "which keeps normal-map detail". Denoise: separable bilateral Gaussian weighted by normal,
  depth and hit-distance deltas, a 4-tap Poisson bilateral upscale, then a temporal filter. **About 1.7 ms at 4K on
  PC**, 1.4 to 2.1 ms on consoles. Fine detail missing from the BLASes comes back through directional occlusion and
  parallax occlusion contact shadows.
  https://www.advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf
- **GTA VI** (Rockstar, 2026). No Rockstar talk exists. Digital Foundry's trailer analyses see ray-traced GI and
  ray-traced reflections, possibly a hybrid of software and hardware tracing, and no RT shadows. GTA V Enhanced (PC,
  March 2025) shipped RTGI and RTAO, read as a preview of the same engine path. Secondary sources only:
  https://wccftech.com/grand-theft-auto-vi-ray-tracing-global-illumination/
- **Avatar: Frontiers of Pandora, "Raytracing in Snowdrop"** (Kuenlin, Ubisoft Massive, GDC 2024). Per-pixel diffuse
  RTGI at quarter resolution on consoles, screen trace first (only 29% of rays reached world tracing, about one ray
  per 14 pixels), then BVH, then probe cascades (4 of 32x32x8, 1024 probe updates a frame). A hit first reprojects to
  the previous frame and reuses its lighting when valid, else sun with CSM, probes and point lights. RTX 4080 at 4K:
  **2.57 ms** (SS 0.28, WS 0.18, light 0.82, denoise 1.28) plus 0.26 ms probes. Grass is not in the RT world;
  screen tracing supplies it.
  https://media.gdcvault.com/gdc2024/Slides/GDC+slide+presentations/Kuenlib_Quentin_Raytracing_In_Snowdrop.pdf
- **NVIDIA SHaRC** (RTXGI 2.0 SDK, 2024-2025): spatial hash radiance cache. Update from a random pixel in each 5x5
  block (4% of paths), query "on each hit except the primary hit", end the path on success, only when the segment is
  longer than the voxel. https://github.com/NVIDIAGameWorks/Spatial-Hash-Radiance-Cache/blob/main/docs/Integration.md
- **Unreal Engine 5 Lumen** (Epic docs for 5.9; Wright, SIGGRAPH 2022 Advances as background). Screen traces first,
  then hardware ray tracing with surface cache or hit lighting, world radiance cache for distant light; "small objects
  are culled from Lumen Scene leaving only the Screen Traces". Far field to 10 km with HLOD.
  https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine
- Neural options checked and set aside: Neural Irradiance Volume (Coomans et al., Eurographics 2026) is precomputed
  per scene, so it cannot follow the weather, the day and streaming cells of a 44 km world; OctaOctree neural radiosity
  (arXiv 2606.08469, June 2026) targets glossy light at primary hits and is a preprint.

**The technique, named:** *quarter-resolution one-ray-per-pixel diffuse final gather from the raster G-buffer, with
hit lighting ended in a world-space hashed radiance cache, L1 SH (YCoCg) output, NRD-style spatiotemporal denoise and
joint-bilateral upsample resolved with full-resolution normals* (AC Shadows 2025, idTech8 2025, Snowdrop 2024, SHaRC).
Variable rate tracing (MW4 2026) and a screen-space trace first are the next cost levers on top.

## What the fork already has (checked on main c7855841)

| piece | where | reused as |
|---|---|---|
| Path tracer raygen, closest-hit materials, NEE with inline shadow rays | `shaders/raytracing/scene_raytracing_raygen.glsl`, `raytracing_closest_hit_common_inc.glsl` | the GI ray's hit shading: the same materials, lights and shadows as the Ultra frame, so the tier cannot disagree with PT on what a surface looks like |
| SHaRC-style radiance cache (PR 110, 0.25 m cells near the camera, doubling per octave, 1 pixel in 8 trains) | `raytracing_radiance_cache_inc.glsl`, binding 45 | the world radiance cache that ends GI rays at their first hit (as idTech8's world cache and AC's probe volume) |
| Radiance cache before material (PR 440, `RT_PARAM_RADIANCE_CACHE_BEFORE_MATERIAL`) | `rt_rc_end_before_material()` | a cached hit skips its material entirely: the cheap path that makes quarter-res GI affordable |
| TLAS build, vertex captures, bindless materials | `render_raytracing.cpp` `build_tlas()` | built for the raster frame when the tier is on |
| Plant ray proxies (lever 3) on the bounce mask | `RT_BOUNCE_MASK` | GI rays are bounce rays, so they already trace plant stand-ins: AC's "coarse BVH" for free |
| Raster GI buffers (SDFGI and VoxelGI write `RB_TEX_AMBIENT` / `RB_TEX_REFLECTION`, the opaque pass mixes them in by alpha) | `render_forward_clustered.cpp` `_pre_opaque_render()`, `scene_forward_clustered.glsl` | the tier writes the same ambient buffer: no change to any material shader |
| Depth + normal-roughness prepass (normal maps included) | raster prepass | the G-buffer the gather starts from |
| SSAO (raster) | `ss_effects` | contact detail after the GI, as AC's GTAO post-pass |
| ReSTIR GI (PR 439), DLSS RR, OMM, SER | other threads | later steps, below |

Not in main and not needed for step 1: screen-space trace, irradiance probe volume, variable rate.

## Design

### Frame order (raster frame, tier on)

1. Depth + normal-roughness prepass (already drawn when any GI is on).
2. TLAS build (the PT path's `build_tlas()`, captures and decals as path tracing records them).
3. **Gather (ray tracing dispatch, quarter resolution).** A new raygen variant (`RT_FLAG_HYBRID_GI`): for each 2x2
   block, one full-resolution pixel picked by a per-frame rotating pattern; its position from depth and its normal
   from the normal-roughness buffer. One cosine-distributed ray from there with the bounce mask, entering the
   existing path loop **as bounce 1** (non-singular, last bounce diffuse): the hit closest-hit shades with NEE and
   the radiance cache ends the path where valid (most hits after warm-up), training pixels trace on and train it. No
   light sampling at the start point: the raster frame lights it directly; the ray gathers everything else (sky,
   emissive surfaces, bounced sun and lamps). Output: the irradiance at the gather normal (RGB) and the luma L1 SH of
   the incoming light (two RGBA16F images), and the hit distance (see Status: L0 + L1 alone was biased).
4. **Temporal accumulation** (compute, quarter res): reproject by world position to the previous frame, reject on
   plane distance and normal (built so only since 24 Dec, see Status), blend with 1/(n+1) down to 1/32. The history is never clamped (see Status: a history-relative firefly cap
   took 25-40% of the shade's light).
   A history is shortened where the light changed (NRD's antilag, ReBLUR and ReLAX): each block also keeps the luma of its
   last 6 frames, and the 5x5 blocks around tell the two apart by a paired t-test, so what sets the blocks apart cancels.
   A lamp put out in a closed room (768x432) left 67% of its bounced light after 100 frames, now 26%; without the
   radiance cache it is gone in 16. What stays is the cache's: a cell sees the change after some 10 samples, and in a closed
   room each cell learns from others that still hold the old light, so it leaves in steps, faster with more pixels.
5. **Anti-firefly, then spatial filter** (compute, quarter res): NRD ReLAX's RCRS clamp (a block's luma to the range
   of its eight same-surface neighbours, `Shaders/RELAX_AntiFirefly.cs.hlsl`) on the history's output, not fed back.
   Then the spatial filter (compute, quarter res): two separable bilateral passes (idTech8), weights on depth plane, normal
   and hit distance, radius shrinking with history length (ReBLUR's idea).
6. **Upsample and resolve** (compute, full res): joint bilateral upsample from the four nearest quarter-res samples
   (Kopf et al. 2007: bilinear times depth and normal similarity), SH evaluated with the full-resolution normal into
   irradiance, written to `RB_TEX_AMBIENT` with alpha 1. `RB_TEX_REFLECTION` alpha 0 keeps raster reflections.
7. Opaque pass reads the ambient buffer exactly as for SDFGI. SSAO multiplies it.

### Why this keeps detail (the fork's rule)

Primary visibility, textures, normal maps, direct light and shadows are the raster frame's own: nothing in them is
traced, filtered or upscaled by this tier, so a 100% crop of the tier against raster differs only in indirect light.
The indirect light is low-frequency, and the per-pixel SH resolve brings normal-map detail back into it (idTech8's
reason for 2-band SH). SSAO keeps contact shadows that the quarter-res gather filters out (AC's GTAO pass). The parity
check for every change is still the 100% crop against PT and raster.

### What it does not do (against Ultra PT)

Raster shadow maps for direct light, SSR plus probes for reflections (no RT reflections yet), no refraction or
caustics, no multiple glossy bounces. Those stay Ultra's. The tier's job is the light raster gets most wrong: sky light
leaking into interiors and under canopies, bounce from off-screen surfaces, emissive light.

### Settings (project, startup unless noted)

| setting | default | notes |
|---|---|---|
| `rendering/raytraced_gi/enabled` | false (until the 4090 gate) | the tier on for raster frames (no effect on path-traced views) |
| `rendering/raytraced_gi/resolution` | 1 = quarter | 0 full, 1 quarter (2x2), 2 sixteenth (4x4) |
| `rendering/raytraced_gi/max_bounces` | 2 | path length after the first hit when the cache does not end it |
| `rendering/raytraced_gi/temporal_max_frames` | 32 | history cap |
| `rendering/raytraced_gi/spatial_passes` | 1 | 0 off, each pass is one separable pair |

Ladder (Paulo, 8 Dec): off by default until the 4090 gate passes; then High turns it on (rendering_quality.cpp row
in GROUP_EFFECTS) and Ultra stays path traced. View the resolved ambient alone with the viewport debug draw GI buffer.

### Cost model and what decides it on the 4090

Shipped references at quarter resolution: 2.65 ms on a 4070 at 1440p (AC), 2.57 ms on a 4080 at 4K (Avatar),
1.7 ms at 4K (idTech8). Ours differs in two ways that cut opposite directions: the fork's hit shading is the full
material with NEE (heavier), but a cache hit skips the material altogether (PR 440). No saving is claimed until the
4090 splits it (lesson 9): the PC job times gather, temporal, spatial and resolve separately at realtime settings.
The raster frame itself is still over budget (meadow raster 82 ms, 7 Dec), so the tier reaches 60 fps only with the
raster levers (GPU-driven plants, terrain VT, shadow caching) in.

## Build order

1. **Gather + resolve, cloud** (this thread): raygen variant, quarter-res SH output, temporal, spatial, upsample into
   the ambient buffer, settings, bench `docs/bench/rt_gi` with a raster / tier / PT-reference A/B in one launch and
   PSNR against a 256-sample path-traced reference.
2. **4090 job**: `next-batch-rt-tier.md` (realtime split per pass, PSNR, 100% crops).
3. **Screen-space trace first** (AC, Snowdrop, Lumen): march the depth buffer, BVH only for rays that leave it.
4. **Variable rate** (MW4 2026): per-pixel ray probability from history validity and variance, fixed ray budget
   (first cut done 8 Dec, Step 3 below; variance buckets and the load balancer not yet).
5. **RT reflections and sky occlusion** (done 8 Dec, see Step 2 below; AC's specular, 3.2 ms on a 4070).
6. **ReSTIR GI** reuse of the gather's samples (PR 439's reservoir) and DLSS RR as the denoiser where DLSS scales;
   check ORCA for the cache.
7. Opaque-approximated foliage for diffuse rays (AC: average-opacity triangles, about 60% of alpha-test cost), if the
   plant proxies do not already cover it.

## Status

**Step 1 done (8 Dec, cloud, lavapipe).** Code: raygen `rt_hybrid_gi_main()` (RT_FLAG bit 23 `RT_FLAG_HYBRID_GI`, moved from 19 on 9 Dec: ReSTIR's IR passes had it first;
compile key bit 28, raygen set bindings 57 normal-roughness, 58/59 raw sample), `shaders/effects/rt_gi_denoise.glsl`
(modes 0 temporal, 3 anti-firefly, 1 spatial, 2 resolve), `RenderForwardClusteredPT::_render_rt_gi()` before the
opaque pass, the culler's `rt_gather` (RT instance lists without turning raster shadows off).

Bench `docs/bench/rt_gi` (640x360, 96 frames, PT reference 64 spp, linear tonemap), PSNR against the PT shot
(`tools/rt_gi_psnr.py`):

| shot | frame | interior |
|---|---|---|
| raster | 14.33 dB | 14.90 dB |
| tier (quarter, cache on) | 30.20 dB | 30.57 dB |
| tier, cache off | 30.48 dB | 30.93 dB |
| tier, full res | 29.93 dB | 30.28 dB |
| tier, sixteenth | 29.85 dB | 30.16 dB |

Mean linear light against PT (x1000): back wall 10.3 vs 11.3, red wall 8.4 vs 8.2, box 24.6 vs 27.8, floor 16.2 vs
13.1. The floor's excess is the raster frame's own sky reflection (specular ambient stays raster, no occlusion): the
tier does not cover specular (build step 5). Snag found and fixed: the first version capped each sample at 8x the
history's luma, which cut the rare rays that find sunlit surfaces and left the shade 25-40% dark (more bounces came
out darker still). NRD keeps its anti-firefly out of the history (ReBLUR history fix, ReLAX RCRS); this tier now does
the same.

Lavapipe pass split (CPU stand-in, no claim): build 7.6, gather 32.0, temporal 6.9, anti-firefly + spatial 22.4,
resolve 11.3 ms at 640x360; raster frame 38.9 ms, with the tier 120.6 ms. The 4090 numbers come from
`fork/pc-jobs/next-batch-rt-tier.md`.


**Step 2 done (8 Dec, cloud, lavapipe): reflections and sky occlusion.** Sources, newest first: AC Shadows' specular
(Leblanc and Conte, SIGGRAPH 2025 Advances: half res shipped, GGX VNDF rays, rays skipped above a roughness threshold
and replaced by the diffuse SH, hits fully lit, NRD-style demodulation, firefly clamp to neighbours; 3.22 ms on a 4070
at 1440p), idTech8 (Sousa, SIGGRAPH 2025: RT only for very smooth surfaces, probes re-fit by the frame's irradiance,
about 2 ms), COD MW4 (SIGGRAPH 2026: reflections share the GI denoiser; nothing on thresholds), Lumen's
MaxRoughnessToTrace 0.4 and RoughnessFadeLength 0.1 (the defaults taken here, as AC gives no number).

- **No new bits or bindings.** With `rendering/raytraced_gi/reflections` on, the launch is twice as tall: its lower
  half casts one GGX visible-normal ray (Heitz 2018, alpha = roughness^2) per block from the same gathered pixel,
  through the same path loop (bounce 1, not diffuse, singular below roughness 0.05), into the lower half of the same
  raw images. Surfaces at or above `reflection_roughness_cutoff` (0.4) cast nothing. The cutoff rides in the launch
  band's sample_begin field (the gather variant has no sample runs).
- **Denoise.** Temporal per half: reflections reproject by the reflected image (the surface pushed back along the view
  ray by the hit distance, ReBLUR's virtual motion) on smooth surfaces and by the surface on rough ones, reject on
  surface distance, roughness and (below 0.2) hit distance. Anti-firefly as the diffuse (the hit distance kept). The
  spatial blur scales with roughness: none on a mirror, full from 0.25, only among like roughness.
- **Resolve** writes `RB_TEX_REFLECTION` (alpha 1): traced reflection below the cutoff, handed over to the diffuse
  SH's irradiance / pi along the reflected direction across the 0.1 band, and that SH alone for rougher surfaces.
  That SH is the **sky occlusion**: a floor indoors no longer reflects the open sky (`specular_occlusion`, on).
  Reflections without occlusion leave the raster specular where no ray is traced (alpha 1 - handover).
- Bench `--floor-rough=0.15 --metal-box` (polished floor, mirror box), PSNR against PT 64 spp: raster 13.53 dB,
  diffuse tier only 26.75, + sky occlusion 29.33, + reflections 29.82. Mirror box mean light 5.8 (PT 6.4), occlusion
  alone 14.8. Rough room unchanged (30.39 dB with both on). A mirror's history needed the full length: capped at 8
  frames its hit-lighting noise showed as blotches.
- Found and fixed (same day): with the sun off the sky-lit interior read walls about 25% under and the floor about 34%
  over PT. The cause was L1 SH itself: L0 + L1 holds light from one side as E/4 + E cos(t)/2 against E cos(t)
  (Ramamoorthi and Hanrahan 2001: the L2 band carries the rest; ZH3, Roughton et al. 2024, recovers only part of it
  without storage). The first image now keeps the irradiance at the gather normal itself (pi L per cosine draw,
  unbiased, no 1/cos weight), and the luma L1 SH only moves it to another normal (normal-mapped pixel, reflection
  direction) by its linear change. Sun off: back wall 8.5 vs PT 9.0, floor 9.8 vs 9.7 (were 6.8 and 13.0); polished
  room 31.09 dB (was 30.21), rough room with sun 30.63 dB (was 30.39).
- Lavapipe pass split, rough room (CPU stand-in, no claim): gather 59.5 ms with reflections on vs 23.4 off (the
  doubled launch, mostly early-outs on lavapipe), spatial 31.7 vs 12.2. The 4090 lines time both.


**Step 3 done (8 Dec, cloud, lavapipe): variable-rate gather.** COD MW4's VRRT (Olejnik, SIGGRAPH 2026 Advances):
once a pixel's history is full, it is traced with a probability (BO7 shipped a quarter rate; MW4 picks the rate by
variance in four buckets, with a blue-noise threshold, a fixed-budget load balancer and temporal gradients for light
changes). Our first cut: a diffuse block whose history was full last frame (the raygen reads it from the raw image,
which holds last frame's denoised block until the gather writes it) traces with probability
`rendering/raytraced_gi/converged_ray_rate` (0.5; 1 = every block every frame) by a per-block hash; on a skipped frame
the raw sample says so (alpha -1) and the temporal pass carries the reprojected history on, its length unchanged.
Disocclusions and resets come back with short histories and trace every frame. Reflections always trace. No new
bindings: binding 58 becomes read-write; the rate rides in the launch band's pad1 and the full length in pad2 (439's
padding; word 5 stays 0 because ORCA, PR 461, reads it as its phase).
- Lavapipe, rough room, still: PSNR against PT 30.62 (rate 1), 30.50 (0.5), 30.48 (0.25), repeat of rate 1 30.42:
  within noise. Panning (frame-locked camera), each rate against rate 1: 0.5 47.5 dB, 0.25 46.5 dB, a repeat of
  rate 1 45.4 dB: no visible lag. Gather (CPU stand-in, includes the reflection half's early-outs): 35.1 / 29.4 /
  18.7 ms. Not a 4090 claim.
- Not done: variance buckets, the load balancer, temporal gradients (a light switched on in a converged area reaches
  the history at the converged rate: half speed at 0.5).

**Repeatable frames (8 Dec, after the freeze).** Last frame's folds (the radiance cache's resolve; PR 455 adds the
light visibility memory's) run in a dispatch of their own before the gather (256 x 256 threads, sample_end
0xfffffffe as PR 455's path tracer), not at the start of each gather thread. Lavapipe, two launches of the same 48
frames: before, 4991 pixels differed by 1/255; now bit-identical. PSNR unchanged.

**Barrier after the gather (9 Dec).** The tier's first meadow run on the 4090 (integration a8a59ab5) lost the device
about 60 s in: the device fault listed only warp instruction pointers inside one shader (a hang, no faulting address),
with the gather pipeline as the last breadcrumb. The path tracer records an untracked barrier after its trace because
later captures, MultiMesh merges and BLAS builds rewrite what the trace reads through device addresses (phase 3, top
of render_forward_clustered_pt.cpp); the gather had none, so the graph could run that work beside it. The gather now
records the same barrier. Lavapipe runs work serially and never showed it (the meadow tier ran to the end there); the
bench room is bit-identical with the barrier.

**Light round edges (24 Dec, cloud, lavapipe).** Undersides of blocks came out up to a quarter brighter than path
traced. Two faults, both at rough and dark surfaces:
- The history was rejected by the distance from the camera alone (8% + 5 cm), not by plane distance and normal as
  step 4 above says. The gathered pixel changes every frame, so even a still camera reads the history between blocks:
  a recurrent blur (Zhdan, "ReBLUR", Ray Tracing Gems II, 2021) that over 32 frames reaches a few blocks, and here ran
  round edges. Skipped frames (variable rate) blur as well and made it worse. At full resolution the reads fall on
  the texel and the light was right, which gave it away. Now a tap must lie on the surface's plane (1% of the distance
  + 1 cm, as the spatial filter) and face within 45 degrees (SVGF, Schied et al., HPG 2017; NRD's current ReBLUR and
  ReLAX test plane distance and normal too), with SVGF's 3x3 search where all four fail (a block that spans an edge).
  The history keeps its surface's normal and distance (one RGBA16F image a frame, two in all) and plane offset.
- Grass, leaves and hair are narrower than a block: the pixel gathered from lands on another blade every frame, nothing
  passes those tests and the light starts anew each time. Where all nine fail, the 16 nearest blocks at about the same
  distance serve, without the normal: AC Shadows' cure for its vegetation (Leblanc and Conte, SIGGRAPH 2025 Advances,
  "Vegetation disocclusion": no normal weight, relaxed test, 16 pixels for 4), which there goes by a material mask. A
  wall that comes free behind a moving object may take the object's light this way for a few frames, as before.
- Tried and dropped: reading the history at the block's own centre. It ends the blur, but still pictures turned blotchy.
- The raster frame dims indirect specular by how dark the ambient light is (its stand-in for occlusion). The tier's
  reflected light already is what reaches the surface, so it was dimmed twice. For the tier's share only the
  material's AO counts now (Lagarde and de Rousiers 2014).
- The rough reflection read from the L1 SH counted the part of its cosine lobe below the surface as black: under an even
  sky it gives (1 + cos t) / 2 of the light at angle t from the normal. The raster BRDF term already leaves that part
  out, so the SH is divided by it.
- A pixel with no gathered neighbour on its surface no longer turns their light's direction to its own normal, which
  could give black.

| linear light, edges left out | before | after | tier, full res | path traced |
|---|---|---|---|---|
| blocks on a plane, undersides, no specular (x1000) | 5.4 | 4.2 | 4.1 | 4.4 |
| blocks on terrain, undersides (x1000) | 13.5 | 12.5 | | 11.8 |
| blocks on terrain, all shaded faces (x1000) | 17.6 | 17.3 | | 16.8 |
| bench room, PSNR | 35.17 dB | 35.18 dB | | |

What is left on a plain material is the diffuse model: the raster ambient is Lambert's, the path tracer's Burley's. With
Lambert in both, undersides agree (3.9 and 3.9).

| grass of 1 to 2 cm blades, software renderer | main | plane and normal test alone | with the 16 blocks |
|---|---|---|---|
| flicker of settled frames, sun and sky | 16% | 40% | 11% |
| flicker, sky alone | 47% | 84% | 27% |

| sky alone, Lambert, linear light (x1000) | before | after | path traced |
|---|---|---|---|
| floor | 23.7 | 24.4 | 25.0 |
| grass | 9.0 | 10.8 | 15.0 |
| grass, no specular | 6.5 | | 6.0 |

What grass still lacks is specular at grazing angles, where the raster frame's own is below the path tracer's too.

**No flash while a shader variant builds (24 Dec, cloud, lavapipe).** The gather runs in the path tracer's pipeline
variants, and a scene change can ask for another one: shadow rays going inline after the first traced frame, or a
material that brings a feature none had (hair or skin, snow, mud). The tier then dropped to the raster ambient until
that variant was built (seconds), which showed as a flash. Now the last variant goes on gathering until the new one
holds every material, picked as the path tracer picks its stand-in. It may also go on without the feature that has just
come back: for a few seconds the gathered light misses that alone. Epic names the same aim for Unreal ("keep rendering
the previous material while the new one is compiling", "Game engines and shader stuttering", 2025). The first
frames gather without showing it until every material they met is built (rays pass through surfaces whose hit group is
missing), at most 10 s. They must gather: that is what registers the materials and starts their build.
Test: `docs/bench/rt_gi_switch`, a closed room where a variant is built mid-run. Run it twice: a second launch starts
from recorded materials.

| room's light, linear | before the switch | while the variant builds |
|---|---|---|
| raster ambient as fallback | 0.247 | 0.309 |
| last variant kept | 0.247 | 0.247 to 0.248 |

**Transparent surfaces keep the raster light (25 Dec, cloud, lavapipe).** The gathered light lies in screen buffers and
belongs to the surface the depth prepass drew. Transparent surfaces read the same pixels, so water, glass and particles
took the light and the reflections of whatever stood behind them. They now take the raster ambient light and
reflections, as with the tier off; alpha surfaces with a depth prepass, which the buffers do hold, still take the
gathered light. Test: `docs/bench/rt_gi_transparent`, panels half before a wall and half before the sky (linear light,
largest channel apart):

| panel | plain raster | tier, before | tier, now |
|---|---|---|---|
| matt | 2.8% | 14.4% | 2.8% |
| glossy | 2.3% | 51.6% | 2.2% |

Next, for transparents under a roof, which the raster ambient light over-lights: a froxel irradiance volume that shares
the opaque surfaces' cache lookups, as id Tech 8 lights its particles and glass (Sousa, "Fast as Hell: idTech8 Global
Illumination", SIGGRAPH 2025 Advances).

**Rays that grew to 2 s, and a lost card (27 Dec).** On a valley floor full of plants the gather's rays went from 20 ms
to 2.1 s a frame within 16 printed frames and Windows reset the device; the path tracer needs a small part of that in
the same view. The structures took 9 to 12 ms throughout and no bad read was reported: slow rays, not a fault,
and they slowed step by step, as the structures of a fresh view arrive. What the two views gave their rays differed:

- A path traced view takes the plants' draw blocks apart (`VegetationField3D.draw_block_size`,
  [tree-draw-blocks.md](tree-draw-blocks.md)); this tier left them, as the picture is raster. A block holds a near and a
  far MultiMesh with *every* plant in both, and raster picks one form per record on the GPU. Rays know no range per
  record, so they met both forms, at full detail up to half a block past the near range.
- A block's MultiMesh keeps unused slots (half as many again a tile, and 64 or more spare): records of no extent, parked
  at 10,000 km. Raster drops them. The TLAS took each as an instance, at that distance, with a transform that has no
  inverse. A distant outlier spoils the tree: in one published test a single far mesh among 1000 near ones made rays 3 to
  5 times as slow, on two GPUs, more so the farther away it was; the advice was to detect such objects and leave them out
  ("Ray traversal slowdown with a distant object", NVIDIA developer forum, 2024). Here they came by the thousand,
  more with every block built.

Now:

1. While rays trace a field's plants, path traced or under this tier, the field keeps its tiles' cells (as path tracing
   always had it). A MultiMesh that raster picks per record is ranged for the rays at its centre, as in a path traced view,
   without the margins in which raster dithers a plant's two forms against each other.
2. Any MultiMesh: a record of no extent is not traced. As a TLAS instance it gets no structure, which makes it inactive:
   "inactive" instances are not part of the build (Vulkan specification, "Inactive Primitives and Instances"). In a merged
   or captured BLAS it collapses to the origin of a record that is drawn, since a refit must keep a triangle active (not
   to the middle of the MultiMesh's box, which the parked records stretch). Lavapipe before Mesa 27 loses other instances
   when some are inactive (`DriverWorkarounds::avoid_inactive_primitives`): there it stays in, as a point at the node.
3. The gather is cut into bands of rows at the cost its last frames had (`rendering/pathtracing/max_dispatch_time_ms`), as
   the path tracer cuts its trace. Slow rays then cost frames, not the device. The cost is timed a few frames late, so another
   pipeline, a sharp change in what is traced or a camera cut puts it back to the small first cap at once.

Counted in that view once every structure was in (`RTGI_DISPATCH`, 300 to 480 frames; the structures of a fresh view
arrive over a few hundred frames, so an early count says nothing):

| Rays' scene | Instances | Triangles |
| --- | --- | --- |
| Ray traced GI, blocks left whole | 335,528 | 2,128 million |
| Ray traced GI, now | 116,405 | 403 million |
| Path traced | 116,465 | 393 million |

The counts explain a cost several times the path tracer's; the step to seconds would be the parked records' part. That
part is not measured on a GPU yet.

`BERLENGA_PT_DISPATCH_LOG=1` prints a line a frame with the rays, their cost, the dispatches and the instances and
primitives traced. Test: `docs/bench/rt_unused_copies`.
