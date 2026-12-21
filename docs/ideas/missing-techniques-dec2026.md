# Performance techniques the fork does not cover yet (sweep of 16 Dec 2026)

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
