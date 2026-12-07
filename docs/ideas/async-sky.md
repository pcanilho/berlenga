# The sky's lower resolution passes on the async compute queue

Research note, 7 Dec 2026, written before the code. Follows [frame-graph.md](frame-graph.md) (the async queue and
the planned frames) and [clouds.md](clouds.md) (7 Dec: the 1 ms sky plan, and the 4090 logs that show the sky passes
are latency-bound).

## Why

On the 4090 (meadow storm shot, 2560 x 1440, DLSS 0.75) the sky's passes last as long as their longest cloud marches,
not as long as their ray count says: 8x8 marches about 32 000 rays a frame, a sixth of what the GPU keeps in flight,
and cutting 14.6 ms of sky timestamps saved only 7 ms of frame. A pass like that leaves most of the GPU idle, and on
one queue every barrier after it waits for its slowest wave. On a second queue the same marches run beside the
depth pre-pass, the shadows and the opaque pass, and only the sky's own reader (the sky draw after the opaque pass)
waits for them.

## What the established engines do

- **Unreal Engine 5.** Volumetric clouds have a compute path, and `r.VolumetricRenderTarget.PreferAsyncCompute`
  ("whether to prefer using async compute to generate volumetric cloud render targets", default 0, only where the
  hardware has efficient async compute) puts the cloud render targets on the async queue
  ([cvar reference](https://indxzero.github.io/ue544cvarwiki/articles/r.volumetricrendertarget.preferasynccompute)).
  `r.SkyAtmosphereASyncCompute` does the same for the sky atmosphere LUTs, overlapping them with the depth pass
  ([cvar reference](https://indxzero.github.io/ue544cvarwiki/articles/r.skyatmosphereasynccompute),
  [Sky Atmosphere docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/sky-atmosphere-component-in-unreal-engine)).
  RDG forks after the last graphics producer of the async pass and joins before its first graphics consumer.
- **Frostbite FrameGraph** (GDC 2017): async compute is opt-in per pass, never derived, with the sync point at the
  first use of the output on the other queue.
- **Guerrilla, Nubis** (SIGGRAPH 2015, 2017, 2022, 2023): the clouds are a compute march into a low resolution
  buffer, reprojected; it is the shape every shipped cloud renderer since uses.
- **NVIDIA** ([Vulkan dos and don'ts](https://developer.nvidia.com/blog/vulkan-dos-donts)): the driver ignores
  `VkSharingMode`, so `VK_SHARING_MODE_CONCURRENT` costs nothing against `EXCLUSIVE`; do not overlap graphics-queue
  compute with async compute before Ampere (the 4090 is Ada).
- **VK_KHR_compute_shader_derivatives** (Vulkan 1.3.300, 2024; NVIDIA has had the NV extension since Turing):
  `derivative_group_quadsKHR` makes each 2 x 2 block of a compute workgroup a quad, so `dFdx`, `fwidth` and
  implicit-LOD `texture()` work in compute as in a fragment shader. Lavapipe exposes it. Our glslang only knows the NV
  spelling; the SPIR-V capability numbers are the same, so the driver renames the extension string when only the
  KHR extension is enabled.

No 2025 or 2026 talk changes this: no SIGGRAPH 2025 Advances or Talks session covered clouds (clouds.md), and no
newer engine release note moves sky work to async compute in another way.

## What we have

- The sky's quarter and half resolution passes, the 8x8 / 16x16 reprojected half resolution pass and its resolve
  (sky_reproject.glsl) are written by `SkyRD::update_res_buffers` before the depth pre-pass and read only by the sky
  draw after the opaque pass. The quarter and half resolution passes are raster draws of the sky shader (a full-screen
  triangle); the resolve, its copies and the jitter resample are already compute and copies.
- The frame graph's planned frames (frame-graph.md) take one acceleration structure build batch to the async queue,
  with a fork after the levels before it and a join before its first successor.
- Weather bakes (WeatherMap3D, the sky's maps) are CPU work uploaded as textures: nothing there for a GPU queue.

## Design

1. **A compute variant of the sky shader**, made at start-up from the sky shader's own fragment source (so every
   change the clouds work makes to sky.glsl carries over): `layout(derivative_group_quads) in`, 8 x 8 groups, the
   fragment's `main` called per pixel, `gl_FragCoord` from the invocation id, `discard` turned into writing the
   cleared values, and the outputs written with `imageStore`. The user sky code is the same generated code. Only the
   single-view quarter and half resolution variants (multiview and the radiance map passes stay raster for now).
   The sky's quarter and half resolution targets get storage usage.
2. **Uniform sets for compute.** Vulkan set layouts carry their stages, so the compute variant gets its own copies of
   the sky's scene, material, texture and fog sets (the same resources, made against the compute shader and cached).
3. **Async compute lists in the frame graph.** `RenderingDevice::set_async_compute_scope(true/false)` marks the
   compute lists, copies, buffer updates and clears recorded between the two calls. A planned frame takes up to two
   async groups (the acceleration structure batch and the marked scope), each with its own fork and join: the fork
   after the last main-queue level that any of its commands depends on, the join before the first main-queue level
   that depends on any of them. A group whose join would come before its fork (a main-queue command between two of its
   commands, or a timestamp inside it) stays on the main queue that frame. Each async command records its own
   barriers on the async queue, with stage masks widened to all commands (graphics stages are not valid there) and
   layouts kept. The async queue runs the groups in fork order, so neither queue can wait on the other in a cycle.
4. **Images shared by both families.** On NVIDIA (sharing mode ignored, so free) every image is created
   `CONCURRENT` across the main and async families when the async queue is a family of its own. Elsewhere images
   stay exclusive and the sky stays on the main queue unless forced.
5. **Switch.** `rendering/environment/sky/async_compute` (default on), env `RD_SKY_ASYNC=0/1`. Off, or without
   compute derivatives, an async queue or concurrent images, the sky runs as today. The compute variant can also be
   forced on the main queue (`RD_SKY_ASYNC=compute`) to prove the images.

## Proof

- Lavapipe: the compute variant against the raster passes, same frames, PSNR and 100% crop (the derivatives may round
  differently at quad edges). Forced async (`RD_ASYNC_COMPUTE=force RD_SKY_ASYNC=1`): byte-identical to the compute
  variant on the main queue, and synchronization validation clean of new VUIDs.
- 4090: frame time with async on and off on the meadow storm shot, per-pass profiling off (timestamps make every
  pass its own level, which keeps the join right after the fork). PC job in
  /mnt/project-files/fork/pc-jobs/next-batch-async-sky.md.

## Later

- The radiance map bands (USE_CUBEMAP_PASS) on the same path: the clouds note measures the reflection band at 8 to
  12 ms. They are read by the opaque pass, so they overlap the pre-pass and shadows only.
- Segmented cloud marches (a ray split front to back) as a second lever for the longest rays (clouds thread).
