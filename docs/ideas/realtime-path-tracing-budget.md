# Real-time frames: 16.7 ms on the 4090, path traced and raster

Plan note, 4 Dec 2026, written before the code. The target is 60 rendered frames a second, path traced, on an RTX 4090,
with no visual loss against today's stills. DLSS Frame Generation then doubles what the screen shows; it does not
count toward the 60, because it adds latency and needs a steady base rate (NVIDIA recommends Reflex alongside it).

## Where we are

Measured on the 4090 (4 Dec), all as stills: 16 samples a pixel, native resolution, the clouds drawn whole each frame.

| shot | frame | where it goes |
|---|---|---|
| bamboo meadow, 1080x1920 PT | about 1 s | trace 620-630 ms (39 ms a sample), sky half-res 351-356 ms, sky setup 42-59 ms, AS build 1.0 ms, capture 0.6-0.9 ms |
| valley PT | 0.3 s | not split yet |
| coast PT | 0.3 s | not split yet |
| ridge PT | 0.1 s | not split yet |
| valley_hero raster | 1.6 s | not split yet (raster opaque pass split queued) |
| willow raster | 1.6 s | not split yet |
| coast raster | 2.2 s | not split yet |

So the stills are slow mostly by choice: 16 samples where a game takes 1, native pixels where a game upscales, and the
sky's temporal reprojection switched off so a single frame has no stipple. None of that is how a game runs. The first
job is to measure the scenes the way a game runs them, and only then cut.

## What the shipped path tracers do

