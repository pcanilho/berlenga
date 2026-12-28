# What one path traced ray costs: structures or shader

24 Dec 2026. A measuring aid, not a feature. Everything here is read from the environment at startup and off without it.

## Why

NVIDIA's RTX Mega Geometry forest demo, run on the 4090 at eye height among its plants (1920x1080 for 2560x1440, 1
sample), traces in 4.2 ms. Our meadow takes about 23.5 ms at the same size. With all its ray savings off (always a
bounce, two light rays, 4 bounces) the demo still traces in 8.2 to 8.7 ms, so about 15 ms of the difference is not the
number of rays but what each one costs. Its camera rays with their shading and no light rays take 1.8 to 2.2 ms.

Two suspects, which need opposite work:

- **The structures.** A ray through our grass and bamboo may cross many more boxes and triangles.
- **The shaders.** Nsight shows the meadow's trace with the registers 87 to 97% full and 14 to 15 of 48 warps
  resident (pt-core-occupancy.md). A thread that waits for a ray still holds the registers of the largest hit shader.
  The demo's closest hit returns geometry only, one place shades it, its leaves read baked records, and nothing runs
  an alpha test.

## What is measured

**`BERLENGA_PT_RAY_COST=1`** (render_raytracing_ray_cost.h, raytracing_ray_cost.glsl): after each frame's trace, a
compute shader traces the same kinds of rays through the same top level structure with ray queries, every surface
opaque, nothing fetched at the hit. One timestamp a set of rays, each set holding the one before:

| Timestamp | Rays a pixel |
|---|---|
| PT Ray Cost Camera | the camera's |
| Camera+Sun | and one to the sun |
| Camera+Sun+Sky | and one to the sky |
| +Bounce 1 | and a bounce ray |
| +Bounce 1 Light | and the sun's and sky's rays from where it lands |
| +Bounce 2 Light | and all of that once more: the path tracer's full set |

The last line is the floor any shader could reach with these rays and these structures, short of sorting them (SER is
not used). The bounce directions come from the ray and not the surface, so they scatter as widely as the real ones but
do not land in the same places. `=2` also counts the triangles a ray would meet on its whole way (slow, for the cloud).
A `PT_RAY_COST` line every 60 frames says how many rays of each kind hit, and how near.

**`BERLENGA_PT_HIT_WORK=1..4`**: the path tracer's own closest hit cut short at compile time, so its registers go too.

| Value | The hit does | Paths |
|---|---|---|
| 1 | its distance | camera ray only |
| 2 | and its geometry (vertices, normal, UVs) | camera ray only |
| 3 | and its material | camera ray only |
| 4 | everything, over plain grey surfaces: no material code, no lobes past diffuse and specular | full paths |

Until 24 Dec 2026 mode 4 still ran every material's `vertex()`, for a normal that was handed on. Its older times therefore
price `fragment()` and the lobes only.

`GRASS_DIAG=bounce0` in the grass bench adds the first hit's lights to 3.

**`--set=rendering/pathtracing/leave_out_for_timing:N`** on a shot of docs/bench/landscape: 1 compiles simulated gas out of the
path tracer's shaders, 2 water and other media, 3 both, though the scene has them (the falls lose their mist, water its depth).
The difference is an upper bound of what carrying that code costs every pixel, because the work goes too: 1 also stops the
steps through gas and lets indirect reuse run where gas blocked it, 2 also drops the caustics' photons and bends paths no more at
water. Judge a view that sees little of either, only on frames whose `PT_DISPATCH` flags show the code left out, after a warm shot
with the same value. Offline (RADV, navi31, a scene with plants, the hit groups
compiled into raygen), raygen takes 234,700 instructions and 265 registers with both, 114,800 and 233 without gas, 31,700 and 191
without either; the bamboo meadow, which has neither, runs the last one. The log says "left out for timing: gas yes, water yes",
and `PT_DISPATCH`'s flags carry 0x200000 (gas out) and 0x400000 (media out).

## One place for the scattered light's shadow rays

24 Dec 2026. Where a path scatters in gas, in haze or in water, raygen lights that point (`rt_volume_direct()`). At most one of
the three happens on a segment, yet each had its own call, and the function had a place for each shadow ray it can need: the
sun's, a lamp's, and the two legs of a lamp's ray bent at the water's surface. A shadow ray is the walk through thin leaves and
the one through the gas, and compilers write functions out at every call: twelve copies of both.

The technique is the one the hit shaders' lights took before (one light site, one lobe site): gather what differs into
variables, then trace from one place in a loop kept as a loop. NVIDIA's advice on live state and instruction cache misses
gives the reasons (pt-code-size.md). Random numbers are drawn in the same order, so the picture is the same but for rounding.

Proof: haze with four lamps and coloured glass, path traced on lavapipe: 0 of 57,600 pixels differ. A lamp over water
and one in it, seen from under water, 64 samples a pixel with the scene held: 16 of 57,600 pixels differ, by one level of 255
(products taken in another order). Before the scene is held it does not repeat: two runs of the old build differ in 15,034.
Simulated gas does not repeat between launches, so for the proof both builds took its density from a fixed formula of the
position: thick coloured gas under four lamps, 0 of 57,600 pixels differ.

