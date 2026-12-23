# Path tracer core: reshaping it for occupancy

Research note, 13 Dec 2026, written before any code. The coordinator passed on Paulo's pick: "Research now, size later".
This note sets out the design and how to size it. The rebuild is built only after the 13 Dec 4090 run's numbers are in,
and then as a switch that is off by default.

## Why

Today the whole path is one ray tracing pipeline. The raygen at `scene_raytracing_raygen.glsl` loops over the bounces
and calls `traceRayEXT` (or, with SER, `hitObjectTraceRayEXT` + `reorderThreadEXT`). Each material's closest hit
evaluates the full material, samples lights and picks the next direction (`raytracing_closest_hit_common_inc.glsl`).
The payload is 36 bytes (`PathPayload`, `raytracing_inc.glsl`).

The meadow at 0.75 on the 4090 (`fork/pc-results/9dec/meadow_budget_a8a59ab5.md`):

- The trace takes 33.1 ms. Of that, bounces cost 22.0 ms, and the primary hit plus its light sampling cost 11.1 ms.

The meadow Nsight GPU Trace exports (`fork/pc-results/nsight-8dec-traces/meadow_pt_033` and `meadow_pt_050`, range
"Main / Raytracing (L27)", the trace dispatch) show:

| Metric | 0.333 | 0.5 |
|---|---|---|
| Register file allocated (compute, sync queue) | 86.6% | 93.3% |
| Warps active, % of peak | 28.9% (about 14 of 48) | 31.1% (about 15 of 48) |
| SM throughput (= instructions issued, % of peak) | 5.5% | 5.7% |
| L1 hit rate | 47.6% | 48.6% |
| L2 throughput | 27.5% | 28.8% |
| DRAM throughput | 25.6% | 25.9% |
| SMs idle | 10.4% | 5.3% |

So the SMs are busy but starved. The register file is nearly full, which allows only about 14-15 warps an SM. That
works out to about 130 registers a thread (0.93 x 65,536 / (14.9 x 32)). Each warp mostly waits on memory and RT
cores, so 5.5% of issue slots are used. Memory is far from its limit (DRAM 26%, L2 28%).

This is the textbook megakernel limit (Laine, Karras and Aila 2013): register allocation follows the largest code
path, and every path pays for it. Our offline RADV counts (`fork-closest-hit-registers`, PR 482) back this up:

- The bounce hit group is 54.9k instructions, with 3.5k spilled registers and a 992 B stack.
- The camera hit group is 60.7k instructions.
- The raygen is the launch-wide register peak (RADV preVGPR 367 versus 288-292 for the hits; `pt-raygen-scene-elision.md`).

SER on its own measured flat (98.3 versus 98.2 ms, `engine-frame-budgets.md`), because the divergence is inside the
shaders. PR 482 now gives SER a termination hint bit, but that does not change how many registers the pipeline holds.

## What others do (latest first)

- **Capcom, "Implementing Real-Time Path Tracing in RE ENGINE for Resident Evil Requiem and PRAGMATA" (GDC 2026)**,
  with NVIDIA DevTech's part on GPU performance.
  - The shipped path tracer is compute shaders with RayQuery (inline ray tracing), **one Dispatch per bounce**.
    Each dispatch runs NEE (streaming RIS), BSDF sampling, Russian roulette, the trace and emissive hits.
  - Ray tracing and path tracing share one RayQuery and material shader infrastructure through bindless resources.
  - Shadow rays: two or three at the first bounce, one at later bounces.
  - NVIDIA's measurements, RTX 5090, 4K with DLSS: baseline "CS wavefront" 21 ms (13.7 threads a warp, 43% coherence),
    then a simplified RIS BRDF 17.7 ms.
  - A naive port to DispatchRays + SER was slower at 23.5 ms. Merging the direct and indirect compute passes into one
    ray dispatch doubled the instruction count (24k), and 35% of the time was instruction cache stalls.
  - SER + bindless got to about 16.9 ms (12k instructions). An unshipped driver got to 13.3 ms.
  - Capcom's own future-work slide says SER was tried and the gain is "not enough" yet.
  - Lesson for us: small kernels, one per bounce, with shared bindless materials. The instruction count, not the API,
    was the cost.
  - Slides: https://www.docswell.com/s/CAPCOM_RandD/5DM2NL-gdc2026-implementing-real-time-path-tracing-in-re-engine ;
    summary of the NVIDIA part: https://wccftech.com/re-engine-path-tracing-ser-restir-gi-dlss-rr/ ;
    Q&A: https://developer.nvidia.com/blog/qa-how-capcom-brought-path-tracing-to-re-engine-across-pragmata-and-resident-evil-requiem/
