# Raster mesh-shader clusters

Paulo asked on 4 Dec whether the cluster work applies to raster too. The path tracer traces captured surfaces as cluster
BLASes ([mega-geometry.md](mega-geometry.md)). This note brings clusters to raster: meshes cut into meshlets, each
meshlet culled on the GPU, and the survivors drawn with mesh shaders. The goal is to cut the raster triangle cost.
On the valley hero view, plants put 268 M primitives on screen and the shadow cascades put 244 M through the
pipeline, after the shadow texel LOD work (trees.md 9f).

## Sources (newest first)

- Ubisoft, "Micropolygon Rendering in Anvil" (GDC 2026; 80.lv 16 Mar 2026). This is the virtualized geometry that
  shipped in Assassin's Creed Shadows (2025): cluster streaming without authored LODs, rasterization and culling work,
  and a deferred material system. The slides are not public, and the summaries name no numbers.
- Unreal Engine 5.7 (Nov 2025) Nanite Foliage (Experimental). Nanite Voxels draw dense far canopies as voxels, Nanite
  Assemblies share parts, and Nanite Skinning moves them in the wind. Epic gives no numbers. The base design is still
  Karis et al., "Nanite: A Deep Dive" (SIGGRAPH 2021): a cluster DAG, two-pass HZB occlusion, hardware raster for big
  triangles and software raster for small ones.
- NVIDIA `vk_lod_clusters` (2025-2026, nvpro-samples). One cluster LOD hierarchy and one streaming system feed both
  rasterization and ray tracing. Raster draws the traversal's cluster list with a mesh shader (VK_EXT_mesh_shader or
  VK_NV_mesh_shader). Its compute software rasterizer "is typically not faster" than the mesh shader. Culling is
  frustum plus last frame's HiZ, with two-pass variants. All of it runs indirectly, with no readbacks.
- AMD GPU Work Graphs mesh nodes (DirectX 12 preview, updated Nov 2025). Mesh shaders launched from a GPU work graph.
  There is no Vulkan equivalent, so this is out of reach here.
- Remedy, Alan Wake 2 (Northlight, 2023): mesh shaders and meshlet occlusion culling, everything an occluder
  (far-ring-occlusion-streaming.md). Bevy virtual geometry (0.14-0.16): two-pass meshlet occlusion, "culling is the
  biggest bottleneck".
- meshoptimizer 1.1 (vendored, 2026): `meshopt_buildMeshlets` (at most 256 vertices and 512 triangles), meshlet
  bounds (sphere and normal cone) and the meshlet codec. `clusterlod` builds the LOD DAG that `vk_lod_clusters` uses.
- No source newer than these covers a mesh-shader cluster raster in a shipped Vulkan title with numbers.
  SIGGRAPH 2026 Advances had no geometry-pipeline talk; its geometry talk was Hable's adaptive tessellation.

## Where the fork stands

- RenderingDevice has no mesh or task stages. Godot's raster is vertex-shader based, and the GPU MultiMesh cull
  (PR 441) culls whole instances per view.
- Lavapipe exposes VK_EXT_mesh_shader, so the cloud can check the mesh-shader path for correctness, but not for
  speed.
- RTClusters already cuts LOD 0 indices into clusters of 128 triangles and 256 vertices for the path tracer.

## Plan (each step pushed on its own, settings under `rendering/mesh_shading/`, on where supported)

1. **RD mesh shading.** Add task and mesh stages to RenderingDevice, the shader container and the GLSL builder
   (`#[task]`, `#[mesh]`). Render pipelines without vertex input, and `draw_list_draw_mesh_tasks`, its indirect form
   and its indirect-count form. Add a capability query, with VK_EXT_mesh_shader in the Vulkan driver. A lavapipe test
   draws a meshlet grid and compares it with the vertex path.
