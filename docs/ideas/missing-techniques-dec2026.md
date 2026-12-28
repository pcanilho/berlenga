# Performance techniques the fork does not cover yet (16 and 24 Dec 2026)

## 24 Dec: what could still win 3 ms or more outdoors

The sweep of 16 Dec (below) asked whether each technique existed in the fork. This one asks which would save time on
the frames as measured (RTX 4090, 1920x1080 for 2560x1440, medians of 23 and 24 Dec), leaving out what is being built:
page shaders for the ground, sun shadows and depth in compute, plant colour from the depth pass's IDs, cheaper light
rays and hit shaders.

| Frame | Total | Largest parts |
|---|---|---|
| Meadow, path traced | 35 ms | trace 22.5 (8.2 with the bounces off), structures 3.1, Ray Reconstruction 2.5, sky 2.3 |
| Valley from above, path traced | 57 ms | trace 44.6, of which the camera's hit 21.6 (its rays 0.6) and the first bounce 11.1 (its rays 0.6) |
| Valley floor and slope, path traced | | trace 74.8 and 41.9, the camera's hit about 44 of either in a separate, less steady measurement |
| Meadow, raster | 37 ms | depth 15.3, sun shadows 10.4, colour 2.9, sky 2.5 |
| Valley, raster | 25 ms from above, 34 to 59 on foot | colour 15, on foot 20 to 23 |

| # | Technique | Newest source | Expected | Rests on |
|---|---|---|---|---|
| 1 | Bounces for a share of the pixels each frame, Ray Reconstruction filling in the rest | RTXPT 1.9 (Oct 2026): 3/4 of the pixels by default, 1/2 in its two performance presets | Meadow 3.6 ms at 3/4, 7 at 1/2. Valley from above 5.7 and 11.5 | The bounces' measured share of the trace shrinking with the number of paths. Prototype: `bounce_ray_rate` |
| 2 | The camera's hit from a visibility buffer, shaded once outside the hit shaders | RTXPT 1.9 (its pre-pass writes one, paths start from it), DOOM: The Dark Ages (GDC 2026) | Valley only: up to 6 ms from above, less with every page shader that lands | Raster colours the same view in 15 ms, sun shadows included, against 21.6. Meadow: nothing (measured 9 Dec) |
| 3 | Plants' sun shadows traced in the raster frame, no shadow map for them | MegaLights (Unreal 5.7 to 5.9) | Meadow raster, at most 5 ms | Bare sun rays cost about 1.3 ms there, but the structures 3 more. Only if shadow maps drawn in compute fall short |

In the raster frames nothing else of 3 ms was found: after the depth pass, the sun shadows and the ground's colour,
all being rebuilt, no single pass is left that large. On foot in the valley the processor is the limit.

Checked and left out: the next frame's structures and trace on the async queue beside this frame's Ray Reconstruction
(RTXPT 1.9; Ray Reconstruction takes 2.5 ms and the sky already fills most of it, so at most 1.4 ms is left by
another count of 24 Dec), voxels for far plants (3% of the meadow's triangles), one light ray per bounce point (no gain on
the 4090, 24 Dec), a depth pre-pass bounding the camera's rays (lost 5 ms, 9 Dec), ORCA (2.7 ms slower in the meadow,
9 Dec), a lower render scale (Ray Reconstruction at 0.5 saves 9 ms and loses blown leaves; its own thread). Neural
Irradiance Volumes (2026, 1 ms) are trained per scene and hold for one or two moving things.

### 1. Bounces for a share of the pixels: `rendering/pathtracing/bounce_ray_rate`

