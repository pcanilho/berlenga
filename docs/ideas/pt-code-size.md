# Path tracer code size: the trace waits on instruction fetches (23 Dec 2026)

## What the 4090 shows

Nsight GPU Trace of the path traced passes, five scenes over two weeks. "Code and constants" is the share of the L2
cache's peak taken by requests from the GPC's instruction and constant cache (`lts__t_sector_throughput_srcunit_gcc`).

| trace | ms (captured) | code and constants | SM busy | registers |
| --- | --- | --- | --- | --- |
| valley, 23 Dec | 99.2 | 33.4% | 6.6% | 97% full |
| meadow, 23 Dec | 39.2 | 33.3% | 5.7% | 97% |
| valley S1, 9 Dec | 124.0 | 33.0% | 6.4% | 96% |
| sea, 9 Dec | 72.7 | 33.1% | 7.7% | 95% |
| meadow at half size, 8 Dec | 29.1 | 32.4% | 5.7% | 93% |

Passes with small shaders in the same captures read 0.01 to 2.4% there and keep the SMs 20 to 80% busy. The same
33% in every scene looks like the most that path can carry. That is a reading, not something Nsight labels: a 4090 run
of the same scene with less code is the test. The raster ground reads 21%, and its shader profile of 8 Dec named "No
Instructions" as the top stall (docs/ideas/terrain-virtual-texture.md).

## What others do (latest first)

- Capcom, RE Engine path tracer (GDC 2026, with NVIDIA): merging the direct and indirect passes doubled the
  instructions to 24 k and 35% of the time became instruction cache stalls; bindless materials at 12 k was the faster one.
- NVIDIA, "Improving GPU Performance by Reducing Instruction Cache Misses" (2024): hot code cut from 39,360 to 16,912
  by unrolling less made the "No Instruction" stalls negligible.
- NVIDIA on Indiana Jones (2025) treats live state only; it has no figure on code size.

## Where ours comes from

Drivers inline every call. The terrain's closest hit in the landscape_edits scene (SPIR-V, the frame's flags) is 21 k
unique instructions and 151 k once inlined. The most copied are the value noises: `tm_vn` 119 copies, `tm_cl_noise`
89, `wc_vn` 75, each with 8 copies of its hash.

`[[dont_unroll]]` was also lost here: the path tracer's shader compiler never had `loop_attributes` on, so the ground's
kept loops (docs/ideas/terrain-virtual-texture.md, "The ground shader's size") were plain loops in every hit shader.

## Built

1. `[[dont_unroll]]` works in the path tracer's closest hit, any hit, intersection and callable code.
2. `tm_vn`, `tm_cl_noise`, `tm_rd_noise` and `wc_vn` take their eight corners in a kept loop, with one copy of the hash.
   The corners are summed by weight, not mixed in steps, so values differ by float rounding only.
3. The light sampling's loops (`raytracing_lights_inc.glsl`) are kept loops too.

4. A hit reads its triangle once. The texture cone, the terminator's lift, the curvature, the subsurface probe and
   CUSTOM0-3 each resolved the streamed page, the indices, the positions and the normals again: on the terrain a hit
   made 5.6 position, 8.7 frame and 3.9 index reads (counted on lavapipe) where 3, 3 and 1 do. `compute_hit_data()`
   now keeps the corners, and `rt_triangle_shape()` takes the lift and the curvature before the material runs.
5. CUSTOM0-3 of four floats are read as vectors; the other formats share one decoder in a kept loop.
6. A material that can't be hair leaves the fibre scattering out (`RT_HIT_HAIR`, raytracing_closest_hit_common_inc.glsl):
   a shader that never writes HAIR, and BaseMaterial3D while no live material has hair. Drivers can't drop it by
   themselves: the hair mask comes to the lighting in a structure, beside values read from memory. A usage define the
   includes test has to be put right after `#version` (`stage_defines`): among the material's other defines it comes too
   late, and simulated strands lost their fibres.
7. The water's foam pattern (water_foam_shared.h) keeps its loops in hit shaders: the noise's octaves and the nine cells
   around a point. Every place that reads the pattern paid for 81 copies of the noise. Raster shaders are as before.
8. The water reads its waves at 85 places, and each held up to six texture reads (two phases of the current, three
   corners of tiling and blending). In hit shaders they are one read in a kept loop (`wave_tex()`), the current's phases
   are worked out once a point, and a point and its mirror image at a steep face go through one call. A read waits on the
   one before it only where a tile blends or a current runs; a swell tile in still water is one read, as before.
9. A sea and a lake beside it share one shader: the foam against rocks and bodies is compiled into both.

7. A hit works out where its point was last frame once (`rendering/pathtracing/hit_motion_once`, on, restart). The motion
   vector, the lights' reuse, Ray Reconstruction's guides and indirect reuse each did it, and every one of those calls was a
   copy of the same reads: the instance's motion, a plant's pose, a deformed triangle's last corners. Off, each does it
   again, for an A/B in one build. `BERLENGA_PT_LEAF_COUNT=N` prints `RT_HIT_MOTION_COUNT`.
8. The segment's fog has one call for a transparent layer and an opaque hit.

`rendering/terrain/material/compact_shader_loops` off drops the marks from the ground's code, for an A/B in one build.

## Measured in the cloud

RADV, offline, the frame's own variant (`tools/rt_shader_stats`):

