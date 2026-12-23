### Changed

- Path tracing: on by default: `rendering/pathtracing/tiny_far_cull` (11% less GPU time path tracing an open valley on an RTX 4090), `ser_termination_hint` (5% less frame time in a dense meadow), and `opacity_micromap_2state_sky_visibility`.
- Water: breaking lips and live water run on the GPU by default (`physics/physx_3d/water/breakers_gpu`, `live_water_gpu`).
- Mobile renderer: cached sun and lamp shadows are on by default (`rendering/lights_and_shadows/mobile/cached_shadows`).
- Sky: a grazing cloud path takes at most twice `cloud_steps` steps (`cloud_steps_grazing_max` 2, was 3).