**Source.** RTXPT 1.9's "sub-sampling": the primary surfaces and the guides are traced at every pixel, the main pass
only at three quarters, half or a quarter of them, a traced pixel weighed by 1 / rate and the rest left at zero noisy
light, sun and sky included, straight into Ray Reconstruction. Off with ReSTIR. This corrects variable-rate-ray-tracing.md, which held that
Ray Reconstruction takes no sparse input. NVIDIA names it a first step towards adaptive sampling; Call of Duty: Modern
Warfare 4 (SIGGRAPH 2026) picks the rate per pixel with a denoiser of its own, and "Forget Superresolution, Sample
Adaptively" (2026) finds a learnt choice of pixels at 1/4 sample better than a uniform one.

**Here.** 0.5 by default since 28 Dec, only in frames Ray Reconstruction runs in (the viewport scales with DLSS) and at
up to 4 samples a pixel. A frame traced without it keeps every sample's light, whatever denoiser the Environment asks
for, and so does a still of many samples (`BERLENGA_PT_BOUNCE_RATE_ALWAYS=1` lifts both for tests).

- The camera's hit, its guides and its own sun, sky and lamp light stay at every pixel. That differs from RTXPT, which
  thins those too: sun shadow edges among blades are the detail most easily lost, and bounces are the larger part.
- The bounce ray goes out from every pixel; the rate decides which of its hits are shaded. A skipped hit ends the path
  before its shader and before the SER reordering, a shaded one weighs 1 / rate, and a miss, the sky, keeps weight 1
  everywhere. This is Russian roulette moved past the visibility test, onto the one outcome that costs a shader. No
  published renderer was found doing it; RTXPT leaves the skipped pixels' sky to Ray Reconstruction. The price is the
  bare ray, about 0.6 ms for the whole first bounce in the valley, so at 1/2 up to 0.3 ms of the saving there.
- Which pixels: an 8x8 block ranked along a quadtree shuffled at every level (Ahmed and Wonka, SIGGRAPH Asia 2020),
  and a window over the ranks that moves on by its length each frame. 3/4 leaves out one pixel of every 2x2, 1/2 traces
  a diagonal of each, and at a rate in eighths each pixel is traced at it exactly over 8 frames.
- Full rate for reflections and glass (only the diffuse lobe is thinned), for subsurface scattering, whose direct light
  is found past the camera's hit, and in the radiance cache's training pixels (a dimmed or boosted path would
  be stored for others). No effect with the indirect reuse, whose variable rate does the same with its reservoirs.

**Cloud (lavapipe, 192x108, 64 samples, 3 bounces).**

| Scene | Rate | Mean, 0 to 255, against rate 1 | RMS |
|---|---|---|---|
| Leaf forest, 4,000 cards | 0.75 | -0.03 | 1.9 |
| | 0.5 | -0.04 | 2.7 |
| | 0.25 | -0.20 | 5.5 |
| Glass, cut-outs, lamps | 0.5 | -0.01 | 1.3 |
| The same with skin, wax and polished balls | 0.5 | -0.02 | 1.1 |

The differences are the noise left at 64 samples; the tone curve turns noise into a slightly lower mean. These rows are
from before the sky kept every sample, and all but the forest at 0.5 and the balls from before reflections did.

The forest under a sky alone, `sky_light_sampling_by_need` on, against 128 samples at rate 1:

| Sky | Samples | Rate | Mean | RMS |
|---|---|---|---|---|
| Even | 128 | 0.5 | 0.00 | 0.5 |
| | 2 | 1 | -2.88 | 20.7 |
| | 2 | 0.5 | -2.90 | 20.8 |
| | 2 | 0.5, the ray skipped too (first version) | -4.48 | 24.6 |
| With a sun's glow | 128 | 0.5 | 0.00 | 0.7 |
| | 2 | 1 | -3.65 | 23.1 |
| | 2 | 0.5 | -3.77 | 23.3 |

With that setting off the means at 128 samples stay within 0.03 as well, and so do rate 1 and 0.5 of each other with
`path_core` 2 at 32 samples. The skin, wax and polished balls under the even sky: 0.00, RMS 0.7 at 64.

