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
- Records hidden behind others: docs/ideas/mobile-occlusion-culling.md.
- Not on Mobile: clusters of MultiMeshes, multi-view jobs, the visible-record filter (they need a depth prepass Mobile
  does not run, or features phones lack). Heavy lone meshes are drawn by clusters: docs/ideas/mobile-cluster-culling.md.
- Reflection probes keep drawing every record. Multiview (VR) culls against the frustum around both eyes and measures
  LODs and ranges from its origin (23 Dec); both eyes' pictures are identical with the cull on and off.
- Settings shared with Forward+ (`rendering/gpu_driven/multimesh_culling`, `multimesh_visibility_range`).

## Built (22 Dec)

- `multimesh_cull_job_rd.h`: the Job struct both renderers upload (moved out of Forward+).
- `render_forward_mobile_multimesh_cull.cpp`: jobs, buffers (grown from the last render's needs), one dispatch per
  job then MODE_FILL, for the camera after its lists are filled and for the shadow views in `_render_shadow_process()`.
  Set 2 gets stand-ins where nothing is tested against a depth pyramid.
- **Storage buffers** (23 Dec): the shader declared Forward+'s 18, where Vulkan guarantees 4 a stage. The Mobile
  variants (`MM_CULL_BASIC`) leave out the 11 buffers of the passes Mobile has not, so they read 7 (8 since the shadow
  receivers, docs/ideas/mobile-shadow-receivers.md). The Vulkan Hardware
  Database's Android reports (all ages, 23 Dec 2026,
  https://vulkan.gpuinfo.org/displaydevicelimit.php?name=maxPerStageDescriptorStorageBuffers&platform=android&age=all):
  406 of 9,165 (4.4%) allow fewer than 18. Of those 369 allow 4 (Adreno 4xx and 5xx, Mali-T7xx and T8xx, first drivers
  of Mali-G71 and G72: 363 of them Vulkan 1.0, most on Android 7 and 8), 5 allow 8 (Raspberry Pi) and 32 allow 16 (Tegra
  X1 and K1, SwiftShader). Every other report allows 24 or more. Below 8 the pass is not made: every record is drawn, as with the setting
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

## Mesh parts under a MultiMesh (24 Dec)

A planted tree's, shrub's or bamboo's leaves are instanced parts of its mesh (`ArrayMesh.parts`,
docs/ideas/plant-assemblies.md, step 4). Under a MultiMesh the renderer draws them, and only Forward+ did: a
VegetationField3D's woody plants were bare branches on Mobile.

- As on Forward+: a part's instance has the owner MultiMesh as its base and the part MultiMesh beside it, and draws
  records x kept part records. The part's records are read in the vertex shader (set 2, binding 2), the counts and
  flags come in the push constant, and a specialization constant (`sc_assembly`) keeps the read out of every other
  pipeline. So the parts share their plant's transform, custom data, sway and visibility range.
- The cull tests each plant against each part MultiMesh's own box, and picks its level of detail and thinning
  (`mesh_set_parts_thinning()`) by the plant's distance. The box, the thinning and the state job are one function for both
  renderers now (`multimesh_cull_job_part_boxes()`, `assembly_thin_parts()`, `InstanceStateRD`).
- A cell holds few plants of many leaves, so a MultiMesh under 64 records is culled when it is heavy enough
  (`multimesh_culling_min_triangles`), as on Forward+.
- The cull's buffers grow to what the last frame asked for at once. They grew by a quarter a frame, and what did not fit
  was drawn uncut meanwhile: a field's first frames drew every leaf in every shadow split.
- Parts are tested one by one (`part_culling`) where the camera's plants are drawn in two phases
  (mobile-occlusion-culling.md). Not here: the path tracer's planes and cards.
- Needs 13 storage buffers a stage. Below that MultiMeshes draw without parts, as before, and `--verbose` says so: about
  4% of the Android reports above (369 allow 4, 5 allow 8).
- What others do is in plant-assemblies.md (Nanite Assemblies in Unreal 5.7 to 5.9, 2025 and 2026, is the newest shipped
  one). Mobile takes this fork's Forward+ design, so that the two renderers can't drift apart.

Lavapipe, `docs/bench/mobile_parity --subject=planted` (a hazel, a rowan and three bamboos in the wind, 320x180, against
Forward+): 17 dB without the parts (640x360, no wind), 34.4 dB with them; 43.8 dB from 40 m further away; 34.2 dB where the shrub changes
from its near to its far form. Instance state on against off: 36.2 dB, as on Forward+ (36.3): leaves a pixel wide.
Forward+ itself, plants, grass, hair, the planted slope and the far trees are the same to the byte as before. Headsets
(`xr_smoke`): the posts' arms are drawn in both views. Known cost: a headset's two views don't cull per
plant, so every plant of a MultiMesh in view draws all its leaves, thinned only by the nearest plant's level.

**What it reaches in the bamboo meadow** (`docs/bench/grass --bamboo-shot --weather --wind=7,0 --day=200 --raster`, default
settings, lavapipe at 160x90; `PERF_FEATURES`, summed over a frame's renders; since then the parts and
culling counts stand for its largest render, the main view with its shadows):

| | Mobile | Forward+ |
| --- | --- | --- |
| Parts tested on the GPU (`mesh_parts`) | 56,467,088 | 52,778,248 |
| Parts drawn (`mesh_parts_drawn`) | 1,859,970 | 795,028 |
| Plants and blades that work out their wind once (`state_records`) | 676,844 | 676,655 |
| Of them blades that keep their pose and colour (`state_records_whole`) | 613,946 | 613,946 |
| Left to the vertices (`state_records_left`) | 0 | 0 |
| MultiMesh draws not culled per record (`cull_uncut`) | 0 | 293 |

Forward+ draws fewer because it also culls against what hides a plant and leaves out what casts no visible shadow. The
leaves cost Mobile there 5.3 MB of video memory (878.3 to 883.6), and triangles: 7.5 million for the camera instead of
4.1, 20.3 million for the sun's shadows instead of 6.1. No GPU time from a phone yet.

The meadow's sky is darker round the sun than on Forward+: volumetric fog, which phones have off by default
(`rendering/environment/volumetric_fog/mobile/enabled`). With it on the sky alone is 35.2 dB from Forward+, without 17.

**Depth of field.** The meadow's still showed one more thing: leaves in focus before a blurred sky were blurred with it.
Composing the half-size blur, the raster passes took a pixel's share from the blurred copy's blur size where it was the
larger one; the compute version (Forward+) only does that for near blur, which is negative, and else goes by the pixel's
own. The two operands were swapped, in Godot's `master` too (24 Dec). `--subject=focus`, Mobile against Forward+: 23.5 dB
before, 30.5 dB after.

Compatibility draws the plants without their parts: bare branches.
