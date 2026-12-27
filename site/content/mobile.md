---
title: "Mobile"
weight: 3
blocks: true
summary: "Android and iOS: the Mobile renderer, display, device and builds."
---

Android and iOS run the Mobile renderer, with PhysX on the CPU or Jolt Physics. Pick Mobile in the renderer switch at the top to see every line it draws; this page gathers the ones made for phones.

Phones are early support: large outdoor scenes don't run smoothly there yet, so test on your own devices. Known limits are on the [release page](../releases/0.1/).

## Rendering

- **Volumetric fog on Mobile** (`rendering/environment/volumetric_fog/mobile/enabled`): the Mobile renderer draws the same froxel volumetric fog as Forward+. More on [Weather](../features/weather/#volumetric-fog-on-mobile).
- **Bounced light on Mobile** (`rendering/global_illumination/sdfgi/mobile/enabled`, off by default): the Mobile renderer lights rooms and shade by bounced light. More on [Lighting](../features/lighting/#bounced-light-on-mobile).
- **Ambient occlusion on Mobile** (`Environment.ssao_enabled`): the Mobile renderer draws Forward+'s screen-space ambient occlusion. More on [Lighting](../features/lighting/#ambient-occlusion-on-mobile).
- **Upscaling and dynamic resolution** (`Viewport.SCALING_3D_MODE_GSR`, `SCALING_3D_MODE_FSR`; `rendering/scaling_3d/dynamic_resolution`): GSR 1 and FSR 1 upscale the Mobile renderer, and its render size follows a frame-rate target, in VR too. More on [Quality and performance](../features/quality-and-performance/#dynamic-resolution-on-mobile).
- **Contact shadows on Mobile** (`rendering/lights_and_shadows/mobile/screen_space_shadows`): screen-space sun shadows where a depth prepass is drawn. More on [Lighting](../features/lighting/#contact-shadows-on-mobile).
- **Mesh clusters on Mobile** (`rendering/gpu_driven/cluster_culling_mobile`): heavy meshes draw only the clusters in view. More on [Large worlds](../features/open-worlds/#mesh-clusters-on-mobile).
- **Mesh level streaming on Mobile** (`rendering/streaming/mesh_levels`): heavy meshes load their near levels of detail inside a memory budget. More on [Large worlds](../features/open-worlds/#mesh-level-streaming-on-mobile).
- **Adaptive shading rate** (`rendering/vrs/mode.mobile` = Adaptive, the default on phones): flat parts of the image, water and glass included, are shaded at a coarser rate, on Android GPUs with shading rate support. More on [Quality and performance](../features/quality-and-performance/#adaptive-shading-rate).
- **Light under skin** (`BaseMaterial3D.subsurf_scatter_enabled`): light spreads under skin and wax, and shines through ears and leaves lit from behind. More on [Materials](../features/materials/#subsurface-scattering).
- **Bright colours on Mobile** (`rendering/viewport/mobile_color_format`): glow and tonemapping see bright lights as on Forward+. More on [Exposure](../features/exposure/#bright-colours-on-mobile).
- **Water on phones**: water surfaces, rivers, waterfalls and wakes build without PhysX and render with their reflections on the Mobile renderer. More on [Water](../features/water/#water-on-phones).
- **Water in VR**: the sea and lakes draw for both eyes. More on [Water](../features/water/#water-in-vr).
- **Caustics on phones** (`physics/physx_3d/water/caustics_map_size.mobile`): water draws its caustics from a smaller map on phones.
- **Animated crowds** (`MultiMesh.baked_animation`): hundreds of animated figures draw as one MultiMesh. More on [Characters](../features/characters/#animated-crowds).

## Physics

- **PhysX on phones**: rigid bodies, joints, vehicles, Blast destruction, cloth and soft bodies run on the CPU; garments, strand hair, liquids and sand run in compute shaders. Hair, liquids and sand warn when the GPU can't bind their buffers; garments run on every Vulkan phone. More on [Physics](../features/physics/).

  ![A ship sails round a small harbour, through a boom of buoys and coloured smoke, brings down a stone tower and tears three sheets with its mast](media/ship-harbour.mp4)

  *A lap of a small harbour in the Mobile renderer: floating crates and a jointed boom, smoke that parts round the ship, a tower broken by its cannon, sheets that tear on the mast, a giant with strand hair and a cloak, and a beacon whose fire and smoke are simulated, over curling surf. The project is [examples/ship_harbour](https://github.com/pcanilho/berlenga/tree/main/examples/ship_harbour).*

## Display and device

- **HDR output** (`display/window/hdr/output_encoding`): HDR on Android and iOS displays. More on [Exposure](../features/exposure/#hdr-output).
- **Thermal quality steps** (`rendering/quality/thermal/enabled`, off by default): a hot phone lowers the render size first, then caps the frame rate. More on [Quality and performance](../features/quality-and-performance/#thermal-quality-steps).
- **Phone haptics** (`Haptics`, `HapticPattern`): taps, presets, patterns and Apple `.ahap` files on iOS and Android. More on [Quality and performance](../features/quality-and-performance/#phone-haptics).
- **Phone audio sessions** (`AudioSession`): calls and other apps interrupt cleanly, and the music bus goes quiet while the player's own music plays. More on [Quality and performance](../features/quality-and-performance/#phone-audio-sessions).

## Builds

- **Export templates**: Android and iOS templates ship with each release; double precision covers Android. See [Getting started](../getting-started/#download).
- **Phone test** (`tools/phone_test.sh`): runs a scene as an Android app, in the iPhone simulator or through Metal on a Mac, and brings back its stills, a report and its log.
- **Native Metal**: renders through Metal directly on iOS. <span class="tag-soon">Coming</span>
