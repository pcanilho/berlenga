# How path traced rays cross gas

24 Dec 2026. `raytracing_volume_inc.glsl`.

## Why

In the valley's usual view (4090, 1920x1080, build of 24 Dec) all rays of a frame together, traced with ray queries and
nothing shaded, take 1.8 ms; the path tracer's trace takes 38 ms. Each of those rays also crosses whatever gas is
published: the nearest simulated gas (a sparse block atlas), or else up to five boxes of waterfall mist. How much of
the 36 ms is gas is being measured (`simulated_gas` off, `PhysXWaterMist3D` hidden); nothing here claims a time yet.

Two faults show in the code:

- **The mist's boxes shared one span.** A ray tracked through the box around all of them. Clear air was skipped a metre
  at a time, each step testing every box, at most 256 steps for a light ray and 1,024 for a path segment. Past the
  limit the rest of the ray had no mist. How far that reaches depends on the densest box, as every metre skipped was
  followed by a step of its majorant: about a kilometre with heavy mist (several g/m^3), far beyond the view with thin.
- **One majorant for all the gas.** Steps are as short as the densest gas anywhere asks for. For simulated gas it is
  a fixed smoke density of 2, whatever the gas holds, so thin haze takes the steps of thick smoke.

## What others do

- **Local majorants.** pbrt-v4 (Pharr, Jakob, Humphreys, 4th ed. 2023, 11.4) stores the largest density of each cell of
  a coarse grid and walks it with a DDA; a step that passes a cell's end starts again there with the next cell's
  majorant. Its example: a medium of density 1 with a spot of 100 spends 99% of its steps on nothing under one majorant.
- **Barney, compared with a VDB renderer** (arXiv 2504.04564, 2025): a uniform macrocell grid with a DDA. A hierarchical
  walk over the VDB gave little more, so they kept the flat one.
- **RT cores over macrocells** (arXiv 2607.28047, IEEE TVCG 2026): only cells that hold something become boxes in an
  acceleration structure; over twice as fast as a DDA on a 4090, for volumes whose every sample is costly.
- **Unreal's Heterogeneous Volumes** ray march at a fixed step factor and cache lighting in ortho and frustum grids; its
  documentation names no majorant.
- **Hofmann et al. 2024** (NVIDIA, "Interactive Path Tracing and Reconstruction of Sparse Volumes"): the estimators
  this file already uses.

I found no published numbers from a 2025 or 2026 game on this.

## Built

**Mist boxes** (this change). `rt_volume_dense_piece()` gives the box a ray is in and where that piece of the ray ends:
the next near or far side of any box. Clear air is one step. Inside a box the majorant is that box's own densest texel.
With at most five boxes a test of all of them is cheaper than a grid or an acceleration structure.

The distribution is the same: exponential steps are memoryless, so restarting at a border changes nothing on average.
The random numbers differ, so the noise does.

A CPU copy of both loops, five boxes spread over a kilometre, 24 random directions of 1,500 samples (steps a ray):

| Camera | light ray, before | after | path segment, before | after |
|---|---|---|---|---|
| between the falls | 56 | 1.2 | 56 | 1.2 |
| inside the mist | 55 | 13.9 | 9 | 4.0 |
| above them all | 0 | 1 | 0 | 1 |

Five boxes on a plain (lavapipe, 320x180, 64 samples), old and new: at 1.3 g/m^3 both views match but for the noise. At
65 g/m^3 the near view matches, and from 1.5 km the old build draws no mist where the new one draws all of it.

The showcase valley's mist is thin (0.022 g/m^3 on 24 Dec): at that density the old loop took few steps too, so this
change should not make the valley much faster.

Transmittance matches a fine ray march in both loops (inside the mist 0.163, 0.164 and 0.163 exact).

## Next

**Simulated gas**: one majorant per allocated Flow block, written by a small compute pass after a step that changed
the gas (held gas keeps its values), read by the block walk that already skips empty blocks. A block's value covers one
texel past its sides, as the filter reads those. Only if the measurement shows simulated gas costs something.
