---
title: "Mobile"
weight: 3
blocks: true
summary: "Android and iOS: the Mobile renderer, display, device and builds."
---

Android and iOS run the Mobile renderer with Jolt Physics. Pick Mobile in the renderer switch at the top to see every line it draws; this page gathers the ones made for phones.

## Rendering

- **Volumetric fog on Mobile** (`rendering/environment/volumetric_fog/mobile/enabled`): the Mobile renderer draws the same froxel volumetric fog as Forward+. More on [Weather](../features/weather/#volumetric-fog-on-mobile).
- **Bounced light on Mobile** (`rendering/global_illumination/sdfgi/mobile/enabled`, off by default): the Mobile renderer lights rooms and shade by bounced light. More on [Lighting](../features/lighting/#bounced-light-on-mobile).
- **Ambient occlusion on Mobile**: screen-space ambient occlusion on the Mobile renderer. <span class="tag-soon">Coming</span>
- **Water on Mobile**: sea and rivers with raster reflections on phones. <span class="tag-soon">Coming</span>

## Display and device

- **HDR output** (`display/window/hdr/output_encoding`): HDR on Android and iOS displays. More on [Exposure](../features/exposure/#hdr-output).
- **Haptics**: vibration patterns for touch and impacts. <span class="tag-soon">Coming</span>
- **Audio session**: plays along with calls, other apps and the silent switch. <span class="tag-soon">Coming</span>

## Builds

- **Export templates**: Android and iOS templates ship with each release; double precision covers Android. See [Getting started](../getting-started/#download).
- **Native Metal**: renders through Metal directly on iOS. <span class="tag-soon">Coming</span>
