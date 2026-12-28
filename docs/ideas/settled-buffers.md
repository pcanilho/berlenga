# Buffers the frame graph need not follow one by one

A path traced valley slope reads about 19,000 buffers a frame by device address: every plant MultiMesh's records, its
instance states and its parts. Each read was declared to the frame graph, which looked the buffer up, joined it to the
list, searched its barriers and kept its readers for a next writer. Almost none of them had been written for minutes.

## What others do

- **No tracking per resource.** Malyshau, [*Global Pass Barriers Without Per-Resource RHI Tracking*](https://arxiv.org/pdf/2607.26506)
  (July 2026): one global memory barrier between passes. The renderer that tracks each resource spent 1.3 to 5.9 times as
  much processor time on recording and submitting 16 passes; not all of that is the tracking.
- **Leave out what is only read.** Unreal's render graph puts a resource into external access
  ([`UseExternalAccessMode()`](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/RenderCore/FRDGBuilder/UseExternalAccessMode)):
  read only for all following passes, until it is taken back.
- **Keep the scene on the GPU and send what changed.** Unreal's
  [mesh drawing pipeline](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine):
  cached draw commands and the GPU Scene.

## As built (28 Dec)

- **Settled reads** (`RenderingDeviceGraph::add_settled_read()`): a buffer last written at least 8 frames ago, whose barrier
  reached the reading stage, is left out of the list. Nothing has to say so by hand, as with external access: the graph
  knows when the last write was. A later write still waits for this frame's lists with such reads and for the stages of
  earlier frames' ones.
- **Buffer groups** (`RenderingDevice::buffer_group_create()`): the instance state buffers of all MultiMeshes are written by one
  compute pass and then read together. They share one tracker, and its barrier is the pass's memory barrier. Not on drivers
  that keep a state per buffer (Direct3D 12 without enhanced barriers).
- A MultiMesh's new instance states are cleared together after that pass, not by one clear each.
- `buffer_get_device_address()` asks the driver once a buffer.
- `BERLENGA_BUFFERS_APART=1` follows every buffer alone, for comparison.
- Counters: `address_reads`, `address_reads_settled`.
- `BERLENGA_SETTLED_READS_SELFTEST=1` (in `tools/precheck.sh`): a draw list, then a compute list, reads a settled buffer late in a
  frame that writes it afterwards. Both must read the old contents. It caught draw lists whose settled reads the graph did
  not keep: the write ran first, 4 times of 4.

With it, for the same slope:

- A plant's cage capture is found at last frame's place in the list instead of by its key (`rt_cages_in_place` of
  `rt_cages_captured`). A capture that isn't there is looked up as before.
- The capture budget sorts rank and index alone.
- The resting copies' record jobs stay on the GPU (docs/ideas/persistent-instances.md, "Record jobs that stay on the GPU").

## Measured (lavapipe on 4 cores, no GPU work; not timed on a 4090)

The valley slope at default settings, 400 frames after settling, old and new in turn.

| | before | after |
|---|---|---|
| address reads the graph follows, a frame | 18,872 | 5 |
| captured cages looked up by key, mean of 120 frames | 8,433 | 436 |
| frames of 120 that send the 16,522 record jobs | 120 | 19 |
| `render_cpu_ms`, two runs before, one after | 40.5, 47.0 | 34.4 |
| RT Capture Plan, ms | 15.4 to 18.1 | 15.4 |
| RT Vertex Capture | 7.4 to 8.2 | 6.8 |
| RT Multimesh Merge | 5.4 to 5.9 | 3.9 |
| RT Gather Instances | 3.7 to 4.1 | 2.6 |
| RT Cage Transforms | 3.3 to 3.7 | 1.1 |
| Instance State | 2.4 to 2.7 | 1.1 |

- The path traced meadow, last frame: 4,935 of 4,973 address reads settled, 2,154 of 2,154 captured cages in place, 3,590 record
  jobs kept and 0 sent. `tools/perf_reach.json` holds the first two to 0.9.
- **While the camera walks** (8 m/s over the slope, 80 m, one run each): `render_cpu_ms` 105 to 86, RT Cage Transforms 8.0 to 1.6.
  Slots are written each frame there, so all 13,829 record jobs are sent, though once and without their 288-byte copies in
  the frame's list; the captured cages change places, so they are found by key as before; 8,886 of 9,229 address reads are
  settled.
- Even with the camera still, a few plants change now and then (about 11 slots written in such a frame), and that frame sends all
  record jobs. Judge by the running totals `rt_mm_job_frames_sent` and `rt_cages_searched`, not by the last frame.
- 0 px between before and after in 14 `persistent_mm` scenes, also with `BERLENGA_BUFFERS_APART=1`. The bench prints how often
  each path was taken: `cages`, `mixed`, `bare`, `moving` and `fall` between them take all of them, resting and changing.
- `BERLENGA_CAGE_JOBS_VALIDATE=1` over the slope, still and walking: no job on the GPU differs from a list made afresh.

## Left

- The walk: docs/ideas/walking-slots.md (only the record jobs that changed are sent since).
