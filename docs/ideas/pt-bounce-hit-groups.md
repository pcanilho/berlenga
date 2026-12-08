# Bounce hit groups: a second ray type for rays past the camera's hit

Note, 8 Dec 2026. Part of the 60 fps path tracing roadmap ([realtime-path-tracing-budget.md](realtime-path-tracing-budget.md)),
after [pt-bounce-cost.md](pt-bounce-cost.md) (PR 440: radiance cache read before the material, RAY_PATH_FOOTPRINT).

## Problem

A hit shader is allocated registers for its worst path, whatever ray runs it. TerrainMaterial3D's closest hit is
about 388 k instructions with 38 k spilled VGPRs on RDNA3 (RADV null device, terrain VT notes, 925dbb85), and the
base closest hit 196-216 k with 13-15 k ([pt-register-survey.md] on the inline shadow branch). Much of that code only
runs for the camera's hit:

- the material's own branches on `RAY_IS_PRIMARY` (the terrain's full layer blend, where bounces could read the
  coarsest virtual texture page instead);
- the core's first-hit work in every closest hit: DLSS-RR guides, depth and motion writes, light reuse (ReSTIR DI)
  at the first vertex, the first layer of transparency peeling, first-segment fog.

A branch no bounce takes still costs bounces its registers (occupancy) and its spills.

## What others do (latest first)

- Unreal Engine path tracer (5.9 docs, current): `PathTracingRayTypeSwitch` gives a material different logic for
  camera rays (Main) and for indirect diffuse, indirect specular, volume and shadow rays; `PathTracingQualitySwitch`
  and the real-time `RayTracingQualitySwitchReplace` replace whole parts of a material for ray traced hits. Unreal
  builds path tracer permutations of each material (they cost shader compile time).
- Indiana Jones and the Great Circle (NVIDIA blog, May 2025; MachineGames, REAC 2025): the main trace's win was live
  state (222 to 84 spilled bytes, SER gain 11% to 24%, RTX 5080); hit shaders were trimmed below a register
  threshold so the common ones run without spills.
- Assassin's Creed Shadows (Advances 2025): terrain hits shade from a world-space atlas, not the layer blend (the
  terrain VT already is that atlas).
- RTXPT 1.9 (NVIDIA, design notes): one closest hit permutation per material, bounces looped in the raygen, hits
  reordered with SER, mips by ray cones; no separate bounce material.
- The SBT mechanism is the standard one for ray types (Ray Tracing Gems II, ch. 15, "The Shader Binding Table
  Demystified", 2021): hit group record = instance offset + sbtRecordOffset + stride x geometry index.

No newer source than these describes a per-ray-type hit group in a shipped real-time path tracer; Unreal's ray type
switch is the closest shipped equivalent, done at the material level.

## Design

- Each hit group slot gets two SBT records: `2 * slot` (camera) and `2 * slot + 1` (bounce). TLAS instances point at
  `RT_SBT_RAY_TYPES * slot`; traces pass `sbtRecordOffset` 0 or 1 with stride 0 (geometry index unused, as before).
- The bounce hit group is the same SPIR-V with specialization constant 1 (`RT_BOUNCE_HIT_GROUP`) true. In it
  `rt_ray_is_primary()` is false at compile time, and the closest hit's bounce count is at least 1
  (`rt_hit_bounces()`), so the driver folds out every first-hit branch, the material's `RAY_IS_PRIMARY` ones included.
  No extra glslang compile: the driver builds one more pipeline library a material (the hit group library cache keys
  on the specialization constants).
- The raygen picks the record with `rt_sbt_ray_type(flags)`: 1 for every ray that is not primary (bounces, shadow
  rays, guide and photon rays), 0 otherwise. A bounce group only ever runs rays for which `rt_ray_is_primary()` is
  false, and its closest hits never run for shadow rays (they skip closest hits), so folding is exact. Rays that stay
  on record 0 (camera, subsurface probes) run the full shader as before.
- Setting `rendering/pathtracing/bounce_hit_groups` (on). The build reads it for the libraries; the frame reads it
  (RT_MATERIAL_FEATURE_BOUNCE_HIT_GROUPS) for the record, so turning it off at run time is an A/B in one launch: every
  ray goes back to the camera's groups. A slot without a bounce group maps both records to its camera group.

## Costs and risks

- Twice the hit group libraries in the driver (pipeline precompile, PR 442, builds them with the variant).
- Two hit groups per material split SER's sort key; reordering already sorts by hit group, and camera and bounce
  hits rarely share a warp anyway.
- GPU instance writers on other branches (cluster LOD, GPU plants, world partition) must write the slot times
  `RT_SBT_RAY_TYPES` into the instance record's SBT offset.
- Traces on other branches (ReSTIR PT's replays) stay correct on record 0 until they pass `rt_sbt_ray_type()`.