**With other settings.** `sky_light_sampling_by_need` (on) leaves an even sky to the bounce ray alone; since that ray
is always traced, the two work together. What makes each bounce cheaper (light rays through leaves) and this do not add
up.

**4090, 28 Dec** (1920x1080 drawn for 2560x1440, Ray Reconstruction, v0.1.1; trace in ms, two shots each in turn):

| View | Rate 1 | 0.5 | 0.25 | First bounces' hits not shaded at 0.5 / 0.25 |
|---|---|---|---|---|
| Valley floor | 45.2, 44.9 | 41.3, 41.4 | 38.8, 38.9 | 37 / 55% |
| Valley, high view | 28.8, 28.7 | 27.4, 27.4 | 25.8, 25.9 | 39 / 59% |
| Meadow, standing | 12.4, 12.5 | 11.2, 11.3 | 10.1, 10.1 | 39 / 58% |
| Meadow, walking | 13.4 | 12.1 | 10.9 | 39 / 58% |

Less than hoped (1.2 to 3.7 ms at 0.5): 61 to 78% of those hits end in the radiance cache inside their shader anyway.
Pictures: the high view at 0.5 is as near rate 1 (48.5, 48.7 dB) as two shots at rate 1 are to each other (48.8). Meadow stills
against their own 64-sample references: 44.6 dB at 1, 44.2 at 0.5, 44.3 at 0.25. Crops at 100% of the floor and the walk,
with plants moving, show the same detail. Flicker from frame to frame wasn't filmed, so 0.25 waits for that.

**Open.** A sequence of frames in motion at 0.25. The slope, not timed yet. Then a rate per pixel: less where the sun lights the surface, more where the bounces
are all the light there is.

### Sources of 24 Dec

- NVIDIA, RTXPT 1.9.0, https://github.com/NVIDIA-RTX/RTXPT/releases/tag/v.1.9.0 , and its Docs/Design.md
- M. Olejnik, "Variable Rate Ray Tracing in Call of Duty: Modern Warfare 4", SIGGRAPH 2026 Advances,
  https://advances.realtimerendering.com/s2026/index.html
- "Forget Superresolution, Sample Adaptively (when Path Tracing)", 2026, https://arxiv.org/abs/2602.08642
- Coomans et al., "Real-time Rendering with a Neural Irradiance Volume", 2026, https://arxiv.org/abs/2602.12949
- A. Ahmed, P. Wonka, "Screen-Space Blue-Noise Diffusion of Monte Carlo Sampling Error via Hierarchical Ordering of
  Pixels", SIGGRAPH Asia 2020 (background; the pattern only)

# The sweep of 16 Dec 2026

Paulo asked whether we are missing anything big, optimisation-wise, from Unreal and the other engines. This sweep
read the 2026 releases and talks first, then checked each technique against the fork's notes (docs/ideas, 146 notes),
the coverage page (every optimisation item, last rechecked 16 Dec) and fork main at e0672bab.

## Verdict

Nothing big is missing from the path tracer, geometry, lighting or streaming side: every 2026 technique found is
already built, planned, or rejected with a reason. Three things are missing, all outside the path tracer core:

1. **Dynamic resolution** (holding the frame rate by varying the render size each frame). Every engine below ships it;
   the fork has none.
2. **Profile-guided, whole-program builds of the shipped binaries** (CPU side). Release and Precheck builds all pass
   `lto=none`, and nothing uses PGO.
3. **One check for frame generation and async compute together**, after RE Engine's 2026 finding.

## Ranked missing items

