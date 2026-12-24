# How path traced rays cross gas

24 Dec 2026. `raytracing_volume_inc.glsl`.

## Why

Measured in the showcase valley without plants (4090, 1920x1080 to 2560x1440, build of 24 Dec), two timings each, the
trace in ms with the simulated pollen round the camera in the rays' way and without:

| View | with | without |
|---|---|---|
| usual | 44.9 | 42.4 |
| standing on the floor | 88.8 | 77.7 |
| at a cliff | 73.6 | 58.3 |

That haze cannot be seen: pictures with and without it differ less than two pictures of the same setting. Every ray
still steps through it, since all rays start or end near the camera. The waterfalls' mist costs nothing measurable there.

Two faults show in the code:

- **The mist's boxes shared one span.** A ray tracked through the box around all of them. Clear air was skipped a metre
  at a time, each step testing every box, at most 256 steps for a light ray and 1,024 for a path segment. Past the
  limit the rest of the ray had no mist. How far that reaches depends on the densest box, as every metre skipped was
  followed by a step of its majorant: about a kilometre with heavy mist (several g/m^3), far beyond the view with thin.
- **One majorant for all the gas.** Steps are as short as the densest gas anywhere asks for. For simulated gas it is
  a fixed smoke density of 2, whatever the gas holds, so thin haze takes the steps of thick smoke.

## What others do

- **Local majorants** come from Yue, Iwasaki, Chen, Dobashi and Nishita ("Unbiased, Adaptive Stochastic Sampling for
  Rendering Inhomogeneous Participating Media", SIGGRAPH Asia 2010), who split space by density. pbrt-v4 (Pharr, Jakob,
  Humphreys, 4th ed. 2023, 11.4) stores the largest density of each cell of a coarse grid and walks it with a DDA; a
  step that passes a cell's end starts again there with the next cell's majorant. Its example: a medium of density 1 with a spot of 100 spends 99% of its steps on nothing under one majorant.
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

**One loop for both kinds of gas.** `rt_volume_piece()` gives the piece of a ray that starts at a distance: its end, its
majorant and what it reads. A piece without gas is one step.

**Simulated gas.** A piece is one block of the sparse atlas (32 x 16 x 16 cells), whose majorant is its densest texel,
the border the filter reads included. `raytracing_volume_majorants.glsl` finds it, one workgroup a block, and the values
follow the gas's parameters in the same buffer. It runs only after a step that changed the gas: `RTSparseVolume.version`
is the same while gas is held. The block walk is the one that skipped blocks not allocated. Flow keeps the neighbours of
every block that holds gas, so many allocated blocks are empty: those are one step now too.

Glowing gas keeps its denser steps for the emission, but only in blocks that hold smoke.

**Mist boxes.** `rt_volume_dense_piece()` gives the box a ray is in and where that piece of the ray ends:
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

Transmittance matches a fine ray march in both loops (inside the mist 0.163, 0.164 and 0.163 exact).

Simulated gas, old and new steps in one build otherwise (lavapipe, `docs/bench/flow_steps`: pollen, dust, ground mist and a
fire, held still, 320x180, 256 samples): blurred by 4 pixels the pictures differ by 2 of 255 at most, mean brightness by
0.2 at most. Moving dust and fire match too, but for the fire's own flicker. A frame of the pollen scene takes 1.2 s
instead of 2.1 there. Not timed on a graphics card yet.

The ground's closest hit shader, the largest in the valley, keeps its size (RADV: 267 registers before scheduling, 192,219
instructions against 192,264).

## The lost device with reordered threads (24 Dec)

On an RTX 4090 a large landscape with five waterfalls' mist lost the device in its third traced frame, in every
launch with shader execution reordering on. The fault dump shows a hang, no page fault: three to twenty groups of threads
stopped at the same few instructions of two hit shaders. NVIDIA's ray tracing validation reports nothing.

One change a launch, the same day:

| Launch | Result |
|---|---|
| as it is | lost, every time |
| no reordering, or no light sampling of the sky | runs |
| the sky's ray traced by the lights' shadow ray function | lost |
| bounce rays stopped by blended surfaces again | lost |
| **no walk through gas behind the sky's ray** (two launches) | **runs** |

So it takes the reordering and that walk. The walk itself can't run on: every loop in it has a cap (256 steps, five boxes,
the table's length), and the same steps in one build without the sky's ray run. That leaves how it is compiled with
reordering; this is an inference, the machine code can't be read. A report of the same kind, open at NVIDIA: a shadow ray
traced as a hit object in a branch after a BSDF is evaluated gives wrong results with reordering from driver 591.44 on, and
switching optimizations off for the SPIR-V's float operations hides it
([developer forum, November 2026](https://forums.developer.nvidia.com/t/bug-report-non-deterministic-behaviour-when-raytracing-with-ser/388677)).

`rt_volume_transmittance()` is now one loop with one way out: no break, continue or return in it, nor in the two lookups it
calls. The steps, the random numbers and the light are the same: `PhysXWaterMist3D` boxes under a sky and a sun (lavapipe,
16 samples, 3 bounces) differ in 0 pixels from the old form, and a control without the texture read in 5,040. **Not yet run on the 4090.**

`BERLENGA_PT_GAS_WALK` picks the form for a launch: 0 this one, 1 the old one, 2 the walk before local majorants (which ran
there), 3 at most 16 steps, 4 no texture read. The last two darken or brighten the gas and are for finding the cause only.
`BERLENGA_PT_DISPATCH_LOG=1` now also prints the traced feature bits, the thin casters' share and whether gas is traced.
