# One lighting shader for every material's hit

`rendering/pathtracing/shared_hit_lighting` (off, needs a restart). A closest hit shader is a small material and a large
lighting (light sampling, light rays, the bounce, the denoiser's guides), and every material's hit group carries its own
copy of the second. With the setting on, a path's hit runs its material alone, and one shader lights the hits of all
materials.

## Why

Nsight on the 4090, bamboo meadow, build 46c191a710: the ray tracing units are busy 16.4 % of the trace, the largest
stall is "no instruction" (22.9 %), and 42 % of the L2 cache's traffic is code and constants. The meadow has 16 material
groups. A hit group is 65,223 instructions (RADV, below), of which the material is under a tenth. Threads that wait for
code are what 16 copies of the same lighting would give. That they are the cause is not shown: no test has yet changed
the number of copies alone.

## Technique

Two-step shading: execute the hit object for the material, then point it at another shader table record and execute it
again.

- HLSL proposal 0027, "Shader Execution Reordering", describes it with `HitObject::SetShaderTableIndex`:
  https://microsoft.github.io/hlsl-specs/proposals/0027-shader-execution-reordering/
- id Tech 8 (Sousa, SIGGRAPH 2025) stores a packed hit for each ray and lights it with fewer than ten shaders:
  https://advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf
- MegaLights (Unreal Engine 5, SIGGRAPH 2025) keeps the material's evaluation apart from its light sampling:
  https://advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf
- Indiana Jones and the Great Circle: what a thread keeps alive across reordering decides its gain:
  https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/

In Vulkan: `hitObjectRecordHitWithIndexNV` with the attributes read back, or
`hitObjectSetShaderBindingTableRecordIndexEXT`, then execute. There is no second trace and no second reordering, so
threads keep their material's order for the lighting. The EXT proposal does not say whether one hit object may be
executed twice; the validation layers and the 4090 have to agree (see "Open").

## Built

- The shader table holds 8 records a slot in place of 4 (`rt_sbt_ray_types`). Types 4 to 7 are the same four ray types
  with a closest hit that ends after the material (`RT_HIT_STEP` 1, a specialization constant). One last slot,
  `RT_SBT_LIGHT_SLOT`, holds the lighting (`RT_HIT_STEP` 2) for camera and bounce hits.
- Only the ray generation's main path loop asks for them. The guides', photon, subsurface, ReSTIR and GI rays keep the
  whole hit shader.
- The payload carries 12 more words, 84 bytes in place of 36 (`raytracing_hit_surface_inc.glsl`): normal, albedo and
  alpha, roughness, metallic and specular, emission, backlight, coat, the cached light, a normal of its own for rested
  grass, flags. The lighting reads the triangle again.
- What does not fit keeps its whole shader: transmission, a refractive index, subsurface light, hair, anisotropy under a coat, swept
  sphere hits, premultiplied alpha, a coat normal beside a normal of its own. The material step answers "not mine" and the ray generation
  runs the whole hit shader (`payload.hit_t` = -FULL_HIT_SCALE t, as the cheap camera hits do). Materials whose code writes
  one of the first four, and procedural ones, never get a material step (`_writes_rare_lobe`).
- Anisotropy and its tangent take the coat's 16 bits (7 and 9: half a degree or so), as no material here has both. Grass
  blades have it (their fibres' streak): without it a sixth of the meadow's hits asked for their own shader after all.
- The words are zeroed once read, and a hit keeps only the rest of its payload across its own rays
  (`rt_payload_keep()`): 24 registers less at the peak.
- A rested grass tile's hit is one of many blades (docs/ideas/grass-patches.md). The lighting step finds the blade again as
  the material step did (`RT_REST_VARIANTS` in the base shader): the tile's own row has no normals, so without it the blade
  loses its shadow offset, its curvature and its motion.
- Off, no shader changes: everything is behind `RT_SHARED_HIT_LIGHTING`.
- Without reordering in hardware (`use_shader_execution_reordering` off, or no extension) the setting does nothing.

## Sizes

RADV, offline, navi31, the meadow's flags, a custom material (`tools/rt_shader_stats`):

| closest hit | instructions | spilled registers |
| --- | --- | --- |
| whole, as now | 65,223 | 2,071 |
| material step | 6,163 | 0 |
| lighting step, once for all | 60,972 | 1,935 |

For the meadow's 16 materials that is about 1.04 million instructions before and 0.16 million with the setting.

## Checked

lavapipe has no hit objects. `tools/lavapipe/execute-again.patch` teaches a private build to run the last hit's shader at
another record, and `BERLENGA_PT_EXECUTE_AGAIN=lavapipe` uses it, so records, payload, lighting and refusals are the ones
a real device runs; only the Vulkan calls differ. `BERLENGA_PT_LEAF_COUNT=N` prints `RT_SHARED_LIGHT_COUNT`.

On against off, same random numbers. "Lit" is the share of lit hits that took the one shader; the other hits ran their own.

| scene | lit by the one shader | pixels off by more than 2 of 255 | mean on / off |
| --- | --- | --- | --- |
| bamboo grove, leaves | 100 % | 0.6 % | 1.0001 |
| 48 plants | 100 % | 0.1 % | 1.0001 |
| coats | 100 % | 0.2 % | 0.9998 |
| back light | 100 % | 0.2 % | 0.9999 |
| textures, coat, glass | 95.4 % | 0.1 % | 0.9998 |
| subsurface light | 89.3 % | 0.2 % | 1.0000 |
| hair | 79.0 % | 0.1 % | 0.9999 |
| anisotropic metal and paint balls | 100 % | 0.7 % (sparkles) | 1.0000 |
| water, glass | 47.1 % | 0.1 % | 1.0000 |
| rested grass tiles (persistent_mm rest) | 100 % | 0.06 % (3.7 % before the lighting step found the blade) | 1.0000 |
| walked grass (walk) | 100 % | 0.03 % | 1.0000 |
| plant parts (parts) | 100 % | 0.03 % | 1.0000 |
| vertex() shapes (shaped), displaced varyings | 100 % | 0.00 % | 1.0000 |
| cages | 100 % | 0.1 % | 1.0000 |
| premultiplied cards | 85.5 % | 0 | 1.0000 |
| terrain with a class map (survey_terrain) | 100 % | 0.6 % | 1.0000 |

The pixels that differ come from rounding (16 bit normals and half floats) that sends a later ray another way.

In the real bamboo meadow (docs/bench/grass --bamboo-shot --weather --wind=7,0 --day=200, no other setting changed) 14 of
14 material groups hand their surface over, and all 240,578 counted hits were lit by the one shader, none asking for its own.
Before the hand-over held anisotropy it was 88.2 %.

The shader check compiles 3,901 stages with the setting on, for NV and for EXT, without a failure.

## Open

- The 4090's time, and one run with the validation layers. The test is one launch with the setting on and one with it off,
  same shots: at least 3 ms less trace in the meadow makes it the default, under 1 ms stops this line of work.
- A scene of glass or water pays for a refused step and a whole hit after it. Water's own shader never gets a step; a
  StandardMaterial3D with refraction does and refuses.
- The larger payload is live across every path's trace.
- PR 923 moves Ray Reconstruction's mirror motion into the ray generation and changes the guides' alphas; the lighting
  step must follow when it lands.
