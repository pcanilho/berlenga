# Persistent ray tracing instances and partitioned TLAS

Research note, 8 Nov 2026. Step 3 of [open-world-geometry.md](open-world-geometry.md):
how to stop paying for every instance every frame. Written before any code, from the
4090 measurements and what other engines, NVIDIA, Microsoft and Valence do.

## What we measured

The open-world bench (`docs/bench/open_world`, 4090, 1080p, 1 spp, 2 bounces):

| Objects (instances) | Frame ms | GPU ms | AS build ms | Trace ms | Buffers |
|---|---|---|---|---|---|
| 10k (14k) | 5.8 | 1.7 | 0.3 | 1.9 | 70 MB |
| 30k (42k) | 10.1 | 2.5 | 0.6 | 1.8 | 94 MB |
| 100k (140k) | 31.1 | 7.0 | 2.2 | 4.2 | 152 MB |
| 100k, raster | 10.9 | 1.9 | | | 52 MB |
| 100k, cull 0.1 deg / 500 m | 16.4 | 3.9 | 0.8 | 2.8 | 99 MB |

The frame is CPU-bound: 31 ms of frame for 7 ms of GPU, against 11 ms in raster. The
20 ms difference is the path tracer's per-instance work on the render thread. A CPU
profile on the cloud renderer (42k instances) shows it spread over the TLAS builder's
per-instance chain rather than one hot spot: `_apply_surface_group`, `_plan_captures`,
`gather_instances`, `_prepare_tlas`, `_instance_kind`, `_reuse_mesh_plan`,
`_plan_mesh_record`, `_instance_masks`, `_push_tlas_entry`, `_push_tlas_instance`, then
the RenderingDevice instance validation and write. Every instance in range walks that
chain every frame, changed or not. `RenderingLightCuller::cull_directional_light` also
shows up: the directional shadow cull for raster still runs under the path tracer.

So the cost to remove is per-instance CPU work for instances that did not change. The
GPU TLAS build (2.2 ms at 140k) is the second target.

## What others do

- **Valence** (Godot path tracer, D94a to D94c, 2 Oct 2026, ffb98e75e3, 1d8854cf02,
  7708bc4d94):
  - Each RT surface keeps a persistent slot. A slot shadow holds what was last written
    (BLAS, transform relative to the origin, flags, mask, SBT offset, geometry and
    material row generations), and the slot is written only when that differs.
  - The walk skips instances it proves unchanged. Later (P2a, 24cdc67af2) it skips even
    the transform compare when the instance's transform was not set since the last
    build. Per-instance rows (geometry, material, motion) live in slot-indexed buffers,
    and a compute pass scatters the changed ones.
  - Instances that left the list are swept and disabled in the same build.
  - Partitions are 128 m columns of up to 8,192 enabled slots. A slot rewritten while
    enabled moves to the global partition and returns after 16 unwritten builds.
  - Partition translation (D94c) stores slots relative to their cell, so an
    origin shift writes one translation per partition and no slots.
  - Result: on 302,801 foliage instances, CPU p50 went from 23.87 to 0.15 ms and GPU p50
    from 10.64 to 9.69 ms.
  - Costs: about 2,700 lines, and only with `VK_NV_partitioned_acceleration_structure`.
    Without it Valence keeps the plain per-frame path.
  - Follow-ups measured walk costs that came back at crowd scale: a quadratic
    slot-range scan (4d3436e8eb) and cache misses on first touches, fixed with
    prefetch (208278701d).
- **NVIDIA vk_partitioned_tlas**:
  - 1.2 M static objects on a uniform 2D grid of partitions, with 170,000 toppling
    dominoes in a global partition.
  - Instance writes are made on the GPU into an indirect op buffer, with an atomic
    count. Only partitions with changed instances rebuild.
- **Microsoft DXR** (preview, 28 Oct 2026):
  - Partitioned TLAS and clustered geometry are now in D3D12. They are previewed on all
    NVIDIA RTX GPUs, AMD RX 9000, Intel Arc B-series and Core Ultra 200V.
  - The ops are the same three as NVIDIA's: write instance, update instance (swap the
    BLAS, for LOD) and translate partition. They are GPU-driven through
    `ExecuteIndirectRTASOperations`.
  - Their domino sample: full TLAS rebuild 2.88 ms against 0.79 ms partitioned, with
    slightly slower trace.
  - No Vulkan EXT or KHR is announced yet. A cross-vendor Vulkan version is likely to
    follow, so the design should not tie itself to NV-only data layouts.
- **Unreal Engine 5**:
  - Rebuilds the TLAS every frame. Its render-thread gather (GatherRayTracingWorldInstances)
    scales with instance count, and Epic's budget is about 100,000 instances after culling
    for 30 fps on consoles.
  - Culls by distance and projected angle (`r.RayTracing.Culling` 3, Radius 100 m by
    default, Angle 1 degree).
  - Compacts the active instance list on the GPU
    (`r.RayTracing.Scene.CompactInstances`).
  - A Far Field of HLOD meshes covers what culling drops.
- **Moana on PTLAS** (Maven Kim, Nov 2025):
  - 36 M instances in SAH-built partitions of under 1,024 instances each.
  - Partitions whose screen size falls under a threshold are disabled on the GPU, and
    their slots go back to a free list.
  - Pitfalls: disabled instances still count toward a partition's capacity, and a
    duplicate instance index in one build is an error.

## What to build

Two stages, each behind a setting with today's path as the default:

**Stage A: persistent instance slots, any RT GPU** (`rendering/pathtracing/persistent_instances`)
- Each traced surface of a geometry instance gets a stable slot in a per-viewport slot
  table. The slot is freed when the instance is freed or the viewport goes idle.
