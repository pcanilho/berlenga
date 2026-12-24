# Light rays traced from the ray generation shader

`rendering/pathtracing/light_rays_in_raygen`, off: the 4090 says there is little to win ("What came of it"). Thread "Port NVIDIA's Mega Geometry
forest techniques", 24 Dec 2026.

## Why

RTX 4090, meadow at 1920x1080, one build (9325ef9d), trace pass:

| | ms |
|---|---|
| full trace | 22.5 |
| the sun without its shadow ray | 11.45 |
| without the sun at all | 9.2 |
| 5% of the shadow rays filter through grass, not 25% | 19.7 |
| without the sky's sample and its ray | 19.6 |
| every material plain grey | 22.6 |
| shadow rays as ray queries in the hit shader | 29.8 |
| all the frame's rays alone, every surface solid, no shading | 4.5 to 5.2 |

The sun's shadow rays cost 11.1 ms, and about 1.3 when traced alone. Filtering through grass is about 3.5 of it
(thin-shadow-casters.md). Some 7.6 ms are left that neither the rays nor the materials explain.

What differs is where they start. The probe traces from the ray generation shader. The path tracer traces from the
closest hit, one level down: the hit shader is suspended, its state is put away, the ray runs, the shader comes back.
That this is the cost is a guess until the 4090 has timed this setting.

## What others do

- **NVIDIA, "Real-Time Path Tracing in Games: Best Practices" (June 2026)**: the closest hit returns a compact surface
  record and the ray generation shader integrates.
- **NVIDIA's RTX Mega Geometry forest demo (2026)**: the hit returns the surface; the ray generation shader traces sun
  and sky with ray queries. 4.2 ms of tracing at eye height on the same 4090.
- **NVIDIA, "Best Practices for Using NVIDIA RTX Ray Tracing (Updated)"**: as little recursion as possible, small
  payloads, little state live across a trace.
- **Khronos, VK_EXT_ray_tracing_invocation_reorder (Nov 2025)**: a shadow ray needs no shader, only
  `hitObjectIsHitEXT()`.
- Against it: **RTXPT 1.9** samples lights in the hit shader, with ray queries. Here ray queries lose, because grass
  and leaves need their own any-hit shaders (inline-shadow-rays.md).
- Our own `path_core` 2 traced the same rays from a ray generation pass of its own on 22 Dec and was 7 ms slower. That
  build still ran a shader on every blade of every ray, and its pass also redid the segment's set-up.

## Design

- The hit already queues its light rays and traces them last (`shadow_resolve_at_end`, `sky_ray_at_end`). Now it can put
  them in the payload instead: per ray a direction (2x16 bits), the origin's offset from the point where the path's ray
  met the surface (3 half floats) and the light it brings if nothing is in the way (3 half floats). Two rays and a word
  of flags: the payload grows from 36 to 72 bytes.
- `rt_light_rays_resolve()` in the ray generation shader traces them right after the hit and adds the light to the
  payload's radiance, in the hit's order: the lights, then the sky, whose ray may go by its share of the light.
- The ray generation shader asks for it (`RT_LIGHT_RAY_ASKED`). Where it does not, the hit traces its own rays as
  before: transparency layers, guide rays, subsurface walks, ReSTIR PT, the shade kernels of `path_core` 2.
- A hit with more than one light ray, or a lamp whose visibility memory wants the answer, also traces its own. If the
  4090 shows a gain, lamps come next, and then the hit shaders can lose their tracing code altogether.

## What came of it

The 4090 tested the idea first with what was there: `path_core` 2 traces the light rays of its bounces from the ray
generation shader, in passes of their own (meadow, build 9325ef9d, 24 Dec, two plain traces beside it at 22.7 ms).

| ms | 25% filter through grass | 5% |
|---|---|---|
| light rays of both bounces, sun and sky | 7.9 | 6.1 |

6 or less would have made this the cure, 11 would have ruled it out. The same rays inside the hit shader take 7 to 10 ms
by subtraction (not measured), so 0 to 2 ms are left to win here, not 7.6. The setting stays off, and the work stops
here. What the measurement did point at is the filtering after a bounce (thin-shadow-casters.md).

Checked on lavapipe, off against on, one or two samples a pixel: the shadow bench (casters, and the forest with 3
bounces) to the pixel; polished balls and rippled water within 0.2% of the pixels; leaves and back-lit cards draw other random
numbers behind see-through casters, with the mean within 0.01%. That the new way was taken was proven by painting the
handed over hits.