| hit shader | instructions | spilled registers |
| --- | --- | --- |
| terrain, before | 246,900 | 23,700 |
| after the kept loops (with the overlay skips) | 197,000 | 17,400 |
| after reading the triangle once | 191,100 | 16,900 |
| StandardMaterial3D, before | 54,600 | 4,050 |
| after reading the triangle once | 48,400 | 3,230 |

| StandardMaterial3D with Ray Reconstruction, the meadow's flags, before 7 and 8 | 48,800 | 3,250 |
| after | 40,000 | 1,720 |
| the shared lighting step ([pt-shared-hit-lighting.md](pt-shared-hit-lighting.md)) before 7 and 8 | 28,500 | 1,710 |
| after | 21,900 | 670 |

7 and 8 also take the lighting step's memory reads from 4,260 to 1,980, its registers from 235 to 197 and its scratch from
25,600 to 16,384 bytes. Ray Reconstruction's own share was found by leaving parts out one at a time, with
`DLSS_RR_ENABLED` defined: without it the sizes in the cloud miss about a third of what the 4090 runs. Checked on
lavapipe with the guides forced on, moving instances, plant parts, walked grass and mirrors: the four guide images are
bit-identical to the build before, the picture too but for one pixel in 57,600 (1 of 255, the fog's rounding).

Leaving the fibre scattering out takes 5.3 and 5.7% of the instructions off two plain shader materials' hits (SPIR-V, all
calls inlined, the frame's flags folded in). Path traced stills on lavapipe: a hair head 0 px different, simulated
strands through a shader's HAIR outputs 666 px where two runs of the build before differ in 2,147.

The foam's kept loops take the sea's hit shader from 190,872 to 158,334 instructions, 17% (SPIR-V, all calls inlined,
the frame's flags folded in; its any-hit has no foam and stays at 40,316). A path traced storm sea on lavapipe: 146 of
57,600 pixels differ, equal means.

The waves' reads take a stormy sea's hit shader from 168,497 to 100,747 instructions, 40%, and its any-hit from 43,695 to
18,909 (counted the same way). That scene's ray tracing pipeline builds in 67 s instead of 106 s on lavapipe. Path traced
stills: 137 of 57,600 pixels differ, equal means. Raster: 28, where two runs of the build before differ in 63.

The vector reads of CUSTOM0-3 take about 4,600 more from the terrain's, measured apart. Path traced stills against the
build before, same frame: 82.5 dB with the kept loops, 70.1 dB with the triangle read once too, equal means.

## Verdict on the 4090 (27 Dec 2026): size alone is not the limit

The test set here was: at least 2 ms less trace, or this line of work stops. It stops.

| change | in the cloud (RADV) | on the 4090 |
| --- | --- | --- |
| 7 and 8 above (one last-frame lookup a hit, one fog call) | 18% less code, 235 to 197 registers | 0.07 ms, meadow |
| the blended layers' code left out where none is traced | 11 to 13% less code | 0.45 ms, meadow |
| one lighting shader for every material ([pt-shared-hit-lighting.md](pt-shared-hit-lighting.md)) | one copy instead of one a material | none, meadow and valley |
| reading no empty weather, mud and snow maps | same code, about 14% fewer instructions run | 1.4 ms of 29.6, valley slope |

So the share of the L2 taken by code is a symptom, not a cost to remove by itself: what a hit runs and waits for is what counts.

What is left in a plant's hit, measured before deciding not to cut it. A plant's shader in a valley with everything on;
each row leaves one part out (instructions / registers / memory reads):

| part left out | camera's hit | bounce's hit |
| --- | --- | --- |
| none | 31,060 / 175 / 3,660 | 24,280 / 169 / 2,144 |
| decals | 29,240 / 171 / 3,108 | 23,079 / 169 / 1,947 |
| diced (displaced) triangles | 29,020 / 175 / 2,994 | 22,583 / 169 / 1,752 |
| curvature | 29,212 / 173 / 2,891 | 23,246 / 169 / 1,798 |
| deformed triangles' last corners | 28,565 / 172 / 2,586 | 22,657 / 169 / 1,414 |
| decals, diced, deformed and the cage's record | 24,831 / 169 / 1,557 | 20,045 / 169 / 1,018 |

None of these runs on a leaf that has no decal, is not displaced and is not captured, so leaving them out only makes the
shader shorter: the first three rows of the table above say what that is worth. Leaving decals out by scene would also
show the first decal late, after a pipeline build.

Water and gas code, and blended layers, are also in every hit of a scene that holds some (the same shader, Ray
Reconstruction on):

| part left out | camera's hit | bounce's hit |
| --- | --- | --- |
| none | 35,143 / 182 / 4,499 | 28,003 / 179 / 3,080 |
| gas | 34,138 / 182 / 4,465 | 27,064 / 179 / 3,046 |
| water and other media | 32,795 / 182 / 4,009 | 25,743 / 179 / 2,573 |
| blended layers | 31,060 / 175 / 3,660 | 24,280 / 169 / 2,144 |

A loop only helps where its body is worth more than its overhead and does not wait on memory in turn. A vectorised
noise (four hashes at a time, no loop) was tried and dropped: smaller SPIR-V, but 257,500 RADV instructions.

Since then the stall has a name (Nsight, meadow, 24 Dec): "no instruction" is 22.9 % of the threads' waiting, twelve times the
next. The lighting that every material's hit shader repeats can now be one shader:
[pt-shared-hit-lighting.md](pt-shared-hit-lighting.md).