- A per-instance RT generation is bumped by everything that changes what the trace
  sees: transform, material, mask and visibility layers, mesh or BLAS rebuild, LOD
  level, shadow group.
  - A slot whose generation and BLAS match its shadow is skipped before any planning.
  - This is Valence's slot shadow keyed by generation instead of by comparing
    fields, so the common case costs one load and one compare.
- Instances not in this frame's list are disabled (mask 0) by a sweep over the slots
  not stamped this frame. Instances in range keep their slot while out of view.
- Changed slots are written into a persistent instance buffer and per-slot row buffers
  by a scatter pass, like Valence's `ptlas_rows`. The plain TLAS is then built from the
  whole persistent buffer.
  - On any GPU this removes the CPU walk for unchanged instances. The GPU build stays a
    full build, 2.2 ms at 140k on the 4090.
  - The slot range is compacted when more than a quarter of it is disabled.
- A relative-origin shift (1024 m cells) rewrites every slot once. This is rare and costs
  the same as today's frame.
- Things that need care in this codebase:
  - Shadow-caster groups are assigned in instance order each frame. They must become
    stable per instance, or a group change must bump the generation.
  - Expanded MultiMesh ranges and particles stay on today's per-frame path at first.
  - Vertex captures and deformed BLASes keep their own dirty tracking.
  - Each viewport, including editor viewports, has its own slots.

**Stage B: partitioned TLAS where available** (`rendering/pathtracing/partitioned_tlas`)
- Use `VK_NV_partitioned_acceleration_structure`, which the 4090 has at rev 1. Keep the
  slot model from stage A, so the extension only changes how changed slots reach the
  structure (write and disable ops) and how much the GPU rebuilds.
- Partitions are square cells, with a global partition for slots rewritten while
  enabled. They return after N stable builds.
  - Start from Valence's tested values: 128 m cells, 8,192 slots, N = 16.
  - Measure 256 m too, since our relative-origin grid is 1024 m.
- Partition translation is set from each cell's origin minus `rt_origin`, so an origin
  shift writes one translation per partition. The global partition can't be translated,
  so its records carry their cell's offset.
- When the extension is missing, keep stage A's plain TLAS with one warning. When a
  cross-vendor Vulkan version appears, map the same ops onto it.

**Also, separately:** skip the raster directional shadow cull when the viewport is path
traced and nothing rasterizes shadows (done, see below).

## Stage A as built

- `RenderGeometryInstanceBase::rt_generation` is renewed by every setter the trace reads and by surface rebuilds.
- `RTPersistentInstances` (render_raytracing_persistent.h) keeps, per viewport and by `rt_index`, the instance's
  TLAS entries (already converted for RenderingDevice), geometry rows, motion indices and emissive candidates.
  Per-frame instances (MultiMesh, particles, procedural, deformed, captured, billboards, mesh LOD) follow them.
- A changed material rewrites only the slots whose rows use it, found by scanning the material cache when the
  global material version moves. Mesh, readiness, pipeline, camera layers, LOD, light caster masks and origin
  changes rewrite every slot once.
- Shadow-caster groups persist while the lights' caster masks stay the same set; the self-shadow group is always
  reserved.
- Disabled entries get mask 0, and RenderingDevice now leaves mask-0 instances out of every TLAS build. Lavapipe
  faults on mask-0 and null-BLAS instances, both legal in Vulkan.
- Still per frame: the plan arena reserve and one load per listed instance (the next CPU target).
- Keyed TLAS builds (`RD::TLASBuild::keyed`): the TLAS keeps its instances in a GPU buffer, packed, with a CPU copy
  of their driver records. A build writes only the instances listed as changed (written slots, disabled entries and
  the per-frame tail), stages them and copies them in one command behind a barrier. A removed instance gives its
  place to the last one, so the build never sees mask-0 or null-BLAS instances. On the cloud renderer the
  RenderingDevice validation and write fell from about the cost of the gather to nothing measurable.
- Cloud (llvmpipe CPU), 30k objects (42k instances): `build_tlas` CPU 12.7 ms off, 2.7 ms on. Images match the
  per-frame path except for noise from the TLAS order.
- 4090, 100k objects, frame ms off and on (median; images match within noise):

  | Run | Off | On | GPU off | GPU on | AS build off | AS build on |
  |---|---|---|---|---|---|---|
  | Still | 25.3 | 6.7 | 7.1 | 2.5 | 2.1 | 0.86 |
  | Cull 0.1 deg / 500 m | 15.6 | 6.5 | 4.3 | 2.1 | 0.92 | 0.43 |
  | 500 movers | 25.9 | 7.4 | 6.8 | 2.6 | 2.1 | 0.87 |
  | Fly at 60 m/s | 29.7 | 7.4 | 5.2 | 2.6 | 1.2 | 0.90 |

  The GPU passes get faster too, most likely because the GPU no longer idles between CPU-bound frames. The frame
  is still CPU-bound (6.7 ms for 2.5 ms of GPU). Raster runs the same scene in 10.9 ms.
- The raster directional shadow caster cull is skipped while path tracing, as positional shadows already were:
  the path tracer never draws the shadow maps.

## Measuring

Each stage uses the same bench runs (W3 to W6: 100k objects, with and without cull)
plus a moving-objects case (`--movers=N`, to add) and an origin-crossing flight.
The numbers to watch:
- Render-thread CPU per frame.
- AS build GPU ms.
- Trace GPU ms. Partitions can slow tracing.
- Slot writes per frame.

Images must match the current path to within noise. Valence held bit identity on its
primary guides.

