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