- **One or two samples a pixel, upscaled and denoised.** Cyberpunk 2077 Overdrive, Alan Wake 2 and Indiana Jones
  path trace one or two paths a pixel with two bounces or fewer, at a quarter of the output's pixels (DLSS
  Performance at 4K renders 1920x1080), with ReSTIR DI for lights and DLSS Ray Reconstruction as the denoiser and
  upscaler. Cyberpunk's path tracing ran at about 16 fps on a 4090 at native 4K; DLSS upscaling and Frame Generation
  are what made it playable (Tom's Hardware; NVIDIA GDC 2023 blog).
- **The trace is one big, divergent dispatch.** Chips and Cheese profiled Cyberpunk's path tracing: one ray-tracing
  call is most of the frame (26.4 ms on an RTX 4070 at 1080p); only 11.6 of 32 threads in a warp were active on
  average, at 42.7% of peak issue rate. Divergence, not ray count alone, is the cost. Shader Execution Reordering
  (SER) regroups threads by hit shader; NVIDIA reports about 24% in Indiana Jones and much more in Black Myth: Wukong.
- **Alpha-tested foliage gets opacity micromaps.** Indiana Jones' jungle: main trace 7.90 to 3.58 ms on an RTX 5080
  (see [opacity-micromaps.md](opacity-micromaps.md)). The fork has the runtime bake; plant materials here are solid
  geometry with no discard, so bamboo gains nothing from it, but cut-out cards elsewhere do.
- **Geometry detail is cut by distance in ray tracing.** Unreal traces Nanite through fallback or ray tracing proxy
  meshes, evaluates world position offset only within `r.RayTracing.Geometry.StaticMeshes.WPO.CullingRadius` (50 m in
  NVIDIA's UE 5.4 guide), and culls small far instances (`r.RayTracing.Culling.Radius` 300 m, `Culling.Angle` 1
  degree). Its guide names grass as a cause of high traversal cost and budgets about 100,000 instances after culling
  for 30 fps on consoles (Epic, Ray Tracing Performance Guide).
- **RTX Mega Geometry** (clustered LOD, partitioned TLAS, cluster BLAS animation) is the current answer for dense
  animated foliage: "Real-time Path Tracing of Massive Dynamic Foliage" (van Antwerpen et al. 2026) and The Witcher 4.
  The fork's order (Paulo, 4 Dec) is tetrahedral cages first, then Mega Geometry; see
  [animated-foliage-ray-tracing.md](animated-foliage-ray-tracing.md) and [tetrahedral-cages.md](tetrahedral-cages.md).
- **Sampling and reuse.** ReSTIR DI/GI/PT give a clean image from 1 sample. NVIDIA's unified DI+GI ReSTIR (2026)
  reports 35 to 15 ms at 1080p on an RTX 5880 Ada. In this project another thread owns ReSTIR (unified DI+GI
  reservoir, primary surface record, reuse and final shading passes feeding RR, sky NEE with MIS); this note plans
  around that pipeline and does not change sampling.

## The budget

At DLSS Performance (internal 1920x1080 for 4K output; 1440p output at 0.67 is about the same pixel count), with
Ray Reconstruction, on the 4090. GPU passes run in series; the CPU's frame preparation runs beside them and must also
fit 16.7 ms.

| pass | budget | today (bamboo, scaled to 1 sample at 2.07 MP) | owner |
|---|---|---|---|
| Acceleration structures: captures, cages, BLAS, TLAS | 1.5 ms | about 2 ms | this thread |
| Sky and clouds (the sky pass and its setup) | 1.0 ms | about 400 ms drawn whole; with reprojection unknown | clouds |
| Path trace: primary, two bounces, light sampling | 7.0 ms | about 39 ms | this thread (geometry, SER, LOD); ReSTIR thread (sampling) |
| ReSTIR reuse and final shading | 2.0 ms | not built | ReSTIR thread |
| DLSS Ray Reconstruction to 4K | 3.0 ms | to measure | this thread |
| Fog, water, weather, particles, post | 2.0 ms | to measure | owners |
| **total** | **16.5 ms** | | |

The trace needs about a fifth of today's cost per sample. The levers in order of expected payoff:

1. **Run the shots as a game does** (this note's first step, built): 1 spp, DLSS from half resolution, clouds
   reprojected, live frames timed. Until then every number above is a guess.
2. **Mesh LOD in the path tracer** (`rendering/pathtracing/mesh_lod`, built, off by default). The bamboo groves at 40
   to 80 m are traced at about 600k triangles each, at full detail, though their raster LOD at that range is a few
   percent of that. Turning it on keeps exactly what the raster draws in view, so it should hold detail at 100% crop;
   it must be shown side by side before it is the default. Mega Geometry's clustered LOD is the continuous version of
   the same thing, without pops.
3. **Radiance cache under fog.** The cache ends a bounce on a rough surface at a cell instead of tracing further. It is
   switched off whenever environment fog is on (`raytracing_radiance_cache_inc.glsl`), which is every weather shot,
   so those shots trace every bounce in full. A cache that stores surface light only, with fog applied along the
   segment, would bring it back. To the ReSTIR thread, through the coordinator, since it touches indirect light.
4. **SER coverage.** SER is on (`use_shader_execution_reordering`), but only some trace calls reorder. Check the
   heatmap, then reorder the bounce trace by hit shader where it does not yet.
5. **Cages and Mega Geometry** for animated plants: memory and AS upkeep, so every plant can sway without the 62 GB
   of issue 430.
6. **Instance culling of tiny far instances** for shadows and bounce light (Unreal's culling angle), on top of
   `offscreen_record_cull`, which already does it for MultiMesh records outside the view.

## Video memory

Streamline warns when a frame runs past the budget the OS gives the process (`sl::eWarnOutOfVRAM`): the bamboo wind
loop on the 4090 logged it 393 times at 1920x1080, so Ray Reconstruction ran with its resources at risk of paging.
Issue 430's peak there was 20.2 of 24.6 GB. Budget: 16 GB on the 4090 for path tracing at 1920x1080 internal, so the
OS, the compositor and DLSS keep their share, and the quality ladder sets lower budgets for smaller cards. The
captured plants are most of it (each holds displaced and rest vertices, attributes, replicated indices, previous
positions and a BLAS); tracing them at the raster's LOD and tetrahedral cages are both memory cuts as well as
trace and build cuts. The realtime runs log memory through the run (`GRASS_MEM_EVERY`).

## Raster: the same 16.7 ms (Paulo, 4 Dec: raster must be performant too)

Raster is the path for every GPU without fast ray tracing, so it gets the same target: 60 rendered frames a second on
the 4090 at DLSS Performance, Frame Generation on top, no visual loss. Measured today: valley_hero 1.6 s a frame,
willow 1.6 s, coast 2.2 s; the S1 landscape view draws 4.3 M grass triangles (9.4k blades of 7 triangles per tile out
to about 175 m, thinned only in the shader), 1.1 M in boulders, 0.7 M undercoat, and its opaque pass runs at six times
its depth prepass on lavapipe (vertex bound). The 1.08 M-triangle footprint patch is gone from far views
(643ba330, sand thread).

| pass | budget |
|---|---|
| Depth prepass | 1.5 ms |
| Shadows (sun cascades, local lights) | 3.0 ms |
| Opaque | 5.0 ms |
| Sky and clouds | 1.5 ms |
| Water, transparent, particles | 2.0 ms |
| Volumetric fog | 1.0 ms |
| SSAO, SSR, post, DLSS upscale to 4K | 2.0 ms |
| **total** | **16.0 ms** |

The split (4090, S1 landscape view, last GPU profile of each run, build 97680448): everything on, 194.4 ms; opaque
65.2, depth prepass 17.0, shadows 17.2, sky half-res 31.9, 17.6 M primitives. Grass, plants, prints and boulders off
change it by 3 ms at most. The plain StandardMaterial3D ground instead of TerrainMaterial3D brings it to 97.3 ms:
opaque 1.78, prepass 0.35, shadows 0.63, with the same primitives. **The ground material's shader is about 97 ms of
the frame**, in every pass that draws the ground, prepass and shadows included; geometry is not the raster problem.
Left at all off: the sky (31 ms, issue 435), the refraction second layer 6.4 ms, the post-transparent compositor 3.4 ms.

What the established engines do for these costs:

- **Terrain materials: blend once, not per pixel per pass.** Shipped open worlds do not run the full layer blend for
  every pixel in every pass: Far Cry 4 and Battlefield bake the blended terrain into a virtual texture cache of pages
  around the camera and sample it once (Chen, "Adaptive Virtual Texture Rendering in Far Cry 4", GDC 2015; Widmark,
  "Terrain in Battlefield 3", GDC 2012); Unreal's Runtime Virtual Texturing does the same for landscapes. Depth-only
  passes (prepass, shadows) must not run the colour blend at all; only a displacement or alpha test belongs there.
  Within the blend, the usual savings are fewer layers per pixel (top weights only) and triplanar sampling only where
  the slope needs it.

- **Grass and small plants by distance.** Ghost of Tsushima (Wohllaib, GDC 2021, "Procedural Grass in Ghost of
  Tsushima") generates blades per tile in compute, with fewer vertices per blade with distance and whole tiles culled
  against the frustum and depth; far grass becomes the ground's own colour. Here the blades keep 7 triangles to 175 m
  and the far ones are thinned in the shader after the vertex work is spent. Fewer blades and fewer triangles per
  blade with distance, chosen on the CPU or in compute before the draw, removes that work. To the vegetation thread.
- **Mesh LOD and impostors everywhere.** Godot's automatic mesh LOD and visibility ranges (HLOD) already exist; the
  split shows which meshes draw at LOD 0 where they should not (the `--prim-report` list).
- **Occlusion culling.** Godot's occlusion culling (Embree, CPU) and the GPU-driven two-pass hierarchical-Z culling
  of Nanite (Karis, SIGGRAPH 2021 "A Deep Dive into Nanite Virtualized Geometry") skip what is behind hills and
  trunks. The open world's far ring has [far-ring-occlusion-streaming.md](far-ring-occlusion-streaming.md).
- **Shadows.** Foliage redrawn into every sun cascade each frame is a common top cost. Unreal's virtual shadow maps
  cache pages that did not change; with a moving sun and swaying plants the cache helps less, so far cascades at lower
  rates and coarser casters (impostors, LOD bias in shadow passes) are the usual answer.
- **DLSS Super Resolution and Frame Generation.** Already in the fork (`Viewport.SCALING_3D_MODE_DLSS`,
  `frame_generation`), so raster can render a quarter of the pixels as path tracing does.

The raster split job (O1 to O6, base with `--prim-report`, then grass, plants, prints and boulders, ground
material, and all off) is queued for the PC; with `--realtime --raster` it now gives frame times as a game runs.

## Measuring

`--realtime[=S]` on the grass and landscape benches (with `--raster` for raster): 1 spp, `Viewport.SCALING_3D_MODE_DLSS` at scale S (0.5 by
default), cloud reprojection on, then 240 live frames timed (`--time-frames=N`) and printed as `GRASS_REALTIME` or
`REALTIME` (mean, median and 95th percentile wall milliseconds). `--fg` adds frame generation. On the PC, with
`--gpu-profile`, vsync off and no frame cap, so the number is the frame's own cost. `--pt-debug=24` on the grass bench
renders the timing heatmap (where the trace spends its time).

## Results

- Ground material sampling (6 Dec): the S1 sweep (F2, 4090) put face_multiplanar at 21 ms of the 144 ms raster frame,
  rock detail at 9. Every scan sample is a hex-tiled read of three taps (Mikkelsen, "Practical Real-Time Hex-Tiling",
  JCGT 11(3) 2022) per projection plane, up to four planes on faces. Taps under 1% of the hex blend and planes under 1%
  of the face blend are now skipped and the rest renormalised: 1.95 taps a sample on average instead of 3, at most 2%
  of a weight moved to another tile of the same scan. Waiting on the 4090 for the time and a 100% crop A/B.
- Mesh LOD for swaying plants (4 Dec): captured surfaces, MultiMeshes included, now trace the level the raster
  draws (its index buffer over the captured vertices; the capture itself is unchanged). Grass bench default view,
  lavapipe 480x270: video memory 3386 to 2717 MB, BLAS triangles built 500k to 273k, refit 1.50 M to 1.02 M, the frame
  the same but for single blade edges. `--pt-mesh-lod` on the 4090 decides the default.
- Plants that jumped every 30 frames: the dynamic BLAS budget (`dynamic_blas_update_triangle_budget` 1.5 M,
  `dynamic_max_stale_frames` 30) held most swaying plants; on the plain grass bench 2343 of 2807 were held each frame.
  `--rt-unbudgeted` lifts it for realtime runs; the budget is to be sized per quality level.

## Sources

- NVIDIA, "Cyberpunk 2077 Brings Beautiful Path-Traced Visuals to GDC", 22 Mar 2023,
  https://blogs.nvidia.com/blog/2023/03/22/cyberpunk-2077-path-traced-visuals-gdc/
- Tom's Hardware, "RTX 4090 Gets Just 16 FPS in Cyberpunk 2077 RT Overdrive Preview", 2023,
  https://www.tomshardware.com/news/rtx-4090-16fps-cyberpunk-2077-overdrive
- Chips and Cheese, "Cyberpunk 2077's Path Tracing Update", 7 May 2023,
  https://chipsandcheese.com/2023/05/07/cyberpunk-2077s-path-tracing-update/
- Epic Games, Ray Tracing Performance Guide (Unreal Engine 5),
  https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine
- NVIDIA, UE5 Raytracing Guideline v5.4, 1 Jul 2024,
  https://dlss.download.nvidia.com/uebinarypackages/Documentation/UE5+Raytracing+Guideline+v5.4.pdf
- TechSpot on NVIDIA's unified ReSTIR research (2026),
  https://techspot.com/news/112130-nvidia-research-promises-2x-3x-faster-path-tracing.html
- van Antwerpen, Gautron, Biddulph, Kubisch, Schmid, Stich, "Real-time Path Tracing of Massive Dynamic Foliage",
  2026, DOI 10.1145/3820021
- Indiana Jones opacity micromap numbers: see [opacity-micromaps.md](opacity-micromaps.md)
