---
title: "Mobile"
weight: 3
blocks: true
summary: "Android and iOS: the Mobile renderer, display, device and builds."
---

Android and iOS run the Mobile renderer, with PhysX on the CPU or Jolt Physics. Pick Mobile in the renderer switch at the top to see every line it draws; this page gathers the ones made for phones.

## Rendering

- **Volumetric fog on Mobile** (`rendering/environment/volumetric_fog/mobile/enabled`): the Mobile renderer draws the same froxel volumetric fog as Forward+. More on [Weather](../features/weather/#volumetric-fog-on-mobile).
- **Bounced light on Mobile** (`rendering/global_illumination/sdfgi/mobile/enabled`, off by default): the Mobile renderer lights rooms and shade by bounced light. More on [Lighting](../features/lighting/#bounced-light-on-mobile).
- **Ambient occlusion on Mobile** (`Environment.ssao_enabled`): the Mobile renderer draws Forward+'s screen-space ambient occlusion. More on [Lighting](../features/lighting/#ambient-occlusion-on-mobile).
- **Upscaling and dynamic resolution** (`Viewport.SCALING_3D_MODE_GSR`, `SCALING_3D_MODE_FSR`; `rendering/scaling_3d/dynamic_resolution`): GSR 1 and FSR 1 upscale the Mobile renderer, and its render size follows a frame-rate target. More on [Quality and performance](../features/quality-and-performance/#dynamic-resolution-on-mobile).
- **Water on phones**: water surfaces, rivers, waterfalls and wakes build without PhysX and render with their reflections on the Mobile renderer. More on [Water](../features/water/#water-on-phones).
- **Caustics on phones** (`physics/physx_3d/water/caustics_map_size.mobile`): water draws its caustics from a smaller map on phones.
- **Animated crowds** (`MultiMesh.baked_animation`): hundreds of animated figures draw as one MultiMesh. More on [Characters](../features/characters/#animated-crowds).

## Physics

- **PhysX on phones**: rigid bodies, joints, vehicles, Blast destruction, cloth and soft bodies run on the CPU; garments, strand hair, liquids and sand run in compute shaders, and warn when the GPU can't bind them. More on [Physics](../features/physics/).

## Display and device

- **HDR output** (`display/window/hdr/output_encoding`): HDR on Android and iOS displays. More on [Exposure](../features/exposure/#hdr-output).
- **Thermal quality steps** (`rendering/quality/thermal/enabled`, off by default): a hot phone lowers the render size first, then caps the frame rate. More on [Quality and performance](../features/quality-and-performance/#thermal-quality-steps).
- **Phone haptics** (`Haptics`, `HapticPattern`): taps, presets, patterns and Apple `.ahap` files on iOS and Android. More on [Quality and performance](../features/quality-and-performance/#phone-haptics).
- **Phone audio sessions** (`AudioSession`): calls and other apps interrupt cleanly, and the music bus goes quiet while the player's own music plays. More on [Quality and performance](../features/quality-and-performance/#phone-audio-sessions).

## Builds

- **Export templates**: Android and iOS templates ship with each release; double precision covers Android. See [Getting started](../getting-started/#download).
- **Native Metal**: renders through Metal directly on iOS. <span class="tag-soon">Coming</span>
