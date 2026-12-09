# World partition: placed content streamed by cell

Status: research 6 Dec 2026, then built (`WorldPartition3D`, modules/hlod). Far-ring step 5 ("Cells and HLOD",
[far-ring-occlusion-streaming.md](far-ring-occlusion-streaming.md)) and the optimisation roadmap's streaming item.

## The gap

Everything the engine generates already streams round the views by tile: terrain chunks and collision
(Landscape3D), plants, grass and rocks, PhysX statics, all on workers and all driven by `StreamingSource3D`.
What does not stream is what a game places by hand or by script: houses, props, lamps, fences, a whole city. A 44 km
bowl with a city in it holds every such node in memory and in the scene tree at once, and every one of them is
culled, has its transform kept and its physics body registered each frame, even with HLOD3D drawing its far side.
HLOD3D (hlod.md) already gives each 128 m cell a stand-in, so the originals of a cell are never drawn past the
stand-in's switch distance. They only need to be in memory inside that distance.

## What others do (primary sources read 6 Dec)

- **Unreal, World Partition** (dev.epicgames.com, "World Partition in Unreal Engine"): the world is one map whose
  actors are split into the cells of a runtime grid, a **loose hierarchical grid**: cell size 128 m by default,
  loading range 256 m, each level above twice the cell size. "An actor goes on the lowest level whose cell size is
  at least its largest bounds dimension, placed in the cell containing its bounds centre." Cells load round
  **streaming sources** (the player, plus streaming source components with a priority and a shape), at most
  `wp.Runtime.MaxLoadingStreamingCells` (4) at a time; a cell's own priority orders loads. **Is Spatially
  Loaded** off keeps an actor always loaded. "Block on slow streaming" stalls the game when loading falls behind
  (off by default).
- **Unreal, World Partition HLOD** (same docs; "Streaming and HLODs" for UEFN): "Content in unloaded cells is
  replaced with HLODs"; "the shortest distance at which an HLOD appears is the grid's loading range". HLOD actors sit
  on their own grid. The stand-in shows because the cell is unloaded, not only because of a distance.
- **Unreal, level streaming budgets** (Project Settings, Streaming): async loading runs on its own thread
  ("Async Loading Thread Enabled"); adding to the world is time-sliced by "Actor Initialization Update Time Limit"
  and "Components Registration Granularity", removing by "Component Unregister Update Time Limit": the main thread
  takes a few milliseconds of it a frame, never the whole cell.
- **Unreal 5.6 to 5.8, The Witcher 4 tech demo** (Unreal Fest Orlando 2025, "Streaming improvements for dense
  worlds"; UE 5.6 release notes; Epic's Fast Geometry Streaming guide, whose body could not be read, only its
  summary and the forum thread quoting its setup): the 2025 work found that the cost of streaming a dense world is
  not the loading but making each object live on the game thread (registering components, creating render and
  physics state). Fixes: **physics state created and destroyed asynchronously** (`p.Chaos.EnableAsyncInitBody`),
  components pre-registered **incrementally** (`LevelStreaming.AllowIncrementalPreRegisterComponents`), and the
  experimental **Fast Geometry Streaming** plugin, which turns immutable static geometry into light primitives
  without actors so it "will load faster with constant frame rates". This is the newest shipped answer and the
  reason the design below keeps activation time-sliced per actor and measures it; the step after, if the PC shows
  activation cost, is the same idea in Godot terms (static meshes and static colliders of a cell made directly as
  RenderingServer instances and physics bodies on the worker, both servers being thread-safe, no nodes).
- **Decima, Horizon Zero Dawn** ("Streaming the World of Horizon Zero Dawn", Guerrilla, GDC 2017 slides):
  content is a graph of files; loading a root loads its graph depth-first, **every file once, reference counted**,
  "files are unloaded automatically on last release", so two characters share one mesh. Loading phases:
  deserialise, resolve links, initialise, **activate** (add to world, physics). **Streaming strategies** evaluated
  "once per frame to queue load/unload": AlwaysLoaded (never unloaded), TileBased (9 high, 9 medium, 9 low and
  12 very low tiles round the player, the very low always loaded), AreaBased (a primary hull round the player for
  loading, a secondary one for activation). A job scheduler keeps frame jobs and non-frame jobs (loading) apart;
  "non-frame jobs run in idle time of frame jobs".