- **Padilla, Webster, Kim, "Megakernel vs Wavefront GPU Path Tracing" (arXiv 2605.27323, May 2026).**
  - Vulkan, Slang compute shaders, hardware ray queries, RTX 3060 Ti, one scene.
  - Wavefront was 13.58 ms and megakernel 15.47 ms (+16% for wavefront). The gain came from cache locality.
  - Wavefront had lower SM throughput (34 versus 37%) and higher L2/VRAM traffic. Neither saturated the GPU.
  - The stages are generate, intersect, shade and accumulate, plus a compaction kernel and indirect arguments.
  - There is no material sorting and only one scene, so this is weak evidence for many-material scenes.
  - https://arxiv.org/abs/2605.27323
- **Microsoft, SER released in Shader Model 6.9 (Agility SDK 1.619, 26 Feb 2026).** HitObject can start shading from a
  RayQuery result, and MaybeReorderThread is shown in raygen.
  https://devblogs.microsoft.com/directx/shader-execution-reordering/
- **Khronos, VK_EXT_ray_tracing_invocation_reorder (Nov 2025).** `hitObjectRecordFromQueryEXT` makes a hit object from
  a ray query. Compute shaders are called "not ideal for reordering", so there is no reorder in compute.
  https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_ray_tracing_invocation_reorder.html
- **Epic, MegaLights (SIGGRAPH 2025 Advances).**
  - Inline ray tracing in compute "by default, since we get better performance on current generation of consoles".
  - Compaction runs between trace stages (16x16 tiles).
  - Tile classification by material and light type raised occupancy by about 20%.
  - Alpha-masked hits get a lightweight inline trace first, then a continuation ray with any-hit only where needed.
  - https://www.advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf
- **Meister, Bokšanský, Guthe, Bittner, "On Ray Reordering Techniques for Faster GPU Ray Tracing" (arXiv 2506.11273,
  Jun 2025).** In a wavefront tracer on RTX, sorting rays makes the trace 1.3-2.0x faster, but the sort's own cost is
  hard to win back. https://arxiv.org/abs/2506.11273
- **NVIDIA, Indiana Jones SER and live state (May 2025).** This is the other shipped answer: one raygen megakernel.
  - SER took active threads from 38% to 70%.
  - Cutting live state from 222 to 84 bytes took TraceMain from 4.08 to 3.08 ms (1080p, RTX 5080).
  - https://developer.nvidia.com/blog/path-tracing-optimization-in-indiana-jones-shader-execution-reordering-and-live-state-reductions/
- **id Software, Doom: The Dark Ages (2025):** "Some of our biggest optimizations ... utilizing shader execution reordering".
  https://developer.nvidia.com/blog/how-id-software-used-neural-rendering-and-path-tracing-in-doom-the-dark-ages
- **NVIDIA, RTX best practices (2022, updated 2023).**
  - Avoid divergent shading with inline ray tracing.
  - Prefer one hit shader per material model to an übershader.
  - Ray query objects use registers.
  - https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/
- Background: Laine, Karras, Aila, "Megakernels Considered Harmful: Wavefront Path Tracing on GPUs" (HPG 2013). Its
  answer was per-material shade kernels fed by queues, so a kernel's registers are only its own.

Summary: shipped engines split into two camps.

- **Small compute kernels with ray queries** (RE Engine, MegaLights).
- **One raygen kept small, plus SER** (Indiana Jones, Doom: The Dark Ages, Cyberpunk).

