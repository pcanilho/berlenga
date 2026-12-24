# Falling leaves and the wind, four at a time (24 Dec 2026)

12,000 leaves in the air (`docs/bench/leaf_steps`) cost about 21 ms of thread time a physics step, spread over the
workers: half of it the wind where each leaf is, half the leaf's flight (four small steps of the plate model a step, more
in a strong wind). In the meadow at 30 frames a second that is paid twice a frame.

## What others do

- **Wide SIMD**: several things at once, a lane each, with an array of every number rather than of every thing. Erin
  Catto, [SIMD Matters](https://box2d.org/posts/2024/08/simd-matters/) (August 2024): about twice as fast with four lanes
  over plain floats in Box2D 3, 14% more with eight; the compiler did not find it by itself. The same for collision in
  [SIMD for Collision](https://box2d.org/posts/2026/07/simd-for-collision/) (July 2026): 2.2 to 2.3 times on a whole
  simulation with SSE2.
- **Particles on the GPU**: [Ghost of Yotei](https://blog.playstation.com/2025/10/23/ghost-of-yotei-tech-deep-dive/)
  (October 2025) moves its particles there, reading ground, deformation and flowing water. No newer talk on leaves was
  found; the plate model is the one in `leaf_fall_3d.cpp` (quasi-steady thin plates; arXiv 2408.08864 and 2508.19899 are
  the recent measurements).

Compute was left for now. The leaves here settle on the litter, float on lakes, melt out of snow, are blown up again by
passing bodies and are read back by scripts; the GPU is what limits the frame on a fast PC; and with this change what is
left to move is small.

## What was built

- `modules/world/wide_float.h`: four floats, SSE on x86-64, NEON on arm64, plain floats elsewhere. Every operation is one
  the plain code has, so a lane gives the plain result whatever its neighbours hold. Sine and cosine are Moshier's Cephes
  polynomials (as in Pommier's sse_mathfun), within 2e-7.
- **The flight**: `plate_step()` steps four leaves. Leaves of one run of 128 are sorted by how many small steps they need;
  a lane that is done keeps its state while the others go on.
- **The wind**: inside one lookup, the gusts' eight waves an axis four at a time, and the eddies' three noises a lane each.
  Everything that asks `WeatherMap3D` for the wind gains, not leaves alone.

## Measured (cloud, 4 cores)

| | before | after |
| --- | --- | --- |
| 12,000 leaves, ms a step | 5.4 | 3.0 |
| one `get_wind_at()` from a script, us | 0.82 | 0.44 |

- The wind at 100,000 places is within 1e-6 m/s of the old one.
- 600 single leaves let fall for 8 s: every fall speed within 2e-6 m/s, every resting place within 0.04 mm.
- The unit tests and 4,000 groups of flights give the same bits with SSE and plain floats, and with NEON and plain floats
  (run under qemu).

Eight lanes (AVX2) would give Catto's further 14%, for a second code path chosen at start: not worth it here.

## Once a frame, not once a physics step (24 Dec 2026)

First times on an RTX 4090 PC (raster and path traced alike, before the lanes above): the leaves took 2.5 of the meadow's
3.1 ms of physics a frame, because a frame there holds two physics steps. Do they, and the drifting seeds, need those steps?

What engines do in 2024 to 2026:

- **Unreal's Niagara** ticks a system once a frame, over the frame's time. A fixed step is the option, not the rule, and
  it keeps the system on the game thread ([Epic, forum](https://forums.unrealengine.com/t/2690785)). Its lightweight
  emitters (5.4 on) drop even that, at the price of wind and collision modules
  ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-lightweight-emitters-overview)).
- **On the graphics card**: Ghost of Yotei's particles (above). Niagara's own advice is the card for many particles that
  the game does not ask about.

What a leaf takes from physics is nothing but the time: it collides with the ground and water by asking for their
height, and its flight takes its own steps of at most 1/240 s whatever time it covers. So:

- **Leaves** are stepped after a frame's last physics step, over all of them: wind, ground and water are read once. A
  leaf low enough to land reads the ground again where its flight ends, or a fast one would come to rest at the height of
  where it was.
- **Seeds** move in steps as long as before (their drift and sinking are plain sums a step), one after another, in one
  reading of the world.
- **Kicks** by feet and wheels stay in every physics step: a fast body must not skip leaves.

The haze of the picture moved with them: `WeatherMap3D` now sets the fog once a frame, as it already did its cloud
textures.

| cloud, 4 cores, a frame | every step | once a frame |
| --- | --- | --- |
| 12,000 leaves in a gale, 30 frames a second | 6.4 ms | 3.8 ms |
| the same at 20 frames a second | 9.3 ms | 4.4 ms |
| 2,500 leaves in a light wind, 20 frames a second | 2.1 ms | 1.0 ms |
| the leaves in the moving meadow, 30 frames a second | 9.1 to 9.6 ms | 6.0 ms |

At 60 frames a second a frame holds one step, and nothing changes. The flight is the same within 1%: mean height and speed
of the leaves aloft after 5, 10 and 15 s, in a gale and in light wind; the seeds aloft, at rest and afloat agree within
2% of those released. `docs/bench/leaf_steps` runs three steps a frame and checks that leaves come to rest on the ground: 3% are more
than a centimetre off it, as before this change, and 75% are without the second reading of the ground.

### Why not the graphics card

- The leaves settle in the litter, float on lakes, are buried by snow and melt out, creep, are kicked by bodies and are
  read by scripts. All of that reads and writes state other systems hold on the processor.
- What is left is small: at two steps a frame, 917's lanes and this take the 2.5 ms measured on the PC to about 0.8 by the
  cloud's ratios (not yet measured there). The frame on that PC waits for the graphics card, not for the processor.
- It would pay for ten times the leaves, or for leaves far away that nothing touches.
