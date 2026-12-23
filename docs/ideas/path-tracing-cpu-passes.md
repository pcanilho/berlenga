# The render thread's time by pass (23 Dec 2026)

`BERLENGA_FRAME_CPU_STATS=N` now also prints `FRAME_CPU_PASSES`: the render thread's CPU time by pass, from one
`RENDER_TIMESTAMP` to the next, then the frame graph's compile and recording, the submit and the next frame's start. It
takes no GPU timestamp, so the passes stay on the queues they run on (a GPU profile moves the async ones).

## What it found

On a path traced grass field in the wind, one uniform set was made, bound and freed for every MultiMesh, every frame, for a
dispatch of a few workgroups (`_write_mm_records()`), and one more for every plant tile baked again
(`_build_merged_mm_blas()`). Making and freeing them was about a fifth of the render thread's work outside the submit.

## What engines do

- One dispatch over a job list, each job reaching its buffers by device address: Vulkanised 2026, "GPU driven rendering"
  (already the way the batched Instance State and MultiMesh cull passes work here).
- `VK_EXT_descriptor_heap` (January 2026, https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_descriptor_heap.html)
  replaces sets with plain memory. It would make each set cheaper, not remove the dispatch per MultiMesh, and needs new
  drivers; an address in the job needs neither.

## What is built

- The record pass (`multimesh_tlas_records.glsl`) is one dispatch for every MultiMesh: a workgroup finds its job by binary
  search on the jobs' first workgroups, and the job holds its records' address. The buffers are still declared to the frame
  graph (`compute_list_add_buffer_usage()`), so uploads come first.
- The merge bake keeps its uniform sets while their buffers live (`UniformSetCacheRD`).

## Measured

Grass field in a 7 m/s wind, path traced at 160x90 on a software renderer (4 cloud cores), frames 140 to 160, CPU ms a frame:

| pass | before | after |
|---|---|---|
| RT Cage Transforms (holds the record pass) | 6.6 | 0.8 |
| next frame's start (frees) | 10.1 | 4.2 |
| RT Multimesh Merge | 20.2 | 19.3 |

The still at frame 160 is identical (0 of 14,400 pixels), and so is the rock field of `docs/bench/record_lod` with
`--gpu-records=1`, still and with the camera moving.
