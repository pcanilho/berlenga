# Froxel fog and screen-space lighting on async compute, beside the depth pre-pass and the shadows

Research note, 8 Dec 2026, written before the code. Follows [frame-graph.md](frame-graph.md) (the async queue,
planned frames) and [async-sky.md](async-sky.md) (the async scope, images shared across families).

## Why

The 4090's raster meadow (storm shot, 2560 x 1440, DLSS 0.75) takes 82 ms a frame and is GPU-bound (GPU 74.5 to
76.5 ms against a frame of 79 to 86 ms, 7 Dec reruns). The coordinator asked for the next frame-graph lever, choosing
between more async compute, transient aliasing and threaded recording of the shadow cascades. The data picks:

- **Transient aliasing**: no. The bamboo render buffers are 301 MB of 29.6 GB (7 Dec memory report); the meadow's
  memory is captured plant geometry, not render targets.
- **Threaded recording of the cascades**: no gain where the GPU is the limit. The graph already records its levels on
  worker threads (a7e9c17e), and the meadow's frame sits within a few ms of its GPU time.
- **More passes on async compute**: yes, for the work the meadow actually runs. The storm shot has froxel
  (volumetric) fog on (`GRASS_BAMBOO_AIR ... volumetric true`: the weather's haze layers turn it on). It has no SSAO,
  SSIL or SSR, so those only matter for other scenes (trees bench, quality presets). The sky's own passes are already
  async (async-sky.md, waiting on the PC).

## What the established engines do

- **Vulkan's async compute tutorial** (Khronos, 2025,
  [overlap candidates](https://docs.vulkan.org/tutorial/latest/Synchronization/Async_Compute_Overlap/02_maximizing_throughput.html)):
  the two pairings it names are the shadow pass (depth-only rasterisation, "compute and shading units sit idle")
  with async compute work, and the depth pre-pass with compute that waits only for the work it reads.
- **NVIDIA, Advanced API Performance: Async Compute and Overlap**
  ([blog](https://developer.nvidia.com/blog/advanced-api-performance-async-compute-and-overlap)): pair shadow-map or
  G-buffer rasterisation with compute; do not run long async work that the main queue waits on soon; do not overlap
  two bandwidth-bound passes.
- **id Tech 8** (Sousa, SIGGRAPH 2025 Advances,
  [slides](https://advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf)): the light grid and the
  radiance cache shading as async dispatches, 0.4 to 0.5 ms saved per frame on Series S, X and PS5 ("we would not have
  hit our target without async"). That is the scale to expect: a fraction of a millisecond to a few, not tens.
- **Unreal Engine RDG**
  ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine)): opt-in
  async passes; the fork goes after the last graphics producer and the join before the first graphics consumer, in
  pass order. UE 5.8 keeps moving small passes there (CombineLUTs; [highlights](https://tomlooman.com/unreal-engine-5-8-performance-highlights/)).
- **Task graph renderers** (REAC 2023,
  [slides](https://enginearchitecture.org/downloads/reac2023_task_graph_renderer.pdf)): async is a per-task tag with a
  queue per hardware queue; the scheduler adds artificial dependencies "to influence the render order for optimization
  purposes". No 2024-2026 talk gives a different placement rule.
- **List scheduling** (high-level synthesis; ASAP/ALAP and mobility, Paulin and Knight, "Force-directed scheduling",
  IEEE TCAD 1989): a node whose earliest and latest legal steps differ can go anywhere between them without changing
  the result.

## What we have, and the gap

Godot's graph orders commands by levels (longest path from the frame's start), so every independent command runs as
early as it can. Two consequences for async work:

1. **No main-queue work beside a late fork.** The fog reads the shadow atlas, so its group forks after the last
   cascade; the depth pre-pass, which does not depend on the shadows, already ran at level 1. Between the fog's fork
   and its first reader (the opaque pass) the main queue has nothing left to do, so on its own queue the fog would
   overlap nothing.
2. **One async queue.** The groups run in fork order on one queue. Behind the sky's long march (tens of ms on the
   4090), a fog group would start only after the sky's commands, because each group's own barriers wait for
   everything earlier on that queue, and the opaque pass would wait for the sky.

## Design

1. **Scopes with lanes.** `RenderingDevice::set_async_compute_scope(bool, AsyncComputeScope)` with three scopes: SKY
   (today's), FOG (froxel fog update) and SCREEN (SSAO, SSIL, SSR and their depth downsample). Each scope is its own
   group in the planned frame, with its own fork and join.
2. **A queue per group.** The Vulkan driver creates up to four queues in a compute-only family (NVIDIA exposes 8,
   AMD 4), and RenderingDevice opens one async queue per group on them. Groups on separate queues do not wait for
   each other. Where the family has fewer queues than groups, only the sky scope goes async (unless forced).
3. **Filling the window (ALAP placement).** In a planned frame with async groups, a main-queue command that runs
   before a group's fork and whose latest legal level (one less than its earliest successor) is at or after that
   fork moves to the fork level. Commands that feed any async group, timestamps and driver callbacks stay. Successors
   and barriers are untouched: every barrier is recorded with its command, and a command only moves later than it
   was, but never past one of its readers. For the meadow this moves the depth pre-pass beside the fog.
4. **Two false orderings removed (found with the graph stats on lavapipe).** With the fill on, the pre-pass still
   stayed before the fog's fork, because two edges tied it to the shadows and to the fog:
   - The texture streaming feedback buffer is bound writable in every pass's set 1, so the graph chained every pass
     on it (pre-pass, shadows, opaque), though depth variants never write it (the write is under
     `!MODE_RENDER_DEPTH`). Depth-only passes now bind a placeholder; the pre-pass has its own.
   - Set 0 holds the light, probe and decal buffers that `_setup_lights_cluster_decals` rewrites after the shadows.
     A pass that reads a buffer before its update in the same frame is ordered before that update (write after read),
     and so before the fog, which reads the lights. Depth-only passes now bind a set 0 of their own: placeholders for
     the omni, spot and area light, probe and decal buffers (no depth variant reads them: checked line by line in
     scene_forward_clustered.glsl), and a copy of the directional lights that LightStorage updates with the main
     buffer. Depth passes read the directional lights only through user-callable functions (`sun_visibility()`,
     `sun_direction()`, relief); before, they read the main buffer before that frame's update, so they saw the last
     update's data, which is what the copy holds.
5. **Switches.**
   - `rendering/rendering_device/async_compute_lighting` (on): fog and screen-space passes in their scopes. Env
     `RD_LIGHTING_ASYNC=0/1`.
   - `rendering/rendering_device/async_compute_fill` (on): the ALAP placement. Env `RD_ASYNC_FILL=0/1`.
   - Both follow their settings at run time, so one launch can A/B them (`--set=`).
   - `RD_GRAPH_STATS=2` prints each scope's group and the main-queue work beside it.

## Proof

- Lavapipe, docs/bench/async_lighting (sun and omni shadows, froxel fog with a fog volume, SSAO, SSIL, SSR), 640 x 360,
  40 frames at a fixed 30 fps: lighting async + fill (forced async queue), lighting async alone, fill alone and both
  off are byte-identical, and identical to the build before this change. Graph stats: the screen-space group runs
  beside the 4 shadow draws and the light cluster bake; with SSAO, SSIL and SSR off (the meadow's case) the fog group
  has the depth pre-pass and the opaque pass's buffer uploads beside it. Synchronization validation: no hazards, the
  same single pre-existing VUID with the switches on and off.
- Planned before the build: lavapipe (one queue, so `RD_ASYNC_COMPUTE=force`): frames with lighting async and fill on are byte-identical to
  both off (same commands, other queue, other order of independent work). Graph stats show the fog group with the
  pre-pass beside it. Synchronization validation: no new VUIDs.
- 4090: the storm meadow, raster, one launch with shots lighting/fill off, on, off again; and the trees bench (SSAO)
  the same way. Per-pass profiling off (timestamps make every pass a level); frame medians judge.
