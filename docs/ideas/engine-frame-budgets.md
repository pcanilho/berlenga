# Engine frame budgets: why the 4090 runs our scenes at 17-27 fps

Research note, 9 Dec 2026, written before any code. It compares our 4090 frames pass by pass with Unreal Engine
5.7-5.8 and with shipped path traced and ray traced games, newest sources first, then ranks the structural changes.
Reader page: https://claude.ai/artifact/7ABSvz9rPEubpqFpvWxBpj

## Our frame (4090, 2560x1440 output)

From fork/pc-results/9dec/judge_1a71b98d.md, the A3pt_a8a59ab5 logs, and the 9 Dec Nsight GPU traces
(nsight10_meadow_pt_033, meadow_raster, s1_pt, sea_pt; --gpu-markers, frame 249 and later).

| Pass | Ours | Shipped reference | Multiple |
|---|---|---|---|
| Path trace, meadow | 33 ms at 0.75 (2.07 MP) = 16 ms/MP; 9.8 ms at 0.333 | Indiana Jones TraceMain 3.1 ms at 1080p, RTX 5080 (1.5 ms/MP); Cyberpunk whole frame, native 4K on a 4090, about 7.5 ms/MP | ~10x |
| Path trace, S1 valley | 124 ms trace (gpu trace); frame 136 ms with VT bounce pages, 272 ms without | AC Shadows traces coarse BVH LODs with no moving vegetation | 20x+ |
| Sky and clouds | 13 ms at 0.75 (half-res reprojected 9.6 + octmap 3.3); 10.5 ms at 0.333 (async queue); 10.7 ms raster | Hillaire sky + aerial perspective 0.31 ms (GTX 1080, 720p); Horizon clouds ~2 ms on PS4 | 5-10x |
| Raster sun shadows | 9.1 ms of draws (the 14.5 ms range overlaps the async sky) | Fortnite: grass casts no shadow-map shadows, tree shadow proxies, WPO culled by distance | ~3x |
| Raster depth + opaque | 10.8 ms, 15,633 draws | Nanite visibility buffer; Witcher 4 demo dense foliage 60 fps on a base PS5 (whole frame) | ~3x (estimate) |
| DLSS RR | 0.9 ms at 0.333, 2.3 ms at 0.75 | same SDK | 1x |

GPU utilisation in every capture: SM throughput 8-18% of peak; SMs idle 23% (meadow PT) and 33% (meadow raster)
of the frame; 161 (meadow PT) to 562 (S1) wait-for-idle commands a frame. S1 has 607 command graph levels,
7,689 dispatches and 30 ms of unlabelled work in alternating copy/compute levels (about 300 pairs from L357).

Outliers: sea PT trace 72 ms a frame at native 2560x1440, 1 spp (~20 ms/MP; ocean owner making open sea opaque in the BLAS); the grass far colour bake renders the full cloud sky in its own viewport every frame
while it runs (+24.5 ms a frame in the raster capture); the boot splash 3D view was still drawn at frame 249.

## The structural differences

