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

## Many instances (23 Dec 2026)

`docs/bench/many_instances` is a field of 20,000 small MultiMeshes, a fifth of them swaying, path traced: the number of
instances a dense meadow has. About 70 ms of its 120 ms of render thread time a frame was outside the TLAS fill.

- With no streamed texture in the scene, `TextureStreaming` freed and remade its feedback buffer every 30 ms, so every
  frame below 33 fps, and with it each uniform set that binds it, the scene's own included. It now keeps the buffer.
- The capture memory budget and the cage captures resolved each instance's MultiMesh and tested its box against the view
  before looking for a surface that needs either. Both now look first, and the budget keeps its list's storage.

CPU ms a frame, frames 100 to 120, software renderer on 4 cloud cores, before both this and the record batch / after:

| pass | before | after |
|---|---|---|
| after the frame (streaming feedback) | 12.8 | 0.03 |
| next frame's start (frees) | 25.5 | 8.0 |
| RT Multimesh Merge | 25.9 | 10.6 |
| graph compile and record | 17.5 | 12.9 |
| RT Capture Plan | 8.0 | 4.6 |
| RT Vertex Capture | 4.8 | 13.6 |
| all of it but the submit | 122 | 78 |

RT Vertex Capture did not gain work: glibc tidies the frame's small frees at the next large allocation, which used to
be the feedback buffer's and is now this pass's. Read the total, not that row. The still is identical.

Left: `RTTlasBuilder` regrows its list of pending surfaces from nothing every frame (about 9 ms here, in RT Gather
Instances), and one BLAS update is recorded per swaying MultiMesh (about 9 ms, in the driver).
