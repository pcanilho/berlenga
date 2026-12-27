# The engine's own memory in a wide landscape

24 Dec 2026. On a phone, the processor and the graphics share one memory, and the system ends an app that takes too much of it. This
note is about the engine's own share, not textures and buffers (docs/ideas/vram-budget.md, docs/ideas/texture-memory.md).

## What a phone gives a game (checked 24 Dec 2026)

- **Android.** Google Play counts anonymous memory and swap in the foreground, at the 90th percentile, and enforces limits from
  15 February 2027: 2.25 GB on phones with 4 GB, 2.75 on 6, 3.5 on 8, 4 on 12, 5 on 16
  ([rule](https://support.google.com/googleplay/android-developer/answer/18852573)). Android 17 also has a limiter in the system
  ([docs](https://source.android.com/docs/core/perf/memory-limiter)).
- **iPhone.** Apple publishes no numbers. Measured by others, so estimates: 2.0 to 2.4 GB on phones with 4 GB, 3.6 to 4.0 on 6,
  5.5 to 6.2 on 8 ([table](https://github.com/zsqdx/ios-ai-ram-matrix)).

## Where it went

`docs/bench/landscape`, the valley's land without plants, headless, with jemalloc's heap profile
(`MALLOC_CONF=prof:true,lg_prof_sample:17`, linked without `-s`). The headless renderer's own copies of meshes (about 400 MB) are
in the totals and are not there with a real one.

| | Before | After |
|---|---|---|
| Counted by the engine, settled | 1,812 MB | 1,507 MB |
| Resident | 2,561 MB | 2,082 MB |

The bench gives the whole 4 km its collision and full heights. A game has them near the player only: with `--collision=near`, 2,058 MB
resident after the first frames become 1,915.

1. **A node for each group of stones.** A `MultiMeshInstance3D` brings a name, metadata, signal connections and a node's own data:
   more than 100 MB here, to hold one instance. The field now makes the instances itself, as `GridMap`
   does for its cells. What found the groups as nodes has `get_drawn_groups()`, `VoxelGI` reads `get_meshes()`, and
   navigation meshes have a parser for the field.
2. **A collision hull for each stone.** Each had its points moved to its place, so PhysX cooked and kept as many hulls as there are
   stones. All stones of a shape now share one, placed and scaled by the shape's transform. Rays against both agree: of 9,344 hits on 60
   stones 1 or 2 graze an edge on one and miss the other, and the distance differs by at most 1.6% of the stone's size (PhysX).
3. **Cliff blocks with what can be worked out.** Of 96 bytes, 52 follow from the face's slope and the column's number. They are
   worked out when read. The hash over all 309,639 blocks is the same as before.
4. **Tables for one element.** The smallest `HashMap` had 23 slots. Most hold one to three elements (an object's metadata and signals,
   an instance's dependencies). They now start at 5, and grow to 23 as before. Swiss tables do the same: Abseil keeps one element
   without a table at all, and Go 1.24 starts with a single group of 8 ([Go](https://github.com/golang/go/issues/54766)). Reading
   takes the same time. A table that passes three elements is filled 60 ns slower, once.
5. **The ground's collision heights twice**, once as the floats a shape was made from and once in PhysX. Only PhysX's stay.
6. **The stones as obstacles for plants** (with plants on). The rock field kept the list of every stone a plant field ever asked
   for, 78 MB for the valley, until a rebuild. It now keeps 16 MB, the 512 m squares asked for lately; the others come back from the
   world cache (without one it keeps them all). The plant fields' own copies are a change of their own (one list for all of them, 76 to 25 MB).
7. **The cliff blocks**, 80 MB for the valley's cliffs. They are kept to 16 MB the same way: the 32 m squares read longest ago go, and
   come back whole from the world cache when a mesh or a cell of rocks reads there again.

## The valley on the Mobile renderer

The same valley with its plants, `--rendering-method mobile` on a software renderer, right after set-up:

| | |
|---|---|
| Textures | 108 MB |
| Buffers | 137 MB |
| Video memory, all of it | 292 MB |
| Counted by the engine | 1,015 MB (1,112 before cuts 6 and 7) |

About 1.3 GB together, below the 2.25 GB that Google Play allows on a phone with 4 GB. The driver's own copies of the pipelines come
on top. The software renderer's reach 10 GB here and end the run before the first picture, so later frames, and the driver's part,
need a real phone.

## What is left

The largest shares now: the shaders' code (160 MB) and, while pipelines compile, its parsed form (127, given back after three idle
seconds), the landscape's heights (85), the erosion's tiles (84), the meshes' surface data (73), the terrain data maps (63).

Not run on a phone.

## Memory maps while pipelines compile (27 Dec 2026)

A Galaxy A35 (Mali-G68) ended an app 25 seconds in, with memory to spare. Its crash report lists 65,485 memory maps and Linux
gives a process 65,530 (`vm.max_map_count`). Nearly all were blocks of about 4 KB from the Mali compiler: Android's allocator
(Scudo) keeps a region per block size, and once a region is full it gives every further block a map of its own. Three pipelines
had just been refused within 11 ms, and a fourth was unrolling a loop when it got no map. A Galaxy S25 held 5,600 maps in the
same scene.

What fills the region is the working memory of several long shaders compiled side by side. Unreal's documentation says the same of
its threads: up to 2 GB for each one that compiles, and fewer threads where that is too much
([PSO Precaching](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)).

So on phones pipelines of big shaders are made one at a time, a mutex around the driver's call (`BigPipelineLock` in
`rendering_device.cpp`). Big is a stage of 96 KB or more as SMOL-V: the Mobile renderer's ordinary materials have 67, a water
surface 124 to 158, a weather sky 136. The ordinary ones still compile on every thread. `BERLENGA_BIG_PIPELINES_ONE_AT_A_TIME=1`
does the same on a computer, and `--verbose` prints a line for each.

Not run on the A35 yet.
