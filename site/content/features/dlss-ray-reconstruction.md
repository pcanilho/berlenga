---
title: "DLSS Ray Reconstruction"
weight: 40
group: "Path tracing"
summary: "DLSS 4.5 Ray Reconstruction; pixel antialiasing when it is off."
---

- DLSS 4.5 (`rendering/streamline/dlss_ray_reconstruction_preset`).
- Continuous thin rain and correct blending over its output; frame generation fixes.
- **Pixel antialiasing** when Ray Reconstruction is off: samples after the first spread over the pixel (R2 sequence), so sub-pixel detail antialiases instead of sparkling.

  ![Path traced strand hair: sparkling at 256 spp before, smooth at 64 spp with pixel antialiasing](media/pixel-aa.jpg)

  *Pixel antialiasing: sub-pixel strands sparkled even at 256 samples; now 64 resolve smoothly.*

- **Curved mirror motion** (`rendering/pathtracing/curved_mirror_motion`): reflections in curved chrome, car bodies and panels move at the right speed instead of smearing.
- **Steadier far canopy** (`rendering/pathtracing/rr_albedo_guide_flatten`, 0 = off by default): the colour guide fades toward grey where one pixel covers more than a leaf, so distant leaves don't flicker into soft blotches.
- **Frame generation driver profile** (`rendering/streamline/frame_generation_driver_profile`): on Windows, the executable gets a driver profile of its own, so driver settings made for all programs, such as Smooth Motion, don't apply to it; the global settings stay as they are. A warning says when generated frames aren't shown.