- **Witcher 3 with Umbra, Star Citizen object containers** (already in far-ring-occlusion-streaming.md):
  per-tile data streamed with the tiles; entities streamed by visible range, simulation frozen far away.
- **Snowdrop (The Division)**: no technical talk on its world streaming could be found (GDC 2014 and Nordic Game
  2014 talks are on tools and philosophy). Nothing is taken from it.
- **Godot** (docs, "Thread-safe APIs", and the fork's code): building a scene chunk outside the tree on a thread
  is fine ("parts of a scene can be built or instantiated in a thread, then added in the main thread"); resources
  can be loaded on a thread, taking care that one resource is not loaded by two threads at once
  (`ResourceLoader` serialises that and its cache keeps each file once, reference counted: Decima's rule).
  RenderingServer calls from other threads go through its command queue. A visibility range is measured from the
  camera to the centre of the instance's box (`RendererSceneCull::_visibility_range_check`), and a child with a
  `visibility_parent` is drawn only while its parent is hidden for being too close.

## Design

`WorldPartition3D` extends `HLOD3D`: the same node bakes the stand-ins and streams the originals.

1. **Partition** (editor button or `partition()`): bake the HLOD, then split the node's children (the actors)
   into cells and save each cell as a scene in `cell_path`. Actors whose meshes are used by several cells get those
   meshes, materials and other built-in resources saved once under `cell_path/shared/`, so every cell links the same
   file and Godot's cache keeps one copy (Decima's shared files; also keeps Godot's automatic instancing, which needs
   the same mesh). The stand-ins, hulls and occluders stay in the scene: they are the always-loaded layer.
   `restore()` puts every actor back for editing.
2. **Each actor's range comes from what draws it, so streaming cannot change a frame.** Godot hides an original
   while its stand-in is "too close"; the original is needed only while the camera is within the stand-in's
   `visibility_range_begin` (plus margin) of the stand-in's box centre. A cell is loaded while any view is within
   that distance plus the distance from the stand-in's centre to the cell (triangle inequality on the ground plane,
   which never exceeds the 3D distance): so whenever an original would be drawn, its cell is in. The same for a
   mesh with its own `visibility_range_end`, a light or decal with distance fade, a sound with `max_distance`.
   A visible thing with no range (a skinned mesh, particles, a light without fade) keeps its actor always loaded,
   as does the meta `spatially_loaded` = false (Unreal's Is Spatially Loaded). Nodes that draw nothing (bodies,
   areas, scripts) take `loading_range` (256 m, Unreal's default).
3. **Range classes and a loose hierarchical grid.** Actors are grouped by range rounded up to 64 m (the stand-ins'
   switch distances give a handful: 800 m, 3.2 km for meshes placed many times, and so on), so a shared house needed
   to 3.2 km does not drag a cell of unique ones out with it. Each class has its own grid, its cells at least a
   quarter of its range and a power of two times `cell_size`; an actor goes on the lowest level whose cells are at
   least its width, by its centre (Unreal's rule).
4. **Loading off the main thread.** A cell's scene is read by `ResourceLoader.load_threaded_request` (low-priority
   workers, so frame jobs come first, Decima's split), claimed on the main thread, then instantiated on a worker.
   Not `ResourceLoader.load` inside a pool task: Godot makes such a load wait, at its end, for the main thread to
   connect the loaded resources' `changed` signals, which deadlocks any main-thread wait for the cell (`flush()`,
   a loading screen) once cells share resources. Cells dropped while read have their requests claimed later, at most `max_loading_cells` (4, Unreal's default) at once,
   nearest and highest priority first (`StreamingSource3D` priority, then share of the reach, as the other
   systems). Lead: the views come from `StreamingSource3D` (system `Cells`) plus the camera, whose reach is
   stretched along its velocity by `lead_time` (2 s), so loads start before the camera arrives.
5. **Activation time-sliced on the main thread**: actors are added one at a time until `frame_budget_usec`
   (1,500 us) is spent, removals likewise (Unreal's update time limits; Decima's activation phase). At least one a
   frame, so streaming always moves.
6. **Path tracing.** `path_tracing_cells` (on) gives each loaded actor's geometry its cell's id through
   `RenderingServer.instance_set_streaming_cell`, so the path tracer keeps one top-level acceleration structure
   partition per cell (a load or unload rebuilds only that partition), and `instance_set_rt_prewarm`, so the
   bottom-level structures of a loaded cell's originals are built ahead, under the renderer's per-frame triangle
   budget, while its stand-ins still show. Both are called only where the renderer has them.
7. **Never a hole.** While a cell a view needs is not fully in, the stand-ins its actors hang on are held visible at
   any distance (their begin set to 1 mm), which hides the cell's originals as they arrive, so a half-added cell is
   never seen. When the last actor is in, the stand-ins get their switch distances back in the same frame (Unreal
   shows HLOD for an unloaded cell the same way). With the lead this only happens when a view jumps (fast travel,
   a cut). Unloading starts only past the reach plus `unload_hysteresis` (10%).
8. **Cost of the update**: per frame the grid keys round each view are looked up (no pass over every cell), plus
   the cells loaded or in flight.

Not in this step: data layers, and keeping an actor's runtime state across an unload (an unloaded cell comes back
as saved, as in Unreal unless the game stores state itself).

## Tests (bench docs/bench/world_partition)

The HLOD bench's town, partitioned, the camera flown across it on a fixed path at walking, driving and fast-travel
speeds. Each shot along the path is taken streamed and with every actor resident: byte-identical. Per frame: main
thread streaming time (max and 99th percentile), actors and cells resident, loads in flight, held stand-ins;
memory resident against everything loaded.

## Results (6 Dec, cloud, lavapipe, 320x180, `--fixed-fps 30`)

Town of 4,000 houses, each its own mesh (`--unique`) with a static body, and 256 lamp tiles over 4 km; HLOD
128 m from 800 m, 256 m from 3.2 km. Partition 18 s (13.5 s of it the HLOD bake): 5,024 actors in 256 cells of
256 m (one range class, 896 m), 18 shared resources. Camera driven 2.4 km at 60 m/s, 20 m up:

| | nodes | static memory | main-thread streaming per frame |
|---|---|---|---|
| not partitioned (`--plain`) | 22,497 | 297 MB | none |
| partitioned, every cell resident | 22,754 | 310 MB | none |
| streamed | 9,230 (1,093 of 5,024 actors in) | 245 MB | mean 0.10 ms, p99 1.2 ms, max 1.7 ms |

- **Frames:** all 13 shots along the drive byte-identical in the three runs (`compare_shots.py`). No shot had a
  held stand-in inside its switch distance: with the 2 s lead, every cell was in before it could be seen.
- **Worst frame:** the update stays inside `frame_budget_usec` (1.5 ms) apart from one actor's own add; the 1.7 ms
  maximum was spent in a loop that takes 30 us on other frames (the cloud box was saturated by the software
  renderer). The PC run decides.
- **Teleport 1.5 km:** settled in 12 frames (0.4 s at 30 fps); 9 of them showed stand-ins where originals were
  due, never a hole. Its worst update 3.8 ms: adds 1.6 ms (budget), first resolution of the new cells' stand-in
  paths 1.2 ms, holding them 0.7 ms. A cut or a fast travel behind a fade can call `flush()` instead.
- 8 shared house kinds (the HLOD default `keep_instanced` 16) hang on level 1 at 3.2 km, so their cells load to
  about 3.5 km: in a 4 km town nearly everything stays in. That is the contract (the originals are drawn there),
  and the gain grows with the world: a 44 km bowl keeps only what is within each range class's reach.

### Round 2 (6 Dec evening)

- Holds are indexed by stand-in, resolved ahead (64 a frame), and set only while a view is inside the stand-in's
  switch distance; actors that never entered the tree are freed on a worker. 4 km town: 13 shots byte-identical to
  resident, update mean 0.12 ms, p99 1.5 ms, teleport worst frame 3.8 -> 2.4 ms (the 1.5 ms add budget plus
  0.8 ms of holds). The teleport now settles in 23 frames rather than 12: a cell takes one frame to be read and
  claimed and one to be instantiated.
- Engine fixes found by the bench, all three hit any streaming game:
  - `ResourceLoader`: a load started from a pool task could drop its token's last reference without freeing
    it, so every cell scene, its token and its task stayed cached for good (64 leaked objects in a 64-cell run, the
    town's 61 unloaded scenes still cached). The token is now deleted on its last reference: 0 cached after
    unload, 0 leaks at exit. Upstream master has the same code.
  - `RaycastOcclusionCull`: with many large occluders dirty at once (HLOD stand-ins), each worker ran the outer
    group and waited on an inner group of its own with no thread left to run it: the render thread hung before the
    first frame. Pool tasks now transform inline. Upstream master has the same code.
  - The pool-load deadlock above (`flush()` hung with shared kinds; the impostor bench's 150 trees too).
- **44 km bowl** (30,000 houses of 8 shared kinds, 7,396 lamp tiles kept resident because their MultiMeshes have
  no range; HLOD level 1 only, 18,839 stand-in cells): partition 37 s (bake 30 s), 1,936 cells of about 1 km
  (the 3.5 km class), 23 shared resources, peak 3.5 GB RSS. A 6 km drive at 120 m/s keeps 52 to 62 cells and
  about 1,000 houses in; update mean 0.10 ms, p99 0.8 ms, max 3.1 ms (one add over budget); a 1.5 km teleport
  settles in 5 frames, worst 8.7 ms, almost all of it claiming 4 finished reads on the main thread
  (`load_threaded_get` connects the resources' signals). Claims now share `frame_budget_usec` (at least one a
  frame): the teleport settles in 4 frames, worst 1.8 ms. No held stand-in was ever inside its switch distance.

- **Path tracing hooks** (renderer branch bb0bbf9c with this node; 1,000 unique houses over 2 km, 600 m drive,
  1 spp, 160x90, lavapipe). On vs `--no-pt-cells`: the first traced frame builds 1.02 M triangles vs 0.84 M (on also
  prewarms the loaded cells' hidden originals); after it, frames that build anything 82 vs 93 of 301, p99 12.6 k vs
  6.4 k triangles a frame, worst 16 k vs 7 k. In this town no switch made a spike in either run, so the hooks move
  small builds ahead rather than remove a stall; whether that pays is for the PC (frame time p99). Shots cannot be
  compared on the cloud: 1 spp path tracing there differs run to run by as much (7,800 px) as on vs off.

### Round 3 (8 Dec): data cells, after Unreal's Fast Geometry Streaming

Source: Epic, "FastGeo Documentation 5.8" (licensee reference PDF linked from the Fast Geometry Streaming Guide on
dev.epicgames.com, state of UE5 Main in May 2026; plugin experimental, first shipped in 5.6 for the Witcher 4 demo).
What it does: static, immutable actors are converted at cook time by a cell transformer into compact data
(`FFastGeoComponent` clusters instead of actor and `UPrimitiveComponent` objects). At run time their render state
(scene proxy, `Scene->AddPrimitive`) is created on worker pipes under a per-frame budget, their physics bodies by
the async physics state queue on a worker (`p.Chaos.EnableAsyncInitBody`), and hits go through one surrogate
component per cell and collision profile. Anything with scripts, overlap events, animation, child actors, editor-only
parts or collision without async support is left as an actor. Epic's measured result in the document: budgeted PSO
completion removed 20 to 30 ms game-thread spikes. No newer engine source on this was found (5.7 notes only add PCG
interop and async PSO precaching for it).

Ours, `WorldCell` (on by default, `fast_geometry`):
- At partition, an actor made only of plain `Node3D`, `MeshInstance3D`, `MultiMeshInstance3D`, `StaticBody3D` and
  `CollisionShape3D`, with no script, group, saved connection, skin or blend shapes, hidden node, moving body, and
  whose visibility parents are stand-ins, is written as data: per render instance every setting a
  `GeometryInstance3D` gives the renderer (base, materials, ranges, shadows, GI flags, layers, sorting, custom AABB,
  instance shader parameters, its stand-in), per body layer, mask, priority, friction, bounce and its shapes. The
  actor's nodes are kept beside it for `restore()` only. One `.res` per cell holds the data, the node actors and
  that copy, so resources inside a cell are written once.
- At run time the worker that used to instantiate the cell also makes the render instances (`RenderingServer` queues
  calls from workers) and the bodies, out of any space, as Godot makes a `CollisionObject3D`'s body when a scene is
  instantiated on a worker. The main thread only lets bodies join the physics space, 32 a step, within the frame
  budget. A hit on a data body reports the `WorldPartition3D` node as the collider (Unreal's surrogate);
  `get_body_actor()` names the actor. Transforms and visibility of the node are followed.
- Limits, as in Unreal: no per-actor node for scripts to find; runtime navigation mesh baking from nodes does not see
  data bodies (bake before partitioning or mark the actor `fast_geometry = false`).

Results (cloud, lavapipe):
- 1,000 unique houses over 2 km: 4 shots byte-identical across data cells, node cells, every cell resident and never
  partitioned.
- 4,000 unique houses, everything loaded at once (where each part of the work lands): node cells instantiate in
  65 ms (worker) and add to the tree in 15.2 ms (main); data cells take 22.6 ms on the worker and 4.1 ms on the main
  thread. Nodes 22,754 -> 5,730, static memory 275 -> 238 MB.
- 4 km town drive: 13 shots byte-identical to resident; streaming update mean 0.12 -> 0.08 ms, p99 1.5 -> 0.9 ms.
  The worst teleport frame stays about 2.3 ms: with the renderer on the main thread ("Safe" thread model, every
  project here), the instances the workers queued run on the main thread at its next renderer call, which can fall
  inside the activation step. With rendering on its own thread that work leaves the main thread.
- 44 km bowl (30,000 houses, 1,936 cells), against round 2 node cells: partition 37 -> 29 s; update p99 0.8 ->
  0.31 ms (max 0.49 ms over 1,501 frames); teleport 1.5 km settles in 5 frames; peak memory unchanged (3.5 GB). The
  worst teleport frame read 4.8 ms (round 2: 1.8 ms), split between claiming reads and the view pass, which does no
  more work after a teleport; on the cloud lavapipe renders on the same 4 cores, so single-frame phase times there are
  noisy. PC job 4 in next-batch-world-partition.md times it on real hardware.

### Round 4 (9 Dec): stand-ins streamed by their parent's grid, after Unreal's HLOD runtime partitions

What stayed: every stand-in level was in memory for the whole world, all the time. At 44 km with 6,000 unique houses
that is 5,866 level-0 cells and 5,423 level-1 cells, 1.9 M stand-in triangles, the larger part of the video memory.
Deeper levels alone do not fix it (4 levels instead of 2: draws 2,977 -> 2,616, memory up).

Newest source: Unreal 5.7 to 5.9 (World Partition HLOD page, read 9 Dec) puts the actors of each HLOD layer in a
runtime grid of their own ("Is Spatially Loaded", Cell Size, Loading Range; on Runtime Hash Set worlds each HLOD setup
doubles the cell size and loading range of the one below), chains layers with "Parent Layer", and keeps the top
layer loaded or adds it to the ray tracing far field ("Force Ray Tracing Far Field"). 5.7 also added Custom HLOD
actors injected into the HLOD partition. No newer engine source on HLOD streaming was found.

Here: `WorldPartition3D.stream_stand_ins` (on). partition() groups every stand-in hung on a coarser one by that
parent and saves its meshes in a stand-in cell (a WorldCell with `stand_in_nodes` and `stand_in_meshes`) on the
parent's level grid. A child is drawn only while a view is inside its parent's switch distance, so the cell's reach
is that distance plus the parent's distance to the cell (and, for actor holds, the child's own switch distance plus
its distance to the cell). Out, the node keeps a shared empty mesh with the same custom box: switch distances,
visibility parents, hold indices and data-cell parents are all unchanged. A needed stand-in cell not in yet holds its
parent (the same hold as actor cells), so a missing level always shows the next coarser one. The top level stays in.
Stand-in cells load four times as many at once as actor cells (they hold a few meshes each); far grids are walked
again only after a view moves half the hysteresis of their nearest cell (they were found with that padding).

Two renderer fixes it needed (servers/rendering/renderer_scene_cull.cpp), both stock Godot behaviour:
- Freeing an instance left it in its visibility parent's dependency set (a dangling pointer), read by the next base
  change of that parent. free() now unhangs it both ways.
- A parent whose last dependency left kept its stale "check inline" flag at depth 0, so its own distance check was
  skipped and it drew at every distance (seen as 7,475 objects instead of 2,977). Hanging and unhanging now refresh
  the parent's flags.
- And the "dependency not indexed" error on a parent's base change is now a plain skip (hidden or pending
  dependencies are linked when they are indexed).

Results (cloud, lavapipe, `--fixed-fps 30`; update times are now also measured as thread CPU time, since lavapipe
shares the 4 cores and wall-clock phase times there include preemption):
- 44 km, 6,000 unique houses, 2 levels: shots byte-identical to the build before; video memory 224 -> 128 MB, static
  540 -> 473 MB, peak RSS 1.91 -> 1.86 GB; update CPU p50 59 -> 76 us, p99 399 -> 289 us; teleport 1.5 km settles in
  7 frames (6 before).
- 8 km town, 3,000 unique houses, 3 levels (1,220 stand-in cells, 8,178 stand-in nodes): 16 shots byte-identical
  across streamed stand-ins, everything loaded, and stand-ins kept loaded; video memory 180 -> 155 MB (most stand-ins
  are inside reach in a town this size); teleport settles in 23 frames either way. Cost: update CPU mean 64 -> 215 us,
  p99 0.43 -> 1.45 ms at 120 m/s (stand-in swaps run inside the 1.5 ms activation budget).
- Before the second renderer fix, a build without stand-in streaming differed by up to 14 of 57,600 pixels at the
  horizon: those were stand-ins drawn past their own switch distance, now gone.

Occluders by distance (same round). The baked occluder cells (HLOD3D.occluders) were all loaded too: at 44 km with
30,000 houses, 10.6 M occluder triangles in 26,500 nodes cost 607 MB of static memory (1,322 vs 715 MB without) and
culled nothing on the town path (same object count with and without). Godot's occlusion buffer (raycast module,
renderer_viewport.cpp) casts occlusion_rays_per_thread (512) x worker threads rays, one per buffer pixel: about 96
rows at 16:9 with 32 threads, so with a 75 degree view one row is about 0.0136 rad and an occluder farther than ~73
times its size covers no ray. `WorldPartition3D.occluder_distance` (2,048 m: a 28 m building) puts the occluders in
1 km cells loaded within that distance; leaving an occluder out can only draw more, never less.
- 44 km, 30,000 houses: static memory after the path 1,322 -> 786 MB; shots byte-identical to every occluder loaded.
- 4 km town, 4,000 unique houses (where occluders do cull): shots byte-identical to every occluder loaded.

Cloud timing caveat: on this sandbox even thread CPU time jumps by up to 1.9 ms in a plain arithmetic loop (measured
9 Dec: 20 M clock reads, minimum step 173 ns, maximum 1.87 ms), so per-frame maxima and p99 of sub-millisecond
phases are not trustworthy there; the bench now also sums thread CPU time per phase (`phase_cpu_total`), whose means
are. PC jobs judge the worst frames.

## Sources

- World Partition, https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine
- World Partition HLOD, https://dev.epicgames.com/documentation/unreal-engine/world-partition-hierarchical-level-of-detail-in-unreal-engine
- Streaming and HLODs (UEFN), https://dev.epicgames.com/documentation/en-us/uefn/streaming-and-hlods-in-unreal-editor-for-fortnite
- Streaming settings, https://dev.epicgames.com/documentation/en-us/unreal-engine/streaming-settings-of-the-unreal-engine-project-settings
- Streaming improvements for dense worlds in The Witcher 4 UE5 tech demo (Unreal Fest Orlando 2025), https://forums.unrealengine.com/t/talks-and-demos-streaming-improvements-for-dense-worlds-in-the-witcher-4-unreal-engine-5-tech-demo-unreal-fest-orlando-2025/2672458
- Unreal Engine 5.6 release, https://www.unrealengine.com/news/unreal-engine-5-6-is-now-available ; Fast Geometry Streaming guide, https://dev.epicgames.com/community/learning/knowledge-base/zqzP/unreal-engine-fast-geometry-streaming-guide ; its setup quoted in https://forums.unrealengine.com/t/how-to-properly-enable-asyncinitbody-to-be-able-to-use-fast-geo-streaming-ue-5-6/2613667
- Guerrilla, Streaming the World of Horizon Zero Dawn, https://www.guerrilla-games.com/read/Streaming-the-World-of-Horizon-Zero-Dawn
- Godot, Thread-safe APIs, https://docs.godotengine.org/en/stable/tutorials/performance/thread_safe_apis.html
- World Partition HLOD (5.7 to 5.9), HLOD layer settings, https://dev.epicgames.com/documentation/unreal-engine/world-partition---hierarchical-level-of-detail-in-unreal-engine?application_version=5.7
- Unreal Engine 5.7 release notes (Custom HLOD actors, FastGeo PSO precaching, PCG FastGeometry), https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5-7-release-notes
