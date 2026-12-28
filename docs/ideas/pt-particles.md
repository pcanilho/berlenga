# Particle systems in path traced frames

Rays reach a particle system wherever it stands, so the renderer simulates it, merges its drops into one mesh and builds
that mesh's structure anew every frame, whether or not the camera or any ray could show it. This note says what that
costs, and the rule that cuts it for a waterfall's drops.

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

## The rule (24 Dec 2026)

A splash's flying drops end where all of them together cover less than one pixel (`modules/water/water_drop_range.h`): the
largest drop's width times the root of their number, on a picture of 2160 lines and 60 degrees. 64 drops of 6 cm end at
900 m, 1,211 at 3.9 km. It is the node's own visibility range, so raster, shadows and rays leave the system out alike
and it isn't simulated either; a mirror or a lake, which show a thing no larger than it is, lose nothing. The puffs of fine spray
beside the drops are far larger and stay.

Counted in the valley as above, sprays only (20 systems of the 41):

| From | Together under a pixel | Left out | Triangles left, all systems |
|---|---|---|---|
| usual view | 14 | 14 | 118,000 to 75,000 |
| valley floor | 16 | 16 | 118,000 to 66,000 |
| slope | 17 | 17 | 118,000 to 63,000 |

(One of the 14 lies within the 5 % margin that keeps a system from flickering at its end: it stays if it was in range before.)
Most of what is left is one spray of 58,128 triangles below the tallest fall, whose drops together cover 200 pixels from the usual view.
In a test at 3840x2160, 64 drops at 900 m changed no pixel without antialiasing and one pixel by 0.47 with 8x MSAA.

Why the sum and not one drop: distant spray whitens a fall though each drop is far under a pixel. Unreal's 1 degree would take
out whole falls at 1440 lines, where it is 24 pixels.

Not built: a rule in the renderer for any particle system. It would need each system's drop size, which custom process
shaders don't tell.