Expected, from Valence's numbers:
- Stage A: the CPU part of the 31 ms frame at 100k objects falls toward raster's 11 ms.
- Stage B: the 2.2 ms GPU build falls to well under 1 ms in a static scene.

## Sources

- Valence commits ffb98e75e3, 1d8854cf02, 7708bc4d94, 2a89cc5abf, f5c1c66595,
  24cdc67af2, 4d3436e8eb, 208278701d (github.com/Rman887/valence-engine-rtx).
- `VK_NV_partitioned_acceleration_structure` proposal, docs.vulkan.org.
- NVIDIA nvpro-samples/vk_partitioned_tlas README.
- Microsoft DirectX blog, *Clustered geometry and partitioned TLAS preview*,
  28 Oct 2026.
- NVIDIA, *UE 5.4 Raytracing Guideline* (2024); Epic, *Ray Tracing Performance Guide in
  Unreal Engine*.
- Maven Kim, *Interactive Moana, part 2*, 9 Nov 2025.

## Stage C: one retained instance model for every kind (22 Dec, design)

Paulo, 22 Dec: "Make sure that we fix this right. We have been having similar issues often." Per-frame CPU rebuilds
keep coming back (open world 8 Nov, tet cages 22 Dec, now the meadow's MultiMeshes), each time for a kind that stage A
left on the per-frame path. So stage C is not one more kind given a slot: it makes the slot the only path, for every
kind, with dependency tracking that says when a kept slot is stale, and a Precheck gate that fails when steady-state
work per frame climbs again.

### Why

A12 (f755e83f) bamboo meadow PT, 2560x1440, still camera: the frame is 103 ms at render scale 0.67 and 105 ms at
0.33, so pixels don't bound it. `BERLENGA_TLAS_CPU_STATS=60` puts 76 ms of it in the render thread's TLAS fill:
MultiMesh step 28.9 ms, gather 17.3, geometry rows 21.3 (962 k rows uploaded whole every frame), AS recording 6.6,
cages 1.6. Slots kept: 4 of about 12,000 written each frame.

On the lavapipe grass bench (`RT_TLAS_KEEP`), 2,370 of 2,374 listed instances are MultiMeshes and none has a slot.
Stage A gives slots only to MultiMeshes whose copies the CPU writes. A MultiMesh that is captured (wind), merged into
one BLAS, rested on rest variants, cut into tet cages or written by the GPU record pass (`gpu_tlas_records`) is
gathered and expanded again every frame: about 3 µs per instance in `_gather_mm_surfaces()` and its expansion in
`add_multimesh_surfaces()`, with all its rows pushed and uploaded again.

### What shipped engines and the 2025-2026 work do

- **Unreal Engine 5** (5.4-5.7 API docs):
  - Proxies declare how their ray tracing instances behave (`ERayTracingPrimitiveFlags`). `CacheInstances`: the
    instances are cached and reused while the primitive is clean. `Dynamic`: polled every frame. `ComputeLOD`: the LOD
    is picked per frame. The three exclude each other.
  - A change marks the primitive dirty by scope (`EPrimitiveDirtyRayTracingState`: mesh commands and instances, draw
    in game, lighting channels), and only dirty primitives are cached again.
  - GPU Scene keeps every primitive's and instance's data on the GPU and uploads only what is marked dirty
    (`FPrimitiveSceneInfo::MarkGPUStateDirty`).
  - The TLAS itself is still rebuilt every frame from the instance list (Ray Tracing Performance Guide). The
    render-thread gather (`GatherRayTracingWorldInstances`) is the cost Epic tells users to watch, with a budget of
    about 100,000 instances after culling for 30 fps on consoles.
  - Lesson for us: cached by default, per-frame only by declared exception, and invalidation pushed by the thing that
    changed, not found by comparing every frame.
- **NVIDIA, *Real-time Path Tracing of Massive Dynamic Foliage*** (van Antwerpen, Gautron, Biddulph, Kubisch,
  Schmid, Stich; ACM, 2026; DOI 10.1145/3820021) and its sample `vk_forest_ray_tracing`:
  - All plant state stays in persistent GPU item slots. The write pass (`forest_6_write_instances.comp.glsl`) sorts
    each slot into one of seven paths: inactive, removal, invalid, three skip paths (only pixel counters are touched
    for plants that didn't move, animate or change bounds), and a full write.
  - Only full writes emit PTLAS write records. A partition that got a new index forces its plants onto the write path.
  - The CPU records a fixed set of dispatches per frame, whatever the plant count.
- **Microsoft DXR partitioned TLAS** (DirectX blog, preview):
  - An instance has a stable index. Records that aren't written stay as they were.
  - `WRITE_INSTANCE` writes a transform or partition. `UPDATE_INSTANCE` swaps only the BLAS and hit group (a LOD
    switch). `TRANSLATE_PARTITION` moves an origin.
  - The build cost follows what changed, not the scene size.
- **Assassin's Creed Shadows** (SIGGRAPH 2025 Advances):
  - The BVH persists, with instances added and removed as they stream, and only dynamic objects get transform
    updates.
  - The TLAS is rebuilt every frame on the async queue: about 30,000 instances on Series X.
  - Culling is time-sliced over about a second.
- **Valence** (stage A sources): per-instance slot shadows, rows in slot-indexed buffers, and a scatter of changed
  rows. CPU p50 went from 23.9 to 0.15 ms on 302,801 foliage instances.

Common rule across all of them: an instance's contribution is stored, and the frame touches only instances that
something marked changed. Per-frame work is a declared exception (animation on the GPU, LOD on the GPU), not the
default.

### What we have, and why it keeps breaking

- Stage A's slot holds CPU-written TLAS entries and geometry rows. Its keep test is the instance's `rt_generation`,
  the LOD camera margin and the materials.
- Anything the slot can't describe falls to the per-frame path, which is correct, so nothing fails. It just gets
  slower:
  - GPU record jobs and tet cage jobs, whose record block positions are allocated afresh every frame.
  - Merged MultiMesh entries, captures, rest variants and dice records, whose state lives outside the instance.
- Each new feature added another per-frame kind. The tet cage rows (+48 ms on A9) and this meadow are the same
  failure: no tool notices when steady-state work grows.

### What to build

**1. The slot holds everything an instance puts in the frame.** A slot's payload is:
- CPU TLAS entries, as today.
- Geometry rows, motion and emissive candidates, as today.
- GPU record jobs (`MMRecordJob`) and tet cage jobs (`CageJob`), each with a record range that the slot owns in the
  record block. That is the same `Range` and `place()` as the TLAS entries, so `record_first` stays put while the
  slot is kept.
- The per-frame state each job reads but the slot doesn't own (cull band, LOD camera, `trace_origin`) is already
  passed in `MMRecordView` and the cage view, not baked into the job.
- A kept slot's jobs are copied into this frame's job list as stored. That is a memcpy, not a gather. The GPU still
  writes their records every frame: that is GPU work, about 0.1 ms for the grass bench. Writing only changed records
  is phase B of the PTLAS port.

**2. Dependencies say when a kept slot is stale.** Everything a payload reads from outside its instance gets an epoch
in one table (`RTDependencyEpochs`: an id per source, a 32-bit epoch, bumped by the source when what it hands out
changes). While a payload is produced, the builder records each source it read, as `(id, epoch)` pairs on the slot
(1-4 for most instances). The keep test is `rt_generation`, then one compare per pair. Sources:
- **Capture entry:** bumped on a rebuild, on a relocation, or on a change of the records it holds. A refit in place
  writes the same BLAS at the same address with the same records, so it doesn't bump.
- **Merged MultiMesh entry:** its BLAS is rebuilt.
- **Rest set:** ready, or changed.
- **Record split:** the set of captured and rested records changed.
- **Opacity micromap:** built for a surface.
- **Hit group bundle:** a material's hit group became ready (today's `_hit_group_ready()`, which parks a surface as
  pending).
- **BLAS relocation serial:** the address words a job holds.
- **Tet cage level:** the CPU's per-copy level pick changed, from readbacks. `_apply_cage_lod_readbacks` bumps the
  copy's epoch only when the level moves.
- **Assembly records buffer** and **dice records:** each owns an epoch.
- Global inputs stay as stage A has them, as a reset of every slot: global key, origin, caster masks, material scan.

What doesn't fit, such as particles, camera-facing billboards and the cull band's CPU-side picks, stays per frame on
purpose, by declaration (`RT_KEEP_DYNAMIC_*` reason). The stats line then names it.

**3. Only dirty rows are uploaded.**
- Per-frame rows shrink to the declared dynamic kinds.
- `finalize_buffers()` uploads persistent dirty rows in runs, as stage A does for its slots. It no longer uploads the
  whole 962k-row array.

**4. The gather skips kept MultiMeshes the way it skips kept meshes.** `_open_plan_arena`'s clean test already marks
kept instances `INSTANCE_PERSISTENT`, before `_gather_mm_surfaces()`. Stage C makes MultiMeshes pass it.

**5. The gate** (`tools/tlas_cpu_gate.py`, in the Precheck memory stage's grass launch, which adds
`BERLENGA_TLAS_CPU_STATS=20`):
- From the settled `RT_TLAS_*` lines (no pending surface), it reads:
  - rows rebuilt per frame (`frame_rows`);
  - instances written per frame (`per_frame_instances` + `slot_written`);
  - MultiMesh instances not kept (`RT_TLAS_KEEP` columns 2-8).
- It fails when any of them is over its budget in `tools/tlas_cpu_budget.json`. These are counts on a fixed scene and
  fixed frames, so they are exact on any machine: lavapipe's milliseconds aren't trustworthy (lessons 24 and 33), so
  ms are printed and never judged.
- The budget is a ratchet. It starts at today's measured counts plus a small margin, so a regression of the cage kind
  (+370k rows) fails today. Each stage C step lowers it to what that step measured. A change that needs more per-frame
  work must raise the budget in the same commit, which a reviewer sees.
- On the 4090, the meadow line of every GPU tree prints the same lines. The grouping thread's `run_batch.ps1` WARNs
  when steady `frame_rows` is over 2% of the meadow's instance rows.

### Order of work

Each step must keep stills identical (0 px on lavapipe against the per-frame path, same binary, setting off) and
lowers the gate's budget.

- **C0:** the gate, at today's counts (this commit).
- **C1:** slot payload with GPU jobs and owned record ranges, the dependency table, and keep for GPU-record
  MultiMeshes (the grass bench's 2,364 surfaces). Setting `rendering/pathtracing/persistent_instances` covers it: no
  new switch.
- **C2:** rested stand-ins, then rest variants and merged MultiMeshes (merged entry and rest set epochs).
- **C3:** captured surfaces, including assembly parts and record splits (capture epochs, split epochs).
- **C4:** tet cage jobs (cage level epochs). The rows already follow the level picked since 6b411097.

The grass bench's own split (wind, settled, `RT_TLAS_MM`, 22 Dec) reordered the work after C1. Its MultiMesh step is
12.5 ms on lavapipe: CPU-expanded copies 6.1 ms (1,555 surfaces, 11,985 copies, nearly all animated tet cages), merges
4.1 ms (captured and merged stand-ins), GPU record jobs 1.4 ms, rest variant tiles 0.2 ms (195 tiles). So C2 does the
rested stand-ins first and leaves rest variant tiles for later, and C4 comes before C3.
- **C5:** dirty-only row upload for all persistent rows, and the per-frame row array cut to declared dynamic kinds.
  Not built: after C3 the grass bench writes 512 rows a frame (the rest variants and their tiles), and listing them takes
  0.17 ms of a 14.5 ms fill (39.2 ms with the slots off, same settled frames). What is left there is the driver's
  build call (7.7 ms on lavapipe), queueing the kept jobs (2.1) and the gather (1.1). The meadow's own split on the 4090
  says whether any of these is worth a step.
- **4090:** the meadow line of next-batch-ptlas.md section 11, with RT_TLAS_* lines, frame time and stills against
  A13.

Expected: the meadow's MultiMesh step (28.9 ms), most of the gather (17.3) and most of finalize (21.3) only run for
what changed. That is about 60 of the 76 ms on a still camera. It's an estimate until the 4090 line, and the next
GPU day's split says which kind dominates (lesson 33).

### C1 as built (22 Dec)

- `RTPersistentInstances` slots own a range of GPU record jobs (`jobs`, `job_buffers`, `job_blas`, `job_owner`,
  `job_live`). `_persistent_store()` moves the jobs an instance queued into its slot, with entries turned into
  persistent row indices. `_persistent_queue_jobs()` (in `_persistent_finish()`) queues every live slot's jobs again
  each frame, with entries less `rows_end`, because the record pass adds it. It encodes BLAS address words again when
  `acceleration_structure_get_relocation_serial()` moves.
- A slot isn't stored while a job stands in level 0 for a level whose BLAS isn't built yet, or when the instance
  queued tet cage jobs (C4). A trace-origin shift frees slots holding jobs, so their float node transforms are rebuilt
  exactly. A freed job BLAS drops its slot, as it does for CPU entries.
- `RT_TLAS_MM_REFUSE` names the first reason each gathered MultiMesh wasn't stored.
- Lavapipe, open-world bench, 3,000 objects as MultiMeshes in 64 m tiles, 160x90:
  - still camera: 964 MultiMeshes kept, rows a frame 2,002 to 73, MultiMesh step 0.91 to 0.04 ms;
  - `--fly=600 --mmmove=20`: across origin cells with moving records.
  - Both are 0 px against `persistent_instances` off.
- Grass bench (wind, settled): 0 of 2,370 kept. `RT_TLAS_MM_REFUSE`: 1,465 rest on rest variants (`waits capture`, the
  far-rest stand-ins), 905 captured. Those are C2 and C3, so the gate's grass budget is unchanged by C1.

### C2 as built (22 Dec): rested stand-ins

- A captured surface traced from its rest mesh because it rests (`is_rest_surface(surf, true)`: past the rest
  distance, or out of view past the capture budget's distance) used to refuse its slot (`waits capture`). Now the
  gather records it in `MMInstanceSurfaces::rest_mask` (bit per position in the surface list), and the slot keeps it
  (`SLOT_RESTS`, `Slot::rest_mask`).
- The dependency is checked where the keep test runs, before the capture plan (`_open_plan_arena`'s parallel pass):
  `slot_rests_hold()` asks again, for each rested surface, whether it still rests and has no capture binding. If the
  camera turns or the capture budget's distance moves, the slot is written again that same frame, as the gather would
  write it. A kept instance gets no capture plan, so this check must be exact.
- Surfaces in view that wait for their first capture (pending) and tiles on rest variants still refuse their slot
  (`waits capture` and the new `rest variants` column).
- `RT_TLAS_KEEP` gets a `rest woke` column.
- Grass bench (wind, settled): 486 MultiMeshes kept (was 0), GPU record rows a frame 3,820 to 952.

### C4 as built (22 Dec): animated tet cages

- A cage copy's job (`CageJob`) goes into the slot with what's needed to queue it again
  (`RTPersistentInstances::CageJobInfo`: surface, cage, level key, world box, drawn instance, off-view scale).
- `_persistent_queue_cage_jobs()` queues each kept job every frame:
  - the corner word from this frame's cage capture (the corners move in the arena every frame);
  - the level from the read-backs, using only the keys they changed (`cage_lod_changed`, with a cursor for each
    view; a view that missed changes looks every job up);
  - the off-view scale, worked out again when the rest view moves;
  - record offsets after this frame's other records.
- A MultiMesh going into a slot pushes every level's shared tet rows once, so a level switch changes the job alone.
  Cage pass index: `entry_base + level offset + tet`.
- `slot_rests_hold()` also checks that each animated cage's corners are captured this frame and that no other rested
  surface starts animating. It matches `_collect_cage_captures()`, which runs after it with the same rest view.
- Moving copies keep their own rows at their picked level (`fixed_level`) and are written again each frame anyway.
- Origin shifts free slots with cage jobs. A cage landing or going reset all slots until "Resets by mesh" below.
- A kept cage is marked used each frame at queue time (`last_used_frame`). Without that, `_evict_cage_surfaces()`
  freed kept cages after 120 frames, which bumped `cage_version`, reset every slot and left 1,000 surfaces pending.
- Grass bench, wind, settled (lavapipe): 909 MultiMeshes kept (from 486 with C1 alone), rows a frame 8,629 to 3,668,
  cage shared rows 2,359 to 223, MultiMesh step 12.5 to about 7 ms. Validation mode: 0 mismatches over 160 frames.
  Still at frame 160: 0 px against `persistent_instances` off.
- A rested surface whose tet cage is still building traces its plain mesh, then its cage once it lands, and the keep
  test can't see it land. So no slot is stored while a cage is pending (`MM_CAGE_PENDING`). The validation mode found
  this at frame 9 of the grass bench (10 slots).
  Before the fix, the still at frame 300 differed from slots off in 1 pixel. With it, the still is 0 px at frame 300
  (past the caches' 120-frame lifetimes).

### C4 kept on the GPU (24 Dec): only changed cage jobs are sent

- Before, the kept jobs were built and sent again every frame: 87,000 of 112 bytes on the valley's slope on a 4090. Now
  they stay in a buffer of their view, and a frame sends only what changed, as Unreal's GPU Scene does and as
  NVIDIA's foliage keeps its plants in GPU item slots ("What shipped engines and the 2025-2026 work do").
- What moved every frame was never the job's own: the corner word, the cage's place in the level table, the record
  offset, the MultiMesh's records and the pose. Neighbouring jobs of one slot and surface share them, so they form a run
  (`CageRun`), and a frame sends one 32-byte `CageGroup` a run. A kept job holds its place within its run.
- A job is sent again when its slot is written or a level in its run changes, since the record offsets after it move.
- The cage pass is dispatched twice: over the kept jobs, then over the frame's own. The level errors come back in that order;
  the keys they belong to are copied on write, so a read-back holds the ones it was asked with.
- Partitioned TLASes keep the old way: a job's partition is the frame's.
- `BERLENGA_CAGE_JOBS_RESEND=1` is the old way, for comparison. `BERLENGA_CAGE_JOBS_VALIDATE=1` compares what the GPU
  holds with every job as it should be (`RT_PERSISTENT_MISMATCH kept cage jobs`). Counters: `rt_cage_jobs_kept`,
  `rt_cage_jobs_sent`.
- Slope, settled, lavapipe on 4 cores with no GPU work: 43,491 jobs kept, 0 sent on the last frame; `RT_TLAS_CPU` about 13 to
  8.6 ms, of which its finish step 2.8 to 0.9. Not timed on a 4090.
- The path traced meadow: 11,413 kept, 0 sent; `tools/perf_reach.json` holds it to at least 2,000. The usual valley view has no
  plant on an animated cage.

### Record jobs that stay on the GPU (28 Dec)

- The slots' GPU record jobs (stage C) were copied, given their addresses and uploaded whole every frame, 288 bytes each:
  16,522 of them on the valley's slope, 4.8 MB a frame. They now stay on the GPU like the cage jobs above
  (`RenderRaytracing::_persistent_keep_jobs()`).
- A job keeps its place in the buffer, so only those written since are sent again (docs/ideas/walking-slots.md). Where its
  workgroups and records start depends on the live jobs before it: that is a list apart, 12 bytes a job, sent when the live
  ones are others. Nothing in a kept job is the frame's own: its entries are persistent rows, and the place of the kept jobs'
  records among the frame's is added in the shader (`record_base`).
- The record pass is dispatched twice: over the kept jobs, then over the frame's own. Partitioned TLASes keep the old way.
- `BERLENGA_CAGE_JOBS_RESEND=1` and `BERLENGA_CAGE_JOBS_VALIDATE=1` hold for these too (`RT_PERSISTENT_MISMATCH kept record
  jobs`). Counters: `rt_mm_jobs_kept`, `rt_mm_jobs_sent`, and over the run
  `rt_mm_jobs_sent_total` and `rt_mm_job_frames_sent`.
- Slope, settled: 16,522 kept; some were sent in 19 of 120 frames. Times are in docs/ideas/settled-buffers.md.

### C3 as built (23 Dec): merged and captured surfaces

- A slot also holds a MultiMesh's merged surfaces, static or captured: the TLAS entry, its row, and what the bake needs
  to run again (`MergedInfo`). Transparent ones, record splits, mesh parts, particles, camera-facing billboards and
  surfaces with records diced on their own stay per frame.
- The bake still runs every frame, through the same code as the gather's (`_resolve_merged_jobs()`,
  `_build_merged_mm_blas()`), with this frame's capture, level and micromap. `patch_merged()` then writes the entry
  only if the BLAS changed, and the row only where the bake's words changed (a capture frame's previous positions, a
  new level's indices).
- Captures are still planned for a kept instance (`CLEAN_KEPT_PLANNED`), so it keeps its plan range. Once they are
  recorded, `slot_captures_hold()` checks that each captured surface has a capture and no other surface got one. If
  not, the instance is gathered again in the same frame.
- A mesh instance's captures are decided where they are planned, on workers (24 Dec): a surface whose capture is
  current, that isn't diced and whose relief fades as it did is `RT_PLAN_CAPTURE_SETTLED`, and the render thread only
  binds it. A kept slot's record is entered in the plan lookup without its traced part, so the next frame's plan finds
  the capture entries. `rt_captures` and `rt_captures_settled` in the benches' PERF_FEATURES line count both, and the
  RT_CAPTURE_PLAN line of `BERLENGA_TLAS_CPU_STATS` says why the others weren't settled.
- A worker hands an instance back to the render thread when its custom material wasn't checked this frame
  (`_refresh_custom_shader_slots()`, for the materials used last frame) or changed. A kept slot never marked its material
  as used, so the valley's ground tiles were planned twice, on a worker and then again on the render thread. Their
  captures mark it now, and changed materials are rebuilt in that refresh, once, before the workers start. `rt_plans` and
  `rt_plans_on_workers` count what is handed back.
- A resting surface can be merged too (few triangles over all copies), and then takes no cage. The slot names those
  (`rest_merged_mask`), so the keep test doesn't ask whether their cage corners are captured (it did at first: 73
  MultiMeshes a frame in the grass bench were written again for nothing).
- Open, not from the slots: those merged surfaces stand still while the same plant's caged copies sway, and their
  corners are captured for nothing. Whether a rested surface with a cage should stay unmerged is a cost to measure on
  the 4090.
- Grass bench (lavapipe, 160 frames, settled, wind): MultiMeshes kept a frame 909 to 1,855 of 2,370, rows written 3,709 to
  512, TLAS instances written 1,981 to 0; 0 px against slots off. What stays per frame: 195 tiles on rest variants and
  the 320 variants themselves.
- An edited material: MultiMesh rows had no material slot, so a kept MultiMesh went on with the old parameters after an
  edit (since stage A, for expanded ones). The rows name their material now, and `can_keep()` refuses them that frame.
- Found after C4 was pushed (0c00d1b7): slots that held cage jobs and no GPU record job never queued them again
  (`_persistent_queue_jobs()` returned first), so every caged copy left the path tracer after its first frame. Every
  bench had both kinds, and validation mode writes each slot again, so neither saw it. `docs/bench/persistent_mm
  --scene=cages` has caged copies alone.
- `docs/bench/persistent_mm` covers these in about a minute: merged, expanded and captured MultiMeshes with edited
  materials, one hidden and shown again, and a moved camera. 0 px against slots off, 0 mismatches. The Precheck's smoke
  stage runs both scenes with the slots on and off and fails on any differing pixel. The scene starts only when path
  tracing is ready, in a new viewport state and without the automatic switch to inline shadow rays: with an empty shader
  cache the first launch used to differ from the later ones (141 and 221 px), as the frames that compiles take were
  counted. The grass bench has the same dependency, so its pairs need a warm cache on both sides.
- After the merge with main (shadow roulette on by default), grass stills with slots on and off differ in 379 of 14,400
  pixels at frame 160, though each side repeats exactly: the roulette's draw hashes the TLAS instance index, and slots
  give copies other indices. With `shadow_transmittance_roulette` 0 on both sides: 0 px, and 0 mismatches in
  validation mode with it on. So on/off stills need the roulette off; `docs/bench/persistent_mm` sets that.

### Captured in part (24 Dec)

`vertex_capture_triangle_budget` captures only the nearest copies of a MultiMesh and leaves the others on their cages
([capture-memory-budget.md](capture-memory-budget.md)). At first such a MultiMesh got no slot: the set follows the camera, so
every frame entered its captured surfaces and walked its caged copies again. But a set stands for many frames, so it is
one more thing a slot is checked for, as with Unreal's cached ray tracing instances, which stay until their state is marked
dirty (`MarkGPUStateDirty`, above):

- `MergedInfo::split_hash` is the set the capture held when the slot was written. `slot_captures_hold()` compares it with the
  set the capture holds this frame (the one just recorded, or the one kept), and `caged` with whether the cage's corners are
  captured, which the other copies follow. Either differs: the slot is written again, once.
- A captured copy's hits read its instance data from a buffer packed anew each frame (`split_records`). A kept slot packs its
  part too and patches its row where the address moved.
- Easing between capture and cage changes the captured points alone, so no entry changes for it.

| Grass bench, settled, lavapipe | Before | Slots kept |
| --- | --- | --- |
| Captured surfaces entered again a frame | 115, of 52 MultiMeshes | 0 |
| Caged copies walked again a frame | 840 | 0 |
| TLAS instances written a frame | 200 | 85 |
| Rows written a frame | 584 | 469 |
| MultiMeshes without a slot | 469 | 417 |

The picture is the same to the bit. What is left are the grass tiles at rest and their variants. `docs/bench/persistent_mm
--scene=near` walks along such a grove: slots on and off give the same stills, `BERLENGA_PERSISTENT_VALIDATE=1` finds no
difference, and standing still 0 rows are written a frame (33 before). The precheck runs it, and fails if they are.

### Captured merges are copies (22 Dec)

The `RT_TLAS_MERGE` line splits `_build_merged_mm_blas()`. On the grass bench (wind, settled, lavapipe), there are
2,332 calls a frame. 273 rebake. Recording those 273 merge dispatches took 3.4 of the 3.9 ms, mostly a descriptor
set per dispatch. Every one was a captured merge. That merge only copies: `copy_captured()` writes each word of the
merged vertex buffer from the capture's word at the same place. So a captured rebake is now one `buffer_copy` from
the capture arena, recorded after the merge compute list (`flush_merged_capture_copies()`). The merged buffer's
bytes are the same, so the image is too (slots off at frame 300: 0 px against the dispatch). Merge step 5.3 to
1.4 ms, MultiMesh step 6.3 to 3.2 ms a frame. Merges that transform vertices still dispatch. Unity's batched compute
skinning cuts per-renderer dispatches for the same reason.

### The builder's lists keep their storage (23 Dec)

The builder's per-surface lists (`pending_mm_surfaces` and five others) grew from empty every frame. With thousands of
surfaces, each growth copies the list and touches fresh pages. `RTTlasScratch` now holds them between builds, and gives
the memory back when 300 builds in a row used less than a quarter of it. 20,000 MultiMeshes with slots off (lavapipe,
one launch a side, four samples each): gather 12.4-16.3 to 6.6-8.7 ms. The stills are identical. With slots on the
same lists are filled by the merged surfaces of the kept slots, and the MultiMesh step went from 14.0-17.2 to 9.6-12.7 ms.

### Moved BLASes (23 Dec, found on a 4090)

Kept GPU record jobs hold BLAS addresses, encoded again whenever compaction moves a BLAS. That encode was given no hit
group range, so it failed, and each job kept address 0: the copies left the path tracer until their slot was written again
(since C1, 5593000c). A path traced meadow measured on such a build is void: it traced less than the scene.

No cloud check saw it, because on lavapipe no BLAS gets smaller when compacted, so none moves.
`RD_BLAS_COMPACTION_MOVE_ALL=1` forces the moves. The Precheck's slot smoke now sets it and fails on any `ERROR:` line,
and the mixed scene of `docs/bench/persistent_mm` ends with a mesh that joins after the last edit, whose move makes every
kept slot encode again. Old code: 5 errors, 232 pixels. Fixed: none. `docs/bench/record_lod` with GPU records and a moving
camera: 471 pixels before, 0 after. A slot whose BLAS can't be encoded is now dropped and written again.

### C5 as built (23 Dec): mesh parts under MultiMesh records

A meadow plant is one mesh with parts (leaves, twigs) drawn under every record of its tile (`Mesh.parts`). Each part of
each tile was gathered, baked and written every frame: on the 4090 meadow 14,850 of 18,200 listed MultiMeshes, most of a
16.5 ms TLAS step. Unreal's scene primitives and NVIDIA's partitioned TLAS keep such entries until something marks them
changed (sources above), and so do the slots now.

- A rested part keeps its slot (`SLOT_PARTS`) while no record of it is captured (`slot_parts_hold()`): by its owner's
  split by record, or because the whole tile rests by its motion bound (`rt_motion_rest_frame`).
- Tiles of one plant share the part's merged BLAS and its geometry (`PartMerge`), which is baked once a frame for all of
  them. What differs per entry, the owner's records, is in a GPU table of its own (`part_records`).
- With mesh LOD, each entry keeps how far the camera may move before the part's level or its far planes change
  (`_gather_margin()`). Before, a part with nothing to draw at its distance kept an empty slot, and its leaves stayed away
  when the camera came closer.
- Kept far planes are gathered again when their assembly's parts are captured. Plane aggregates, captured parts and
  single-owner planes stay per frame.
- 15,000 parts on lavapipe, TLAS step: 11.3 to 7.2 ms without mesh LOD, 21.9 to 14.5 ms with it (one launch a side).

### Resets by mesh (23 Dec)

Any mesh edited, any cage or micromap landed, or any hit group ready reset every slot. A valley whose breaking waves edit
their meshes each frame kept no slot at all (4090: 0 kept, 198 written, every frame), and a meadow filling in kept none for
about 300 frames.

- `slot_mesh_holds()`: a slot stores the mesh version and the cage and micromap change count it was written at. When either
  moved on, the instance's own surfaces and mesh are looked up, and only slots tracing a changed mesh are written again.
- A hit group that lands resets nothing: a slot is only stored once its hit groups are ready, and they keep their place. One
  that stops being ready, or a material that changes hit group, still resets all.
- A tet cage's shared rows are found by the build they came from (`cage_serial`), so a cage at a reused address never
  finds another's.
- `RT_TLAS_RESET` (`BERLENGA_TLAS_CPU_STATS`) counts the resets by cause.

### Checking a step: `BERLENGA_PERSISTENT_VALIDATE=1`

In this dev mode no slot is kept. Each slot that would have been kept is written again by the gather, and
`_persistent_validate()` compares the result with what the slot held: TLAS entries, rows (word by word), material
slots, GPU jobs and cage jobs. The per-frame words patched at queue time are left out of the comparison. The first
difference is printed as an `RT_PERSISTENT_MISMATCH` line. It catches dependencies the keep test misses in slot
contents. Side effects that a kept slot skips, such as cache use marks, need the pixel A/B against
`persistent_instances` off, run past the caches' 120-frame lifetimes.

### Words nobody wrote: `BERLENGA_RT_FILL_RECORD_TABLE=1`

The record table holds a MultiMesh record for every TLAS record, then the source slot of each shared cage copy, then the
sources' addresses. The MultiMesh record pass writes the first part only. The hit shader took "no address of its own" to
mean "a shared cage copy", but a MultiMesh without colours and custom data has none either: its hits read a source slot
nobody had written, and with it an address up to 32 GB past the table. The row's layout tells the two apart.

A new buffer often reads as zeros, which hides such a fault. This switch fills the table with 0x7E when it is made, so
that the read faults on every device. The Precheck runs `docs/bench/persistent_mm` with it (`--scene=bare`).

## Sources (stage C)

- Unity, Batched Compute Skinning (Skinned Mesh Renderer mode, released):
  https://activation.unity3d.com/roadmap/1969-batched-compute-skinning

- Epic, `ERayTracingPrimitiveFlags` and `EPrimitiveDirtyRayTracingState` (UE 5 API reference), `FPrimitiveSceneInfo`
  (`MarkGPUStateDirty`), *Ray Tracing Performance Guide in Unreal Engine*.
- D. van Antwerpen, P. Gautron, E. Biddulph, C. Kubisch, J. Schmid, M. Stich, *Real-time Path Tracing of Massive
  Dynamic Foliage*, ACM 2026, DOI 10.1145/3820021; nvpro-samples/vk_forest_ray_tracing,
  `shaders/forest/forest_6_write_instances.comp.glsl`.
- Microsoft DirectX blog, *Raytracing: Clustered Geometry, Partitioned TLAS, Indirect Acceleration Structure Builds*
  (preview).
- L. Leblanc, M. Conte, *Ray Tracing the World of Assassin's Creed Shadows*, SIGGRAPH 2025 Advances in Real-Time
  Rendering.
