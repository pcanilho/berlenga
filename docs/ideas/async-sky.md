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

## The radiance map's half band

With realtime time slicing the octahedral radiance map draws its half resolution pass in bands of rows, one band a
frame, and composes the map only when the last band lands. The band (SKY_COMPUTE_VERSION_OCTMAP_HALF_RES: USE_CUBEMAP_PASS +
USE_HALF_RES_PASS) runs as compute in the same async scope as the screen passes, so it overlaps the pre-pass, shadows
and opaque pass and joins at the sky draw. On the frames between composes nothing reads it, so a scope of its own
that joins at the end of the frame would overlap more (later). params.projection carries the map's size and the band's rows; the dispatch starts on an even
row so the 2 x 2 quads, and so the derivatives, match the raster pass's.

## Segmented march (REPROJECTION_SEGMENT, REPROJECTION_SEGMENTS)

The 4090 sky passes are latency bound: a quarter of the rays costs as much as all of them, because each thread's march
is long and serial. Splitting each ray into K stretches marched by K threads, then compositing them, is the ray
segmentation used in parallel direct volume rendering (front-to-back "over" is associative, Porter and Duff 1984; ray
segmentation in DVR: US patent 10304235; per-segment compositing in distributed volume rendering, Wang et al., LDAV
2014). Contract with the clouds thread:

- A sky shader that reads `REPROJECTION_SEGMENT` gets `rendering/environment/sky/march_segments` (default 1 until the 4090 A/B, env
  `RD_SKY_SEGMENTS`) invocations per pixel in its compute passes: workgroup 8 x 8 x K, each z its own 2 x 2 quads.
- Segment s marches its own stretch (s of `REPROJECTION_SEGMENTS`) from transmittance 1, and writes COLOR as its
  premultiplied in-scattered light and ALPHA as 1 minus its transmittance. The background goes in the last segment.
- The compute main composites in shared memory, front to back, then runs brightness, fog and the luminance multiplier
  once on the result (sky_finish() in sky.glsl). ALPHA out = 1 minus the product of the transmittances.
- REPROJECTION_DEPTH: the nearest segment with alpha above 0.01 and a depth, else the nearest that wrote any.
- A segment that discards adds nothing; segment 0 discarding drops the pixel (the 16x16 settled turn).
- Raster passes and GL Compatibility: `REPROJECTION_SEGMENT` 0, `REPROJECTION_SEGMENTS` 1, so the same code marches the
  whole ray. A shader that does not read REPROJECTION_SEGMENT is unchanged.

Lavapipe (docs/bench/async_sky, 150 frames at 30 fps): band and screen passes as compute vs raster 71.6 dB (max 1/255);
forced async byte-identical to compute, the band inside the async scope. Segmented slab sky (`--segments`): raster vs
K=1 65.5 dB, K=1 vs K=4 67.6 dB (max 1/255), K=4 forced async byte-identical. Weather sky (docs/bench/sky --sky
--reproject): compute vs raster 59.4 dB (13 isolated pixels over 8/255 in the noisy march), async identical to compute.

Clouds sky with the segmented march (5cea757d, lavapipe): K=4 vs K=1 49.5 dB, about 3x the work, because segments
behind thick cloud march from transmittance 1 and cannot terminate early. Default stays 1 until the 4090 A/B
(RD_SKY_SEGMENTS=4 vs 1); early termination across segments is the clouds thread's research.

## Early ray termination across segments (segment_front_transmittance)

A split ray loses early termination: a segment behind thick cloud starts at transmittance 1 and marches to its end
(the clouds sky: K=4 did 3x the work on lavapipe). Research (also in docs/ideas/clouds.md): sort-last parallel volume
rendering loses it (Moloney, Ament, Weiskopf, Moller, Sort-First Parallel Volume Rendering, IEEE TVCG 2011, sec. 5.1);
pipelined hardware passes the accumulated opacity back so later stages stop (US 6654012, Early ray termination in a
parallel pipelined volume rendering system); Moloney passes occlusion between pieces with a depth buffer updated
between chunks; Gao, Shen et al. (IEEE Vis 2004) reuse last time step's visibility. No newer source (2024-2026) changes
this: current GPU volume renderers keep each ray in one thread and stop it at an opacity threshold (Rauter et al.,
IEEE VIS 2024, 0.98).

