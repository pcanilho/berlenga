---
title: "Lighting"
weight: 10
group: "Path tracing"
summary: "Thousands of path-traced lights, emissive surfaces as lights, and light caching and reuse."
share: "home-lights.jpg"
---

- **4096 lights** (upstream 64): camera-following light grid with resampled importance sampling.
- **Emissive surfaces as lights** (`rendering/pathtracing/emissive_lights`, `emissive_light_pool`): glowing meshes light the scene, their triangles picked by the light they send; the points light rays go to are drawn once a frame, before the trace.
- **Light visibility memory** (`rendering/pathtracing/light_visibility_memory`): hidden lights stop taking samples.
- **Radiance cache** (`rendering/pathtracing/radiance_cache`): bounces end on cached light, which fades soon after a lamp goes off or a door shuts. Short bounces among leaves and grass use smaller cells (`radiance_cache_fine_levels`), and a bounce that ends there can skip the hit shader (`radiance_cache_before_hit`, off by default).
- **Transmission bounces** (`rendering/pathtracing/transmission_bounces`): glass, ice and water get their own bounce budget; matches 6 bounces in about 70% of the time, so icicles under an eave no longer go dark at the default 3.
- **Light reuse** (`rendering/pathtracing/light_reuse`, off by default): ReSTIR DI reuses light samples across pixels and frames.
- **Indirect light reuse** (`rendering/pathtracing/indirect_reuse`, off by default): ReSTIR GI; rooms and shade lit by bounced light are far less noisy at the same samples.

  ![A window-lit room at 4 samples per pixel, indirect light reuse off and on](media/indirect-reuse.jpg)

  *Indirect light reuse: the same 4 samples per pixel, off then on; both brightened 3x to show the noise.*

- **Inline shadow rays** (`rendering/pathtracing/inline_shadow_rays_auto`; `inline_shadow_call_batch`, `inline_shadow_rays_auto_batched`): shadow rays run inline when no material needs its own shadow test; custom shaders run theirs once after the walk.
- **Shadow roulette** (`rendering/pathtracing/shadow_transmittance_roulette`): shadow rays through dense grass and other back-lit casters end early by Russian roulette.
- **Bounce rate** (`rendering/pathtracing/bounce_ray_rate`): a share of the pixels light what their bounce rays hit each frame, in turn, for denoisers that gather light over frames.
- **Thin casters** (`rendering/pathtracing/thin_shadow_light_by_material`, `thin_shadow_ray_share`, `thin_shadow_share_by_throughput`, `ser_thin_shadow_hint`; `render_mode rt_thin_caster` in shaders): grass blades and leaves are opaque to the ray tracing hardware, and the light they let through comes from their material, with no shader run; where a material can't tell it, a share of the shadow rays measures it.
- **Sky rays by need** (`rendering/pathtracing/sky_ray_by_share`, `sky_light_sampling_by_need`): rays that check for open sky go mostly to the shade, where the sky's light counts, and are left out under an even sky, which the bounce ray finds by itself.
- **Light on transparents** (`rendering/pathtracing/transparent_lighting/enabled`, `bounce`, `bounce_block`): transparents drawn over a path traced frame, such as rain, smoke and glass, take direct, sky and bounced light from a light grid, refreshed only where they are seen.

- **Flickering lights** (`Light3D.flicker_mode`): a light-style pattern or a failing lamp with seeded faults, with its emissive material following.
- Shadow-only casters bounce light.
- **Cached far sun shadows** (`rendering/lights_and_shadows/directional_shadow/far_cascades_cached`, Forward+, and Mobile with `rendering/lights_and_shadows/mobile/cached_shadows`; `far_cascades_every_other_frame`, `swaying_casters_kept_from`, `far_cascades_kept_frames`, `kept_cascades_draw_movers`, `far_cascades_measured_turns`): the sun's far shadows redraw still casters only when they change, and moving ones each frame; while the sun and camera hold nearly still, the far cascades take turns, each redrawn every other frame, so no frame draws them all, in the frames the GPU's own times show to have the most room. On Forward+, swaying plants redraw every other frame or less often past the first cascade, and people, cars and particles every frame.
- **Plant shadows in compute** (`rendering/gpu_driven/shadow_compute_raster`): on Forward+, a compute pass draws swaying plants' small triangles into the sun's shadow maps, with the same shadows; larger triangles and cut-out materials stay with the hardware.
- **Cached shadows on Mobile** (`rendering/lights_and_shadows/mobile/cached_shadows`; `mobile/cached_shadow_restore`): the Mobile renderer keeps still casters of sun and lamp shadows in a cache, redrawn only where they change, and draws moving ones over it each frame; on tile-based GPUs the cache is restored inside the moving casters' shadow pass.
- **Contact shadows on Mobile** (`rendering/lights_and_shadows/mobile/screen_space_shadows`): the Mobile renderer draws Forward+'s screen-space sun shadows where it draws a depth prepass, as with ambient occlusion on.
- **Thin shadow casters** (`render_mode thin_shadow_caster` in shaders): surfaces a pixel or two wide, such as grass blades, cast a line as contact shadow instead of a wedge, and short turf keeps its shadow.
- **Single-pass lamp shadows** (`rendering/lights_and_shadows/positional_shadow/single_pass_lamps`): on Forward+, what moves in the shadows of all spot and omni lights is drawn in one pass, and a mesh several lights see is one instanced draw.
- **Soft sun shadows** (`DirectionalLight3D.light_angular_distance`; `rendering/lights_and_shadows/directional_shadow/receiver_plane_bias`, off by default): on Forward+, shadows blur as wide as a sun of that size makes them, matching path tracing; the second setting keeps surfaces turned away from the sun free of speckle.
- **Shadow detail by texel** (`rendering/mesh_lod/lod_change/shadow_texel_lod`): lamps and suns draw each caster no finer than their shadow map can show. Generated trees and shrubs carry simpler shadow-only levels for it, with every leaf keeping its place and area.
- **Smoke shadows** (`rendering/lights_and_shadows/smoke_shadows/mode`, off by default; `size`, `max_distance`; `GeometryInstance3D.transmittance_shadow_density`): particle and billboard smoke casts soft sun shadows on the ground, walls and smoke behind it; Fourier keeps shading through a plume's depth.
- **Smoke shadows from lamps** (`Light3D.smoke_shadow_enabled`; `rendering/lights_and_shadows/smoke_shadows/max_lamps`, 0 by default; `lamp_size`): omni and spot lights cast soft shadows through particle smoke, and the smoke shades itself in their light.
- **Bounced light on Mobile** (`rendering/global_illumination/sdfgi/mobile/enabled`, off by default): the Mobile renderer lights every surface from SDFGI's probe grid, the way Forward+ lights moving objects, with a smaller cascade (`mobile/cascade_size` 64) sized for phones.
- **Thin-geometry ambient occlusion** (`rendering/environment/ssao/visibility_bitmask`, `visibility_bitmask_thickness`): screen-space ambient occlusion treats each depth sample as a thin slab, so grass and leaves darken only what lies just behind them.
- **Ambient occlusion on Mobile** (`Environment.ssao_enabled`): the Mobile renderer draws Forward+'s screen-space ambient occlusion from a depth prepass, with normals rebuilt from depth, and shades only ambient light with it.
- Lit raster transparents and rain (`rendering/pathtracing/max_transparency_layers` 0), still traced in reflections.
