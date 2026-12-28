---
title: "Path tracing"
weight: 1
url: "/path-tracing/"
group: "Path tracing"
lead: "A Vulkan path tracer from NVIDIA-RTX/godot, with Berlenga's lights, materials and denoiser support. Off until you turn it on."
spec:
  - {k: "Turn on", v: "`Environment.pathtracing_enabled`"}
  - {k: "Needs", v: "Vulkan GPU with hardware ray tracing"}
  - {k: "Denoiser", v: "DLSS Ray Reconstruction, Windows"}
  - {k: "When off", v: "The scene renders in raster, as in Godot"}
open:
  - {img: "home-bamboo.jpg", x: 38, alt: "Bamboo stems and meadow grass bending in the wind against a stormy evening sky"}
  - {img: "icicles-transmission.jpg", x: 80, alt: "Icicles under a wooden beam"}
  - {img: "home-lights.jpg", x: 50, alt: "A grid of street lamps, every one lit"}
rows:
  - t: "Thousands of lights"
    img: "many-lights.jpg"
    alt: "Street lamps at equal samples per pixel: upstream on the left, Berlenga on the right"
    cap: "Street lamps at equal samples per pixel. Upstream left, Berlenga right."
    text: "A light grid that follows the camera samples thousands of lights. Upstream samples a few dozen."
    links: [{t: "Lighting", u: "features/lighting/#4096-lights"}]
  - t: "Refraction"
    img: "water-refraction.jpg"
    alt: "A pool with refraction off and on"
    text: "Water and glass bend light by their index of refraction, with total internal reflection and depth tint."
    set: "`rendering/pathtracing/refraction`"
    links: [{t: "Water", u: "features/water/#refraction"}]
  - t: "Transmission bounces"
    img: "icicles-transmission.jpg"
    cut: true
    alt: "Icicles under an eave, path traced"
    text: "Glass, ice and water get their own bounce budget, so icicles under an eave do not go dark."
    set: "`rendering/pathtracing/transmission_bounces`"
    links: [{t: "Lighting", u: "features/lighting/#transmission-bounces"}, {t: "Materials", u: "features/materials/#transmission"}]
  - t: "Subsurface scattering"
    img: "subsurface.jpg"
    alt: "Panels with subsurface scattering off and on"
    text: "Skin, wax and marble soften, and thin parts glow when lit from behind."
    set: "`rendering/pathtracing/subsurface_scattering`"
    links: [{t: "Materials", u: "features/materials/#subsurface-scattering"}]
  - t: "Indirect light reuse"
    img: "indirect-reuse.jpg"
    alt: "A window-lit room at the same samples per pixel, indirect light reuse off and on"
    cap: "Same samples per pixel, off then on, both brightened to show the noise."
    text: "Rooms and shade lit by bounced light are less noisy at the same samples. Off by default."
    set: "`rendering/pathtracing/indirect_reuse`"
    links: [{t: "Lighting", u: "features/lighting/#indirect-light-reuse"}]
setup:
  - "Select the scene's `Environment` and turn on `pathtracing_enabled`."
  - "For Ray Reconstruction, set the viewport's `scaling_3d_mode` to DLSS and add the DLSS libraries next to the editor (Windows)."
  - "Raise `pathtracing_samples_per_pixel` and `pathtracing_max_bounces` for stills."
share: "home-lights.jpg"
---