1. **Primary visibility.** Cyberpunk 2077 Overdrive, Indiana Jones, Doom: The Dark Ages and the Unreal titles
   (Lumen, MegaLights, Black Myth's path tracing) start rays from a rasterised G-buffer. RTX Remix is the exception
   because it has no usable game G-buffer. We trace primaries through up to four transparency peels and evaluate the
   full Godot material in the closest hit. Raster gets that first hit cheaper and with at least the same detail.
2. **Hit shader size.** Indiana Jones reached 3.1 ms by cutting live state to 68-84 bytes a thread, with 68% active
   threads under SER (38% without). Our closest hit carries every material feature; SER measured flat
   (98.3 vs 98.2 ms), so the divergence is inside the shader.
3. **Scheduling.** Unreal's RDG merges barriers and runs Lumen, shadows and clouds on async compute. RenderingDevice
   puts a full barrier at every dependency level; async overlap measured flat because little is queued to overlap.
4. **Sky.** Unreal: sky-view LUT 200x100 and a 32^3 aerial perspective volume (0.17 ms of LUTs on a GTX 1080),
   clouds traced at quarter resolution or 1 pixel in 16 a frame with reconstruction, sky light capture
   time-sliced. We already have the air tables (0b2bd1d3, 0.45 ms) and a 16-slice octmap (df895d91); the 13 ms is the
   cloud march (half res 9.7 + octmap band 3.3), whose dispatches are one wave, so the longest ray sets the time.
   In progress: split lighting (Smolder, SIGGRAPH 2026), then reflection-grade octmap rays.
5. **Raster.** Fortnite Chapter 4 took grass out of the shadow maps (contact shadows) and used 60k-triangle tree
   shadow proxies instead of 300k. Nanite and Nanite Foliage (voxels far away, assemblies, skinned wind) make the
   rest a few GPU-driven passes.
6. **CPU.** Valley physics takes one 100-380 ms step a second on the main thread. Unreal's Chaos can tick physics
   async on its own thread; World Partition streams off-thread.

## What others ship, newest first

- **Unreal 5.8 (Jun 2026):** MegaLights production-ready; Lumen Lite (irradiance probes with occlusion) for
  cheaper GI. **5.7 (Nov 2025):** Nanite Foliage (voxels, assemblies, skinning), MegaLights adds directional lights.
  Lumen budget: 4 ms at 1080p for 60 fps on consoles (GI, reflections, fog), each scalability step half the cost;
  fewer than 100k RT instances after culling; reflection rays only below roughness 0.4.
- **SIGGRAPH 2026 Advances:** ORCA online radiance cache (EA SEED; our PR 461); variable rate ray tracing in Call of
  Duty MW4 (fixed ray count a frame, under 1 spp where stable, stable cost).
- **NVIDIA GDC 2026:** Mega Geometry foliage LOD (The Witcher 4, Control Resonant), ReSTIR PT in RTX Kit.
- **AC Shadows (SIGGRAPH 2025):** raster G-buffer and shadows; 1 diffuse ray at quarter res, specular at half res;
  RTX 4070 1440p: diffuse 1.9 ms, specular 3.2 ms, probes 1 ms; opaque scaled triangles for alpha (60% of the
  alpha-test cost).
- **Doom: The Dark Ages (2025):** OMM for alpha, SER the biggest single win, refit never rebuild.
- **Indiana Jones (2025):** OMM took TraceMain from 7.9 to 3.6 ms; 2-state OMM on indirect rays.
- **Avatar: Frontiers of Pandora (Snowdrop, GDC 2024):** per-pixel RT GI and reflections over raster, custom BVH on
  consoles, averaged material representation for rays.
- **Alan Wake 2:** Mega Geometry clusters, about 1 GB less and 13% faster at 4K on a 4090.
- **Kingdom Come: Deliverance 2 (CryEngine, 2025):** no hardware RT; voxel GI and raster forests at 60 fps on consoles.

## Ranked plan

1. Raster G-buffer first hit for the path tracer, as a switch (decision card to Paulo, 9 Dec). The RT GI tier's
   raygen already starts from the raster G-buffer and reuses our closest hit. Pays only with item 5.
   Sizing: meadow 0.75 default vs GRASS_DIAG=bounce0 on the PC.
2. Sky to 2 ms (clouds thread: the cloud march; split lighting, reflection-grade octmap rays, Nubis stages).
3. GPU fed: label and batch the S1 ping-pong; barriers per frame as a tracked metric (frame graph thread).
4. Per-path cost: PR 462 live state, PR 454 bounce hit groups, OMM 2-state default, ray proxies default, mesh/cluster
   LOD, then a per-frame ray budget (VRRT).
5. Raster cheap enough to be the base: PR 441, grass out of shadow maps, tree shadow proxies, PR 443.
6. Valley physics off the main thread.
7. Outliers: sea (72 ms native), S1 terrain per bounce, far colour bake sky, boot splash view.
8. Frame generation once the base frame is near 60 (PR 450).

## Sources

- Epic, Lumen Performance Guide: https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-performance-guide-for-unreal-engine
- UE 5.8 coverage: https://gamefromscratch.com/unreal-engine-5-8-released/ ; UE 5.7 preview: https://80.lv/articles/unreal-engine-5-7-preview-released
- Witcher 4 demo (PC Gamer): https://tech.yahoo.com/gaming/articles/witcher-4s-leafy-glory-down-163807441.html
- NVIDIA GDC 2026: https://www.nvidia.com/en-gb/geforce/news/gdc-2026-nvidia-geforce-rtx-announcements/
- SIGGRAPH 2026 Advances: https://advances.realtimerendering.com/s2026/index.html
- AC Shadows, SIGGRAPH 2025 Advances: https://www.realtimerendering.com/advances/s2025/content/Advances%202025%20-%20Raytracing%20the%20world%20of%20Assassin's%20Creed%20Shadows.pdf
- Doom TDA: https://developer.nvidia.com/blog/how-id-software-used-neural-rendering-and-path-tracing-in-doom-the-dark-ages
- Indiana Jones OMM: https://developer.nvidia.com/blog/path-tracing-optimizations-in-indiana-jones-opacity-micromaps-and-compaction-of-dynamic-blass ;
  SER and live state: https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/
- Snowdrop GDC 2024: https://gdcvault.com/play/1034404/Ray-Tracing-in-Snowdrop-Scene ; Massive: https://massive.se/article/snowdrops-ray-tracing-shines-a-light-on-pandora
- Fortnite VSM: https://www.unrealengine.com/tech-blog/virtual-shadow-maps-in-fortnite-battle-royale-chapter-4
- Hillaire EGSR 2020: https://diglib7.eg.org/bitstream/handle/10.1111/cgf14050/v39i4pp013-022.pdf
- Chips and Cheese, Cyberpunk PT: https://chipsandcheese.com/2023/05/07/cyberpunk-2077s-path-tracing-update/ ; Tom's Hardware 16 fps: https://www.tomshardware.com/news/rtx-4090-16fps-cyberpunk-2077-overdrive
- KCD2 voxel GI: https://wccftech.com/kingdom-come-deliverance-2-dev-60fps-on-consoles-is-not-out-of-reach-game-will-support-voxel-based-gi/

## Item 1 design: raster first hit for the path tracer (prototype, switch, off by default)

Written 9 Dec, before code. Paulo picked "prototype as a switch" (13:34Z); form A is built (below).

**What shipped engines do.** Hybrid pipelines rasterise primary visibility and start rays from it (SEED PICA PICA,
Ray Tracing Gems ch. 25, 2019, as background; Lumen and MegaLights trace from Nanite's G-buffer; AC Shadows and
idTech 8 GI from their G-buffers, 2025). Godot's Forward+ has no full material G-buffer (it writes colour and
normal-roughness), so the deferred form ("shade the G-buffer, trace from it") is not a drop-in here. Two forms fit:

