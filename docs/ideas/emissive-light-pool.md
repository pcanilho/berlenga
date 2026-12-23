# A pool of points on the emissive surfaces, drawn before the trace

`rendering/pathtracing/emissive_light_pool` (restart, on).

## Problem

`rendering/pathtracing/emissive_lights` sends one light ray from every shaded point to a random point on an emissive
surface. The draw picked an entry from up to 1,024 by its power at the camera, then read that surface's geometry entry, a
triangle's indices, its three positions, normals and texture coordinates, its material and its emission texture. Every
pixel lands on another surface, so none of it is in a cache, and all of that code sits in every closest hit shader.

RTX 4090, 1281x721, trace in ms, hair hidden, without the transparents' light grid (23 Dec 2026):

| | with `emissive_lights` | without |
| --- | --- | --- |
| A night street with a train | 8.3 | 6.1 |
| A roof above a city at night | 5.97 | about 4.5 |

That is the draw, its shadow ray and its shading together. How much of it is the draw is not known yet.

## What others do

- Capcom's RE Engine (Resident Evil Requiem and PRAGMATA, [GDC 2026](https://www.docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine)):
  points on the emissive triangles are drawn each frame ahead of the path tracing and written to a buffer, because
  drawing them inside it is too expensive.
- [RTXDI](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/Integration.md): lights are drawn ahead into a buffer, and an
  optional second buffer holds the drawn lights' data, only to keep the first sampling pass's reads close together.

## Built

`emissive_pool.glsl`, a compute pass before the trace, draws 65,536 points (32 bytes each, 2 MB) and writes each one's
place, density over the surface, light and two normals at the end of the light grid buffer. A shaded point picks one
uniformly.

- Each point is drawn with the chances the closest hit used: an entry by its power, a triangle uniformly, a point on it
  uniformly. So the weights against bounce rays that hit the same surfaces stay exact.
- The entry's random number is stratified over the pool: an entry with probability p always has 65,536 p points, give or
  take one. Drawn independently, an entry of 1% would have 655 points give or take 25, and its light would flicker by 4%.
- Emission textures mapped in object space now use the surface's own transform. The closest hit used the shaded
  surface's.

## Checked

`docs/bench/emissive_pool`, a street lit only by textured windows, signs lit on both sides, tubes, lamps and boxes with
emission mapped in object space (first and second UV set), radiance cache off, lavapipe, 512 samples a pixel:

| | mean light (r, g, b) | noise of a frame of 8 samples | worst block's change between frames |
| --- | --- | --- | --- |
| drawn at each hit | 0.54789, 0.36719, 0.28561 | 0.2055 | 4.9% |
| pool | 0.54789, 0.36717, 0.28563 | 0.2055 | 4.5% |

The difference picture shows noise only. The 4090's times are still to come.

Next, if the noise asks for it: several candidates from the pool at each point, one kept by its unshadowed light
(resampled importance sampling, as RE Engine does), which is cheap now that a candidate is one record.