Built: Moloney's occlusion update made continuous. The segments of a pixel share one workgroup, so each publishes its
own running transmittance to shared memory (atomicMin on the float bits, monotone) and reads the product of the
segments in front of it, with no barrier. A stale value is a larger one, so the product is an upper bound of the front's
final transmittance and stopping on it is conservative: the light skipped is at most threshold x what remains. The same
value fixes the gates that read the running transmittance (detail and light reads), which saw 1 at each segment start.
Gao's temporal reuse was not taken: with the 8x8 block a pixel is drawn every 64 frames, so last frame's visibility per
segment would be 64 frames old on drifting cloud, and wrong where cloud thins.

Shader side: `segment_front_transmittance(t)` (stage function of sky()) publishes t, the segment's own transmittance
from 1, and returns the front's; stop when `t * front` falls below the threshold, and check once with t = 1 before the
loop (a segment wholly hidden marches nothing). 1 in raster, at K=1 and with
`rendering/environment/sky/march_segments_share` off (env `RD_SKY_SEGMENT_SHARE=0`).

Lavapipe, slab sky at density 0.02 (`--segments --density=0.02 --cost`, steps summed over segments): K=1 38.0 steps a
pixel, K=4 unshared 47.7 (+26%), K=4 shared 38.0 (lavapipe runs a group's segments in order up to the barrier, so the
front is final: the best case). Images: K=4 shared vs K=1 69.3 dB, unshared 60.5 dB; forced async byte-identical. On a
GPU the segments run together, so the saving lies between; the 4090 A/B decides.

## Band beside the trace (sky_band_beside_trace)

The band ran on the async queue but the path tracer's trace still waited for it, every frame. Two ties:
- the full barrier before the fog (render_forward_clustered_pt.cpp's phase barrier) and the rule that every compute
  list precedes a trace made the band a predecessor of the trace. The band writes only its own texture, which only
  the map's composition reads, through its own edge; RD::set_async_sky_detached(screen, band) now leaves the sky
  group out of those, as pt-sky-after-trace.md does for the screen passes;
- the band read the quarter resolution pass from the radiance map's third mip, a slice. The trace reads the whole
  map, and the graph's slice tracking made the second reader wait for the first one's layout transition: recorded
  before the trace, the trace waited for the band; recorded after, the band waited for the trace.
  A time-sliced map now draws its quarter resolution pass into a texture of its own (like the band's half
  resolution texture), read by the band and the composition. This also fixes a fault: between compositions the
  quarter pass overwrote that mip with the raw sky, and the trace and the raster pass sample it as a roughness level.
  Memory: one quarter-size map (a 256x256 RGBA16F octmap: 512 KB).

Lavapipe (async_sky --pt --ab --ab-setting=rendering/pathtracing/sky_band_beside_trace, RD_GRAPH_STATS=2): with it the
sky group forks at level 4 and runs beside the TLAS build, the fog and the trace to the frame's end; without it the
band joins at the barrier before the fog. On vs off 27.00 dB against a 26.90 dB off/off2 floor; no sync hazards (PT
and raster). Gain on the 4090 = the band's time where it held the trace back (7 Dec meadow: octmap 7.7 ms at RR
0.333, of which the band is the cloud march); unmeasured until the PC job. Setting
rendering/pathtracing/sky_band_beside_trace (on, per frame), env RT_SKY_BAND_BESIDE_TRACE.

## Radiance filter on async compute (async_radiance_filter)

A real-time map composes its octmap and filters the roughness levels once per time-slice cycle
(realtime_filter_per_cycle), all on the main queue ahead of the pre-pass: a spike every 16th frame. On the
lavapipe bench the filter averages 5.8 ms a frame against 19.5 ms for the every-frame half resolution resolve,
so a composition frame carries a large lump. The filter is compute (CopyEffects octmap downsample and filter) and
only the opaque pass and the trace read its output, so it now runs in the lighting async scope (the fog's group and
queue, async-lighting.md): raster, beside the depth pre-pass and the shadows, joining at the opaque pass; path
tracer, beside the acceleration structure builds, joining at the barrier before the fog. Engines run the sky
light's capture and filtering off the critical path the same way (Unreal's real-time sky capture time-slices both;
async compute for image-based-light filtering is the standard use of the compute queue). Kept on the main queue
when the sky shader reads RADIANCE (its own screen passes would wait for it) or the octmap effects are raster.
Setting rendering/environment/sky/async_radiance_filter (on, per frame), env RD_SKY_FILTER_ASYNC.

