# Scene cache: generate once, load after

Every bench launch and every game start builds the same procedural scene again: terrain, rocks, plant species, the
sward and cover, the clouds' noise, and on the GPU the pipelines and acceleration structures. On the 4090 the first
path traced meadow launch on a new build (8 Dec, build 40c39c52) took about 9 minutes to its first shot; warm launches
took about a minute. This note says what is cached today, what the engines we measure against do, where a launch's
time goes, and what is built.

## What is cached today

- **World cache** (`modules/terrain_deform/world_cache.{h,cpp}`, 24 Nov; docs/ideas/optimisation.md, "world cache"):
  per stage and per zone, zstd-packed on disk under a SHA-256 of everything the piece reads. Stages: erosion runs and
  tiles, dunes, falls spray, sky tiles, ground heights (`land_heights*`), rock shapes, rock cells and kits, cloud noise
  volumes, plant species sets (`plant_sets_v2`, PR 441's ray stand-ins included). Size cap 4 GB.
  TreeGenerator stands (`make_stand`, `make_edge`) since 14 Dec, in the set stage under the generator's stored
  properties and source state: the deer wood's grown beech stand and edge are 2.3 GB packed (90M vertices), past the
  old 2 GB per-piece read limit (now 8 GB); cloud setup 142 s -> 26 s warm, every tree mesh and species property
  hash-identical cold vs warm. A wooded scene needs room in the cap beside the other scenes' pieces.
- **Pipelines**: the RenderingDevice's Vulkan pipeline cache (`user://vulkan/pipelines.*/`, one part per shader) is
  passed to every ray tracing pipeline create, and the driver
  keeps its own disk cache. PR 442 records the PT variants used (`user://shader_cache/RaytracingSPIRV/variants.txt`)
  and builds them on the first frame. Shader SPIR-V is cached by source hash (`user://shader_cache`).
- **Not cached**: acceleration structures (built from the meshes each launch), the snow climate (it reads live
  contracts at every step), and whatever the timeline below shows.

The flaw: the world cache's key held the running executable's size and modification time, so **every new build threw
every piece away**. The PC gets a new build most days, often several, and nearly all of them change only the renderer.

## How current engines do it

- **Unreal Engine, Derived Data Cache.** Derived data (compiled shaders, Nanite and mesh builds, landscape data) is
  stored under a key built from the source asset's content and a per-deriver version that the deriver's code owns
  (for example `SKELETALMESH_DERIVEDDATA_VER`, a GUID bumped when its serialisation changes), so an engine rebuild that
  leaves a deriver alone keeps its data; local store is Zen since 5.4, with shared DDCs and DDC paks to ship prebuilt
  data ([Using the Derived Data Cache](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-derived-data-cache-in-unreal-engine);
  [DDC versioning](https://forums.unrealengine.com/t/ddc-versioning/269110)).
- **Unreal PCG, partitioned and hierarchical generation** (5.4 to 5.7): output split into partition cells that
  stream with World Partition; hierarchical grids reuse data generated at a larger grid as the cached input of
  smaller ones; runtime generation schedules cells near generation sources and pools their actors
  ([PCG generation modes](https://dev.epicgames.com/documentation/unreal-engine/using-pcg-generation-modes-in-unreal-engine)).
  GDC 2026 "Developing Large Procedural Systems with Low Friction and Fast Generation" (Murphy, Logut, Epic) covers
  runtime against static (pre-serialised) output: runtime saves disk, pre-serialised output loads faster and is
  deterministic ([session](https://schedule.gdconf.com/session/developing-large-procedural-systems-with-low-friction-and-fast-generation-presented-by-epic-games/917366)).
- **Unity Entities baking**: authoring data is baked into entity scenes once; closed subscenes stream the baked
  result, and edits trigger an incremental bake
  ([Subscenes](https://docs.unity3d.com/Packages/com.unity.entities@1.3/manual/conversion-subscenes.html)).
- **Decima (Horizon)**: placement runs on the GPU at run time, fast enough to need no cache
  ([GDC 2017, van Muijden](https://www.guerrilla-games.com/media/News/Files/GDC2017_VanMuijden_GPUBasedProceduralPlacementInHorizonZeroDawn.pdf));
  no newer Guerrilla source on caching generated data was found. The lesson for us: per-frame placement (the sward's
  tiles) stays generated; heavy simulations and mesh growth are what to keep.
- **Pipelines**: `VkPipelineCache` (what the fork uses) or, since Vulkan 1.3.294 (2024), `VK_KHR_pipeline_binary`,
  where the app stores binaries itself under keys from `vkGetPipelineKeyKHR` and a global key that changes with the
  driver ([proposal](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_pipeline_binary.html)). That is
  the precompile thread's area (PR 442).
- **Acceleration structures**: Vulkan can serialise a built BLAS (`vkCmdCopyAccelerationStructureToMemoryKHR`, mode
  `SERIALIZE`) and load it back, valid only on a device whose compatibility check passes
  (`vkGetDeviceAccelerationStructureCompatibilityKHR`, driver and compatibility UUIDs in the header)
  ([spec](https://registry.khronos.org/vulkan/specs/1.3-khr-extensions/html/chap33.html)). RTX Mega Geometry cluster
  templates pre-compute the position-independent part of a cluster build so instancing is cheap
  ([DirectX blog, 28 Oct 2026](https://devblogs.microsoft.com/directx/clas-ptlas-preview/)). Worth it only where
  static BLAS builds show up in a launch's time; the meadow's per-frame BLAS work is wind refits, which no cache
  removes.

## The key: the code's fingerprint, not the executable

Build systems key derived outputs on the content of their inputs, tools included (Bazel action keys, ccache's direct
mode). Unreal's per-deriver version GUIDs do the same by hand; here many threads change the generators every day, so a
hand-bumped version would be forgotten and a stale piece would load silently. So the build computes the version:
`modules/terrain_deform/SCsub` writes `world_cache_code.gen.h` with a SHA-256 over every source and shader file
(`.cpp .h .hpp .c .cc .inc .inl .glsl .glslinc`, CRLF read as LF) under `core`, `scene`, `servers`, `modules` and
`thirdparty`, minus the code that computes nothing a cached stage keeps (the renderer under `servers/rendering`
except `rendering_server.{h,cpp}`, which packs stored meshes; display, audio, XR, text, camera, movie writer,
debugger servers; script languages, networking, media codecs, XR and lightmapper modules), plus the compiler, its
version and the build options (platform, target, arch, precision, optimisation, flags). The file is rewritten only
when the hash changes, so an unchanged tree recompiles nothing. A renderer, driver, editor or platform change keeps
every piece; a change to any generator, to core or to the scene resources drops them all, which is the safe side.
`BERLENGA_WORLD_CACHE_KEY=exe` brings back the old executable-stamp key for a run.

Eviction is now least recently used: a load sets the piece's modification time (ccache's cleanup does the same), so
pieces of old code and of scenes not run lately go first and pieces every launch reads stay, now that pieces outlive
a build.

`TerrainGenerator3D.get_world_cache_stats()` reports per stage the pieces loaded, missed and stored, the MB stored,
the seconds spent loading and the seconds from each miss to its store (the stage computing it), and the start of the
fingerprint. The grass bench prints a launch timeline (`GRASS_T`, `GRASS_WORLD_CACHE`).

## Plants grown on their own now go through the cache too

The set cache covered only `PlantGenerator.make_sets`. Scenes and benches that build species by hand (a
`PlantGenerator` with its properties set, then `generate_variants`, or a direct `make_bamboo`) grew them on every
launch. Now:

- `generate_variants` keeps its meshes under stage `plant_variants_v1`, keyed by the generator's stored properties
  (`WorldCacheKey::object`, which is what `generate()` reads: the season's bloom values derive from the stored
  season) and the count.
- `make_bamboo` and `make_bamboo_edge`, the slow sets, go through `PlantGenerator::_set_cached`, which keys a direct
  call exactly as `make_sets` keys the same call, so either path fills the piece the other reads. Other `make_*` sets
  can be wrapped the same way when a timeline shows them.
- Set keys now encode object arguments by their stored properties (`encode_variant(..., full_objects = true)`), not
  by instance id, which differed every launch and never matched (`make_bamboo_edge` takes the grove's species).
- Inside a cached set (a `make_sets` job or `_set_cached`), the inner calls are not stored again: the set is the
  piece.
- A loaded set's materials take the live plant shaders by code (`share_live_shaders`), as cached sets already did,
  so nothing compiles twice.

## Where a launch's time goes

Cloud, frozen build 40c39c52 with this change, `docs/bench/grass --bamboo-shot --weather --wind=7,0 --day=200`
(headless, 4 cores; the timeline `GRASS_T` from the bench):

| | cold (empty cache) | warm before | warm now |
|---|---|---|---|
| scene setup (`_ready`) | 32 s | 29 s | 5.2 s |
| of it: plant species | 26 s | 26 s | 0.8 s (load) |
| of it: bamboo groves (`make_bamboo`) | 16 s | 16 s | in the 0.8 s |
| frame 2: data map bake + cover placement | 5 s | 5 s | 5 s |

Proof: `GRASS_HASH_SPECIES=1` prints an MD5 over every cover mesh's surface arrays, LOD indices and material
textures and values: cold and both warm launches print `48 meshes 986c258c2738e2271eec73325e0dddae`. Cache after the
cold launch: 224 MB (bamboo sets 146 MB, other plants 42 MB, cloud noise 35 MB).

Still rebuilt each launch: `TerrainDataMap3D.bake` (3.5 s cloud; the bench's ground is a script stub, which no key can
cover) and `VegetationField3D.populate` (0.9 s). Not worth a cache at those sizes.

On the 4090 the CPU setup is a few times faster, so most of the 9 minutes there was on the GPU side, where the log
has no timestamps: path tracing pipelines compiled cold on the new build (the log's "rebuilt with N hit groups" lines
sum to about 2 min before the path tracer was ready, each new material relinking the pipeline), 126 frames until every surface
had its first BLAS (about 24 s at 188 ms), the sky's settle frames and the timed frames of the shot itself. The
pipeline part is the precompile thread's (PR 442): compiled code of changed shaders cannot be reused, and nearly every
build changes the path tracer's shaders. The next PC launch prints the `GRASS_T` timeline, which splits it.

## Next, if the PC timeline asks for it

- First BLAS while loading: the per-frame BLAS build budget spreads first builds over 126 frames; a loading phase
  could lift it until the first shot (no visual change after loading).
- Shipping: a game could carry the cache of its scenes (Unreal's DDC pak, PCG's pre-serialised output), so even a
  player's first launch loads. That is a choice about download size: a decision card when we get there.
- Acceleration structure serialisation only if static BLAS builds show up in the timeline.

## PC result (8 Dec, build b61e6419, 2560x1440 raster bamboo shot)

First launch on the build 25.7 s to `ready_done` (46 s wall), second 12.5 s (25 s wall), third 12.2 s; every plant
piece loaded on the warm launches, and the cloud noise already loaded on the first one (a piece kept across a rebuild).
The species hash matches cold and warm (`48 meshes 2ac165af47157bef2ab9840048b87de4`). The frames are not comparable
across launches: two warm launches (same data, same speed) differ in about 1 M pixels too (falling leaves, cloud and
mist placement), so the bench's frame is not launch-repeatable with or without the cache (wall-clock budgeted bakes,
for example `weather_ground_mist.cpp`). Next lever on the PC: the Vulkan pipeline cache passed its 1 GB
`max_size_mb` and stopped saving, so each launch recompiles what did not fit (precompile thread).

## Water shader features (14 Dec)

Run 1 on the 4090 (14 Dec, valley): the Sea's first process tick took 42 s, all of it two waits on water raster
pipelines (22 s and 20 s). A shader feature joined the surface's variant after the material was set, the old variant
was dropped, and `PipelineHashMapRD::clear_pipelines()` waits for every in-flight pipeline of the variant it frees; the
new variant then compiled again. Now the surface carries no material while its features settle (it is undrawn then
anyway), and stage `water_shader_features_v1` keeps each surface's final feature bits (key: code, node path, main
scene, the run's arguments less output paths and frame counts), so a later run starts from them. Exact either way:
a compiled-in feature draws nothing until the node sets its uniform.

## Pieces as streams (24 Dec)

A plant set is stored through a resource file. Storing it read that file whole, then packed it into a second buffer of
the same size; loading held the packed piece and the whole unpacked file. On a phone, where a game's own memory is what
the system limits, those copies set the peak of a launch. The cache now moves a piece between its file and where the
data lives in steps of 1 MB with zstd's streaming calls (`ZSTD_compressStream2`, `ZSTD_decompressStream`), as Unreal's
`FCompressedBufferReader` reads its derived data block by block. `WorldCache::store_file()` and `load_to_file()` go from file
to file; `store()`, `load()` and `load_any()` keep their buffer and lose the packed one. The frames are the same format:
builds before and after read each other's pieces, and a damaged piece is a miss.

One woodland floor set (156 MB unpacked), Mobile renderer, peak of the engine's own memory:

| | whole copies | streams |
|---|---|---|
| first launch, grown and stored | 468 MB | 263 MB |
| second launch, loaded | 357 MB | 208 MB |

Storing and loading take the same time; pieces are 0 to 4 % larger.