- **A. Depth-bounded primary rays (small, exact).** In PT mode, run the raster depth prepass (opaque and
  discard-only materials, same LOD and wind as the RT captures), then in raygen bounce 0 trace with
  `[t_min, t_max] = depth * (1 -+ eps)` instead of `[0, inf)`. Traversal of everything in front of and behind the
  surface is pruned at the box tests; the closest hit, material and everything after it are unchanged, so the image
  is identical where the bounded ray hits. A miss (raster and BVH disagree: LOD, sway, cut-outs) falls back to the
  unbounded ray in the same thread. Transparent peels still trace as now. VK_EXT_ray_tracing_invocation_reorder
  dropped NV's `hitObjectRecordHitNV` (record a hit without traversal), so a bounded ray is the portable way to get
  near-zero primary traversal; SER reorder after it is unchanged.
- **B. Raster material, traced light (large).** The RT GI tier (PR 453) already traces from the raster depth and
  normal and feeds RB_TEX_AMBIENT / RB_TEX_REFLECTION, so the raster material applies its own albedo. Growing it to
  full resolution, multi-bounce, traced sun and lamp shadows into a screen shadow mask, reflections at every
  roughness and RR guide outputs from the raster pass gives a path-traced frame whose first hit is shaded by raster.
  This removes primary material evaluation from the hit shaders entirely, but changes how surfaces look at the first
  hit (raster BRDF instead of the PT one), so it needs the 100% crop parity check against today's PT before it can
  count as "no visual loss".

**Economics.** A pays when the primary traversal share of the trace (P, from meadow default vs GRASS_DIAG=bounce0
minus the bounce-0 shading) is larger than the depth prepass cost in PT mode (R: raster meadow prepass is 5.7 ms
with motion vectors today, lower without them and with PR 441). B pays when P plus primary shading is larger than
R plus the raster opaque pass (5.1 ms today). Caveat found while reading the raygen: closest-hit traversal already shortens t_max at the first hit, and the
meadow's plants are solid geometry with no discard, so A's saving there is bounded by the traversal in front of the
surface (cut-outs, peels); bounding t_min also needs a transparents-only ray over [0, depth) so glass and water in
front are kept. The bulk of a primary's cost is likely the material and light sampling at the hit, which only B
removes. So the order is: the bounce0 line plus a per-stage split from the same Nsight capture (raygen traversal vs
closest hit) first, then build A if traversal dominates, B if shading does.

**Allocations needed for A:** one RT_FLAG bit (raygen variant) and one set-0 binding (raster depth), from the
coordinator. Setting `rendering/pathtracing/raster_first_hit` (bool, off). Bench switch `--set raster_first_hit`.
Proof: lavapipe frames identical where bounded rays hit (count fallbacks per frame), then the PC A/B on meadow 0.75.