2. **Meshlets per surface.** Build them when a surface is first drawn on this path, with meshopt_buildMeshlets: 64
   vertices and 124 triangles (Kubisch, "Introduction to Turing Mesh Shaders": 64 and 126, rounded down for 4-byte
   index packing; to measure on the 4090 against 128 and 256, RTClusters' size). Store bounds
   from meshopt_computeMeshletBounds. Upload one buffer per surface (meshlet headers, vertex remap, packed triangles),
   shared by every instance.
3. **Depth-only passes first.** Shadow cascades and the depth prepass drawn by a task shader. It culls each meshlet
   against the view frustum (the cascade's frustum for shadows), its normal cone (skipped for double-sided
   materials), and last frame's HiZ for the camera view (the occlusion pyramid PR 441 builds). Then a mesh shader runs
   the material's vertex() per meshlet vertex. Shadows come first because they carry the most primitives (244 M) with
   no shading.
4. **Colour pass.** The same path for opaque colour passes, drawing exactly the triangles of the depth prepass so
   equal depth testing holds.
5. **MultiMesh copies.** One task workgroup per (instance, meshlet group), reading PR 441's surviving instance list,
   so per-instance and per-meshlet culling stack.
6. **Cluster LOD.** A meshopt clusterlod DAG per surface replaces whole-surface LOD switches. The cut is chosen per
   cluster on screen error, as in `vk_lod_clusters`, and the path tracer's RTClusters can take the same cut. This
   step comes after the 4090 numbers of steps 3 and 4.

## What the fork does (6 Dec)

- Step 1 (f29e0d2f): task and mesh stages in RenderingDevice and the Vulkan driver, mesh task draws.
  docs/bench/mesh_shading, lavapipe: `MESH_TEST differing=0`.
- Step 2 (8637760b): every static triangle surface and each of its LODs is split into meshlets on a worker thread
  right after it is added (`mesh_storage_meshlets.cpp`), not on first draw: the source arrays are only on the CPU then.
  64 / 124, `meshopt_optimizeMeshlet`, sphere and snorm8 cone bounds. One buffer per surface: a 16-word header with
  the vertex fetch layout and buffer addresses, 8-word records, vertex words, one word per triangle. Skinned, blend
  shape and in-place-edited surfaces keep the vertex path. Setting `rendering/mesh_shading/meshlets` (restart).
- Step 3, shadows (c5c92483): ShaderRD builds the task and mesh stages of a `USE_MESH_SHADING` variant from the
  vertex template, so material vertex() code and varyings run unchanged in the mesh stage (inputs become globals the
  stage fetches by address, outputs become per-vertex arrays). Forward+ `SHADER_VERSION_MESH_DEPTH_PASS` draws static
  triangle surfaces, MultiMesh included, in shadow passes. The task stage tests 32 meshlets a workgroup: bounding
  sphere against the pass frustum and the normal cone (shadow passes cull front faces, so the cone is flipped there),
  only for materials that move no vertex. Setting `rendering/mesh_shading/shadow_passes` (every frame). On a CPU device
  the path is off unless `rendering/mesh_shading/cpu_devices` (lavapipe emulates it 4x slower than the vertex path).
  docs/bench/mesh_shadows, lavapipe: `MESH_SHADOW_TEST differing=0`. 4090 timing: next-batch-mega-geometry.md.
- Raster uniforms are reflected visible to vertex and fragment whatever stage uses them (Vulkan: vertex covers task and
  mesh), so the vertex and mesh variants share uniform set layouts.
- Step 4 (c01e6f83): the depth prepass and the opaque colour pass (with and without separate specular and motion
  vectors) take the same path; the mesh stage's position is invariant like the vertex path's, so the colour pass's
  EQUAL depth test holds whichever path drew each surface. The cone's facing follows the sign of
  det(clip_from_model) and the pass's culled face. Setting `rendering/mesh_shading/opaque_passes` (every frame).
- Step 5a, occlusion (464e86cf): after the prepass a compute pass builds a farthest-depth pyramid (reverse Z, min of
  2 x 2, power-of-two levels so texel x of level k covers pixels [x 2^(k+1), (x+1) 2^(k+1))). The colour pass's task
  stage projects the meshlet sphere's view-space box, takes the level where the rectangle spans at most 2 x 2 texels
  (the HiZ test of Hill and Collin, "Practical, Dynamic Visibility for Games", GPU Pro 2; Nanite and Granite use the
  same footprint rule) and skips meshlets whose nearest depth is behind every texel. Those draw nothing under the
  colour pass's depth test, so the result is exact. Kept for materials that move vertices, write DEPTH, use stencil
  or a non-default depth test. Setting `rendering/mesh_shading/occlusion_culling` (every frame). Lavapipe:
  `--only=occlusion` differing=0; with the colour pass's depth test forced to ALWAYS it differs (hidden meshlets
  skipped).
