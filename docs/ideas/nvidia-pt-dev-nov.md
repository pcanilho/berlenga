# NVIDIA's `nvidia-pt-dlss-dev` commits of 1-3 Nov: what we have, what to take

Status: Paulo picked all but position fetch (14 Dec); items 1, 4-9, 11 being ported.
Date: 2026-12-14.

## What is actually new

`nvidia-pt-dlss-dev` holds four NVIDIA commits after the July work:

| Commit | Date | Title |
| --- | --- | --- |
| `e403f89a33` | 1 Nov | Volumetric fog, decals, vertex capture, material improvements, alpha, OIT, depth fetch, primary surface replacement, specular MVs |
| `74b783cad1` | 2 Nov | Fix build after upstream merge (vanilla master of 30 Oct merged in `c412388c80`) |
| `964ff0ecba` | 2 Nov | Ray cones with position fetch and custom shader mips, Texture Mip and Mirror Guides views, curvature-aware mirror MVs, AS scratch shrink, PT-only culling, VRAM overlay |
| `1dd330f7a5` | 3 Nov | ARM64 fixes |

The 1 Nov commit is **already on our main**. `nvidia-pt-dlss` `49a825dc52` (the squashed "NVIDIA: Pathtracer +
DLSS" that we ported in November, PR #93) has exactly the same tree as `e403f89a33` for all 210 files that commit
touches (`git diff e403f89a33 49a825dc52 -- <its files>` is empty). Fog with ray-query shadows, PT decals,
vertex capture, OIT, peeling, depth fetch, primary surface replacement and specular motion vectors came in with
the port. Nothing to do there.

`74b783cad1` only fixes the vanilla merge (renderer files changed by vanilla 23 Jun to 30 Oct). Vanilla stays on
the selective policy of [upstream-cherry-picks.md](upstream-cherry-picks.md).

So the real delta is `964ff0ecba` (47 files, +1782/-319) and `1dd330f7a5` (4 files, +57/-29). Their items are
compared with main (`c7b48e33`) below.

## Item by item

### 1. Custom shader mips (ShaderCompiler texture footprints): ADAPT, high value

NVIDIA: ShaderCompiler walks each `texture()` call's coordinate back through the shader's data flow (uniform
scale, affine math on `UV`/`UV2`), emits `textureGrad()` with the mesh UV footprint scaled by that math, and falls
back to the finest footprint when the math is unknown. Hit shaders get `rt_uv_ddx/ddy` from the ray cone.

Main: ray tracing stages have no implicit derivatives, and our custom hit shaders keep plain `texture()`, which
reads level 0 (`raytracing_custom_globals_inc.glsl`: "a textureGrad() given them reads the finest mip"). Every
ShaderMaterial in PT therefore samples mip 0 at any distance: the terrain, tree, rock, sand, mud, snow and water
shaders of our modules (191 `texture()` calls in the first 30 module shaders alone). Far surfaces alias into noise
that RR has to smear, and mip 0 thrashes the texture cache on bounces.

Technique: ray cones with shader LOD, Akenine-Moller et al., "Improved Shader and Texture Level of Detail Using
Ray Cones", JCGT 10(1) 2021, and Ray Tracing Gems ch. 20 (2019). Raster gets the same result from hardware
derivatives; NVIDIA's compiler pass is the way to give hand-written shaders those derivatives without rewriting
them. No newer published method replaces ray cones for this (checked 2024-2026 HPG/SIGGRAPH/JCGT; Unreal's path
tracer docs do not document its custom-material LOD).

Adapt: feed the pass from **our** cone, not theirs. Ours is anisotropic (footprint ellipse axes `rt_cone_uv_dx/dy`),
follows bounces (eye spread plus `RAY_PATH_FOOTPRINT` after diffuse scatters), handles triplanar and caustic
photons. Theirs is isotropic and stops after primary and mirror segments. Keep the mipmap bias of the render
buffers' samplers (bindings 16-27) as now.
Setting: `rendering/pathtracing/custom_shader_texture_lod` (off until it is compared on a real card). Risk: blur where a shader's coordinate math is
misread; the 100% crop raster vs PT check guards detail. Cost: ~500 lines (compiler pass + tests) plus hit shader
glue. 4090: trace time on meadow and valley, on vs off.

### 2. Ray cones for StandardMaterial3D: SKIP, ours is fuller

Theirs: `rendering/pathtracing/ray_cones` (on), isotropic gradients, primary and mirror paths only. Ours (since the
November port, extended since): anisotropic `textureGrad`, cones through every bounce, path footprint, triplanar
footprints in world units, caustic photon widths, mipmap bias. Nothing to gain.

### 3. Ray cone position fetch (`VK_KHR_ray_tracing_position_fetch`): PARKED (Paulo, 14 Dec)

Parked, not ported. If we ever want it, this is how NVIDIA built it (`964ff0ecba`) and what ours would need:

- RD: `ACCELERATION_STRUCTURE_ALLOW_DATA_ACCESS_BIT` (2048) and feature `SUPPORTS_RAYTRACING_POSITION_FETCH` (18),
  mapped to `VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_DATA_ACCESS_KHR` and the extension's feature struct in the Vulkan
  driver; `blas_create` refuses the flag without the feature.
- RenderRaytracing: one `_triangle_blas_flags()` used by every triangle BLAS (surfaces, mesh groups, merged
  MultiMeshes); `_sync_blas_data_access()` frees all geometry caches when the setting flips, so every BLAS is rebuilt
  with or without the flag.
- Shaders: `RT_RAY_CONE_POSITION_FETCH` define enables `GL_EXT_ray_tracing_position_fetch` and reads
  `gl_HitTriangleVertexPositionsEXT[0..2]` instead of three `fetch_position_vertex()` loads.
- Ours would also have to: keep the flag through compaction (compacted copies keep build flags), OMM builds, cluster
  BLASes on the Mega Geometry branch (cluster templates have their own flags) and refits; our cone reads positions
  in `rt_texture_cone()`, which is where the fetch would go.
- Decide by a 4090 A/B: BLAS memory (`MEMORY_ACCELERATION_STRUCTURES`) and build time against trace time of the
  meadow and valley, setting `rendering/pathtracing/ray_cones_position_fetch` on vs off.

Original assessment: TAKE OFF, measure, low priority.

Reads the hit triangle's three positions from the BLAS (`gl_HitTriangleVertexPositionsEXT`) instead of the vertex
buffer. Every triangle BLAS needs `ALLOW_DATA_ACCESS`, which costs AS memory and slightly slower builds
(Khronos proposal; nvpro sample 10 gives no numbers). NVIDIA ships it off. For us it would also have to play with
compaction, OMM and the Mega Geometry branch. Only a 4090 A/B can say if three saved loads per primary/mirror hit
beat the memory. Setting `rendering/pathtracing/ray_cones_position_fetch` (off).

### 4. Curvature-aware mirror motion vectors: ADAPT, medium-high value

NVIDIA: per hit, the triangle's signed normal curvature `k` from its edges and vertex normal deltas. The specular
motion vector uses the thin mirror equation: virtual image depth `d / (1 + 2kd)`, lateral magnification the same
ratio (clamped for concave focus). Primary surface replacement (mapping hits through the mirror plane) runs only
where `|k| * d <= 0.05`, i.e. the mirror is flat over the reflection distance. Reflection guide motion follows the
reflection only for metallic >= 0.9 and roughness <= 0.1.

Main: our mirror chain (`dlss_rr_householder`, several mirrors deep) treats every mirror as a plane, so the
reflection in a car body, chrome trim, the metro's curved panels or a bent wet sheet moves at the wrong speed under
RR (smearing or ghosting) and gets replaced as if planar.

Technique: paraxial mirror optics (thin mirror equation), the curved-reflector case of specular motion estimation.
The general method is path-space motion estimation (Zimmer et al., "Path-space Motion Estimation and
Decomposition", EGSR 2015) and NVIDIA's own patent family on motion vectors through multiple reflective and
refractive interfaces (US 12,315,064 B2, May 2025); DLSS RR takes a specular motion vector guide for exactly this.
NVIDIA's closed form is the cheap first-order form of those. Adapt it into our chain (curvature of the first
mirror, flat test before replacement, the rest of our chain unchanged).
Setting: `rendering/pathtracing/dlss_rr/curved_mirror_motion` (on). Cost: ~150 shader lines; a few loads for
metal primary hits only. Risk: low; test on the metro train and a car under RR on the 4090.

### 5. Texture Mip debug view: TAKE, adapted to our cone

Colours each primary hit by the mip its albedo samples (red mip 0 ... magenta 7+); metal mirrors show what they
reflect. This is the tool for our "path tracing must not remove detail" rule: it shows at a glance where PT reads
a coarser mip than raster. Built on our `rt_tex_dx/dy` and `rt_tex_lod`; with item 1 it also covers custom
shaders. Debug enum 30 is free (our list also ends at 29). No image change.

### 6. Mirror Guides debug view: TAKE with item 4

Grey: not a mirror; yellow: motion follows the reflection (red tint convex, blue concave); green: replaced. Enum 31.

### 7. Acceleration structure scratch shrink: TAKE

The shared scratch buffer doubles up to `max_scratch_buffer_size_mb` (256) and never shrinks, so a load spike
(world streaming a cell, the first frames) keeps up to 256 MB for the session. NVIDIA's sizer keeps the batch peaks
of the last minute in 10 s buckets and reallocates to 2x that peak (min 32 MB) once nothing grew for 10 s. Same idea
as NVIDIA RTXMU's scratch suballocation and release (RTX Memory Utility, NVIDIA developer blog). Fits the PT gap
list's "VRAM growth fix". ~120 lines, no image change, no setting needed beyond the existing cap.

### 8. PT-only culling: ADAPT

NVIDIA skips, when the path tracer does not use the raster list, the per-instance light/probe/decal/VoxelGI
pairing, the geometry list itself and the occlusion buffer update, and the shadow cascade culling.

Main already skips the shadow cascades and directional shadow culling under PT (`renderer_scene_cull.cpp`), but
still pairs every visible instance with lights (a heap per instance) and updates the occlusion buffer each frame.
We cannot copy their gate: under path-traced transparency we still need the list for screen overlay shaders
(distant weather veils), and the game runs `max_transparency_layers = 0`, which uses the raster list. Adapt: skip
the pairing and occlusion update whenever the raster list draws no lit geometry (PT transparency on, overlays
only), keep the list for overlays. Gain is CPU on big worlds (landscape, valley, the open-world game), none for
the game's own scenes. Measurable in the cloud (headless CPU time of the cull, valley S1).

### 9. VRAM overlay in the editor's frame info: TAKE, adapted

Adds VRAM total, textures, buffers, BLAS and TLAS MB to the 3D view info. Main already counts
`MEMORY_ACCELERATION_STRUCTURES` and has the `RD_MEMORY_REPORT` log; add the BLAS/TLAS split and the lines. Small.

### 10. Texture streaming feedback from PT hits: SKIP

We have our own (bindings 53/54, `RTStreamingFeedback`). Theirs takes binding 42, our light grid's.

### 11. ARM64 fixes: TAKE the diagnostics only

Platform part (OpenGL fallback on Windows on ARM): we ship no ARM64 builds, skip. Take the Streamline per-feature
support lines, the `sl.interposer.dll` load error text and the two RR fallback warnings (RR asked without DLSS
scaling, RR unsupported): they explain silent RR failures like the November `MissingInputParameter` hunt.

## Proposed order

One PR each, behind the settings named, Precheck green, lavapipe stills, 4090 lines to the next grouped run:

1. Scratch shrink + VRAM overlay + Streamline diagnostics (small, no image change).
2. Texture Mip debug view (tool for the next steps).
3. Custom shader mips on our cone.
4. Curvature-aware mirror motion + Mirror Guides view.
5. PT-only culling, adapted.
6. Position fetch: parked by Paulo (14 Dec), documented in item 3.

## Sources

- NVIDIA-RTX/godot `nvidia-pt-dlss-dev`: `964ff0ecba`, `1dd330f7a5`, `e403f89a33`, `74b783cad1`.
- Akenine-Moller, Crassin, Boksansky, Belcour, Panteleev, Wright, "Improved Shader and Texture Level of Detail
  Using Ray Cones", JCGT 10(1), 2021. https://jcgt.org/published/0010/01/01/
- Akenine-Moller et al., "Texture Level of Detail Strategies for Real-Time Ray Tracing", Ray Tracing Gems ch. 20, 2019.
- Khronos, VK_KHR_ray_tracing_position_fetch proposal; nvpro-samples vk_raytracing_tutorial_KHR sample 10.
- Zimmer, Rousselle, Jakob, Wang, Adler, Jarosz, Sorkine-Hornung, Sorkine-Hornung, "Path-space Motion Estimation and
  Decomposition for Robust Animation Filtering", EGSR 2015.
- US 12,315,064 B2, "Motion vector optimization for multiple refractive and reflective interfaces" (NVIDIA), 2025.
- NVIDIA, "Reducing Acceleration Structure Memory with NVIDIA RTXMU", developer blog.
