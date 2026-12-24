# Holes in video memory

A path traced valley with 18 views, one launch: the process grew from 9.5 to 21.6 GB of a 22 GB budget and ray
reconstruction ran out of memory. Nothing leaked. What the engine held went up and down between 14 and 18 GB, and was
14.5 GB at the end. The holes inside the allocator's blocks grew from 0.6 to 6.5 GB.

## Why

Vulkan Memory Allocator puts resources of all sizes into 256 MB blocks, and gives a block back when nothing is left in it.
A jump of the camera replaces thousands of meshes, records and acceleration structures. Each block keeps a few that stay,
so none empties. The next view's resources fit the holes only in part, and new blocks come on top.

## What others do

- jemalloc, mimalloc: segregated fits. A block holds one range of sizes, so a hole always fits the next of its kind, and
  small things that stay never hold large blocks.
- Unreal's Vulkan backend: small buffers in shared buffers by size, large ones apart.
- NVIDIA RTXMU: acceleration structures being built apart from the compacted ones that stay (in the engine already).
- Vulkan Memory Allocator can also move what is there (defragmentation). Every moved buffer needs new descriptor sets and
  new device addresses. Kept for later, if the figures ask for it.

## What the engine does

| Size | Where |
|---|---|
| up to 64 KB, buffers and structures | ranges of shared buffers ([shared-small-buffers](shared-small-buffers.md)) |
| up to 64 KB, the rest | 16 MB blocks of their own |
| to 2 MB | 16 MB blocks |
| over 2 MB | memory of its own, given back when the resource goes |
| structures to be compacted | blocks of their own, as before |

Few resources are over 2 MB, and they hold most of the memory: in the valley about 160 of 66,000 hold half of it.
NVIDIA's drivers allow 4,096 memory objects, so past 2,048 large resources go into 32 MB blocks.

What the GPU draws or writes to (colour, depth and storage images) stays out of the pools at every size: drivers ask for
memory of its own for it, and the allocator passes that over in a pool of fixed blocks.

A pool holds one type of memory, so it has no way to system memory when video memory is full. A create that fails is
tried again without a pool or memory of its own, as every create was made before.

`rendering/rendering_device/vulkan/memory_by_size` (on) turns it off: 256 MB blocks, no memory of their own.

## Measured

The buffers of that launch, made again from its memory reports (counts and total size by name every 600 frames, sizes
log-normal around each name's mean, half to nine tenths replaced at each jump), and played through the engine's own
RenderingDevice on lavapipe:

| At the end | Before | Shared small buffers and this |
|---|---|---|
| Held by the engine | 13.4 GB | 13.8 GB |
| Taken from the driver | 21.2 GB | 16.3 GB |
| Holes in blocks | 7.8 GB | 2.6 GB |

The same sequence through the allocator alone, over a stand-in for the driver, for 35 ways of placing:

| | Holes at the end | Memory objects |
|---|---|---|
| 256 MB blocks | 9.1 GB | 91 |
| 64 MB blocks | 6.1 GB | 298 |
| up to 64 KB apart, 256 MB blocks | 6.7 GB | 82 |
| up to 64 KB and 1 MB apart, over 1 MB alone | 3.6 GB | 1,958 |
| up to 64 KB and 2 MB apart, over 2 MB alone | 2.5 GB | 1,662 |
| the same, over 4 MB alone | 3.0 GB | 1,335 |

## Left

- What stays between 64 KB and 2 MB still leaves holes after a view with many more plants. Moving compacted acceleration
  structures would be the first step: the engine already copies them once.
- Windows takes time to give out memory objects. A jump makes some hundreds, next to the seconds its plants take.