- Step 5b, two-phase prepass (1c2ca0d4): phase 1 tests meshlets against last frame's pyramid from last frame's camera
  and lists those it hides (bound storage buffers, one indirect mesh-task record per draw). The pyramid is rebuilt
  from phase 1's depth and phase 2 redraws only the draws with listed meshlets, indirect, re-testing them. Anything in
  view after phase 1 is drawn in phase 2, so the prepass stays exact (Nanite's two-pass HZB; Granite). Needs motion
  vectors (last frame's camera). Lavapipe, views swapped every frame (`--flip`): differing=0, and 4577 px with phase 2
  skipped.
- MultiMesh copies (9a0eec83): the task stage places each copy by its 3D record, so every cull above runs per copy
  and per meshlet.
- One pyramid, one phase 2 (7 Dec, cluster LOD stack on PR 441): the mesh path's own pyramid (mesh_hiz.glsl) is gone.
  It tests against the camera's depth pyramid PR 441 builds (`_depth_pyramid_update()`, depth_pyramid.glsl; texels
  past the screen hold 0, never occluding), built for the mesh path alone when GPU-driven occlusion is off (its UBO
  then says disabled). Phase 1 binds last frame's pyramid when it is exactly last frame's (the scene data's previous
  camera is its camera). The prepass has one phase 2: one pyramid of phase 1's depth (`_mm_cull_dispatch_phase_two()`,
  or a forced update when only the mesh path listed meshlets), one pass drawing PR 441's phase-2 records and the mesh
  draws with listed meshlets, then the final pyramid for the colour pass and next frame. Lavapipe: occlusion flips
  differing=0 (with `--flip` too), 1225 px with phase 2 skipped; GPU MultiMesh `--test` passes (with `--taa` too);
  dice raster MultiMesh identical to the Mega Geometry branch.
- Next, once PR 441 is on main: its cluster LOD hierarchy (meshoptimizer clusterlod, built at mesh_add_surface) feeds
  this path instead of a second meshlet build, so step 6 picks the cut per cluster in the task stage; draws PR 441
  culls on the GPU (cull_command, cluster_job) keep its path until then.
