# Frame graph: transient memory aliasing, async compute, parallel command recording

Research note, 6 Dec 2026, written before any code. Part of the optimisation roadmap (target: 60 fps path traced
on the 4090, no visual loss, 44 km worlds). Three RenderingDevice core features: transient resource aliasing,
a second (async compute) queue, and command recording on several threads. This note names what the shipped
engines do, says what Berlenga's RenderingDevice already has, and fixes the design and its order.

## What the established engines do

**Frostbite FrameGraph** (Yuriy O'Donnell, "FrameGraph: Extensible Rendering Architecture in Frostbite", GDC 2017,
[slides](https://www.slideshare.net/DICEStudio/framegraph-extensible-rendering-architecture-in-frostbite),
[GDC Vault](https://gdcvault.com/play/1024612/FrameGraph-Extensible-Rendering-Architecture-in)):

- Three phases each frame: setup (passes declare reads, writes and creates), compile (cull unreferenced passes and
  resources, compute each transient resource's lifetime, allocate, derive bind flags, extend lifetimes for async
  compute), execute.
- Transient resources live at most one frame: "acquire right before first use, release after last use". Resources
  with lifetimes that do not overlap share memory (placed resources in heaps on DX12, a greedy allocator).
  Reported savings at 720p: 147 MB without aliasing, 80 MB with (DX12 PC); at 4K 1042 MB to 472 MB.
- Hazards: aliased memory needs an aliasing barrier, and the new resource's contents are undefined (metadata such as
  DCC/CMASK must be initialised by a clear or a full write).
- Async compute is opt-in per pass (`asyncComputeEnable(true)`), never derived automatically: the slides say misuse
  costs performance. A sync point goes at the first use of the async pass's output on the other queue, and the
  resource lifetimes of async passes are extended to that sync point.

**Unreal Engine RDG** ([Render Dependency Graph docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine)):

- Transient allocator plans allocations during compile so non-overlapping resources share memory
  (`r.RDG.TransientAllocator`); external (persistent, temporal) resources are registered or extracted and are not
  aliased. Debug switches: `r.RDG.Debug.ExtendResourceLifetimes` disables aliasing, `r.RDG.ClobberResources` fills
  fresh resources with garbage to catch reads of undefined data.
- Async compute: `ERDGPassFlags::AsyncCompute`. RDG puts a fork fence after the last graphics producer of the async
  work and a join before its first graphics consumer. Falls back to the graphics queue when the platform or
  `r.RDG.AsyncCompute` says no.
- Parallel recording: the graph is built on one thread, then pass lambdas run on several threads, each into its own
  command list (`r.RDG.ParallelExecute`), and the lists are submitted in order.

**Halcyon** (Wihlidal, SEED, "Halcyon Architecture",
[notes](https://media.contentapi.ea.com/content/dam/ea/seed/presentations/wihlidal-halcyonarchitecture-notes.pdf)):
construction is serial by design, evaluation (recording) is "highly parallelized"; automatic queue scheduling; on PC
they kept a simpler transient memory model because they measured "~5% on aliasing barriers and discards".

**NVIDIA, async compute and overlap** ([Advanced API Performance: Async Compute and Overlap](https://developer.nvidia.com/blog/advanced-api-performance-async-compute-and-overlap)):
good pairs are acceleration structure builds with G-buffer or shadow-map rasterisation, DLSS with acceleration
structure builds, ray tracing with math-limited compute (denoising), and end-of-frame post with the next frame's
G-buffer. Do not overlap RT-core work with RT-core work, do not overlap passes that read and write the same
resource, do not overlap passes that are both bandwidth bound, and do not run long async work that the main queue
waits on soon. Find candidates with Nsight GPU Trace (low unit throughput, unused warp slots) and confirm with a
second trace.

**Vulkan specifics.** Acceleration structure builds and `vkCmdTraceRaysKHR` are allowed on compute-only queues.
Resources created `VK_SHARING_MODE_EXCLUSIVE` need a queue family ownership release/acquire pair to move between
families ([Vulkan tutorial: queue family ownership](https://docs.vulkan.org/tutorial/latest/Synchronization/Pipeline_Barriers_Transitions/03_queue_family_ownership.html));
`CONCURRENT` resources need none (on some AMD parts concurrent images lose DCC compression; buffers have none to
lose). A semaphore signal/wait pair orders all earlier work on one queue before all later work on the other and
makes its memory available. VMA's [resource aliasing](https://gpuopen-librariesandsdks.github.io/VulkanMemoryAllocator/html/resource_aliasing.html)
procedure: one allocation sized to the largest requirement, images bound at offsets with `vmaBindImageMemory2`,
non-overlapping use, an `oldLayout = UNDEFINED` barrier when switching to the other image.

**Recent shipped work (2024-2026).**

- id Tech 8 (Sousa, "Fast as Hell: idTech 8 Global Illumination", SIGGRAPH 2025 Advances,
  [slides](https://advances.realtimerendering.com/s2025/content/SOUSA_SIGGRAPH_2025_Final.pdf)): the light grid update
  and the radiance cache shading run as async compute ("async saved around 0.5 ms on Series X and PS5"; "our async
  workload is actually pretty full"). Async compute is used for bounded, independent compute passes with a known join,
  the same opt-in model as above.
- Indiana Jones and the Great Circle path tracing (NVIDIA, 2025,
  [blog](https://developer.nvidia.com/blog/path-tracing-optimizations-in-indiana-jones-opacity-micromaps-and-compaction-of-dynamic-blass)):
  compacting dynamic BLASes (`PREFER_FAST_BUILD | ALLOW_UPDATE | ALLOW_COMPACTION`, never rebuilt after compaction)
  took BLAS memory from 1027 to 606 MB. For video memory that lever is larger than render-target aliasing in a path
  traced frame; the fork compacts static BLASes today, so dynamic compaction goes to the acceleration structure owner.
- Unreal Engine 5 (current RDG, [docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine)):
  unchanged model: opt-in async compute passes, transient allocator binding into heap offsets, pass groups recorded in
  parallel into separate command lists and joined before submission.
- Godot 4.5 and 4.6 ([4.6 release notes](https://godotengine.org/releases/4.6/)) add nothing to RenderingDevice's queues
  or recording; upstream still records the graph on one thread with one queue.

## What Berlenga's RenderingDevice already has

- `RenderingDeviceGraph` (Godot 4.3, [Rendering acyclic graph](https://godotengine.org/article/rendering-acyclic-graph/)):
  every RD call is recorded into a CPU-side command stream with automatic dependencies; at frame end the stream is
  sorted into levels (commands in one level are independent), barriers are grouped per level, and the whole frame
  is replayed into one Vulkan command buffer on the render thread. Render pass load/store ops and transient
  `DONT_CARE` come from the `discardable` flag on textures.
- Parallel recording: the graph keeps a vestigial secondary-command-buffer path, compiled out
  (`SECONDARY_COMMAND_BUFFERS_PER_FRAME 0`). Upstream disabled it because secondary command buffers "can run into some
  strange issues on different hardware" and named recording several primary command buffers as the alternative to
  evaluate. That alternative is what this note builds.
- Queues: one main (graphics + compute) queue, a transfer queue for uploads, a present queue. The Vulkan driver creates
  one queue per family; there is no compute queue. Resources are `EXCLUSIVE`.
- No transient memory: every texture owns its own VMA allocation; render buffers are created per viewport and live
  until resize.

## Design

### 1. Parallel command recording (first: exact image, CPU only)

The UE/Halcyon split, inside the existing graph: building stays serial, replay goes wide.

- After sorting, the frame's levels are cut into up to N contiguous segments (N = worker threads, at most 8), balanced
  by recorded bytes, never inside a level, so every barrier group stays with its level. Each segment is replayed into
  its own primary command buffer on a WorkerThreadPool task; the render thread takes one segment itself.
- All segments go into the frame's one `vkQueueSubmit`, in order. Pipeline barriers in a later command buffer order
  against earlier command buffers of the same queue (submission order), so the synchronisation is the same as
  today's single buffer: the commands, barriers and their order are identical, only the buffer boundaries move.
- What replay touched that is shared: render pass and framebuffer creation in the framebuffer cache (now resolved
  serially before the tasks start), the barrier grouping scratch (now per segment), debug labels (each segment opens
  and closes its own, so the label tree is unchanged inside a segment), breadcrumbs (a mutex). Driver callbacks
  (DLSS/Streamline evaluate) stay on the render thread. Frames with the Adreno workaround or with split command
  buffers record serially as before.
- Small frames record serially: splitting costs a submit-time command buffer each and is only worth it past a
  threshold of recorded bytes.
- Setting `rendering/rendering_device/parallel_command_recording` (on by default). Proof: identical PNGs on the cloud
  (lavapipe) raster and PT, perf profile of `draw_graph.end` before and after; PC A/B through `tools/perf_gate.py`.

The second half of recording, the renderer encoding draws into the graph (`_render_list` for opaque, prepass and each
shadow cascade), stays serial in this step. Godot 4.2 encoded those lists on threads with split draw lists; that path
was removed with the graph. It comes back only if the CPU profile after step 1 shows encoding as the limit.

### 2. Async compute queue (second)

- Driver: a queue from a compute-only family when the device has one (NVIDIA family 2), else a second queue of the
  main family, else none (everything stays on the main queue: the fallback the engines above all keep).
- Opt-in per pass, as Frostbite and RDG do, never automatic. API: `RenderingDevice.compute_list_begin()` and the
  acceleration structure build batch take an async hint; the graph tags those commands.
- At frame end the graph schedules tagged commands on the compute queue: fork after the last main-queue producer of
  the async batch (main submission signals a semaphore), join before the first main-queue consumer (main submission
  waits on it). Commands between fork and join on the main queue are, by the graph's own dependency edges (it tracks
  write-after-read), independent of the async batch, so they may overlap.
- Sharing: version 1 allows only passes whose resources are buffers and acceleration structures on the async queue,
  and creates buffers `CONCURRENT` across the two families when the queue exists (no compression to lose, no
  ownership transfer to get wrong). Image-writing async passes come in a later step with release/acquire barriers.
- First users, from NVIDIA's pairing table: BLAS refits/builds and the TLAS build overlapping the sky update and the
  sky draw (raster, graphics pipe) and the vertex captures of other surfaces; then DLSS-RR of frame N overlapping the
  acceleration structure builds of frame N+1. Path tracing itself is not overlapped with other RT-core work.
- Setting `rendering/rendering_device/async_compute` (on by default where a compute queue exists). Proof: identical
  PNGs (the work and its inputs are the same; only the queue changes), Nsight GPU Trace on the PC to confirm overlap,
  perf gate A/B.

### 3. Transient memory aliasing (third, after measuring what it can save)

- Which textures qualify: per-frame scratch of the render buffers whose contents never cross frames (blur chains,
  SSAO/SSIL intermediates, glow, DOF, luminance reductions, path tracer scratch). History and temporal buffers are
  external (RDG's term) and never alias.
- How: the renderer marks a texture transient at creation; RD places transient textures of one viewport in shared VMA
  blocks (`vmaBindImageMemory2` at offsets) by a greedy interval assignment over lifetimes learned from the graph's
  sorted order of the previous frames (frames repeat; a changed order rebuilds the plan, as a resize does today).
  Aliased textures share one graph tracker for ordering, so the graph cannot reorder their uses into overlap, and each
  first use in a frame is a discard (`UNDEFINED` layout).
- Expected gain is set by the render-target share of video memory, which is small next to the captured plant
  geometry and BLASes that dominate the bamboo run (realtime-path-tracing-budget.md, Video memory). This step starts
  with a measurement of render-target memory at 1920x1080 internal / 4K output in PT and raster; if it is a few
  hundred MB, Halcyon's simpler model (fewer, pooled scratch textures) may beat placed aliasing and its ~5% barrier
  cost, and that choice goes to Paulo with the numbers.

## Cloud results (lavapipe, 6 Dec)

- Identity: the rt_memory bench raster (150 frames, 4.8 segments a frame, forced) and path traced (spp 1, BLAS
  compaction copies forced, async compute forced onto a second queue of the main family, 5 segments a frame, async on
  117 of 120 frames) give byte-identical PNGs to serial recording on one queue. With Vulkan validation and
  synchronisation validation requested, the run reports the same three pre-existing messages as the serial run and
  nothing new. Lavapipe has one hardware queue, so the cross-queue case runs its semaphores but not real overlap.
- CPU: a 6000-draw raster scene (distinct materials, sun and 8 omni shadows, 640x360) records about 1.1 MB a frame.
  Serial: 2.5 ms of recording a frame. Parallel (3.3 segments): 6.3 ms wall, 8.8 ms of segment time, also with
  `LP_NUM_THREADS=0` and with thread CPU time instead of wall time. The extra time is inside lavapipe's recording
  (every `vkCmd*` there allocates and references objects), not in the graph, so a CPU device keeps serial recording.
  Whether a GPU driver gains is a PC measurement (`RD_GRAPH_STATS=1` prints recording time per frame;
  `RD_PARALLEL_RECORDING=0/1` switches it).

## Order and proof

1. Parallel recording: build, cloud PNG identity, CPU profile, PC A/B.
2. Async compute queue with AS builds as first user: build, cloud identity (lavapipe has one queue, so the semaphores
   and split submissions run but do not overlap), Nsight on the PC.
3. Render-target memory measurement, then aliasing or pooling.

## Pipeline statistics (RD_PIPELINE_STATS)

A GPU timestamp can't split one pass into vertex and pixel work, so `RD_PIPELINE_STATS=1` with `--gpu-profile` adds
a Vulkan pipeline statistics query (`VK_QUERY_TYPE_PIPELINE_STATISTICS`, the counts PIX and Nsight show per draw)
to every profiled interval: input primitives, vertex shader invocations, primitives that reach the rasterizer,
fragment shader invocations and compute invocations. Query i starts at timestamp i and ends at the next one, so a
line carries the same name as the GPU profile's pass. About once a second the log prints `PIPELINE STATS` with
averages per frame. A query must begin and end in one command buffer, so the run records serially into the main
command buffer (no parallel segments, no async queues) and a query ends early where recording moves to another
command buffer. The device enables `pipelineStatisticsQuery` only under the variable, so normal runs are unchanged.
Mesh shader draws are not counted (their task and mesh counters are another extension's). Lavapipe: frames
byte-identical with and without, no new validation messages.

## Memory report (RD_MEMORY_REPORT)

`RD_MEMORY_REPORT=N` logs every N frames the textures and buffers that hold video memory, largest first, with their
debug names, and splits textures into per-viewport render buffers (the only candidates for transient aliasing) and
everything else. Cloud reading, rt_memory path traced at 1920x1080, no upscaler: render buffers 71 MB in 6 textures
(color, depth, velocity, the path tracer's accumulation, depth and medium targets). Most of them carry history from
frame to frame (TAA/DLSS inputs, accumulation), so they cannot share memory with anything; the transient share is a
few MB. Aliasing is therefore held until the same report from the bamboo scene on the 4090 shows a large transient
set. The bigger memory lever is acceleration structure memory (dynamic BLAS compaction, Indiana Jones 2025).

The report also splits the card's memory past the resources it lists. "video memory" gives the process usage the
driver reports (VK_EXT_memory_budget), the allocator's blocks and allocations on device-local heaps, the free space
inside those blocks, and what the process holds outside the allocator (driver pipelines and internal buffers,
DLSS/NGX, the swapchain); a whole-card reading such as nvidia-smi adds other processes. Acceleration structures are
grouped by name with their compactable and compacted counts. Why: the 4090 meadow path traced at 21.9-23.3 GB on
the card while the engine's own counters summed to 14.1 GB (8 Dec), and nothing said where the other 8-9 GB were.

## Async-aware GPU profiling (RD_PROFILE_ASYNC)

Per-pass profiling (`--gpu-profile`) used to serialize every async group: a timestamp waits for every earlier
command, so a profiled frame never showed the overlap the async scopes buy. Engines time each queue on its own
track instead: Unreal 5.6's new GPU profiler records per-queue timelines in Insights, graphics and async compute
side by side ([tutorial](https://forums.unrealengine.com/t/tutorial-new-gpu-profiler-and-rhi-submission-pipeline/2683365));
PIX, Nsight Systems and the Radeon GPU Profiler do the same per hardware queue. Vulkan allows
`vkCmdWriteTimestamp` on any queue with `timestampValidBits`, in one time domain per device.

With `RD_PROFILE_ASYNC=1`:
- a timestamp recorded inside an async scope joins the scope's group, so it runs on that queue and orders only the
  scope's commands; it is named after its lane, `[sky screen] Sky Half Res Resolve`. Leaving a scope that recorded
  a timestamp adds a `>end` marker, which closes the lane's last interval;
- main queue timestamps no longer wait for scope commands;
- the GPU PROFILE printer ends each interval at the next timestamp of the same lane, so lane passes and main passes
  overlap in the listing; a main pass's interval includes any wait at the join;
- the path tracer keeps the sky screen detached while profiling, so the trace still runs beside the sky.

No pipeline statistics in scope timestamps (the queries run on the main queue). Lavapipe runs queue submissions in
order, so the cloud profile shows the lanes but no overlap; the 4090 shows it. Lavapipe (async_sky bench, raster
and `--pt`, `RD_ASYNC_COMPUTE=force`): sky screen group stays beside the opaque pass and the trace with profiling
on, lane lines print, no sync hazards under `VK_KHRONOS_VALIDATION_VALIDATE_SYNC`.

## Critical chains (RD_GRAPH_STATS=3)

With `RD_GRAPH_STATS=3` (and `--gpu-markers` for labels), every 120th planned frame also prints two chains: from
the first ray trace, and from the frame's last level, back along the predecessor on the highest level at each step
(the command it waits for last), with each command's level and async group. A chain step that the command does not
need is a false wait; the sky band and sky screen passes were found that way (async-sky.md, pt-sky-after-trace.md).
Lavapipe, grass bench, procedural sky, PT realtime: the trace's chain is capture, AS batch, the pre-fog barrier, the
froxel fog (which the trace samples), all real.
Lavapipe, async_sky bench `--weather-sky --sky-dirty --pt` (the engine's weather sky, its map updating every frame as
in play): the radiance band ("sky" group, fork after the quarter resolution octmap) runs beside levels 4 to 17 of 17
including the trace, and the screen passes ("sky screen") beside levels 3 to 11, joining at the after-trace sky draw.
The bamboo meadow shot itself is OOM-killed on lavapipe (13 GB), so its chains come from the 4090.

## Pass census and grouped shadow copies (8 Dec)

The 4090 Nsight capture of the meadow in raster (build 40c39c52) showed the GPU idle 92% of the frame. That capture ran with `--gpu-profile`, which keeps every async group on the main queue and puts a timestamp, so a wait for idle, between passes. Its idle, async and barrier findings therefore don't describe a normal frame. Its draw count does: 14,241 draws and 2,924 dispatches, with VTG warps at 4.5%. That points to a front end limited by submission, not to barriers.

`RD_PASS_CENSUS=N` (env) prints the graph's own count per pass label, averaged over N frames: lists, draws, indirect calls, dispatches, pipeline binds, and barrier calls (full barriers counted separately). Barrier calls are counted where the graph emits them, one per dependency level, and assigned to the label of the level's first command.

Grass meadow raster on lavapipe, 640x360, per frame:

| pass | draws | binds | barriers |
| --- | --- | --- | --- |
| whole frame | 3,500-3,960 | 123-143 | 19-22 |
| Shadow Render | 1,588-1,783 | 39-44 | 1.1 |
| Prepass | ~963 | | |
| Opaque | ~963 | | |
| FarColourBake radiance updates | ~25 tiny compute lists | | |

Barriers are not the serialiser: about 20 barrier calls per frame. Draw submission is.

`group_shadow_cache_copies` (setting `rendering/lights_and_shadows/group_shadow_cache_copies`, env `RD_SHADOW_COPIES_GROUPED`) reorders `_render_shadow_end`. Passes without a copy draw first, then every cached cascade copies, then the dynamic draws go on top. Before, each copy sat between two cascades' draw passes. Lavapipe: on, off and on again in one launch are byte-identical. This scene copies about 0.5 times per frame, so the barrier saving only shows on the 4090.

## Structure builds with nothing beside them (24 Dec)

On the 4090, the path traced bamboo meadow is 1.2 to 1.8 ms a frame faster with `RD_ASYNC_COMPUTE=0` than with async
compute on: three interleaved pairs of launches (22 Dec), every on shot slower than every off shot, spreads 0.3 to
0.6 ms. Which group costs was never measured.

The structure batch is the likeliest. The trace needs its result at once, and what feeds it (the vertex captures, the
instance records) runs just before it, so the main queue has nothing left to draw in between: the valley's
`PERF_FEATURES` count 9 main queue commands beside the group in most shots. On the async queue the batch then only adds two
semaphores, two more submissions, and whatever other async work shares the queue. NVIDIA, "Advanced API
Performance: Async Compute and Overlap": "Don't use long async compute workloads unless they can finish comfortably
before the dependency on the sync queue"; and a copy or a dispatch beside async compute waits for it, so those do
not count as overlap.

`async_compute_builds_beside_draws` (setting, env `RD_ASYNC_BUILDS_BESIDE_DRAWS`, on) keeps the batch on the main queue
in a frame where no draw would run between its fork and its join (after the fill has moved draws there). A
raster frame with ray traced effects still builds beside its pre-pass and shadows. The other groups are not touched.
`RD_GRAPH_STATS=1` counts the frames kept.

## Quiet async windows (8 Dec, clean 4090 traces)

Clean Nsight traces (no `--gpu-profile`, build 40c39c52, fork/pc-results/8dec/nsight).

Meadow raster, 53.5 ms. Graph labels mark each level by its first command, so a level's range also contains the barrier into the next level. Two main queue ranges at the frame's start are the following:

- "Command Graph (L3) (Copy)" 8.88 ms and "Shadow Render (L3) (Copy)" 15.02 ms. These are buffer updates, with the async fill moving them beside the sky. Their lengths match the async sky passes: band 8.39 ms, view pass L4 15.47 ms.
- During them, sync queue compute is 0.2% active and async compute 99%.

The main queue therefore waits about 24 ms for the sky, then draws for about 30 ms, with no overlap. NVIDIA, "Advanced API Performance: Async Compute and Overlap": "WFIs during simultaneous compute on both queues can result in synchronization across the workloads", and "Don't use long async compute workloads unless they can finish comfortably before the dependency on the sync queue". A copy or dispatch on the main queue forces a wait for idle (a subchannel switch), and that waits for the async dispatch in flight. Hardware-accelerated GPU scheduling is on on the 4090 PC, which rules out the article's software-scheduling caveat about more than two queues.

`async_compute_quiet_main_queue` (setting, env `RD_ASYNC_QUIET`, on) does two things:
- The fill moves only draws beside groups.
- Each group's fork moves past the run of main queue levels after it that hold only copies and dispatches (frame setup, instance state).

Later main queue dispatches inside a window still wait for the async dispatch in flight. The full gain needs the cloud march split into dispatches of about 1 ms (clouds thread).

Meadow PT 0.333: the unlabelled "Command Graph (L13)" of 5.3 ms is the acceleration structure batch. The label code tags no AS command type. It shared the first async queue with the sky group by design, so the band (11.5 ms) waited behind it. The sky group now gets its own queue where the family has one to spare. `RD_ASYNC_COMPUTE_QUEUES=N` caps the async queue count.

Landscape S1 (4090 trace): 301 unlabelled compute ranges total 19.6 ms. Inside the "Render Setup" span they form a down-and-up ladder: two dispatches per level, each level after a labelled buffer upload, costs going 2.1 ms → 0.009 ms → 2.1 ms. NVIDIA Flow's RD backend (flow_context_rd.cpp) records exactly that shape, a constant upload then one dispatch per pass with no label, and the landscape runs PhysXFlow3D. It is the likely owner; the next trace confirms it. Compute lists recorded outside any label now take their shader's name in markers and in the census, and Flow names each pass from its debugLabel.

4090 result (8 Dec, 38918589, meadow raster 0.75, in-launch A/B over 90 frames): quiet off gave median 39.00 ms and p95 48.10, quiet on 39.57 and 56.96. A second "on" shot gave p95 53.14, so p95 noise is about ±4 ms. The Nsight capture (35.0 ms) confirms the setup copies and instance state now run before the fork, and the 24 ms wait at frame start is gone. The depth pre-pass range grew from 3.7 to 7.5 ms, though: the MultiMesh cull dispatch before it syncs with the sky dispatches in flight (band 12.1 ms, view pass 16.3 ms). The wait moved and did not shrink. The setting is now off by default and should be retested once the clouds thread splits the sky passes into ~1 ms dispatches.
