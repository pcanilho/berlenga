# MultiMesh culling, LOD and fades per record on Mobile

Issue #604, item 2. Forward+ culls, picks the LOD of and fades every record of a large MultiMesh on the GPU
(docs/ideas/gpu-driven-plants.md, steps 2a, 3b and 4). The Mobile renderer drew every record of a MultiMesh at the
LOD of its nearest point and faded whole MultiMeshes with alpha blending, so a VegetationField3D cell of a few hundred
trees cost the same at 10 m and 2 km, and its visibility-range swaps went through the sorted transparent pass.

## Latest first (checked 22 Dec 2026)

- Arm, "Mori to Nanite: billions of triangles on mobile" (June 2026): Unreal's Nanite runs on Mali, its clusters
  culled per frame in compute; GPU culling into indirect draws is a shipped path on current phones.
- Vulkanised 2026, "GPU driven rendering" (DevSH): one compute pass appends survivors, indirect draws read the
  counts. The batched form uses buffer device addresses, optional on phones.
- Unity 6 GPU Resident Drawer: GPU instance culling and per-instance LOD crossfade on every API with compute
  shaders except OpenGL ES, so Android Vulkan is in.
- Background: Haar and Aaltonen, "GPU-Driven Rendering Pipelines" (SIGGRAPH 2015); Wihlidal, "Optimizing the
  Graphics Pipeline with Compute" (GDC 2016); Jimenez 2014 (interleaved gradient noise for the dither).

What phones lack, so this avoids it: `drawIndirectCount` (VK_KHR_draw_indirect_count is optional and missing on many
Mali and older Adreno drivers), buffer device addresses for the batched form, and mesh shaders.

## Design

The same compute shader as Forward+ (`multimesh_cull.glsl`, MODE_CULL then MODE_FILL, not batched), so the two
renderers cull, band and fade a record identically:
- A job per MultiMesh (64 or more records) and view: the camera's colour pass and each shadow view (directional
  splits, omni and spot). Planes, the main camera for LOD and ranges, the mesh box grown by a third for wind.
- One plain indirect draw per surface and LOD band (no draw count buffer), the band's records from its first
  instance; the vertex stage reads the record through the list (set 1, binding 36), the list offset in the instance
  data's spare float as on Forward+.
- Visibility ranges per record with the dithered opaque crossfade (flat varying, fade in the entry's top byte), so
  RendererSceneCull's per-record range widening applies on Mobile too.
- Not on Mobile: depth-pyramid occlusion, the two-phase prepass, clusters of MultiMeshes, multi-view jobs, the
  visible-record filter (they need a depth prepass Mobile does not run, or features phones lack). Heavy lone meshes are
  drawn by clusters: docs/ideas/mobile-cluster-culling.md.
- Reflection probes keep drawing every record. Multiview (VR) culls against the frustum around both eyes and measures
  LODs and ranges from its origin (23 Dec); both eyes' pictures are identical with the cull on and off.
- Settings shared with Forward+ (`rendering/gpu_driven/multimesh_culling`, `multimesh_visibility_range`).

## Built (22 Dec)

- `multimesh_cull_job_rd.h`: the Job struct both renderers upload (moved out of Forward+).
- `render_forward_mobile_multimesh_cull.cpp`: jobs, buffers (grown from the last render's needs), one dispatch per
  job then MODE_FILL, for the camera after its lists are filled and for the shadow views in `_render_shadow_process()`.
  Set 2 gets stand-ins; Job.flags never asks for occlusion.
- **Storage buffers** (23 Dec): the shader declared Forward+'s 18, where Vulkan guarantees 4 a stage. The Mobile
  variants (`MM_CULL_BASIC`) leave out the 11 buffers of the passes Mobile has not, so they read 7. The Vulkan Hardware
  Database's Android reports (all ages, 23 Dec 2026,
  https://vulkan.gpuinfo.org/displaydevicelimit.php?name=maxPerStageDescriptorStorageBuffers&platform=android&age=all):
  406 of 9,165 (4.4%) allow fewer than 18. Of those 369 allow 4 (Adreno 4xx and 5xx, Mali-T7xx and T8xx, first drivers
  of Mali-G71 and G72: 363 of them Vulkan 1.0, most on Android 7 and 8), 5 allow 8 (Raspberry Pi) and 32 allow 16 (Tegra
  X1 and K1, SwiftShader). Every other report allows 24 or more. Below 7 the pass is not made: every record is drawn, as with the setting
  off, and the verbose log says so.
- **Lamps** (23 Dec, both renderers): a lamp's shadow map outlives the camera it was drawn for, but its records were cut
  by the visibility ranges from that camera, so plants out of range then cast no lamp shadow once the camera came to
  them. A lamp's map is now measured
  from an eye held until the camera has gone 2 m, as the sun's kept layers are, and drawn again when a MultiMesh of its
  comes into range, leaves it or has the range's edge among its records: of a plant's near, far and hull forms only the
  one in range casts. Its moving casters, drawn again each frame, go by the camera. A dual paraboloid
  omni light and an area light make no cull view, so they draw every record of every form, as they always have.
- Bands need `drawIndirectFirstInstance` (new `RD::SUPPORTS_DRAW_INDIRECT_FIRST_INSTANCE`: Vulkan feature, Metal
  always, D3D12 off): without it every record takes the instance's LOD. WebGPU's survey of Android browsers: 100% on
  Arm, Apple, Imagination, Samsung and Adreno 6xx and later, 0% on Adreno 5xx.
- LOD levels are picked on the colour surface as Mobile's `_fill_render_list()` does (no shadow-only levels and no
  shadow LOD floor on Mobile) and drawn from the pass's surface.
- The fade's discard sits behind the MultiMesh specialization constant, so no other pipeline loses early depth
  (Mali Forward Pixel Kill, Adreno LRZ).
- `BERLENGA_MM_CULL_STATS=1` prints `MM_CULL mobile jobs= commands= instances= drawn= bands=`.

Lavapipe, 2 x 3,000 LOD spheres over 200 m, sun (4 splits) and an omni light:
- Culling on vs off with LODs off: one pixel differs (draw order).
- With LODs: 10 jobs, 16,336 of 30,000 instance-views drawn, over 7 bands.
- Two forms of the same 3,000 records swapping at 32 to 40 m: the same near spheres, dithered ring and far boxes as
  Forward+; before, Mobile drew boxes everywhere (each MultiMesh by its centre).

Phone timing waits for devices (target: 25,000 to 30,000 trees, #604): [mobile-phone-checks.md](mobile-phone-checks.md).