**Built (form A, 9 Dec, switch off by default).** `rendering/pathtracing/raster_first_hit` (`RT_RASTER_FIRST_HIT=0/1`
overrides it) and `raster_first_hit_margin` (0.02). rt_param 124 `RT_PARAM_RASTER_FIRST_HIT` carries the margin (0 =
off), so no new RT_FLAG bit or binding (binding 29, the depth composite's pre-pass depth, is reused); the coordinator
released bit 24 and binding 60. In PT mode the alpha-only fill also collects the surfaces the raster depth pre-pass draws
(`fill_first_hit_depth`), drawn into the render buffers' depth before the trace (the trace's own depth replaces it after).
Raygen: the camera ray's t_min becomes the nearest pre-pass depth in the pixel's 3x3 neighbourhood (reverse Z max) as a
distance, times (1 - margin), less 2 cm, measured along the sample's own ray from its origin. Not bounded: any sky in the
3x3, camera cut-out probe rays, a camera in a medium, gas volumes, orthographic cameras, depth composite, MSAA, multiview.
A bounded ray that misses traces again from the camera. Transparent peels use their own TLAS from t 0.001, unchanged.
Guard: a surface traced as opaque that the raster pre-pass leaves out (raster puts it in the alpha pass: screen or depth
texture reads, depth_draw_never, a visibility fade, `#if defined(RT)` overrides) turns the bound off for that frame and
prints `PT raster first hit: off this frame` once. Known gaps the PC crop must check: raster HLOD impostors or grass
density fall-off that differ from the traced geometry by more than the margin, and vertex animation that differs
between the raster and the BVH captures.

Lavapipe (foliage bench, 300 trees of alpha-cut cards, 4000 grass cards, 480x270): on vs off 251-281 px differ, off vs
off 262 px (the bench is not repeatable launch to launch, mean within 0.03 of 255); a test margin of -0.3 (rays starting
past the surface) changes 10,474 px, so the bound is live. Pre-pass 7-11 ms on lavapipe (CPU, no meaning for the 4090).

PC A/B (meadow PT, RR 0.75 default): `RT_RASTER_FIRST_HIT=0` vs `=1`, interleaved twice, Nsight trace of the `=1` launch
for the trace pass and the new "Render Depth Pre-Pass (Raster First Hit)" range, plus a 100% crop still pair. Gate: trace
pass saving larger than the pre-pass cost, crops identical within the run-to-run noise.

**4090 result (9 Dec, build d5117884, meadow PT 0.75, ray proxies off; judge fork/pc-results/9dec/judge_d5117884_meadow.md):
FAIL, code reverted.** On vs off interleaved: frame 63.31/63.24 vs 57.80/58.19 ms (+5.3). The pre-pass costs 4.96 ms and the
trace does not drop (33.97/33.88 vs 33.45/33.86 ms); no frame fell back, images equal within the run-to-run floor
(52.7 dB on-off vs 55.2/53.7 dB off-off, on-on). Primary traversal in front of the first surface is not what the meadow's
trace pays for: closest-hit traversal already ends at the first hit, as the caveat above expected. The switch is
reverted (dead code otherwise); rt_param 124 is free again.

**Form B is not worth building for the meadow either.** The interleaved bounce0 line (meadow_budget_a8a59ab5.md) puts
the whole primary hit, its material and its light samples at 11.1 ms of the 33.1 ms trace; the bounces are 22.0 ms.
B would replace at most that 11.1 ms with the raster depth pre-pass (5.0 ms) plus the raster opaque pass (5.1 ms
today), so about 1 ms at best, against a change in how first hits look. The meadow's trace cost is in the bounces:
the radiance cache already saves 8.3 ms there (nocache 66.90 ms), so the levers are bounce count and where paths end
in the cache (ORCA, ray proxies, plant stand-ins), not the first hit. Shipped titles' raster-first advantage is real
in scenes where primary shading dominates; ours does not.

Sources for this section: SEED, Hybrid Rendering for Real-Time Ray Tracing, Ray Tracing Gems ch. 25 (2019)
https://media.contentapi.ea.com/content/dam/ea/seed/presentations/2019-ray-tracing-gems-chapter-25-barre-brisebois-et-al.pdf ;
Vulkan VK_EXT_ray_tracing_invocation_reorder proposal https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_ray_tracing_invocation_reorder.html ;
HLSL SER spec (HitObject::FromRayQuery) https://microsoft.github.io/hlsl-specs/proposals/0027-shader-execution-reordering
