# Merged MultiMesh capture residency

The path tracer keeps one merged entry per (MultiMesh, instance, surface): baked vertex buffers, a replicated index
buffer, previous positions and a BLAS. Entries were freed only when their source died (6d238e45c5) or after
`multimesh_blas_cache_ttl_frames` (3600, a minute at 60 fps) without a trace. Streamed plant cells that stay alive
but out of every ray's reach, such as grass tiles behind a moving camera, kept their entries for that whole minute:
about 800 such cells on a lavapipe meadow run.

## What engines do

- Unreal 5.5+: `r.RayTracing.UseReferenceBasedResidency` with `r.RayTracing.ResidentGeometryMemoryPoolSizeInMB`.
  Ray tracing geometry no TLAS references is evicted when the pool is over its size; the size is a soft limit (the
  referenced set is never evicted to fit). Dynamic geometry updates are prioritised by distance and frames since the
  last update (`r.RayTracing.DynamicGeometry.PriorityBasedUpdate`).
- RTX Mega Geometry 2.0 (Sep 2026): a fixed acceleration structure budget (2 GB in the samples); over it, the
  streamer settles at lower detail instead of growing.
- Our PR 451 capture budget caps the captured plants in view by distance (the farthest rest); it does not bound
  entries that nothing traces.

## What we do

`rendering/pathtracing/multimesh_capture_resident_budget_mb` (default 1024, -1 = TTL only, env
`RT_MM_RESIDENT_BUDGET_MB` for A/B). Every 16 frames prepare_frame measures the pool (buffers as allocated, BLAS at
64 B a triangle as PR 451 estimates it). Over the budget, entries untraced for more than 30 frames are freed, least
recently traced first, until the pool fits. Entries traced in the last 30 frames are never evicted, as in Unreal.
A freed entry is rebuilt on its next trace through the usual access path (a stale handle gets a new slot).
`RT_MEM_STATS=N` prints `budget_evicted` per interval.

## Lavapipe check (meadow, grass bench `--dolly=3 --frames=44`, 480x270 PT)

Run with `RT_MM_RESIDENT_IDLE_FRAMES=4` (lavapipe draws a frame in tens of seconds, so 30 frames is minutes) and
`RT_MEM_STATS=4`, `RD_MEMORY_REPORT=3`. Budget off (-1) vs 256 MB at the same frame:

| | merged entries MB | traced MB | RD total |
|---|---|---|---|
| off, frame 64 | 2442 | 304 | 6.3 GB, 7.2 GB at frame 76, then killed (out of memory) |
| 256 MB, frame 60-92 | 590-602 | 335 | 2.2-2.3 GB, flat |

The traced set alone (about 330 MB) passes a 256 MB budget, so the pool settles a little above the traced set:
the soft limit. No timing claim from lavapipe; the 4090 check is in pc-jobs/next-batch-rt-tier.md.

## CPU transform mirror on by default (RTX 4090, 22 Dec)

`rendering/pathtracing/multimesh_cache_cpu_transforms` keeps a RAM copy of each MultiMesh buffer so the path tracer
reads instance transforms without a first-use GPU readback. Grass bench meadow PT (`--bamboo-shot --weather
--wind=7,0 --day=200 --realtime=0.75`, `--fixed-fps 30`, 2560x1440), one launch a side:

| | off | on |
|---|---|---|
| first frame at | 12.97 s | 12.87 s |
| worst frame | 201 ms | 192 ms |
| median frame | 94.69 ms | 94.25 ms |
| peak working set | 5834 MB | 5307 MB |

Video memory was the same; the stills differ only by frame noise (31.3 dB, no missing or moved instances in the diff
map). The RAM copy is smaller than launch-to-launch spread, so the setting is on by default.
