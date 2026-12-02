---
title: "Exposure"
weight: 30
group: "Path tracing"
summary: "Histogram metering, dark-scene key, local exposure."
---

- **Histogram metering** (`rendering/camera/auto_exposure/metering`): lamps in view no longer darken the scene.
- **Dark-scene key** (`dark_scene_luminance`): night stays night.
- **Local exposure** (`local_highlight_contrast`, `local_shadow_contrast`).
- **Natural vignetting** (`CameraAttributes.natural_vignetting`, on for physical cameras): corners fall off like a real lens by the field of view, raster and path traced alike.