| Raygen, RADV navi31, offline (`tools/rt_shader_stats`) | Before | Now |
|---|---|---|
| Places that trace a scattering point's shadow ray | 12 | 1 |
| Instructions, gas and water in the scene | not known: the compile did not end in 26 minutes | 127,100 |
| Instructions, water and no gas | not known: did not end in 16 minutes | 81,440 |
| Instructions, neither (a meadow) | 32,256 | 23,964 |
| Registers before scheduling, neither | 268 | 197 |
| Stack, bytes, neither | 36,352 | 18,176 |

A trap met on the way: with one place for all three, a compiler can't tell that a scene without water never scatters in it,
and the first form kept the water's code in every variant (42,150 instructions with neither). So the tests for gas and water
name the variant's constants too (`scatter_water`). Check the sizes of every variant, not only of the one being cured.

Tried and left: the same loop with one way out and no jumps, as the gas walk itself has (a large scene once lost the device in
that walk). The same picture, but registers before scheduling go from 197 to 262 (with gas and water 217 to 310) and the stack
from 18,176 to 34,560 bytes. The first path traced run on a GPU should be a valley with waterfall mist.

Not timed on a GPU. The row is an A/B of two builds, since the program has no switch: the gas and water code's cost with
`leave_out_for_timing`, before against now.

## Counted: a grassy slope against a bamboo meadow

24 Dec 2026, on the processor: every plant and blade the benches place, and rays through them (docs/bench/landscape's slope,
docs/bench/grass `--bamboo-shot`; three path points, sun and sky at each; no wind, no radiance cache).

| A pixel | Slope, plants | Slope, bare | Meadow |
|---|---|---|---|
| Rays | 4.5 | 3.6 | 6.1 |
| Shaded hits | 1.4 | 0.9 | 2.2 |
| Copies whose box a ray enters | 54 | 15 | 180 |
| Triangles tested | 43 | 13 | 68 |
| Different hit shaders in 8x4 pixels: camera, bounce 1, bounce 2 | 2.3, 4.0, 3.3 | 1.0, 1.2, 1.0 | 1.3, 2.6, 3.1 |
| Trace on the 4090, ms | 54.2 | 20.7 | 13.5 |

The slope does less of everything than the meadow and takes four times as long: the number of rays, copies, triangles or leaf
tests is not its cost, a shaded hit is. Two things differ there: the hits spread over the ground's, the blades' and the herbs'
shaders, each with its own copy of the lighting, and the shaders hold gas and water
(`leave_out_for_timing`). Not told apart yet.

## Counted: the valley floor's rays by kind

24 Dec 2026. `BERLENGA_PT_LEAF_COUNT=N` also prints `RT_PATH_COUNT` every N frames: path segments, hits, sky rays, and the points
lit in gas, haze and water. The valley floor by the river (docs/bench/landscape, clear weather, no plants, one sample a pixel,
640x360, the processor's Vulkan, batch 8 with one light site):

| A pixel | |
|---|---|
| Path segments: camera, bounces in air, bounces in water | 1.00, 0.89, 0.16 |
| Segments that end at a surface | 1.43 |
| Points lit in the air's haze, each a ray to the sun | **1.44** |
| Rays to the sky from surfaces | 0.66 |
| Points lit in water, each a ray to the lights and one that looks for the surface | 0.12 |
| Points lit in simulated gas | under 0.001 |

Every segment that ends at a surface lights one point of the haze in front of it, however thin, so clear air sends more light rays
than anything else there. `haze_ray_by_share` is the cure. No hit ended in the radiance cache before its shader.

The same view on batch 9 with `haze_ray_by_share` (#1150) on, default settings, 320x180 (57,600 pixels), first whole frame:

| A pixel | |
|---|---|
| Points lit in the haze, as before | 1.44 |
| Light rays they send | 0.24 (83.5% left out) |
| Rays to the sky from surfaces | 0.66 |
| of them from the camera's hits, from later hits | 0.36, 0.30 |
| Camera hits' sky rays left out by `sky_ray_by_share` | 0.25 (41% of what they ask for) |
| Hits that left the sky to their bounce (`sky_light_sampling_by_need`) | **0** |

So the sky's rays are now the largest group. Later hits have no rule yet, and keep theirs on purpose: the 4090 showed nothing to win
there (pt-light-ray-cost.md). Open: why `sky_light_sampling_by_need` reached no hit. A clear July 11:00 sky measured even enough in the
sky bench (1.87, the limit is 1.5). This view has a cloud cover of 0.25, and only its first whole frame was counted, so the sky may be
less even here, or its evenness not known yet in that frame. Not told apart.

## Reading it

- "+Bounce 2 Light" near the path tracer's time: the structures are the cost. Then: fewer boxes and triangles a ray.
- "+Bounce 2 Light" far below it: the shader is. 1 against "Camera" is what the pipeline costs before any shading (ray
  generation, reordering, any-hits); 1 to 2 to 3 are geometry and material; 4 against the full trace is what every
  material's code and lobes cost, held registers included.
