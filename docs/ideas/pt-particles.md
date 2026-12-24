# Particle systems in path traced frames

Rays reach a particle system wherever it stands, so the renderer simulates it, merges its drops into one mesh and builds
that mesh's structure anew every frame, whether or not the camera or any ray could show it. This note says what that
costs and which rule would cut it. The rule isn't built.

## Counted (24 Dec 2026)

`docs/bench/landscape --headless --particle-report=x,y,z[;x,y,z]` lists the systems of the built world from any point.
The valley, clear weather, 300 frames after it was built, a 1440 line picture:

| From | Systems | A drop under a pixel |
|---|---|---|
| usual view | 41 | 32 |
| valley floor | 41 | 35 |
| slope | 41 | 35 |

- Four of them are rain, roof drips, snowfall and blowing snow. In clear weather they sleep (`GPUParticles3D.active_amount`): a drop each.
- The other 37 hold about 118,000 triangles, nearly all in spray: drops of 48 triangles and 6 cm at most, 0.03 to 0.3
  pixels from the usual view. 19 of the systems are the smallest spray there is, 64 drops beside a small fall 0.7 to 2.2 km away.
- A 4090 log of the same scene, taken later in its life, also held one system of 144,000 triangles.
- The grass bench's bamboo meadow has no particle pass at all.

Time on a 4090 (path traced valley, 1440p, no plants): simulating every system 0.5 to 0.8 ms of a 55 to 100 ms frame;
building every structure of the scene, particles among them, 1.6 to 1.7 ms. So about 1 ms is the most a rule could give,
beside 40 to 75 ms for the trace.

## Why the existing size rule misses them

`rendering/pathtracing/cull_min_size` and `tiny_far_cull` measure an instance's box. A spray's box is some 10 m wide for
drops of a few centimetres, so it counts as a large object.

## What engines do

- Unreal Engine 5 ([performance guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine)):
  Niagara systems rebuild their structure every frame; the guide's console settings take Niagara sprites, ribbons and
  meshes out of ray tracing. Any instance under 1 degree or past 300 m is left out (`r.RayTracing.Culling.Angle`,
  `.Radius`), and `r.RayTracing.Scene.UseTracingFeedback` rebuilds only geometry that rays hit.
- No 2025 or 2026 talk on particles in path traced games turned up in a first search.

## The rule to build

- By the drop's size on screen, not the box's: the draw mesh's box times the largest scale of the process material.
- Out of the camera's view only at first: a system in view is simulated for the raster passes anyway, and distant spray
  in view still whitens a fall though each drop is under a pixel.
- To check: a mirror and a lake that show a system behind the camera, and the shadow of a dense one.
- To prove: a count in this valley at default settings of the systems left out, out of those above.