- Not yet: occlusion in shadow passes (receiver masks from the camera's depth, Bittner et al. 2011) must agree with
  the sun shadow page cache (PR 443), which reuses pages across frames; per-triangle culling in the mesh stage waits
  for 4090 numbers.

Parity: raster with and without mesh shading must match at 100% crop. The same triangles are drawn, and culling only
removes meshlets that draw nothing.

## 4090 loss and fix (8 Dec)

The 7 Dec bamboo raster A/B put the mesh path at +11% frame median (depth prepass +42%, motion pass +13%). Two
causes, both against the vendors' guidance:
- Wind plants took the mesh path although their materials move vertices (not mesh_cull_safe), so no meshlet was ever
  culled: the path only redid the fixed-function vertex pipeline, which NVIDIA lists as not recommended ("Advanced API
  Performance: Mesh Shaders"). Such surfaces now stay on the vertex path; on the bamboo patch bench that is 208 draws.
- Task workgroups were one row per copy (ceil(meshlets / 32) x copies), so a one-meshlet leaf card used 1 lane of 32
  and launched one mesh workgroup; AMD asks for 32-64 elements per amplification group, as groups that launch little
  mesh work starve the mesh stage (GPUOpen, "Mesh shaders: optimization and best practices", 2024). Task lanes now
  walk the draw's (copy, meshlet) pairs, meshlet fastest (y holds rows past the x limit), and the payload is the
  first pair plus one byte per survivor: 36 bytes, down from 256 (NVIDIA: under 108).
No newer public source (2025-26) changes this guidance that I could find. BERLENGA_MESH_STATS=N prints draws, task
groups, pairs and lane use every N frames, with what one row per copy would have launched. Lavapipe mesh_shadows
checks (default, --only=shadow|opaque|occlusion, --flip, --count=2000) match the old build.

## On PR 441's head, for main (15 Dec)

Steps 1-5 of the stack (RD mesh shading, meshlets, shadow passes, prepass and opaque colour, task-stage occlusion
with PR 441's depth pyramid) were ported onto PR 441's head as one series, so mesh shading can reach main without
the rest of the stack. Everything is off by default (`meshlets`, `shadow_passes`, `opaque_passes`) until a 4090 A/B.

Research checked again for this step (newest first):

- Vulkanised 2026 (DevSH, mesh shading in practice): per-triangle culling in the mesh stage costs more than it saves
  on tiled GPUs. Meshlet culling in the task stage is the part that pays. That matches this path: no per-triangle
  culling until the 4090 numbers say otherwise.
- interplayoflight, "Meshlet culling" (May 2025): frustum plus Hi-Z occlusion per meshlet was about 40% faster than
  frustum alone on a dense scene. Same order as here (frustum, cone, then the depth pyramid).
- Alan Wake 2 (Erik Jansson, Remedy, Digital Dragons 2024): 64-vertex, 64-triangle meshlets; culling per instance,
  then per meshlet (frustum, contribution, Hi-Z), then per primitive in the mesh shader. Normal cones were tried and
  not shipped. Hi-Z saved 2.2 ms; 173 M triangles went to 10.6 M.
- AMD GPUOpen, mesh shader best practices (GDC 2024): up to 128 vertices and 256 triangles per meshlet, 128 threads,
  compaction in the amplification (task) stage, a small payload.
- NVIDIA, "Advanced API Performance: Mesh Shaders": 64 vertices and 126 triangles, payload at most 108 bytes; a mesh
  path that culls nothing only redoes the fixed-function vertex work (why moving-vertex materials stay on the vertex
  path, 8 Dec).
- Nanite (UE 5.x) uses mesh shaders for its hardware raster of big triangles; the cluster DAG and streaming are
  [geometry-streaming-pool.md](geometry-streaming-pool.md) and cluster-blas-main.md.

The fork's meshlets (64 vertices, 124 triangles, 36-byte payload) sit inside both vendors' ranges.

Port fixes found on lavapipe (the mesh_shadows bench compares the mesh path with the vertex path pixel for pixel):

- `SHADER_VERSION_LAST` on PR 441 is the index of the last motion ubershader, not a count. The mesh variants now
  start after it; before, the mesh depth variant shared that slot, a CPU device disabled it, and every mesh pipeline
  failed and fell back to the vertex path (the bench said 0 differing pixels because nothing drew on the mesh path).
- Shader container 6 (stack ec7a9ae8): raster uniforms are exactly vertex + fragment visible, so the mesh variants'
  set 1 layout matches the uniform set built from the vertex variant.
- PR 441's vertex code reads its record through `vertex_instance_index`, set only in the vertex `main()`. The mesh
  stage now sets it from the task stage's instance offset (fade 0); before, every MultiMesh copy read record 0.
- Draws that PR 441's GPU culling reduced to a survivor list (`cull_command`, `cluster_job`) keep the vertex path:
  the task stage would have to walk that list. Reading the list in the task stage is a later step, if the A/B shows
  the mesh path pays on plants.

Forward-clustered set 1: the mesh Hi-Z and the two recheck lists moved from 44-46 to 51-53 (43-46 are PR 441's
plants, 47 terrain VT, 48-49 single-pass cascades, 50 grass shadow LOD).

Lavapipe after the fixes: shadow 0 px, occlusion 0 px (also with `--flip`), opaque 1 px at 1/255 (rounding).
Full precheck passes (815 variants, spirv-val, smoke). Next: the raster page fetch (the mesh stage reads streamed
pages through BDA, [geometry-streaming-pool.md](geometry-streaming-pool.md)).

## What a vertex carries (28 Dec)

On the 4090 (slot 15, streamed rock on against off, the valley floor in raster) the same clusters cost 1.7 ms more in the
depth prepass and 9 ms more in the colour pass. What the colour pass adds per vertex is its outputs. NVIDIA asks to keep
them few, to pack them, and to let the pixel shader fetch what it can
([Advanced API Performance: Mesh Shaders](https://developer.nvidia.com/blog/advanced-api-performance-mesh-shaders/)).

A rock vertex carried about 55 numbers in 20 outputs: 29 of the engine's (position, normal, colour, two UVs, tangent,
binormal, two screen positions, the instance) and 26 of the rock material's, 20 of those the same for the whole stone.

- Rocks: the shared 20 go flat and packed as 9 (`v_copy`, `v_axes`, `v_foot` in `rock_generator.cpp`), 10 outputs to 5. The
  pictures differ by 1/255 at most. Not timed on a card yet.
- Not done: the current screen position could come from `gl_FragCoord`, and the binormal from normal, tangent and a sign.