| # | Item | Who ships it | Expected gain on the 4090 | Cost | Image |
|---|---|---|---|---|---|
| 1 | Dynamic resolution under DLSS (SR and RR): render size picked each frame from last frames' GPU time, between a floor and the user's scale, into max-size buffers with a per-frame view rect | Unreal (`r.DynamicRes.*`, TSR and DLSS plugin), DOOM: The Dark Ages on PC ("Resolution Scaling Mode: Dynamic", target 60 by default), every console title; Streamline `DLSSOptimalSettings`/`DLSSDOptimalSettings` already return `renderWidthMin/Max` for it | Holds 60 fps on heavy frames instead of dropping. The trace is about 38 ms per megapixel (7 Dec gap analysis), so a frame 3 ms over budget at scale 0.333 needs about 0.30 for that frame. It does not lower the average cost of a settled scene | Medium-large: every render buffer the path tracer, ReSTIR, VT feedback and raster use must honour a view rect inside a fixed allocation; history reprojection must scale between rects; RR/SR get the per-frame subrect | Lower resolution only on frames that would miss the target; off unless the player sets a target. Must pass the 100% crop check at the floor |
| 2 | Link-time code generation plus PGO for the Windows release templates and editor | Unreal ships PGO builds (`-PGOProfile` / `-PGOOptimize`; UE 4.27 notes cite about 10%); Fortnite builds Windows with Clang; Microsoft added sample-based PGO to MSVC (May 2026) | CPU only: typically 5-10% of main-thread and render-thread time; the valley's main thread is about 7.6 ms headless, so roughly 0.4-0.8 ms there. No GPU gain | Small to build (`/GL` + `/LTCG`, a training run on the bench scenes, `/LTCG:PGOptimize`), large in CI time and runner memory. Godot's own MSVC default turns LTO off ("doesn't help"); that claim should be measured, not taken | None |
| 3 | Frame generation with async compute: check the async queue is not starved when DLSS-G is on | Capcom, "Implementing Real-Time Path Tracing in RE ENGINE" (GDC 2026): FG plus async compute left the direct queue idle until the queues were paired | Unknown until measured; the fork runs the sky, fog, SSAO and AS builds on the async queue and DLSS-G at 2x | One Nsight GPU Trace line with FG on vs off in a later 4090 run, not a build | None |

## Checked and already covered (newest sources)

