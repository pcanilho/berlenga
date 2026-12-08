# PT sky after the trace

The path tracer's camera rays that reach the sky read the screen sky (the raster sky shader drawn per pixel into
`rt_sky`), so the trace waited for the whole sky chain: the quarter resolution pass, the half resolution
(reprojected) pass, and the full resolution draw that resolves them. The 7 Dec meadow profile had the sky at ~37 ms
of a 58 ms PT frame, and with the 8x8 reprojection default ~20 ms, all of it ahead of the trace.

## Research

- Async compute overlap of independent passes is the established way to fill a GPU that a long, latency-bound
  pass leaves idle: SEED/Frostbite's hybrid pipeline (Barre-Brisebois et al., Ray Tracing Gems ch. 25, 2019) and
  Hillaire's sky/atmosphere LUTs (SIGGRAPH 2020 PBR course) both run such work beside the main queue; idTech 8
  (2025) reports async gains of a few ms. This fork already runs the sky's lower resolution passes as compute on an
  async queue (async-sky.md).
- Unreal's path tracer (5.x docs) shows the background through its sky light map, not a screen sky pass, so it has
  no such wait; it also loses the screen sky's detail, which this fork keeps. No newer source covers deferring a
  screen sky behind a path trace; the method below follows from linearity.

## Method

The pixel value is linear in the screen sky S: every camera path that ends in a primary miss adds throughput x S.
So the miss adds nothing and raygen keeps that throughput as the pixel's sky weight W, through every later change
to the segment's radiance (haze or gas collisions, medium transmittance, transparency peels, the co-tenant
composite). The weight's mean over samples is stored like the radiance (runs of samples included) in
`rt_sky_weight` (binding 56, RGBA16F). After the trace the sky is drawn and `raytracing_sky_composite.glsl` adds
S x W to the traced colour, before Ray Reconstruction or anything else reads it. Bounces keep the octmap, which the
trace still waits for. Output differs from the old order only by float rounding (fp16 payload).

The draw alone moving would gain nothing: the trace's always-on timestamps (dispatch sizing) and the untracked
barrier before the fog made every earlier command, the async sky passes included, a predecessor of the trace, and
the octmap band passes (read by the trace) shared the sky's async group, so its join stayed before the trace. So:

- The lower resolution passes record in a scope of their own (`ASYNC_COMPUTE_SCOPE_SKY_SCREEN`, graph group
  "sky screen") on a hardware compute queue of their own; without a spare queue they stay in the sky's scope.
- The screen passes bind the radiance map only when the sky shader reads RADIANCE (SkyShaderData::uses_radiance).
  Bound unread, it tied them to the octmap band, which writes it on the sky's own group: a group can't wait for
  another group, so the screen group was dropped every frame (lavapipe). Now the octmap band runs async beside the
  acceleration structure builds (joined at the barrier before the trace) and the screen passes beside the trace.
- `RD::set_async_sky_detached()`: while set, timestamps and full barriers recorded outside any scope skip that
  group's commands, and so does the rule that makes every compute list of the frame a predecessor of a trace (for
  device-address reads). They write tracked textures only, so their reader (the sky draw after the trace) still waits
  through its own edge. Plain synchronizations (buffers turning mutable) still wait. Off under per-pass profiling,
  so each sky pass keeps its interval (async gains are judged on frame medians anyway, async-sky.md).

Also fixed: the light cache's sky probe (`plight_update`, no bounce yet) read the camera's screen sky at its launch
pixel for a random direction; misses now take the screen sky only on the path's own segments (cone width set).

## Raster too

The raster frame had the same tie: the octmap band (read by the opaque pass) and the screen passes shared the sky's
group, so the screen passes, read only by the sky draw after the opaque pass, joined before the opaque pass (lavapipe
RD_GRAPH_STATS=2: "join level: Render Opaque Pass"). With the screen scope they run beside the depth pre-pass and the
opaque pass and join at "Draw Sky". Switch `rendering/rendering_device/async_compute_sky_screen` (on, run time; env
`RD_SKY_SCREEN_ASYNC`), which the path tracer's sky after the trace uses as well. Raster frames byte-identical on/off,
no sync hazards.

## Lavapipe results (8 Dec)

Async sky bench `--pt --ab` (still sky, a half see-through pane, shots off/on/off in one launch, 480x270):
off vs on 28.10 dB, off vs off2 28.22 dB (the noise floor: 1 spp, no denoiser); pane and box means equal to
0.3/255; sky pixels within 1/255. With `RD_ASYNC_COMPUTE=force RD_SKY_ASYNC=1`, `RD_GRAPH_STATS=2` shows the
"sky screen" group beside the TLAS build, the barrier, the timestamps and the trace, joined at the sky's draw after
it. Sync validation (`--gpu-validation`, VK_KHRONOS_VALIDATION_VALIDATE_SYNC): no hazards over off/on/off.
Lavapipe can't time the overlap; the 4090 job is pc-jobs/next-batch-sky-after-trace.md.

## Sky mask (sky_after_trace_mask)

The after-trace sky draw ran the sky shader at full resolution on every pixel, while the raster sky draws at the far
plane with a depth test, so geometry rejects it before shading (Godot's sky pipelines: depth test
GREATER_OR_EQUAL at depth 0, reverse Z). The path tracer has no raster depth that says where the sky shows: through
glass, foliage cut-outs and media the first hit is not the last word. The trace knows exactly: the weight image's
alpha is now 0 where camera rays reached the sky and 1 elsewhere. A view of the weight with alpha swizzled into
red feeds the existing R32F-to-depth copy (CopyEffects COPY_DEPTH) into a D16 mask, and the sky draws into its
target with that mask attached, so the hardware's early depth test drops covered pixels before the sky shader
runs (the depth test is the standard sky-culling path; Vulkan runs early fragment tests when the shader writes no
depth). The composite already skips weight-0 pixels, so stale sky there is never read. Setting
rendering/pathtracing/sky_after_trace_mask (on, per frame), env RT_SKY_MASK.

Lavapipe (async_sky --pt --ab --ab-setting=rendering/pathtracing/sky_after_trace_mask): on vs off 28.29 dB against
a 28.17 dB off/off2 floor. Pipeline statistics: sky fragment invocations 518400 -> 494330, matching the boxes'
coverage (the pane passes sky through and keeps it). Saving on the meadow = the full-res sky pass's time times the
covered share; the pass's 4090 time is unmeasured, so no number until the PC job.

## Switch and test

`rendering/pathtracing/sky_after_trace` (on, run time), env `RT_SKY_AFTER_TRACE=0/1`. Off with several views or a
debug view. Lavapipe: on vs off parity; 4090: meadow PT frame medians on/off in one launch without --gpu-profile.
VRAM: one RGBA16F image at internal resolution (16 MB at 1080p internal, 29 MB at 1440p).
