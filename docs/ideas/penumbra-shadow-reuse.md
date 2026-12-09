# Penumbra-only shadow rays and light power culling

Coordinator item 6 of the 8 Dec optimisation survey: "trace shadow rays only where a pixel is in penumbra, and
add light power culling", modelled on Unreal Engine 5.8 MegaLights.

## Sources (newest first)

- **UE 5.8 (2026), MegaLights production ready.**
  - "No longer traces multiple rays towards the same light if it's not in a penumbra": 0.3-1 ms on console.
  - "Early cull lights by light power and falloff": about 20% less light sampling in Firefly. Epic notes it assumes a diffuse surface and cuts a mirror's far specular. `r.MegaLights.LightAttenuationFalloff 0` turns it off.
  - Source: [Tom Looman, UE 5.8 performance highlights](https://tomlooman.com/unreal-engine-5-8-performance-highlights/).
  - The release notes page has no detail beyond "production ready".
- **Occlusion-Point Reuse (arXiv 2607.23122, July 2026).** Reuses first-hit occluder points across pixels for AO and soft shadows. It does not skip rays; its cost is comparable to light-sample reuse. Not adopted.
- **Neural Visibility Cache (Bokšanský et al., 2025, arXiv 2506.05930).**
  - A learned per-light visibility guides light selection. It does not replace the shadow ray, except in its biased "neural DI" mode.
  - The fork's visibility memory (binding 44) already does the selection part.
- **MegaLights (Narkowicz and Costa, SIGGRAPH Advances 2025).**
  - The visible light list, which the fork has as the light visibility memory.
  - Several samples per pixel and per downsampled pixel.
  - Duplicate rays with identical origins, or towards lights whose penumbra is under a pixel, share one visibility result.
- **Stochastic Light Culling (Tokuyoshi and Harada, JCGT 5(1), 2016).** Unbiased culling ranges: a random range per light, with the contribution divided by the chance of being in range.

## What applies to this path tracer

**Penumbra-only rays.**
- MegaLights traces several rays per pixel to the same light. Its 5.8 change is to trace one when the pixel is not in that light's penumbra.
- The fork traces one light sample per hit at 1 spp, so there is no second ray in the same frame to drop.
- The same idea therefore runs across frames instead (`rendering/pathtracing/shadow_penumbra_reuse`, restart, **off**). At a camera ray's first hit, the outcome of last frame's ray to the same light is reused when all of these hold:
  - The pixel is on the same surface: eye distance within 2% and normal cosine at least 0.9.
  - Its last two traced outcomes were whole and agreed: fully through or fully blocked, with no random number drawn.
  - Every neighbour on two rings (1 and 4 px around its last position) that knows the light saw the same, with at least 8 of them knowing it.
- A reused outcome is traced again at most 2 frames later.
- The cost is a lag of at most 2 frames on a shadow that arrives without crossing a seen edge.
- The per-pixel state lives in binding 44's tail: 3 uints, 2 frames.

**Light power culling.**
- UE culls a light outright where its power times its falloff is small. That is biased.
- Here it is Tokuyoshi and Harada's stochastic form (`rendering/pathtracing/light_power_culling`, **off**, threshold `light_power_cull_threshold` 0.002 in exposed units):
  - Below the threshold T, a light reaches a point only where I(d) >= xi * T.
  - xi is drawn per light and frame from a hash of the light's position bits, identical on the CPU and GPU.
  - The contribution is then divided by min(1, I(d) / T), so the mean is unchanged.
  - The light grid bins each light only up to this frame's reach.
- Culled samples have zero unshadowed light, so `shadow_ray_skip_unlit` traces no ray for them.

## Lavapipe results (docs/bench/shadow_rays, 480x270, 1 spp, traced shadows)

**Penumbra reuse**
- It skips 18.4% of first-hit shadow rays on the casters bench, with sun and omni. A first version with 1 ring and a 4-frame refresh skipped 34%, but its moving-caster tail lagged.
- Means of 32 frames, on vs off. The frames repeat exactly, so these show only what reuse changed (off vs off is 78 dB):
  - still: 83.8 dB, worst 32 px tile 71.0
  - pan 0.02 m/frame: 73.7 dB, worst tile 59.0
  - moving sphere 0.08 m/frame: 68.7 dB, worst tile 49.2. This is the shadow tail.
- Reused outcomes still feed the visibility memory. Without that, the light choice drifts and the image differs under coloured shadows.

**Power culling**
- With 40 lamps, the off, 0.002 and 0.02 runs are all at the noise floor (23.4 dB for 16 vs 16 frames), and mean brightness is within 0.03 of 255.
- Grid entries are unchanged, because Godot's range window already ends each light. Lavapipe frame time is within noise.
- It pays where artists set long ranges on dim lights, which our showcase scenes do not have.

## PC

- Lines are in pc-jobs/next-batch-penumbra.md.
- Both switches stay off until the 4090 shows a gain without a visible lag.