| Source (2026) | What it adds | Fork |
|---|---|---|
| NVIDIA RTX Kit 2026.3 (22 Sep): Mega Geometry 2.0 cluster streaming, RTXDI 3.1, NTC 0.10, Neural Shading 1.4, Texture Filtering 1.3 | streamed CLAS, ReSTIR PT for RR, collaborative texture filtering | geometry-streaming-pool.md (PR 546), restir-pt.md (CGNS, decorrelation), texture-memory.md (NTC decided not now) |
| RTXPT 1.9 (Oct): GPU TLAS records, async RR overlap, sub-1 spp | | gpu-tlas-records.md, frame overlap 5bdfa928, variable-rate-ray-tracing.md |
| NVIDIA GDC 2026: Mega Geometry foliage LOD (The Witcher 4) | | far trees = clustered LOD + OMM (Paulo, 15 Dec) |
| HPG 2026: van Antwerpen (massive dynamic foliage), Gruen (animated geometry), Junkins (CGNS), Haydel (merged BVH nodes) | | vram-budget.md, tetrahedral-cages.md, restir-pt.md, optimisation.md (driver-side) |
| SIGGRAPH 2026 Advances: ORCA, variable rate ray tracing (MW4), Smolder, adaptive tessellation | | orca-radiance-cache.md, variable-rate-ray-tracing.md, clouds.md, raster-mesh-shader-clusters.md |
| GDC 2026 DOOM: The Dark Ages (visibility buffer, compute material dispatch, variable-rate compute shaders, GPU triangle culling) | | visibility-buffer.md, raster-mesh-shader-clusters.md |
| GDC 2026 RE Engine PT: RIS with light-grid bitmask, emissive alias tables, ReSTIR GI, BLAS on async compute | | light grid + visibility memory, emissive NEE (#105), restir-pt.md, frame-graph.md |
| Unreal 5.7-5.9: Nanite foliage/assemblies/skinning, MegaLights, Lumen Medium, Mesh Terrain, VSM and Nanite tweaks | | plant-assemblies.md, light-reuse.md / penumbra reuse; voxels rejected for traced far trees; Lumen is raster-only |
| Vulkan 2026: `VK_EXT_ray_tracing_invocation_reorder`, `VK_KHR_opacity_micromaps` | | SER and OMM are in (NV/EXT forms); the KHR promotions add nothing on the 4090 |

## Watch, not now

- `VK_EXT_descriptor_heap` (Feb 2026, NVIDIA driver 610+): replaces descriptor sets; NVIDIA gives no measured gain and
  the cross-vendor KHR form is due at the end of 2026. Revisit when it lands, for the CPU cost of uniform sets.
- `VK_EXT_memory_decompression` (GPU GDeflate): the streaming note already plans a GPU-decoded disk bitstream as a
  later stage; use this extension for it then.
- `EXT_present_timing`: pacing without frame generation; Reflex and DLSS-G already pace the FG path.
- Neural Radiance Cache (RTXGI 2.0, Quake III RTX at GDC 2026): an alternative to SHaRC + ORCA, not an addition.
- Not on a 4090: DLSS 5 (RTX 50 only), Dynamic and 6x Multi Frame Generation (RTX 50 only), FSR Redstone ray
  regeneration (AMD).

## Sources

- NVIDIA, "What's New for Game Developers: DLSS 5 ... and New RTX Kit Capabilities", 22 Sep 2026,
  https://developer.nvidia.com/blog/whats-new-for-game-developers-dlss-5-with-3d-guided-neural-rendering-nvidia-ace-updates-and-new-rtx-kit-capabilities/
- NVIDIA, "GeForce @ GDC 2026", https://www.nvidia.com/en-us/geforce/news/gdc-2026-nvidia-geforce-rtx-announcements/
- NVIDIA RTXPT releases, https://github.com/NVIDIA-RTX/RTXPT/releases
- HPG 2026 awards, https://www.highperformancegraphics.org/2026/ ; CGNS code https://github.com/orion-junkins/ReSTIR-CGNS
- SIGGRAPH 2026 Advances, https://advances.realtimerendering.com/s2026/index.html
- id Software, "Rip & Tear: Breaking Down the Rendering of DOOM: The Dark Ages", GDC 2026,
  https://schedule.gdconf.com/session/rip-tear-breaking-down-the-renderingofdoom-the-dark-ages/915274
- Capcom, "Implementing Real-Time Path Tracing in RE ENGINE for Resident Evil Requiem and PRAGMATA", GDC 2026,
  https://www.docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine
- Unreal Engine 5.7 and 5.9 release posts, https://forums.unrealengine.com/t/unreal-engine-5-7-released/2673913 ,
  https://forums.unrealengine.com/t/unreal-engine-5-9-released/2880274 ; 5.8 summary,
  https://80.lv/articles/unreal-engine-5-8-is-out-today-with-big-optimization-improvements-and-mesh-terrain
- DOOM: The Dark Ages settings (dynamic resolution, target 60), https://www.videogamer.com/guides/doom-the-dark-ages-best-settings
- Khronos, Vulkan BOF SIGGRAPH 2026,
  https://www.khronos.org/assets/uploads/developers/presentations/Vulkan_BOF_-_SIGGRAPH_Jul26.pdf ;
  NVIDIA descriptor heaps blog, https://developer.nvidia.com/blog/streamlining-resource-binding-with-end-to-end-support-for-vulkan-descriptor-heaps/
- Unreal PGO thread (UE 4.27 "10%"), https://forums.unrealengine.com/t/profile-guided-optimization-pgo-results-with-unreal-engine/1253240 ;
  Microsoft, "Introducing sample profile-guided optimization in MSVC", May 2026,
  https://devblogs.microsoft.com/cppblog/introducing-sample-profile-guided-optimization-in-msvc/
- Streamline headers in the fork: thirdparty/streamline/include/sl_dlss.h and sl_dlss_d.h (`renderWidthMin/Max`).
