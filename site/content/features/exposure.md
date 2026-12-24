---
title: "Exposure"
weight: 30
group: "Path tracing"
summary: "Histogram metering, dark-scene key, local exposure, HDR output."
---

- **Histogram metering** (`rendering/camera/auto_exposure/metering`): lamps in view no longer darken the scene.
- **Dark-scene key** (`dark_scene_luminance`): night stays night.
- **Local exposure** (`local_highlight_contrast`, `local_shadow_contrast`).
- **Natural vignetting** (`CameraAttributes.natural_vignetting`, on for physical cameras): corners fall off like a real lens by the field of view, raster and path traced alike.

  ![A mountain valley at midday with natural vignetting off and on, raster](media/exposure-vignetting.jpg)

  *Natural vignetting, 24 mm physical camera, raster: the centre is unchanged and the corners darken.*
- **HDR output** (`display/window/hdr/output_encoding`): HDR on Windows, Linux (Wayland), macOS, iOS and Android; HDR10 output keeps frame generation running in HDR.
- **Bright colours on Mobile** (`rendering/viewport/mobile_color_format`): where the GPU supports it, the Mobile renderer keeps 3D colours in a float format of the same size, so glow and tonemapping see bright lights as on Forward+.
