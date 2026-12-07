---
title: "Path tracing"
weight: 1
url: "/tech/path-tracing/"
area: {t: "Path tracing", u: "path-tracing/"}
lead: "Light, shadow, reflection and refraction from one model: every pixel follows light paths through the scene, cleaned up by Ray Reconstruction."
hero:
  img: "home-bamboo.jpg"
  alt: "Bamboo stems and meadow grass bending in the wind against a stormy evening sky"
  cap: "Bamboo and grass in a gusting wind under a storm sky. Path traced."
how:
  - "Each pixel traces paths that bounce off surfaces and pass through glass, ice and water, so shadows, reflections, bounced light and refraction come from the same light transport instead of separate effects."
  - "A light grid that follows the camera chooses which lights each path samples by resampled importance sampling, so a street of lamps stays clean at few samples. Light reuse and indirect light reuse (ReSTIR DI and GI) share good samples between neighbouring pixels and frames."
  - "A radiance cache ends long paths on light already gathered nearby, and lights that stay hidden from a region stop taking its samples."
  - "Terrain, plants, water, smoke and clouds are traced from the same data the raster renderer draws, including vertex animation, so turning path tracing on keeps the scene's detail."
  - "DLSS Ray Reconstruction turns the few samples per pixel into a clean, stable frame on Windows. With path tracing off, the scene renders in raster as in Godot."
settings:
  - {k: "Turn on", v: "`Environment` `pathtracing_enabled`"}
  - {k: "Light reuse", v: "`light_reuse`, `indirect_reuse`"}
  - {k: "Cache", v: "`radiance_cache`"}
  - {k: "Denoiser", v: "DLSS Ray Reconstruction"}
sources:
  - "Talbot et al., *Importance Resampling for Global Illumination*, EGSR 2005"
  - "Bitterli et al., *Spatiotemporal Reservoir Resampling* (ReSTIR DI), SIGGRAPH 2020"
  - "Ouyang et al., *ReSTIR GI: Path Resampling for Real-Time Path Tracing*, HPG 2021"
  - "Boksansky et al., *Rendering Many Lights with Grid-Based Reservoirs* (ReGIR), Ray Tracing Gems II, 2021"
  - "NVIDIA, Spatial Hash Radiance Cache (SHaRC), RTXGI SDK"
  - "NVIDIA, DLSS Ray Reconstruction"
links:
  - {t: "Lighting", u: "features/lighting/"}
  - {t: "Materials", u: "features/materials/"}
  - {t: "DLSS Ray Reconstruction", u: "features/dlss-ray-reconstruction/"}
---