Neither camp shades many arbitrary user material shaders inside one inline übershader. Our case has Godot's custom
material shaders, so a wavefront here needs per-material shade kernels (Laine's form), not one switch over materials.

## What changes in our raygen and hit groups

Two forms. Form A is small and keeps everything. Form B is the rebuild. Both sit behind one switch, and their PC
numbers decide how far to go.

### Form A: one dispatch per bounce, same pipeline (RE Engine's "one Dispatch per bounce")

- **Raygen splits in two.**
  - The camera raygen traces the primary ray, peels and the camera vertex's light sampling, as now.
  - It then writes the path's continuation to a path queue instead of looping: PathState, pixel, the radiance cache
    training records it keeps today, and the next ray.
  - A bounce raygen (spec constant variant) reads one path, traces one bounce through the same SBT (bounce hit groups,
    PR 454; SER with the PR 482 hint), and writes the continuation back.
  - The CPU records `max_bounces` of these dispatches, with an indirect count from a compaction pass so that ended
    paths cost nothing.
- **What it removes.**
  - The bounce loop's live state across `traceRayEXT`: the loop-carried radiance cache records, peel and transmission
    counters, and the camera-only state.
  - The camera raygen's register peak, from every bounce warp. If the raygen sets the pipeline's register count (RADV
    says it does: 367 versus about 290), the bounce dispatches run at the hits' count instead.
- **Hit groups are unchanged.** So are any-hits, shadow any-hits, OMM, the material code and SER.
- **Image.** Byte-identical to today is reachable: the same RNG state travels in the queue, and the code runs in the
  same order. That is the proof bar on lavapipe.
- **Cost.**
  - Memory traffic for the queue: about 64 B read and 64 B written per path per bounce.
  - One compaction dispatch per bounce.

### Form B: wavefront with per-material shade kernels (Laine 2013, RE Engine's compute + RayQuery)

Per bounce, after Form A's camera raygen:

1. **Extend.**
   - A tiny kernel traces the queued rays and writes a hit record: instance, primitive, barycentrics, t and hit kind.
   - It uses compute + `rayQueryEXT` when no material in the frame needs its own any-hit. That is the same test as
     `inline_shadow_rays_auto` (PR 476), and OMM two-state covers alpha.
   - Otherwise it uses a minimal RT pipeline: one shared "record hit" closest hit plus the existing per-material
     any-hits. The meadow's grass BACKLIGHT any-hit keeps it on this path.
2. **Classify and sort.**
   - The radiance-cache-before-material test runs here first (`rt_ser_hit_ends_early()` logic from PR 482: 32% of
     meadow bounce hits end in the cache), so those paths never reach a material kernel. Misses go to a sky kernel.
   - A counting sort by hit group (material) id writes per-material ranges and indirect dispatch arguments. This is
     MegaLights' compaction plus Laine's per-material queues, and it is the software stand-in for SER, which compute
     does not have.
3. **Shade, one compute kernel per material.**
   - Each kernel is compiled from the same material code as that material's bounce hit group.
   - The hit built-ins come from the record through the `RT_*` macros that the shadow callables and the raygen's inline
     shadows already use (`RT_HIT_T`, `RT_OBJECT_TO_WORLD`, ...). `tools/check_rt_stage_builtins.py` already enforces
     them. The raw built-ins still left in the closest hit common code (about 10 sites) move to the macros.
   - Each kernel evaluates the material, picks one light (PR 482), samples the next direction and does Russian
     roulette. It pushes one shadow request and one continuation.
   - The kernel's register count is that material's own, not the largest across all materials. This is the occupancy lever.
4. **Connect.**
   - Shadow requests are traced in their own kernel: a ray query where allowed, the shadow pipeline otherwise.
   - Light is added to the path's pixel. At 1 spp each pixel has one path, so this is a plain read-modify-write in
     queue order, with no atomics.
5. **Finish.** After the last bounce, the per-pixel bounce radiance goes into the same output the raygen writes today.
   The RR guide buffers come from the camera vertex, so they are unchanged.

Not ported in the first cut (per frame, the switch falls back to Form A or the megakernel, and logs why):

- volumes and media
- caustics
- subsurface random walks
- transmission peels past bounce 0
- ReSTIR indirect reuse
- ORCA sparse insert
- the RT GI tier (its own raygen)

The meadow uses none of these except the radiance cache, whose training records must travel in the path queue
(they are the raygen's live state today).

### Memory (lessons 1 and 26: estimate before the PC)

Per path:

| Data | Size |
|---|---|
| Path record, double-buffered (ray 16 B, fp16 radiance + throughput 12 B, RNG, flags, pixel, bsdf_pdf, cone 20 B, cache training 16 B) | 64 B x 2 |
| Hit record | 16 B |
| Shadow request | 32 B |
| Sort key and index | 8 B |
| **Total** | **about 190 B** |

| Resolution | Paths | Form B | Form A (path queue only) |
|---|---|---|---|
| Meadow at 0.75 (1920x1080) | 2.07 M | about 400 MB | about 270 MB |
| 2560x1440 native | 3.7 M | about 700 MB | |
| 4K native | 8.3 M | about 1.6 GB | |

The meadow PT peaked at 23.7 of 24.5 GB on 9 Dec, so the queues run in screen bands that reuse one queue. The raygen
already runs in `RTLaunchBand` rows. Two bands halve the figures above. `RD_MEMORY_REPORT` on versus off goes into the
A/B, as a speed PASS is not a memory PASS.

Queue traffic estimate: Form B is about 250 B a path a bounce, so 0.5 GB a bounce at 0.75. That is about 0.5-0.8 ms a
bounce at the 4090's ~1 TB/s, partly hidden behind the trace. It has to be won back from the 22 ms of bounces.

## The switch

- `rendering/pathtracing/path_core` (int, default 0):
  - 0 = megakernel (today)
  - 1 = one dispatch per bounce (Form A)
  - 2 = wavefront (Form B)
- Env `RT_PATH_CORE` overrides the setting. Bench: `--set path_core=N` in shots, for in-launch A/B (lesson 7).
- Pipelines for 1 and 2 are built only when the setting is non-zero at load, and they go through the precompile (PR 442).
  Per frame, the engine can drop to 0 for an A/B, or when a frame uses an unported feature. Each switch prints
  "Path tracing: core megakernel|per-bounce|wavefront (reason)", like `inline_shadow_rays_auto`.
- Allocations to ask the coordinator for:
  - One raygen variant selector. A new specialization constant is proposed rather than RT_FLAG bit 25, the last free one.
  - No new set-0 bindings: queues go by buffer device address in the launch band push constant. Every index is
    clamped (lesson 23: BDA loads have no robust access).
- Proof:
  - On lavapipe, byte-identical against the megakernel: the materials bench (6 scenes; SER, radiance cache and light
    visibility memory off), then the grass field with the cache on.
  - The precheck with all variants (mesh variants too, lesson 25).
  - Then the 4090 meadow A/B with Nsight per kernel.

## Form A as built (14 Dec)

Paulo asked for every roadmap fix overnight (14 Dec). So Form A is built ahead of sizing, off by default, and the 4090
A/B measures it instead of the model below.

- **Setting.** `rendering/pathtracing/path_core`: 0 runs the megakernel (default), 1 runs Form A. Read every frame, so
  one launch takes both sides of an A/B (`--set=rendering/pathtracing/path_core:1`).
- **Passes** (`RT_PASS_PATH_*` in the launch band, each its own raytracing list):
  - camera: the path core's camera variant runs segment 0 and parks the path;
  - bounce x `max_bounces`: the bounce variant runs the parked path's next segment and parks it again;
  - finish: the camera variant runs any segments left (transmission and volume scatters past the bounce passes), then
    the radiance cache training, the DLSS replacement and the pixel's output.
- **Variants.** RT_FLAG bit 25 `RT_FLAG_PATH_CORE`, allocated by the coordinator; the spec-constant plan above lost to
  the simpler bit. In its variants one sample a pixel is implied, and the sample mode field picks the raygen: 0 for
  camera and finish, 1 for bounce. Both bits are raygen-only (`RT_HIT_STAGE_FLAGS_MASK` clears them), so both variants
  share every hit group library and only their raygens compile. The trace's own variant (bit clear) folds the queue
  code out at compile time. A first cut that branched on the pass at run time in the trace variant ran the grass bench
  about 50% slower on lavapipe with the setting off. In the bounce raygen `camera_segment` is false at compile time, so
  the 21 camera-only branches of the loop fold out (guides, cut-out, heat shimmer, first-hit replacement), along with
  the code after the loop.
- **Path queue.** Set-0 binding 60 (a storage buffer, not BDA), field-major so loads and stores coalesce. A path
  holds 33 words plus 6 per radiance cache record (four records with `radiance_cache_every_bounce`, else one): 228 or
  156 B a pixel, 473 or 324 MB at 1920x1080. A 16-byte stand-in while off. Every field is stored as fp32 bits, so the
  path resumes exactly.
- **No compaction yet.** An ended path's thread reads one word and leaves. Indirect compaction is the next step if
  the 4090's per-pass timestamps (`PT Path Bounce N`) show the empty lanes cost.
- **Falls back to the megakernel** with indirect light reuse (its state lives across the loop), ORCA, the RT GI tier,
  more than one sample a pixel, runs of samples, or until the bounce variant is built.
- **Proof on lavapipe** (materials bench, 320x180, 1 spp, 24 frames, SER off):
  - Form A is byte-identical to the megakernel on 8 scenes: clearcoat, backlight, transmission, water (medium),
    mirrors, subsurface, hair and caustics.
  - With the radiance cache and light visibility memory on, it is still byte-identical (clearcoat, water, hair).
  - With `path_core` 0, the build is byte-identical to main on all 8 scenes.
- **Registers.** The RADV null device crashes compiling this raygen on 14 Dec, both variants, so the cloud has no
  register count. The 4090 run's `BERLENGA_PIPELINE_STATS=1` (PR 488) prints both pipelines' raygen registers, labelled
  by spec flags (bit 25 set on the bounce variant).

## Form B as built (22 Dec)

Paulo asked for all work that is not blocked to start, without overnight pauses (22 Dec). So Form B is built ahead of
sizing on top of Form A, off by default, and the 4090 A/B measures it.

Sources checked first (22 Dec): the SIGGRAPH 2026 Advances list (ORCA and MW4's variable rate ray tracing, no wavefront
talk), the `VK_EXT_ray_tracing_invocation_reorder` proposal (hit objects only from ray queries, no hit object from raw
data, and it calls compute "not ideal for reordering"), arXiv 2605.27323 (wavefront +16% with Vulkan ray queries), RE
Engine at GDC 2026 (compute plus ray queries, one dispatch per bounce). Laine, Karras and Aila (HPG 2013) is the
background. No newer source describes a different shape, so the plan below stands, with the changes listed.

- **Setting.** `rendering/pathtracing/path_core` 2. Read every frame, so one launch takes all three sides of an A/B.
- **Passes.** Form A's camera and finish passes. Each bounce, per band of whole rows:
  1. **Extend** (raytracing list). The wavefront raygen variant (sample mode field 2) runs Form A's bounce segment up
     to its trace with payload `hit_t` set to `RT_WF_RECORD_T`. A closest hit seeing that value writes its built-ins
     (instance, geometry, primitive, cluster, hit kind, t, attributes, both transforms, the world ray, the swept-sphere
     values) and the payload into the path queue, and returns. The raygen marks the path as waiting (status bit 11)
     and returns without parking. A miss goes on and parks as in Form A.
  2. **Sort** (three compute lists, `raytracing_path_sort.glsl`). A counting sort of the band's waiting paths by key,
     hit group slot times two plus the bounce hit group bit: count, an exclusive scan that also writes each key's
     indirect dispatch, and a scatter.
  3. **Shade** (one compute list). One kernel a key: the hit group's own closest hit source compiled as a compute
     shader (`RT_STAGE_SHADE`), its built-ins macro-mapped to globals loaded from the record, with the specialization
     constants the raytracing pipeline gives that hit group's camera or bounce record. Its register count is that
     material's own, the occupancy lever. A compute shader cannot trace, so the hit's two kinds of rays wait: the
     sky's visibility ray (the hit keeps its light both with the ray blocked and with it through) and the queued
     shadow rays (`shadow_resolve_at_end`'s queue, stored with the radiance, the light scale and the random state).
  4. **Resume** (raytracing list). The same variant redoes the segment up to its trace from the parked state (the same
     numbers), takes the shaded payload in place of the trace, traces the sky ray (picks the blocked or the through
     radiance) and the shadow queue exactly as `rt_shadow_resolve()` would, and runs the rest of the segment and parks.
- **Changes from the plan.**
  - Extend uses the raytracing pipeline with a record branch in every closest hit, not ray queries: any-hits (alpha,
    grass back light) and SER keep working, and no new pipeline is needed. The branch is one compare before the hit's
    work.
  - The radiance cache's early end is not sorted out first: the hit's own closest hit code makes that call, as today.
  - Connect is part of resume, in the raygen, because the closest hit's own rays come from a hit shader's state.
- **Path queue.** Form A's planes (57 words a path whatever the cache records, so the wavefront region has a fixed
  place), then a header (count, offset and cursor for 8192 keys), then the sorted locals and 79 fields a path, all for
  one pool of whole rows (see "Bounded path pool" below). A separate 96 KB buffer holds the kernels' indirect
  dispatches. No new set-0 binding, no rt_param, no RT_FLAG bit: the sample mode field value 2 and launch band word 7
  (the pool's plane size) carry it.
- **Kernels.** Built on a worker for every hit group the wavefront variant's pipeline holds, again whenever that
  pipeline changes. Until they are built, or if one fails to compile (logged with `PT_PIPELINE wavefront kernels`),
  the bounce passes run as Form A's.
- **Runs as Form A instead** with inline shadow rays, a debug view, the timing heatmap, `shadow_single_site` or
  `shadow_resolve_at_end` off, or simulated gas in the frame (the kernels' sky ray assumes no gas).
- **Proof on lavapipe** (materials bench, 320x180, 1 spp, 24 frames, SER off):
  - Form B is byte-identical to the megakernel on 10 scenes: clearcoat (and to Form A), backlight, transmission,
    water (medium), mirrors, subsurface, hair, caustics, and two with custom shader materials, each with shade kernels
    of its own: textures (3 hit groups) and water with a ShaderMaterial (2). The bench's defaults have the radiance
    cache, light visibility memory and bounce hit groups on.
  - With `path_core` 0, the build is byte-identical to main (8980cc9c) on all 10 scenes: the record branch in
    every closest hit and the folded raygen branches change no image.
  - A shade kernel compiles in about 3 to 10 s on lavapipe, like a hit group; the bench's variant changed twice while
    the scene loaded, so the kernels were built four times before the frames settled.
- **4090 job.** `pc-jobs/next-batch-path-wavefront.md`: in-launch A/B of path_core 0, 1 and 2 on the storm meadow,
  with per-pass timestamps (`PT Path Extend/Shade/Resume N`), `BERLENGA_PIPELINE_STATS=1` (the shade kernels' own
  registers) and `RD_MEMORY_REPORT=1`.

## Bounded path pool (22 Dec)

The first cut held every pixel's path: at the meadow's 1920x1080 internal size the queue was 641 MB with Form B and
473 MB with Form A (radiance_cache_every_bounce is on by default, so 4 records a path), against a meadow budget of about
4.1 GB a process with 0.2 GB for all PT state (docs/ideas/vram-budget.md). Neither path core could have gone on by
default.

What the wavefront tracers do (latest first):
- Capcom's RE Engine (GDC 2026) runs one compute dispatch a bounce over the screen; the talk gives no path state size.
- arXiv 2605.27323 (2026) keeps "persistent per-pixel global buffers" for its hit records, with path states in queues
  and an active count per bounce; it gives no pool size.
- pbrt-v4's wavefront integrator (Pharr, Jakob and Humphreys, 4th ed.) "generates camera rays for a number of pixel
  samples (typically, a million or so)" at a time, so it renders the image in batches of rows.
- Laine, Karras and Aila (HPG 2013) keep 1 Mi paths alive at 212 B a path (212 MB) and regenerate paths as they end;
  8 Mi paths were only about 5% faster, "as a high memory consumption is usually undesirable".

Built: pbrt-v4's batches. The path core runs a pool of whole rows through every pass (camera, every bounce, finish), then
the next pool, so the queue holds one pool's paths. Laine's regeneration would refill a slot with another pixel's path
mid-frame, which changes the order the radiance cache and light visibility memory see; batches keep each path's
passes in the same order as before, so the image stays the same.
- `RenderRaytracing::RT_PATH_POOL_PATHS` = 2^18 paths (1080p in 8 pools of 136 rows), or `BERLENGA_PT_PATH_POOL`
  (paths) for tests and memory A/Bs. That is several times what a 4090 keeps resident at the raygen's 130 registers
  (about 15 warps an SM, so about 61k threads), and a quarter of Laine's pool.
- The queue: Form A 2^18 x 57 words = 60 MB, Form B 60 MB + 96 KB + 2^18 x 80 words = 144 MB. Both fit the 0.2 GB
  pt_state line alone; what else in pt_state is measured on the 4090 (the job's memory lines).
- Shaders: every path pass carries the pool's plane size in word 7 (`rt_pq_capacity()`); a pixel's path is
  `(y % rows) * width + x` (`rt_pq_local()`), rows = capacity / width, pools start at multiples of rows. The wavefront
  runs its extend, sort, shade and resume on a whole pool.
- Profiler: the first pool's passes keep their timestamps; the other pools share one, `PT Path Other Pools` (the
  profiler holds 256 timestamps a frame).
- Packing the fields was looked at too. Every field is fp32 bits because the passes must hand on exact values; only
  the small counts (record count, scatter counts) could share a word, about 3 of 57 words. Not worth the risk to
  exactness next to the pool's 8 times.
- Cost: more dispatches (8 pools x 5 passes at 1080p for Form A) and a drain between them. The 4090 job times it
  against one pool the size of the frame.
- Proof (lavapipe, materials bench, 320x180, `BERLENGA_PT_PATH_POOL=7000` = pools of 21 rows, 9 pools with the last one
  partial): byte-identical to the megakernel with both path cores on clearcoat, water, hair, textures (3 custom hit
  groups), mirrors and subsurface, and with Form B on water with a ShaderMaterial. The default pool (one pool at this
  size) is byte-identical too on clearcoat, both path cores.

## 4090 result (22 Dec, build A12)

Storm meadow, 1920x1080 internal (2560x1440 at 0.75), 1 spp, 2 bounces, 17 hit groups. Two launches: the default pool
(8 pools of 136 rows) and one pool the size of the frame. Trace time, medians over about 50 frames a shot:

| side | pools of 136 rows | one pool |
|---|---|---|
| megakernel (0) | 43.1-43.9 ms | 41.6-42.6 ms |
| Form A (1) | 54.6 ms | 42.3-43.5 ms |
| Form B (2) | 59.3-59.4 ms | 49.6-49.7 ms |

- **No flip.** Form A with one pool ties the megakernel (+0.6 ms, inside the megakernel's own drift). Form B is 7 ms
  slower. The images are within the megakernel's shot-to-shot floor, and the memory matches the estimate to the MiB.
- **Form A.** Its camera pass (19.6 ms) and first bounce (19.7 ms) cost about the same, so the bounce raygen's smaller
  code bought no measurable occupancy at 1 spp. NVIDIA reports no register counts for ray tracing pipelines, so the
  register side of the bar can't be read. On time, Form A misses its bar (2 ms or more).
- **Form B.** Every shade kernel, all 34 of them, compiles to 168 registers. The registers come from the shared
  lighting and cache code, not the material, so the bar (30% fewer than the bounce group) fails. Bounce 1 costs
  extend 6.1 + shade 4.8 + resume 15.0 ms against Form A's 19.7. The resume pass redoes the segment's pre-trace code
  and traces the sky and shadow rays from the raygen; that redo is where the time goes.
- **Pooling as built** costs 11 ms (Form A) and 10 ms (Form B): 4 passes x 8 pools, each pass its own list with a
  barrier after it. The cause is likely the drain of each pass's slowest paths at every barrier (32 a frame, not
  measured per barrier). Independent pools need no barrier between them, so the passes of two pools could overlap.
- **Where the time is.** On the meadow the trace is the camera segment and the first bounce, about 20 ms each, mostly
  their light and sky rays. Changing how the dispatches are shaped doesn't move that; casting fewer or cheaper rays
  does.

Next steps:
1. Keep `path_core` 0 as the default. Leave 1 and 2 in, off, as the base for a later port to compute with inline ray
   queries (RE Engine's form). That would remove the resume pass's redo and the second raygen.
2. No more work on the wavefront's shading or on the pools while no path core wins. If one ever does, overlap the
   pools first: they cost a quarter of the trace.
3. Spend the 4090 time on ray-count levers in the camera and first-bounce segments, since 40 of the 42 ms are there.

## Sizing it from the 13 Dec 4090 run

The run (`pc-jobs/plan-lean-13dec.md`) already holds what is needed. Nothing new has to be queued for sizing.

1. **Bounce time left (B).** Meadow trace ms from A1 (ORCA section C) and A9 (PR 482 selection and SER hint), against
   the 9 Dec split (bounces 22.0 of 33.1 ms). B = the 33.1 ms trace minus 11.1 ms for bounce 0, after whatever ORCA
   and PR 482 take off.
2. **Still register-bound?** E2's meadow_pt_033 GPU Trace, if Paulo OKs it. Read the trace range: register file
   allocated, warps active, SM throughput, L2/DRAM. The 9 Dec figures were 87-93%, 29-31% (14-15 warps), 5.5%, 28/26%.
   If ORCA and PR 482 shift these, size with the new ones.
3. **Registers per kernel.**
   - Offline in the cloud, before any build: RADV VGPRs of the camera raygen, a bounce-only raygen (Form A), and the
     meadow's grass and ground materials compiled as shade kernels (Form B, compile-only probe), all with the meadow's
     real spec flags.
   - The NVIDIA counts come from the first Form A/B Nsight capture. Today's captures run with
     `--disable-collect-shader-pipelines` (lesson 21), so they carry no per-shader registers.
4. **Model.** In a latency-bound kernel with idle memory, time scales about as 1 / warps resident, until memory
   throughput nears its limit:

       T_B ≈ B × (1 − cache_end_share) × (warps_now / warps_new) + B × cache_end_share × 0.2 + queue_ms × bounces

   - `warps_new` comes from step 3's register counts: 65,536 / (32 × registers), capped at 48.
   - `cache_end_share` is 0.32 from the PR 482 counters.
   - `queue_ms` is about 0.6 ms (estimate above).
   - Form A uses the hits' register count. Form B uses the meadow's most-hit material kernels.
5. **Bar.**
   - Build Form A if step 3 shows the raygen above the hits by 10% or more, and the model saves 2 ms or more at 0.75.
   - Build Form B if the grass/ground shade kernels come out at 30% or more fewer registers than the bounce hit group,
     and the model saves 3 ms or more after queue traffic.
   - The model is an estimate (lesson 9). The claim to Paulo comes only from the PC A/B, judged on the bench's own
     trace timing line (lesson 10).

## Cloud sizing so far (13 Dec, RADV null device, navi31)

These are step 3's RADV numbers: the grass field pipeline (`--terrain-material`, PR 482 branch), with the meadow's real
flags (RT_FLAGS 0x2007f902). Spec constant 1 is 0 for the camera group and 1 for the bounce group.

| Stage | Pre-sched VGPRs (demand) | Allocated VGPRs | Spilled VGPRs | Scratch | Instructions |
|---|---|---|---|---|---|
| Raygen | 404 | 132 | 19,126 | 71,680 B | 346k |
| Closest hit, camera group (2 materials) | 274 | 132 | 5,994-6,481 | 38,144 B | 66-69k |
| Closest hit, bounce group | 274 | 132 | 5,593-6,295 | 37,632-37,888 B | 59-63k |
| Miss | 60 | 60 | 0 | 0 | 0.9k |

- RADV gives every stage of a ray tracing pipeline the same register budget (132, 10 subgroups a SIMD) and spills the
  rest, so the pipeline-wide count cannot be read from RADV.
- What it does show is demand. The raygen wants 47% more registers than the hits (404 versus 274). It spills 3x as
  much and is 5x the code, because it holds the camera vertex, peels, transmission, volumes and the cache training
  loop for every bounce.
- So Form A's "raygen above the hits by 10% or more" bar holds on RADV. The NVIDIA side still has to come from the
  first Form A Nsight capture: the E2 captures are approved, but they collect no per-shader registers.
- Form B's probe (a material compiled as a compute shade kernel) needs the `RT_*` macro port first, so it is not run yet.

Order once sized: Form A first. It is cheaper, keeps every feature, and tests the "raygen sets the register count"
part of the hypothesis on its own. Form B follows on Form A's queues if its bar is met.