Lavapipe (async_sky --ab --ab-setting=rendering/environment/sky/async_radiance_filter, still sky,
RD_ASYNC_COMPUTE=force): on vs off 42.3 dB against an off/off2 floor of 39.3 dB (the raster sky's reprojection
jitter); the lighting group appears on composition frames only; no sync hazards raster or PT.

## Compute pipelines made ahead (8 Dec 2026)

On the 4090 a cold first frame stalled about 150 s on the render thread: `SkyRD::_compute_sky` made each compute
pipeline on first use, and each of the three variants (half, quarter, octmap band) took tens of seconds in the NVIDIA
compiler (sky group logs on build 38918589: a new `compute_group` alone, otherwise warm, stalled ~150 s; 8x8 cached
was ready in 13.6 s). Unreal's answer to the same problem is PSO precaching: compile when the shader is known and skip
the work (or draw a fallback) until the PSO is ready, rather than block on it
([PSO precaching](https://dev.epicgames.com/documentation/unreal-engine/pso-precaching-for-unreal-engine),
[Epic tech blog on shader stutter](https://www.unrealengine.com/en-US/tech-blog/game-engines-and-shader-stuttering-unreal-engines-solution-to-the-problem)).
The fallback here is free: the raster passes draw the same image. So `compile_compute()` starts one worker task per
variant; `_res_mode()` and `_octmap_band_mode()` stay raster until the variant's ready bit is set (the sky's textures
start again once, at the switch). The tasks count in `pipeline_hash_map_rd_compilations_in_flight`, so
`get_rendering_not_ready_reasons()` reports PIPELINE_COMPILATION until they end. Shader changes and the destructor wait
for the tasks before freeing the shaders. Setting rendering/environment/sky/async_compute_pipelines (restart, on).
Still open: why one variant costs tens of seconds in the driver (clouds owner: loop unrolling of the march?).

## The screen passes' own scene buffer (24 Dec 2026)

Every raster timing on the 4090 until this day ran with `--gpu-profile`, whose timestamps keep all async groups on the main
queue (`async_beside=0` in PERF_FEATURES). So nothing showed that, without it, the screen's sky passes had also lost their queue
in every second frame since hidden sky and alternate frames came in: those two write their values (whose turn it is, last frame's view)
into the sky's scene buffer after the radiance map's band was recorded, and the band reads that buffer in a group of its own.
A write after a read orders the two groups, and the graph takes a group that waits for another one back to the main queue.
In the frames that draw a band these are the air pass and the resolve; in a turning view, which draws its clouds every frame,
the clouds too. The same edge kept the whole sky out of the start beside the previous frame's tail
(async-frame-overlap.md).

The screen passes now have a scene buffer and set of their own, a pair per ring entry, written whole before them. The frame graph
stays as it is: edges between groups would need semaphores between the async queues, for a dependency that is not real.

A fault like this must show by itself, so:
- PERF_FEATURES has `async_kept`: groups meant for an async queue that ran on the main one.
- `RD_GRAPH_STATS=2` names the two commands whose order kept a group back, and prints its details for two frames in a row, since
  passes that take turns by even and odd frames hid behind a report every 120 frames. `RD_GRAPH_STATS_EVERY=N` sets the interval.

What is left: the half and quarter resolution passes sample last frame's volumetric fog, so the froxel fog, which writes it, waits
for them and runs on the main queue while the sky is on its own. That is real, and costs about 0.1 ms of the meadow.

Counted on lavapipe with `RD_ASYNC_COMPUTE=force`:
- The bamboo meadow, raster, default settings: in an even and in the odd frame after it, the screen's sky runs beside the camera's depth
  pre-pass, both plant culls and the sun's cascades, up to the fog's last pass before the opaque one (levels 11 to 115 of 132, 6 to 115
  of 134). Before, the even frame had it on the main queue (levels 125 to 141 of 154 held it).
- The async_sky bench (`--weather-sky --sky-dirty --taa`, 240 frames): kept on the main queue in 120 frames before, in 1 now (the first with
  a filled reflection map). 108 frames start the sky beside the previous frame's tail, none did before. The last frame is
  the same byte for byte.
- The valley's sky (`PROCESS_MODE_INCREMENTAL`) has no time-sliced band, so its screen passes never met this fault. With the profiler on
  its logs show no async group at all: the screen's group holds timestamps, and there is no band to count.

No time on the 4090 yet: pc-jobs/next-batch-raster-async-as-played.md.

## Later

- The radiance band in its own scope, joining at the end of the frame on non-compose frames.
- Cross-group async edges (two scopes that depend on each other could share the queue in fork order).
