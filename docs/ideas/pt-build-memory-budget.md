# Path tracing: new acceleration structures under a memory limit

`rendering/pathtracing/blas_build_memory_budget_mb` (0: by the GPU's memory, -1: none).

## The problem

A bottom level acceleration structure (BLAS) is first built at its uncompacted size, with scratch memory beside it, and
merged ones also need a buffer of merged triangles. Compaction gives most of that back, but only frames later: the size
has to be read back from the GPU first. A camera that jumps into a streamed world asks for everything in reach in one
frame. On a 24 GB card one such jump failed to create 434 structures and then lost the device.

Moving and captured surfaces already had a limit per frame (`RTDynamicScheduler`). Static meshes, their LOD levels, mesh
groups, merged MultiMeshes and merged plants had none.

## What others do

- Unreal Engine 5: a pool for ray tracing geometry with a soft limit
  (`r.RayTracing.ResidentGeometryMemoryPoolSizeInMB`), and dynamic geometry updated up to a number of triangles a frame,
  by camera distance
  ([ray tracing performance guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/ray-tracing-performance-guide-in-unreal-engine)).
- NVIDIA: spread builds over frames, and compact static ones, whose size must be read back first
  ([best practices](https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/)).

Both read on 24 December 2026; no newer talk covers it.

## How it works

`RTBuildMemoryBudget` (`render_raytracing_build_budget.h`):

- **The limit** is 1/64 of the memory the driver lets the process use, from 64 to 512 MB, and never more than a quarter
  of what is free. It is charged with each structure's real size and its merged
  vertices. Scratch memory is not: builds share one scratch buffer with a size limit of its own. Shared index buffers
  aren't either.
- **Nearest first.** The instances are walked once, in scene order. What has to wait is counted in 64 steps of distance
  (four to a doubling), and the next frame admits the distances that fit. In the last step that fits, nearer ones are
  not favoured, but it only gets what the nearer steps leave. After a camera cut nothing has been counted, so the
  instances in reach are counted ahead of the walk.
- **At least one a frame**, so a structure larger than the limit is still built, and still geometry gets its turn beside
  moving geometry, which counts but never waits for the limit.
- **What waits** draws as the nearest level already built, a mesh group without its micromaps or its members alone, or
  not at all. `RenderingServer.get_rendering_not_ready_reasons()` reports `RENDERING_NOT_READY_RT_PENDING_SURFACES` until
  nothing waits, so screenshots and loading screens can hold.
- **Out of memory.** When a structure can't be created and over 7/8 of the memory is in use, nothing more is made that
  frame, structures nothing used for 8 frames go, and the rest is tried again on the next one. There the one that failed is
  passed over, so that the ones after it get their turn, and asked again after them. Any other failure is reported as
  before.
- `RT_BUILD_BUDGET_LOG=1` prints each frame's bytes, what waits and how far the frame reached; `RT_BUILD_BUDGET_MB`
  overrides the setting.

## Measured

`docs/bench/pt_build_budget` on a software renderer: 240 meshes at each of two places, nothing shared.

| | No limit | 1 MB a frame |
|---|---|---|
| Most made in one frame | 60.8 MB | 1.2 MB |
| Frames until nothing waits | 0 | 53 |
| Pixels that differ once settled | | 0 |

The path traced scenes of `docs/bench/persistent_mm` draw the same to the pixel under a 1 MB limit. Not measured on a
ray tracing GPU yet.

With `tiny_far_cull` on, 19 of 14,400 pixels differ at the second place: an object close to that feature's size limit
stays on the side it was on, and which side depends on the frame it was built. Both are right.
