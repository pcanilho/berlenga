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

## Reading it

- "+Bounce 2 Light" near the path tracer's time: the structures are the cost. Then: fewer boxes and triangles a ray.
- "+Bounce 2 Light" far below it: the shader is. 1 against "Camera" is what the pipeline costs before any shading (ray
  generation, reordering, any-hits); 1 to 2 to 3 are geometry and material; 4 against the full trace is what every
  material's code and lobes cost, held registers included.
