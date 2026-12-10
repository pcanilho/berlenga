# Async work beside the previous frame's tail

Setting `rendering/rendering_device/async_compute_frame_overlap` (on), env `RD_FRAME_OVERLAP=0/1`.
Stats: `RD_GRAPH_STATS=1` ("groups started beside the previous frame's tail", "leading copies moved
before them"); `RD_GRAPH_STATS=2` adds a "Render graph frame overlap:" line with each group's fork and why
it did not start early.

## Research (latest first)

- **RTXPT 1.9 (NVIDIA, 2026), "async compute prefix"**, on by default on DX12: everything up to frame N+1's
  DLSS-RR inputs runs on the compute queue while the graphics queue runs frame N's DLSS-RR and post. RR reads
  copies of depth and motion vectors, so the next prefix may overwrite the originals; an early part of the
  prefix binds a variant without the resources the previous tail still uses, the late part waits on the last
  graphics submit. Anything unusual (perf logging, odd modes) falls back to the graphics queue.
  Code: `Rtxpt/Sample.cpp`, `ShouldRecordPrefixAsync`.
- **NVIDIA, "Advanced API Performance: Async Compute and Overlap"**: overlap pays when the two queues are bound
  by different units (RR's tensor work and post vs the sky's ALU/texture work); a wait for idle on either
  queue during async compute syncs both, so keep async dispatches short; more than two queues can serialize
  without hardware scheduling (the 4090 PC has it on).
- Frame-graph engines (Frostbite FrameGraph, GDC 2017; UE5 RDG async compute) overlap within a frame; the
  cross-frame form is what RTXPT 1.9 adds, and it needs per-frame copies of anything both frames touch.

## Why not RTXPT's whole prefix

Our path-traced prefix has draws (RT vertex capture, quarter-res sky, after-trace sky, transparents), which a
compute queue cannot run. What can start early is the async groups that need nothing from the main queue of
their own frame: the sky's screen passes and, where it is compute, the radiance band.

## Ceiling (4090, meadow PT, 2560x1440 output)

The tail after the RR inputs: RR callback 0.99 ms (dlssd evaluate 0.92), depth reconstruct 0.16, DOF about
0.2, tonemap 0.03: **about 1.4 ms**. That is the most this can hide per frame, below the 2-4 ms first quoted.
In raster the tail is TAA/FSR and post, a similar size.

## Design

- `RD::mark_frame_tail()` at the start of `_render_3d_upscaling` (raster and PT): commands recorded after it are
  the frame's tail. The graph cuts a submission where the last pre-tail level ends and that submission signals
  one binary semaphore per async group plus one for the prefix (every one is waited once by the next frame).
- Next frame, a group starts early when its only main queue producers are leading buffer copies (level 0:
  nothing before them) and nothing it or those copies touch was used by the previous frame's tail or by a
  previous group still running after the tail began on another queue. Its batch waits on its tail semaphore
  instead of a fork.
- The leading copies (the sky's uniforms) move into a prefix command buffer on the early group's queue,
  waiting on the prefix tail semaphore; the first main submission waits on the prefix. All prefix users share
  one queue, so queue order plus the recorded barriers cover the group's reads.
- The sky's scene uniforms and directional light buffer are a ring of two (one per `setup_sky` in turn), so the
  previous frame's late radiance band never sees the next frame's values: without it the band (which joins after
  the tail cut) blocked the prefix on every frame.
- Full barriers (acceleration structure copies and builds, `untracked_barrier`) order untracked memory only. The
  sky groups and the buffers they read are tracked, so for them an edge from a full barrier does not count, and a
  copy with only full barriers before it is still a leading copy. Without this the path-traced frame's first
  barrier (instance copies) held the sky back every frame.
- If the previous frame's tail was not signalled (first frame, unplanned frame), early groups fork from the first
  submission and the prefix waits on nothing.

## Checks (lavapipe, async_sky bench, `--taa`)

- Raster: sky screen group starts early on 234 of 236 planned frames; launch to launch `RD_FRAME_OVERLAP=0` vs
  `1` at frame 130: 0 pixels differ. In-launch A/B on/off/off2 within the bench's floor.
- Path traced (`--pt --taa --ab`): the sky screen group starts early; on vs both off shots 39.3/39.9 dB against
  an off/off2 floor of 38.3 dB (lavapipe PT is not repeatable launch to launch).
- Lavapipe serializes queues, so no timing in the cloud: the 4090 meadow A/B decides (pc-jobs).

## Not done / next

- The radiance band still waits when a main queue draw feeds it (quarter-res cubemap drawn on the main queue).
- Read-only sharing counts as a conflict (trackers don't split reads from writes): fine so far, refine if a
  4090 run shows groups held back by it.
