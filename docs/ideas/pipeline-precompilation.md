# Pipeline precompilation: no first-use hitches, raster or path traced

Status: built (6 Dec 2026), on by default; GPU numbers on the PC queue.

## Where we start

Raster (Forward+) already has Godot 4.4's system plus two fork additions:
- **Ubershaders with background specialisation** (Godot 4.4). A pipeline is compiled when a mesh loads ("mesh"
  source) and when an instance enters the tree ("surface"), as an ubershader whose specialisation constants are read
  at run time; the specialised pipeline compiles on a worker and replaces it when ready ("specialization"). A
  "draw" compile, the old stall, happens only when nothing covered the object.
- **The driver pipeline cache on disk** (`rendering/rendering_device/pipeline_cache/enable`, a `VkPipelineCache`
  saved under `user://vulkan`), so a second launch links from cache.
- Fork: identical shader code compiles once while in flight, and the motion vector group starts as soon as a
  viewport turns TAA or an upscaler on (optimisation.md, "compile shaders once, up front").
- On a CPU device (lavapipe, the cloud) there are no ubershaders: each draw waits for its exact pipeline
  (7a8b6ae5), because lavapipe keeps gigabytes per ubershader compile. Benches rely on this.

Path tracing (NVIDIA's pipeline bundles, extended here) works differently:
- One RT pipeline per **variant**, keyed by `rt_flags` (spp, bounces, denoiser, fog, reuse passes, SER, and the
  scene-feature elision bits). Each hit group is its own `VK_KHR_pipeline_library` cached by content, and the
  variant is a link of raygen + miss + those libraries. All RT pipeline calls pass the same `VkPipelineCache`.
- A variant's first build runs on a worker; meanwhile the frame traces a variant that fits or is **drawn raster**.
- The variant first holds only the default hit group. Custom material hit groups (registered when a traced frame
  meets the material) are compiled by one rebuild lane, **one hit group after another**: GLSL to SPIR-V (disk
  cached), reflection, then each library's driver compile, all serial, the last two under a global mutex. Until the
  rebuild lands, those surfaces are left out of the TLAS.
- At start-up only the GLSL of a predicted variant is warmed (no pipeline), and the guess leaves out the sample
  count, bounces and elision bits, which are part of the key, so it never matches a real variant exactly.

So a scene's first path traced second shows: raster frames, then traced frames with custom-material surfaces
missing, then a pop as the rebuild lands. Each later variant change (a quality preset, a snowy material streaming
in) repeats part of it.

## Established methods

- **Unreal 5 PSO precaching** (5.1+, default on; Epic, "PSO Precaching for Unreal Engine",
  https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine). Each component
  lists the pipelines it could need at PostLoad; background tasks compile them; a draw whose pipeline is not ready
  is skipped (or draws a default material) instead of stalling. The loading screen waits on
  `FShaderPipelineCache::NumPrecompilesRemaining()`. Global shaders precompile at start-up.
- **Unreal bundled PSO cache** (https://dev.epicgames.com/documentation/en-us/unreal-engine/manually-creating-bundled-pso-caches-in-unreal-engine):
  pipelines recorded while playing are shipped and compiled at start-up. Precaching and the bundle combine.
- **Godot 4.4 pipeline precompilation**
  (https://docs.godotengine.org/en/stable/tutorials/performance/pipeline_compilations.html): what is precompiled
  per source and what still stalls (features enabled at run time, effects first added mid-game). Does not cover
  ray tracing pipelines.
- **DXR collections / Vulkan pipeline libraries for parallel RT compiles** (NVIDIA, "Parallel Shader Compilation
  for Ray Tracing Pipeline States", https://developer.nvidia.com/blog/parallel-shader-compilation-ray-tracing-pipeline-states/):
  each collection (library) compiles to native code on its own thread; the final link is cheap. Vulkan's
  equivalent is `VK_KHR_pipeline_library`; `VK_KHR_deferred_host_operations`
  (https://docs.vulkan.org/spec/latest/chapters/VK_KHR_deferred_host_operations/deferred_host_operations.html)
  splits a single create call across threads joined with `vkDeferredOperationJoinKHR`.
- **Explicit pipeline binaries** (`VK_KHR_pipeline_binary`, Khronos 2024,
  https://www.khronos.org/blog/bringing-explicit-pipeline-caching-control-to-vulkan): per-pipeline binaries the
  application stores itself instead of one opaque cache blob. Useful later for shipping a prebuilt set; today's
  `VkPipelineCache` already serves the second launch.

### Latest work (2024-2026)

- **Epic, "Game engines and shader stuttering: Unreal Engine's solution to the problem"** (tech blog and Unreal Fest
  2025 talk, https://www.unrealengine.com/en-US/tech-blog/game-engines-and-shader-stuttering-unreal-engines-solution-to-the-problem).
  As of 5.5 the gaps left are global graphics shaders, material changes on visible meshes (a hinting API is planned,
  and keeping the previous material drawn while the new one compiles), pruned rare permutations, and first fetches
  from the driver cache. Fortnite compiles about 30,000 pipelines per match for about 10,000 used, and keeping
  precached pipelines alive can cost over 1 GB. Ray tracing pipelines are not covered by precaching.
- **Microsoft Advanced Shader Delivery** (Aug 2025, extended at GDC 2026,
  https://devblogs.microsoft.com/directx/advanced-shader-delivery-whats-new-at-gdc-2026/): the game records a state
  object database (SODB) of the pipelines it uses; an offline compiler turns it into a per-driver precompiled database
  that players download. D3D12 only; the engine's part is the recording. The recorded variant list below is the same
  shape of data for our ray tracing pipelines, so it could later feed such a service or a shipped
  `VK_KHR_pipeline_binary` set.
- **`VK_KHR_pipeline_binary`** (Khronos, 2024): explicit per-pipeline binaries, the Vulkan counterpart for shipping
  or storing compiled pipelines without the opaque cache blob.

## Design

1. **Recorded variants, precompiled at start-up** (the bundled PSO cache idea, applied to RT variants). Each
   variant a frame traces is written to `user://shader_cache/RaytracingSPIRV/variants.txt`, most recent first,
   keyed by engine build and device so a stale list is ignored (the hit group slot order file beside it already
   does this for materials). At start-up the most recent `rendering/pathtracing/precompile/max_variants` (4)
   variants start full builds on workers instead of the GLSL-only guess. The first traced frame then finds its
   variant built, so it is traced, not raster. A recorded variant the scene does not use is freed after the
   existing eviction delay (8 traced frames and 20 s).
2. **Hit groups built in parallel** (DXR collections / pipeline libraries). In a rebuild, each new hit group's
   SPIR-V and shader object are made on their own thread, and the Vulkan driver compiles the missing hit group
   libraries in parallel before the link. Same SPIR-V, same libraries, same link: the frames cannot change; the
   window in which custom-material surfaces are missing shrinks by about the number of cores.
3. **Readiness stays exact, precompiles reported apart.** `RENDERING_NOT_READY_RT_SHADER_COMPILATION` keeps meaning
   "a variant this view needs is building". Speculative builds (the recorded variants until a frame asks for one)
   report a new reason, `RENDERING_NOT_READY_PIPELINE_PRECOMPILE`, which a loading screen can wait on (Unreal's
   NumPrecompilesRemaining). Bench templates that wait on the old reasons are unaffected.
4. **CPU devices keep first-draw compiles.** On lavapipe, parts 1 and 2 are off unless
   `rendering/pathtracing/precompile/on_cpu_device` is set: lavapipe keeps each hit group's code in system memory
   and needs gigabytes per link, so parallel or speculative builds would push the 15 GB box over.

5. **Raster: the passes the fork adds** (Godot 4.4's own surface precompilation, Unreal's PSO precaching: compile
   at load every pipeline a component could draw with). Godot precompiles each surface's ubershader pipelines for
   its colour, depth and shadow passes, but not for the passes the fork draws besides them, which therefore compiled
   on the first frame a surface reached them. Found with `PIPELINE_CPU_UBERSHADERS=1 PIPELINE_STALL_LOG=1` on
   lavapipe (the bench's `--raster` scene): the refraction second layer's depth-only peel pass (a screen-reading
   surface drawn with its own material into the peel depth target, 0.5 s on a cold cache), the weighted blended OIT
   pass (`blend_oit`), whose shader group was also only enabled on the first frame with such a surface, and the path
   traced transparency layer (DLSS Ray Reconstruction). Each surface now precompiles those pipelines with its
   others, and the OIT group is enabled when a `blend_oit` material is first attached, so it compiles in the
   background during load. Setting `rendering/shader_compiler/precompile_extra_passes` (on).

6. **2D: canvas pipelines.** Canvas items have no ubershader (in Godot 4.4 the canvas renderer compiles only
   specialised pipelines and waits for them), so a canvas shader's first draw with a new key (target format,
   lighting, primitive) compiled its pipeline on the spot: a menu, HUD element or a table baked by a canvas shader
   into a SubViewport hitched on first show. Same idea as Unreal's PSO precaching by "what this component can draw
   with": every key that rects, nine-patches and primitives draw with becomes a template, and every canvas shader
   compiles each template in the background, those loaded when the template is first seen and later ones when
   their code is set. The single-sampled LDR and HDR render target keys are seeded at start-up, so a shader loaded
   before its first draw is ready for it. Polygons and meshes keep first-draw compiles (their vertex format is per
   item). Setting `rendering/shader_compiler/precompile_canvas_pipelines` (on; off on a CPU device).

Settings (all on by default, no visual change): `rendering/pathtracing/precompile/recorded_variants`,
`rendering/pathtracing/precompile/max_variants`, `rendering/pathtracing/precompile/parallel_hit_groups`,
`rendering/pathtracing/precompile/on_cpu_device` (off).

Later, if the PC shows a remaining wait: compile custom material hit groups when the material is created rather
than when a traced frame first meets it (Unreal's PostLoad collection), and deferred host operations inside each
library compile.

## A list shipped with the project (23 Dec)

A player's first launch has recorded nothing, so everything above starts with the second. On the 4090 a first walk from
a foggy place to one without fog was 20 s of raster frames and 34 s of stand-in surfaces.

Established methods:
- **Unreal bundled PSO caches** (link above): recorded with `-logPSO` while playing, merged at cook time by *stable keys*
  (material and shader type names, not bytecode hashes) so a list survives rebuilds, shipped, and compiled at start-up
  behind `NumPrecompilesRemaining()`. The page says ray tracing pipelines are not supported.
- **Unity 6 `GraphicsStateCollection`** (https://docs.unity3d.com/6000.6/Documentation/Manual/shader-pso-trace.html): traced in
  a play session, saved in the project, warmed up at load.
- **Microsoft Advanced Shader Delivery** (above): the recording is also what a store's compiler would need.

Here, for the ray tracing pipelines:
- `--record-pathtracing-pipelines` adds what a launch traces to `rendering/pathtracing/precompile/project_list`
  (`res://pathtracing_pipelines.bin`): variants by feature name, materials as shader source. Those are the stable keys:
  flag bits can move and the generated code can change, the list still reads right, and the engine that plays it makes
  the hit groups.
- An export ships the file.
- At start-up each listed variant is fitted to the player's device and settings (`_fit_recorded_variant()`): ray
  reordering, decals, reuse and so on as they are now, not as on the recording PC. The variants this machine recorded
  itself go through the same, so a setting changed since the last launch no longer builds what nobody asks for.
- Then the fewest that draw everything are built: `_stand_in_cost()` knows which variant draws another's frames (fog
  compiled in, features not left out). The exact ones are built when a frame asks for them, and recorded for the next
  launch.
- The start-up variants are now linked with their materials right away, not once a frame traces them, and
  `RENDERING_NOT_READY_PIPELINE_PRECOMPILE` holds until that is done.
- A shader that no longer compiles is skipped without an error, and an unreadable file changes nothing.
- Path tracing is set up by the first frame that traces, as before: a player on a raster preset builds nothing.

## How it is checked

- Cloud: build with float and double `real_t`; the RT path on lavapipe with the settings forced on for a CPU device
  (small scene) to exercise the code; stills byte-identical with parts 1 and 2 on and off.
- PC: a cold and a warm launch of a PT bench with the precompile settings on and off, logging per frame whether the
  frame was traced, `RT_SHADER_COMPILATION`, and the frame time; the first fully traced frame index and the
  longest frame are the numbers. Driver cache cleared for the cold run (NVIDIA's shader cache folder and
  `user://vulkan`), as Unreal advises (`-clearPSODriverCache`).

## Results (cloud, lavapipe, 6 Dec)

Bench `docs/bench/pipeline_precompile`, 320x180, 4 shader materials, warm caches, with
`rendering/pathtracing/precompile/on_cpu_device` on so the new paths run on the CPU device:
- Stills: precompile and parallel builds on against both off, 64 spp: byte-identical (perf_gate 99 dB).
- With a 600-frame raster loading phase (`--load-frames=600`): with recorded variants the first path traced frame
  is traced (with pending custom-material surfaces); without them the first frames are drawn raster while the
  variant builds, as before.
- Times on lavapipe do not judge this: its compiles share the four CPU cores with its own rasteriser, so every
  configuration, old behaviour included, sometimes shows one 40 s frame when the linked pipeline is first traced.
  The PC run decides speed.
- Bug found and fixed on the way: with recorded variants precompiling, start-up also built the old GLSL guess
  synchronously on the render thread.

Raster passes (`--raster`, ubershaders forced on the CPU device, cold caches): with
`rendering/shader_compiler/precompile_extra_passes` off, 5 draws compiled their own pipeline (3 OIT, 2 refraction
peel); on, none did (the surface precompile count rose from 16 to 21), and the remaining waits were for precompiles
still in flight. Frames byte-identical on and off, and between the CPU path and the forced-ubershader path.

Canvas (`--raster`, six canvas shaders and one HDR SubViewport table loaded at start, first shown halfway, CPU
device with `PIPELINE_CPU_UBERSHADERS=1`, cold caches): 8 draws waited for a canvas pipeline with
`precompile_canvas_pipelines` off, none with it on. Frames byte-identical on, off and on the plain CPU path.

Found on the way, not fixed here (issue 445): on lavapipe `blend_oit` surfaces draw nothing. The accumulation target receives
their fragments but the revealage target never does (it keeps its clear value whatever the shader writes, blended
or not, R8 or R16F), so the resolve adds nothing. Pipelines are valid and the validation layer is silent; a PC frame
tells whether it is lavapipe's or ours.
Narrowed in the cloud: the compiled OIT fragment shader is right (SPIR-V: `oit_accum_buffer` at location 0 and
`oit_reveal_buffer` at location 1, both stored), and the accumulation's average colour is the panes' blue. With the
revealage target made RGBA16F like the accumulation (and a vec4 output) its writes land; as R8 or R16F with a float
or vec4 output they never do. That points at lavapipe's handling of a second colour target of another format, but
the composite still came out tinted in that test, so the PC frame decides.

## Shader compile time (6 Dec)

Cold start compiles every shader variant from GLSL: glslang to SPIR-V, then reflection and packing into the
driver's container, then the driver builds each pipeline. The shader cache (`user://shader_cache`) skips the
first two on later launches; the driver pipeline cache skips the third.

Measured on the cloud landscape bench (lavapipe, cold caches) with `SHADER_COMPILE_LOG=1`, which prints one
`SHADER_COMPILE` line per variant (glslang ms, binary ms, source and SPIR-V size) and one `SHADER_CONTAINER` line
(reflection ms, packing ms):
- 513 scene variants: glslang about 44 s and "binary" about 49 s of CPU time, spread over the worker threads.
  Reflection (spirv-reflect) was 97% of "binary". Under callgrind 59% of reflection was `FindNode`, a linear scan
  over every SPIR-V instruction for each id lookup, so reflection grew with the square of the shader's size.
- Driver pipeline builds: the two biggest materials dominate. The water surface (117 KB of shader code) takes
  20-50 s per pipeline on lavapipe and the terrain material (219 KB) up to 90 s; grass (69 KB) under 1 s. Those
  sizes are the materials' owners' to cut (specialization constants or per-feature defines), reported to them.
  `GALLIVM_PERF=nopt` (no LLVM optimisation in lavapipe) made it worse: 143 s for the water pipeline.

Both host-side costs were already fixed in vanilla Godot after our base, by Stuart Carnie: godotengine/godot#121835
(spirv-reflect id lookup table, O(1), also upstream in SPIRV-Reflect 059fdeb) and godotengine/godot#123319
(glslang preprocessor memcpy). Both picked. Results on the pipeline bench, same 299 variants, cold cache, two
runs each: binary 0.54-0.65 s to 0.14-0.15 s (scene variants 6x), glslang 2.50 s to 2.25 s. On the 56 dumped
scene SPIR-V files reflection went from 706 ms to 82 ms with byte-identical reflection output; raster frames are
byte-identical. Scaled to the landscape that is about 49 s to 8 s of CPU on a cold start (shader edits in the
editor gain the same per variant). The PC load-time lines in `pc-jobs/next-batch-raster-precompile.md` measure it on
the 4090 machine.

## Terrain material compile time (7 Dec)

The terrain material's colour pipeline was the landscape's slowest build after the water surface (up to 90 s on
lavapipe). A one-plane harness compiling the dumped material (`docs/bench/landscape --dump-ground-shader=PATH` writes
it) and removing one feature block at a time showed no single rarely used path: cliff relief, geology, erosion detail
and the layer overlays each cost 10 to 30 s, and all are live in the valley. What made them expensive was structural:
GPU compilers inline every call, and two finite-difference normals evaluated a large helper four times each, so it was
compiled four times over: `tm_rock_detail` (the 8 KB `tm_rd_height`) and `tm_cl_normal` (`tm_cl_disp`, beds, joints and
noise, called twice, so eight copies).

Both are now written as four-iteration loops: the same arithmetic in the same order, so a compiler that unrolls them
gets the old code back and one that keeps the loop compiles the helper once. They were first applied as replacements
on the generated code (`TM_COMPACT_LOOPS`); the terrain virtual texture work then wrote them, and the cliff relief's
second normal and ledge-shadow march, as single-call-site loops in the source itself, marked `[[dont_unroll]]` so
GPU compilers keep them too (docs/ideas/terrain-virtual-texture.md, "The ground shader's size"). Setting
`rendering/terrain/material/compact_shader_loops` (on) off drops the `[[dont_unroll]]` marks and leaves the loops to
the compiler.

Lavapipe, harness with flat soil and a 70 degree rock face, rock detail live: colour pipeline 48.7 s to 26.7 s, the
two depth pipelines 10.5 and 10.8 s to 3.9 and 6.2 s, first frame 100 s to 71 s, image byte-identical. On the dumped
valley material: 66 s to 34 s. Cliff relief needs the landscape's vertex data, which the harness lacks; its loop is
the same transform. Not changed: the face weathering's four rosette calls (inside `fragment()`, which the terrain VT
branch is rewriting) and `ground_deform_vertex`'s five ripple samples (shared ground code, another owner). The
4090's compile and frame time are in `pc-jobs/next-batch-raster-precompile.md` section 3.

## Cold start: link once (8 Dec)

The 7-8 Dec meadow PT logs on a cold build (new engine build, so the driver cache misses) spent about 2 min of
"rebuilt with" lines before PT was ready: variants 0x2007e19e (traced) and 0x2004019e (the standby that leaves no
feature out) were each rebuilt with 1, 10, 11 and 13 material hit groups (6.5-18.6 s each), then 0x2007619e (the scene
now held canopy wetness) built all 13 again (20 s). The rebuild with 11 groups compiled one new group and still took
6.5 s: the link itself compiled the raygen and miss shaders every time, as own stages of the final pipeline, while
only the hit groups came from cached libraries.

What #442 did: recorded variants precompile only the base pipeline (default hit group); materials then rebuild it as
they register. Nothing waited for the known materials, and the variant traced while the scene loaded was not the one
it ended with.

Established practice:
- Compile shaders as separate libraries/collections in parallel, reuse them across pipelines, and keep the final link
  cheap (NVIDIA, [Parallel Shader Compilation for Ray Tracing Pipeline States](https://developer.nvidia.com/blog/parallel-shader-compilation-ray-tracing-pipeline-states/);
  [Best Practices for Using NVIDIA RTX Ray Tracing (Updated)](https://developer.nvidia.com/blog/best-practices-for-using-nvidia-rtx-ray-tracing-updated/):
  collections for multithreaded compile, AddToStateObject to grow a state object incrementally). Vulkan's equivalent
  is VK_KHR_pipeline_library; VK_KHR_deferred_host_operations lets several threads join one pipeline build, which
  only helps where one build holds many shaders (ours are already one library per hit group, built in parallel).
- Unreal precaches PSOs from what the content will use (bundled caches, PSO precaching) and creates ray tracing
  pipelines without blocking, tracing with what is ready meanwhile
  ([PSO precaching](https://dev.epicgames.com/documentation/unreal-engine/pso-precaching-for-unreal-engine)). Its RT
  pipeline cache flags page did not render for us, so the details of its RT path are not verified here.

Changes (all on by default, each with an off switch, the image unchanged):
- **Raygen and miss as a cached library** (rendering/pathtracing/precompile/general_shader_library): the Vulkan driver
  builds them once per (shaders, specialization constants) as a library, like the hit groups, and the final pipeline
  links libraries only, so a rebuild for new materials compiles just those materials. Group order is unchanged (the
  first library's groups come first, as the link's own groups did).
- **Scene-feature prediction** (rendering/pathtracing/precompile/predict_scene_features): the BaseMaterial3D features
  the scene ended up using are written by name to RaytracingSPIRV/scene_features.txt. While the next launch loads,
  its variant keeps them compiled in, so the variant built is the one the scene ends with (the recorded one), not one
  per loading step. When every predicted feature arrives the prediction is the scene. Otherwise it settles once
  every material the last launch held has arrived (no held hit group slot left), none came for 5 s and 120 frames, and the predicted
  variant holds them all; then the variant follows the scene again (PT_PIPELINE settled line); 120 s cap.
- **Standby after the traced variant**: the variant that leaves nothing out is requested only once the traced variant
  holds every material that has arrived, so it no longer doubles each loading rebuild on the single build lane.
- **Timing split**: the PT_PIPELINE rebuilt line now reads
  `rebuilt <ms> ms groups <n> compiled <n> queued <ms> ms shaders <ms> ms pipeline <ms> ms` (lane wait, hit group
  SPIR-V and shader objects, then driver libraries and link), so the PC logs show compile against link.

Cloud check (lavapipe, bench `--materials=3 --stagger=15 --snow --spp=4`, 320x180):
- Prediction, second launch: one variant (0x2803f100) built and rebuilt as the three materials arrived, PT ready in
  24.9 s against 34.6 s without (which built 0x2803f900, rebuilt it twice, then built 0x2803f100 with all three groups
  when the snowy material arrived). Image within noise (PSNR 32.4 dB on against off, 30.5 dB off against off).
- Raygen/miss library: on lavapipe (Mesa 25.2.8) the frame comes out wrong when the raygen shader is linked from a
  library, so the setting is off on a CPU device unless rendering/pathtracing/precompile/on_cpu_device is on. Its speed
  and its image are checked on the PC (frame on against off, and the PT_PIPELINE pipeline ms of each rebuild).
- Validation also reports VUID-VkRayTracingPipelineCreateInfoKHR-pLibraryInfo-07999 for the empty hit group's library
  (no stages); it predates this change and is left for the PC run to judge.

PC follow-up (8 Dec, b61e6419 meadow PT 0.5, landscape bench runs with async_shader_compilation off, so each build
holds the frame): an unused 0x0 start-up guess (18 s), the standby variant (26 s), transient variants and 7 s relinks
made ~130 s of a 234 s start. Added: without async compilation the start-up build is the recorded variant (with the
predicted features kept in) instead of RT_FLAG_NONE, and no standby variant is built; the settle also needs 120 frames
since the last arrival (seconds alone pass in a few blocking frames). Cloud, async off, second launch: one variant,
ready 27.8 s against 137 s, image within noise.

Pipeline cache (same run: "Pipeline cache (1024 MiB) exceeds max_size_mb; no longer saving it"): a VkPipelineCache
has no eviction ([VK_KHR_pipeline_binary proposal](https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_pipeline_binary.html)
lists bounded, app-managed caching as its motivation) and its header names only the driver, so our file, carried
across engine builds, kept every build's pipelines until the cap and then saved nothing new. The file name now holds
the engine build (12 hex of the commit) and other builds' files for the same method and device are deleted at start;
library-only RT links (which compile nothing and whose key changes on every rebuild) no longer go through the cache.
Later option: VK_KHR_pipeline_binary for a bounded LRU cache of our own.

## Sample count swaps keep the hit groups (9 Dec)

On the 4090 (#432, d5117884, landscape valley) a shot that changed only the sample count (1 to 16 spp, variant
0x2007e18a to 0x2c07e18a) rebuilt the pipeline for 138.5 s. The landscape bench runs with
`rendering/pathtracing/async_shader_compilation=false`, so that build ran on the render thread
(`finalize_custom_shaders()` drains the lane inline), which is why no frame was drawn. It was not a lock.

Why it took that long: every hit stage was specialized on the whole `rt_flags`, sample mode bits included, and every
variant made its own hit group shaders. The driver's per hit group library cache is keyed on the shader and its
specialization constants, so all 19 custom hit groups compiled again.

- Hit stages are now specialized on `rt_flags & RT_HIT_STAGE_FLAGS_MASK` (the sample mode bits cleared). Only the ray
  generation shader reads them (`RT_GET_SAMPLE_MODE/COUNT`).
- Variants that compile a hit group or base shader from the same SPIR-V share one RD shader (counted, released with
  the bundle). With both, a sample count swap reuses every hit group library and compiles only raygen, miss and the
  link. This follows what `VK_KHR_pipeline_library` is for (compile hit groups once, link them into many pipelines);
  we found no newer engine talk on splitting specialization constants by stage.
- Separately, `RenderingDevice::update_pipeline_cache()` read the driver cache (`vkGetPipelineCacheData`) under the
  device's global lock, and the save serialized the whole cache under it too (upstream Godot does the same). Drivers
  synchronize a `VkPipelineCache` internally (Khronos, VK_EXT_pipeline_creation_cache_control: "the most common case of
  locks inside vkCreate*Pipelines is internal synchronization of the VkPipelineCache object"), so a long compile on
  another thread could hold every device call. The size check and the save now run on the save task under a lock of
  their own, at most once per half second.

## Pipelines across launches (14 Dec)

The 14 Dec 4090 run (build bc9ff6ff) spent 80-165 s per path traced launch in PT_PIPELINE builds, and a second
launch of the same build and scene (deer wood, O1 then O2) spent 80 s again: one 15-group rebuild read
`shaders 10 ms pipeline 24276 ms`. Raster pipelines were cold too: the valley's first launch waited 260 s on
PipelineCompilation tasks (terrain and Sea materials), the next launch 1.3 s.

Causes found:
- Library-only RT links skipped the pipeline cache (8 Dec, above), on the premise that such a link compiles nothing.
  It does real work: Mesa RADV builds the traversal shader and lowers inlined any-hit/intersection stages at link
  (radv_pipeline_rt.c, `traversal_needed = !library`), and keys the linked pipeline on its libraries' stage hashes
  (content, not handles), so a cached link can hit in the next process. NVIDIA does not document its key; the PC
  run measures it.
- Each build deleted every other build's cache file. The PC runs builds A, B and a Streamline build in turn on one
  project, so each launch of one wiped the others' caches.

Practice elsewhere: Unreal's automated perf tests run one process per map and get PSOs from precaching plus a
bundled PSO cache, so no test pays compile. VK_KHR_pipeline_binary (app-stored pipeline binaries, bounded and
evictable) is the Khronos route for app-managed caches; its proposal says nothing on linked RT pipelines, so it
waits until the cache route is measured.

Changes:
- rendering/pathtracing/precompile/cache_links (on): library-only links go through the pipeline cache.
- RT_LINK lines split each RT pipeline build into library time (with libraries built) and link time.
- One cache file per build, a new build's seeded from the newest other's. Replaced by the cache parts below.

PC check (first launch after a build, then a second): RT_LINK link ms on the second launch, PipelineCompilation
waits on the valley's first launch of a new build, and the "PSO cache:" line at exit (--verbose).

## Link once per scene load (14 Dec)

Run 1 on the 4090 (b929137b) still linked each variant several times while a scene loaded: a variant rebuilt with 1,
2, 10, 13 groups as the materials registered (8 Dec meadow: 1, 10, 11, 13), and each link of libraries costs 5-25 s
per variant on NVIDIA (PT_PIPELINE `pipeline` ms) and 6-9 s on lavapipe (RT_LINK lines, 14 Dec CI). PR 514's cache
makes a repeated link cheap only when exactly the same set is linked again; the intermediate sets differ launch to
launch with arrival timing.

Practice: D3D12 grows a state object incrementally (`AddToStateObject`), which NVIDIA's ray tracing best practices
recommend for streaming in hit groups; Vulkan has no equivalent, every `vkCreateRayTracingPipelinesKHR` with
libraries is a full link (Vulkan guide, ray tracing chapter; VK_EXT_pipeline_library_group_handles only keeps group
handles stable across links). Unreal precaches the PSOs content will use and creates them once off the render thread
(PSO precaching docs; Epic tech blog "Game engines and shader stuttering"). So: gather what is known, link once.

Change (rendering/pathtracing/precompile/recorded_hit_groups, on): next to the hit group slot file the renderer now
records each material's hit group source (RaytracingSPIRV/hit_group_entries.bin: the preprocessed vertex/fragment and
intersection code, uniform layout, texture uniforms and the flags that pick the hit group variant). At start-up the
slots the last launch held are filled from that record and marked ready, so the first rebuild of each variant links
the whole recorded set at once. When the material arrives and its entry matches the record exactly, it takes its slot
with no rebuild; an edited material gets a new slot (one rebuild, as before) and the stale slot stays unused until the
next launch rewrites the record. A first launch (no record) behaves as before. Logged once as
`PT_PIPELINE recorded hit groups: N of the last launch's materials built at start-up`. No timing heuristics: the
link set comes from what the scene used, not from waiting for arrivals (a hold-and-wait variant was tried and dropped).

Check: the PT_PIPELINE rebuilding count per variant on a second launch (cloud: grass bench twice; PC: run 3's meadow
launches), image unchanged.

## Valley cold-start draw waits (15 Dec)

Run 1 (b929137b) spent 260 s of the valley's first launch on main-thread pipeline waits. Split by cause:
- Sea, 22 + 19.6 s: water pipelines dropped from the material at load and rebuilt at the first draw. Fixed by PR 530.
- Landscape, 78 s at frame 78 inside `scenario_bake_material`: the terrain virtual texture's bake pass (draft PR 477,
  not on main). Its pipelines have to be precompiled with the terrain material's others in that PR.
- Two draw-time waits of 66.8 and 61.4 s in the first raster shot. Each was one high-priority PipelineCompilation
  added at the moment of the wait, with 82 low-priority compiles queued behind. In other words, a draw found a key that
  nothing had started. The second launch (run 2) did not wait, because the driver cache was warm.

The valley can't be reproduced on lavapipe with ubershaders. The terrain material's generated shader is 312,097
characters, each of its depth ubershader pipelines takes 18-20 s there, and the run is OOM-killed at about 9 GB
even with two workers. A small project does reproduce one class of miss: the boot splash's ring viewport renders
with 4x MSAA, and precompilation only assumes the project's `msaa_3d`, so its StandardMaterial3D colour pipelines
start at the draw (0.8 s each on lavapipe). Precompiling every scene surface for each sample count any viewport uses
was tried and dropped. The splash draws on frame 1, so its wait stays, and every valley surface (the terrain
included) would compile 4x MSAA variants no one draws.

To attribute the 4090's waits in run 3, `PIPELINE_STALL_LOG` lines now say whether the pipeline had been submitted
before the draw (`precompiled 0` is a miss, `precompiled 1` was still compiling). For a colour pass they also give
the framebuffer format that precompilation used (`precompile`) next to the draw's own and its sample count, plus the
material code's head and length for generated shaders (the path is empty for those). Pair them with PR 526's
`SLOW PIPELINE` lines (compile time per pipeline and material) to tell a miss from a pipeline that is simply too slow
to build.

## Shaders that change during play (24 Dec)

A walk through the valley froze once for 1.5 to 3 s (cloud, GPU work skipped), about 340 frames in. The sea leaves
features out of its shader until they are used; when shore foam first came near, `PhysXWaterSurface3D` wrote the wider
variant, and the main thread preprocessed and translated it (330-550 ms), then the next pass that updated materials
waited for its compile (550-1,570 ms). On a real GPU the driver's pipelines come on top: two water pipelines took about
20 s each on the 4090 (15 Dec, above). The world cache keeps the set of features for the next launch, so a player meets
it once per place and driver, but at the worst moment.

Precompilation never covered this: it starts when a mesh loads or an instance enters the tree, and here the material
of something already on screen changes. What others do:
- **Unreal** (PSO precaching, 5.9 documentation, read 22 Dec 2026): `r.PSOPrecache.ProxyCreationWhenPSOReady` holds a
  new primitive back, or draws it with the default material, until its pipelines are compiled. For a material that
  changes on a visible mesh, Epic's 2025 article names the plan we follow here: keep the previous material drawn while
  the new one compiles.
- **Godot 4.4+**: ubershaders cover settings that change; a new shader still stalls.

Built: `ShaderReplacement` (scene/resources), used by `ShaderMaterial.set_shader_when_ready()`,
`Shader.set_code_when_ready()` and the sea.
1. The new shader is preprocessed, translated and sent to compile on a worker. A shader's path traced code goes along
   (`shader_create_from_code()`): sent apart, it was translated on the render thread even for a threaded load.
2. `RenderingServer.shader_prepare_replacement()`: each frame, without waiting, the renderer looks whether the
   shader's variants are compiled, then starts every pipeline the old shader was drawn with (the same keys, specialised
   ones too, so no slower ubershader frames follow) and those its surfaces are precompiled with. In a path traced view
   it also translates the hit group on a worker and waits until the traced pipeline holds it: before, the surface left
   the picture until the rebuild landed.
3. When all of them are there, the owner is called on the main thread and switches. `set_code_when_ready()` hands the
   compiled data over (`shader_take_code()`), so every material of that shader changes in the same frame.
Until then the old shader draws, and `get_rendering_not_ready_reasons()` says so, so stills and loading screens wait.
Movie writing switches at once: each of its frames has to show what was asked for in it.

**Dropped while it compiles** (28 Dec). Freeing a shader waits for its compiles. When a change was asked for again before
the last one was ready, the main thread freed the half-made shader and waited: 2 to 3 s in the ship demo on an iPhone,
where the sea's constants changed on the way. Now `ShaderReplacement` keeps itself from `start()` until its shaders are
compiled, wanted or not, and only then lets go of them. A dropped shader's compile runs to its end in the background, as
it did before. It asks for no pipelines, unless it was dropped after they were asked for.

**The sky's tables** (28 Dec). A truly cold first start on the 4090 stood still for 4.7 and 2.1 s in the canvas renderer: the
first drawing of something offscreen waited for a pipeline that had been compiling for 7 and 3.5 s. In software, with
`PIPELINE_STALL_LOG=1`, the long one is the weather's sky visibility table (8.6 s of the 8.7), a canvas shader of 41,500
characters that `WeatherMap3D` draws into a texture. That these are the 4090's two is a guess from the renderer, the format
and the moment; the log now prints the shader's first line, so the next cold start names them.
- `WeatherMap3D` asks for the four tables' shaders through `ShaderReplacement` (Unreal's rule above: hold the new thing back
  until its pipelines are there). The sky has a way to draw without each table and uses it until then.
- "Ready" now covers canvas shaders too: `RendererCanvasRenderRD::is_shader_compiling()`.
- The two sky visibility textures share one shader, which compiled twice.
- A weather that stands still (paused, or its process mode off) takes no table up until it runs again.

Nothing stands in for the new shader's materials while it compiles: a hidden material on it was tried first, and the
pass that updates materials waited for the compile, the very freeze this is for (5.1 of 5.8 s in the test).

Translating holds a lock of its own now (`compiler_mutex`): it shared the one every pipeline lookup takes.

Nodes that change a drawn shader during play, from a search of every `set_shader()` and `set_code()` in modules/:

| Node | When | Now |
|---|---|---|
| `PhysXWaterSurface3D` | shore waves, detail, contact foam, flow or shore ground first used | prepared |
| `TreeGenerator` (all shared leaf shaders) | a fire first publishes its maps | prepared |
| `TerrainMaterial3D`, `WeatherSkyMaterial` | only when a setting or a layer changes | at once, as before |

Others make a shader the first time something appears. Nothing older is on screen there to keep, so they take the other
half of Unreal's rule: the new thing is held back until it is ready. `ShaderReplacement::add_for_mesh()` and
`RenderingServer.shader_prepare_for_mesh()` compile a shader for a mesh that is not drawn yet; the owner shows it when
told. Holding back is the last resort, so what can be foreseen is asked for earlier:

| First use | Asked for | Shown |
|---|---|---|
| Water's two underwater passes | at load when an earlier run went under this water (kept beside the shader features in the world cache), else once the camera is within 15 m of the water | when ready; a dive before that has clear water |
| Breakers' lips | when the first lips are built (on the GPU path: as soon as the node looks for them) | when ready |

A walk past a lake in the valley froze for 1.9 s (cloud, GPU work skipped) as the camera first came within 2 m of its
surface: 280 ms to read and translate the two shaders, 780 ms waiting for their compile.

Test: docs/bench/shader_replacement (raster, and `--pt`).

## What a player sees while hit shaders compile (24 Dec)

On a first launch, or after a driver update, a path traced view started as soon as its pipeline had raygen, miss and the
standard hit group, seconds in. The scene's own materials were linked after that, in one build that takes seconds to
minutes. Until then opaque ones showed a guessed look (_rt_infer_stand_in()), and those that discard or blend, so leaves,
grass, glass and water, were missing.

What others do:
- **Unreal** (PSO precaching, 5.x documentation, read 24 Dec 2026): a loading screen waits for
  `NumPrecompilesRemaining()`; in play a new object is not drawn until its pipelines are ready
  (`r.PSOPrecache.ProxyCreationWhenPSOReady`), or, by `ProxyCreationDelayStrategy`, drawn with the default material.
- **DirectX, Advanced Shader Delivery** (Microsoft, September 2026): compiled shaders come with the download. The page
  doesn't mention ray tracing pipelines.
- **RE ENGINE** (NVIDIA's interview with Capcom, 2026) traces with ray queries.
- Nothing was found on what other shipped path traced games do while their hit shaders compile. The articles on Indiana
  Jones and DOOM: The Dark Ages only say to keep hit shaders few and small.

A list shipped with the project (above) and `RENDERING_NOT_READY_*` cover a game with a loading screen. This is for the
rest: raster draws every material right, so it draws the view until the traced picture is whole.

| When | Drawn |
|---|---|
| A view's first frames, any material waits | raster, until none does |
| A quarter of the instances wait, or the view holds more than twice the instances it last showed whole (another scene) | raster, until none does |
| A few materials arrive during play | traced; the new ones as before, until their build lands |

- `RTMaterialHold` (render_raytracing_material_hold.h) decides, per view. A scene that never stops bringing materials is
  traced once those of the hold's first second are linked and less than a quarter wait.
- Materials used to be registered by the first traced frame, so a view drawn raster never learned of them.
  `RenderRaytracing::holds_for_materials()` registers them from the first frame on, and the build starts with all of them.
  Once whole, it walks the instances again only after a surface came whose hit shader nothing has asked for yet
  (`SceneShaderRaytracing::note_surface_material()`), so a swapped scene is raster from its first frame.
- A hit group that fails to compile or link is not waited for.
- While a view is held, its waiting instances count as `RENDER_INFO_RT_PENDING_SURFACES` and
  `RENDERING_NOT_READY_RT_PENDING_SURFACES` is set, so what waits for the traced picture (a loading screen, a capture)
  still does.
- After any frame that isn't traced, the next trace starts without last frame's reservoirs, caustics and transparents'
  light grid: they may be another scene's (`RenderRaytracing::forget_last_trace()`). The radiance cache and the lights'
  visibility forget by frames, so the frames drawn raster count for them too, and a cell that has forgotten drops the
  samples of the last trace as well. A hold shorter than that (32 frames, 256 for ray traced GI) keeps the old light and
  fades it, as any change of scene does.
- In a landscape almost nothing is left to compile on the way. Counted over 420 m with every library the pipeline asks
  for (`BERLENGA_RT_LIBRARY_LOG=1`, `BERLENGA_SKIP_GPU=2`): on a second launch 0, with small plants (14 materials) as with
  trees and rocks (27). On a first launch 1, an opaque ground, which has a stand-in's look meanwhile. So a stand-in for
  materials that cut out or blend isn't worth its guesses.
- Not with `async_shader_compilation` off (each build holds its frame) nor on a CPU device, which holds its first trace
  instead (below). `BERLENGA_PT_ASYNC_ON_CPU=1` treats a CPU device as a GPU, to test this without one.
- The log says "Path tracing: drawn raster meanwhile, N of M instances wait for their hit shaders." and "traced from here
  on".

Checked on lavapipe with a floor and an opaque, a cut-out and a blended material:

| | Before | Now |
|---|---|---|
| First launch, 39 s of hit shader compiles | the cut-out and the blended box missing, the opaque one pale | all three, raster, then all three traced |
| The scene swapped for one with two new materials | not run | raster from its first frame, traced when both are linked |
| One material arrives during play | traced | traced, never raster; it shows when linked (21 s) |
| A scene under red lamps swapped for one under blue lamps, light reuse on | pixels still lit red in the first three traced frames: 5, 8, 12 of 57,600 | 0, 0, 0 |

The cost: a first launch also compiles the raster pipelines of what is in view, and the light changes once, when the trace
takes over. Not timed on a GPU.

## Bounce hit groups shared across variants (22 Dec, 4090 runs: 18 rebuilds in one launch)

A path core switch (rendering/pathtracing/path_core) rebuilt every hit group's library: the camera's records were
specialized on the hit stages' bits only (RT_HIT_STAGE_FLAGS_MASK), but the bounce records (bounce_hit_groups) kept
the variant's whole flags, sample mode and path core included, which only ray generation reads. They now take the same
masked constant. Lavapipe, four custom materials, path core on: the path core variants built 0 hit-group libraries
(before: all of them again).

`BERLENGA_RT_LIBRARY_LOG=1` prints one RT_LIBRARY line per library the driver builds: time, SPIR-V hash of its stages,
shaders and specialization constants. Two launches' lines tell a changed shader (new hash) from a pipeline cache miss
(same hash, slow again). Open: on the 4090 the valley's second launch loaded a 236 MB cache holding the first launch's
libraries and still built 35 of 37 (112 s); in a lavapipe scene the hit groups' SPIR-V and constants are identical
across launches, so the PC log decides.

## Cache parts (24 Dec)

The one VkPipelineCache per build reached max_size_mb (1,025 MB on a development PC) and was then no longer saved, so
every later launch compiled whatever was new since. What filled it: a new build's file started as a copy of up to
half the limit from the build before, each build changes shaders, and a VkPipelineCache is never pruned. One build
alone is far from the limit: a cold launch of one large scene wrote 122 MB, a build that ran every scene 365 to 372 MB.
A game that is updated often would get there in time, the way the development PC did.

Practice elsewhere:
- **Vulkan spec** (https://docs.vulkan.org/spec/latest/chapters/pipelines.html#pipelines-cache): the cache is opaque.
  No call lists its entries, says which were hit, or removes one; merging only adds.
- **VK_KHR_pipeline_binary** (https://docs.vulkan.org/features/latest/features/proposals/VK_KHR_pipeline_binary.html): made for
  this, "an LRU pipeline cache with certain on-disk/memory bounds" kept by the application, one key per pipeline.
  Needs VK_KHR_maintenance5 and a driver that has it, so phones and older drivers would still need another way.
- **Mesa's disk cache** (src/util/disk_cache.c): one file per entry (or a database of many), evicts by last access.
- **Fortnite on Vulkan** (Epic and Samsung, https://developer.samsung.com/galaxy-gamedev/gamedev-blog/fortnite.html):
  keeps pipelines in an LRU, the least recently used go first.
- **Robust serialization** (https://zeux.io/2019/07/17/serializing-pipeline-cache/): own header with size, hash and driver,
  written to a temporary file and renamed.

Built: servers/rendering/pipeline_cache_store.h. One VkPipelineCache and one file per shader, keyed on a hash of its
SPIR-V (a ray tracing library: of its shaders; a linked pipeline: of its own stages and its libraries' keys, in order).
- Works on every Vulkan driver, and knows which parts a launch used: an index file keeps each part's last use.
- Over max_size_mb, the parts unused for the longest are deleted. What this launch used is never deleted.
- Builds share the directory: an unchanged shader has the same key, so kept_builds and seed_from_previous_build are gone.
- A part is only in memory from its shader's first pipeline to the next save, not the whole cache for the whole run.
- A save writes only the parts that grew, and a compile of minutes no longer holds up the save of the others.
- BERLENGA_RT_PIPELINE_CACHE=own is gone: ray tracing pipelines no longer share a cache object with other threads.

Not known until measured on NVIDIA: whether its driver reused anything between two shaders' entries of the one cache
(two links that share most libraries, say). Compare the RT_LINK link times of a cold launch before and after.

What the full cache cost on that PC (RTX 4090, path traced valley, 23 Dec): 54 hit group libraries took 82 s at the
start of every launch and one more, for a material that first showed late, 4.6 s in a timed frame (the bench builds on the
render thread, async_shader_compilation=false). A scene whose cache still fitted built 33 libraries in 18 ms.

## Hit shaders kept across launches and scene features (24 Dec)

On the 4090, one build, one scene, two launches: the second compiled the camera variant's hit groups again (39 of 41
libraries, 121 s), although the first had saved them and the base shaders did come from the cache. Later in the same
launch a leaf with canopy wetness came close: 24 hit groups again, 151 s. The bench compiles on the render thread
(async_shader_compilation=false), so both were stops; with the default a material stays out of the trace that long.

Two causes, both in what the code is keyed on:
- **The slot in the source.** The wavefront (path_core 2, off) sorts hits by hit group, so every material's closest hit
  was compiled with `#define RT_WF_SLOT n`. Slots are handed out in the order materials are met, which follows loading
  threads. Another order is other SPIR-V for the same material, and the pipeline cache is keyed on SPIR-V. The recording
  code and the slot are now compiled only for the wavefront's variant (`RT_WF_HITS`), which also takes them out of every
  other hit shader. This answers what "Bounce hit groups shared across variants" left open.
- **Bits nobody reads.** rt_flags is one specialization constant, and a hit group's library is cached by its value. Of
  the scene elision bits, a material's own closest hit reads a few; snow, ground, mud and canopy wetness are read by the
  base hit shader only. The driver now parses each ray tracing stage's SPIR-V when the shader is made
  (servers/rendering/spirv_constant_bits.h): which bits of each specialization constant it can depend on (an AND or a
  shift with a constant; any other use counts as all). The other bits are cleared before the libraries are keyed and
  compiled. The code can't differ: no instruction sees them. A hand-kept mask per stage (RT_HIT_STAGE_FLAGS_MASK) stays
  for what C++ shares, but no longer has to be right for speed.

Counted on lavapipe with five shader materials (BERLENGA_RT_LIBRARY_LOG=1), same pictures to the pixel:
- a leaf with canopy wetness appears: 12 libraries compiled before, 2 now (the base hit shader's, camera and bounce).
- the same materials met in the opposite order: 4 of the 5 materials' SPIR-V hashes changed before, none now.
Not timed on the 4090 yet.

A library is linked only into pipelines whose layout is defined identically (VUID-VkRayTracingPipelineCreateInfoKHR),
so the library's key now holds a hash of the layout: until now the differing flags kept variants apart by accident.

## What a CPU device compiles, and builds nobody uses (24 Dec)

A path traced landscape did not finish on a 16 GB machine without a GPU: the kernel ended it at 13.2 GB, while the driver
linked 14 materials' hit groups. The scene itself takes 10 to 11 GB of that.

Why the link is so large: Mesa's lavapipe has no ray tracing hardware to hand hit shaders to. It lowers a ray tracing
pipeline to one compute program with every shader of every group in it (src/gallium/frontends/lavapipe/
lvp_ray_tracing_pipeline.c) and compiles that with LLVM at the first dispatch, not when the pipeline is created. So a
pipeline that is traced once and then replaced costs a whole compile, and each new link compiles everything again.

What changed:
- On a CPU device with async compilation, nothing is traced until every material that has arrived is linked and none
  has arrived for six frames (holds_first_trace()): one program is compiled, not one per link. The held frames show the
  clear colour. They are not drawn raster meanwhile, or every material's raster pipelines were compiled as well.
- On any device with async compilation off, only the variant the current frame uses is rebuilt. The last frame's variant
  counted as in use for one frame more, so a scene start whose features had just changed rebuilt two variants, 141 to
  157 s each on a PC with an RTX 4090, one of them never traced.

## Shaders asked for while 3D is off (28 Dec)

A landscape made behind a loading screen (`Viewport.disable_3d`) froze for 31.5 s at its first 3D frame, on a machine with
an RTX 4090 and an empty driver cache. The refraction second layer waited for the water's depth pipeline
(PIPELINE_STALL_LOG: `precompiled 1`): asked for ahead, but in that same frame. The surfaces of instances ask for
their pipelines in `_update_dirty_geometry_pipelines()`, which only drawing a scene called. While nothing draws 3D
nothing was asked for, and `RENDERING_NOT_READY_PIPELINE_COMPILATION` was clear, so the loading screen ended at once.

What others do: Unreal asks when a component registers, whether or not it is drawn, and a loading screen waits for
`NumPrecompilesRemaining()` (PSO precaching, above). Godot 4.4 asks for a mesh's own materials when it is loaded, but
for an instance's (a material override) when it is first drawn.

Now `geometry_instances_prepare()` readies changed instances and has their pipelines compiled:
- once a frame, if no scene was drawn since the last one or a viewport with a camera has its 3D off;
- whenever a project asks `get_rendering_not_ready_reasons()`, before the answer. A loading screen that asks once, right
  after the scene was made, would else hear "ready" because nothing had been asked for.

For each viewport with a camera and 3D off it also asks for what `_render_scene()` would find that its frames need, as far
as settings and the materials there are tell (`_require_pipelines_of_undrawn_view()`): motion vectors (TAA or a temporal
upscaler), also in the prepass; the normals that SSR, SSAO, SSIL, SDFGI or a material reads; the triangle IDs beside them;
separate specular for a material that scatters light under its surface. A path traced view asks for none of the raster
effects' pipelines.

Still found only at the first drawn frame: lightmaps, VoxelGI, compositor effects, ray traced GI, XR's two views, and the
layer path tracing with Ray Reconstruction draws transparents into. So are the triangle IDs of a MultiMesh filled to 64 or
more instances after its surfaces were made. Mobile asks for the instances' pipelines, not for a viewport's.

Checked on lavapipe with cold caches (docs/bench/refraction_peel, `--loading`, `PIPELINE_CPU_UBERSHADERS=1`), the loading
screen ending at the first "ready". Longest wait of a draw for its pipeline in the first two frames:

| | Before | After |
|---|---|---|
| No anti-aliasing | 859 ms | none |
| TAA | 2,094 ms | none |
| FSR 2 | 1,218 ms | none |
| SSAO, with a MultiMesh of 200 | 764 ms | none |
| The same with FSR 2 | not run | none |

The still is the same to the byte with and without SSAO, and in Mobile. With TAA it differs less than two runs of the same
build do. The 31.5 s case has not been timed again on the 4090 yet.

## Reading a shader's text (28 Dec)

A first start of the valley on the 4090 spent 12.7 s in `shader_set_code` and 12.2 s in `shader_set_code_rt`, 101 calls
each, on the main thread: about 120 ms per call. This part runs on every start, cold or warm, because no cache holds the
text's parse. (31 of the calls were one ground shader being written again and again, fixed separately.) A sampling
profile of the 430,000 character ground shader showed where the time went, and none of it was the language itself:

- Each identifier was built one character at a time, then compared with every keyword in turn. Now it is cut out in one
  piece and looked up in a hash table.
- The parser peeks and steps back, and read most tokens twice or more. The last four tokens are kept.
- Each function call compared its name with all built-in overloads, twice. The first overload now comes from a hash table,
  and a name that isn't built in skips the search.

Samples in the text compiler, 25 compiles, twice each: 1,068 before, 554 after. Checked by damaging real shaders in 1,500
seeded ways: every message and line number is the same as before. The compiled shaders of the crowds scene and the ground
have the same cache keys (303 files). What is left is mostly string building in `_dump_node_code`, and the second
compile for the `RT` text, which also runs when nothing is path traced, because each surface asks for its result.

## Settings changed while the game runs (29 Dec)

Mobile only. MSAA, a first compositor effect, glow, ambient occlusion or another 3D scale change the framebuffers a view
draws into, and with them the pipeline of every surface. The first frame after such a change waited for all of them.

The usual answer is to have a pipeline before it is drawn with: Unreal's PSO precaching skips or delays a draw whose
pipeline still compiles, Unity's graphics state collections warm a recorded list up behind a loading screen. Here the
whole view waits, not single draws: it keeps the settings it has until the new ones' pipelines are there.

- `RenderForwardMobile` holds what a view drew with last (`Drawn`) against what its settings ask for (`needs_with()`), both
  as `GlobalPipelineData`, the same description that precompilation works from.
- What is missing is compiled at low priority, the surfaces in view first, then those of the rest of the world
  (`_view_pipelines_ready()`). The view switches when all in view is ready, and up to 3 s later while the rest compiles: a
  turn of the camera would else show it.
- New effects are left out meanwhile. A compositor effect is not called, and
  `RenderingServer.get_rendering_not_ready_reasons()` reports pipelines compiling.
- MSAA and the scaling mode decide the view's textures, so `RendererViewport` keeps the old buffers and tries again each
  frame (`RenderSceneBuffers::is_ready_for()`).
- A setting taken back before it was ready is never drawn.
- Switched at once, as before: a viewport drawn once, a run with a fixed frame rate (`--fixed-fps`, `--write-movie`), a
  view whose first frame this is, and a change of size.

One miss came up on the way: MSAA with a resolved depth buffer and no shading rate image (depth of field, a material that
reads the depth) has a framebuffer format of its own, which was never precompiled (`PIPELINE_VRS_NONE_DEPTH_RESOLVE`).

Checked with docs/bench/settings_no_freeze on lavapipe with a warm driver cache, 60 materials. Longest frame, in ms:

| Change | Before | After |
|---|---|---|
| MSAA | 6,070 | 236 |
| A compositor effect | 6,632 | 296 |
| Glow | 6,107 | 239 |
| Ambient occlusion | 6,645 | 317 |
| 3D scale 0.5 | not run | 239 |
| MSAA, effect, glow and ambient occlusion at once | not run | 326 |

The new setting shows after about 15 s here, against 9 to 11 s when the frame waited. The picture afterwards is the same to
the pixel as in a launch that had the setting from its first frame. What is left is the effects' own few pipelines. Not
timed on a phone yet.

Forward+ still waits when MSAA changes (10 s in the same test). The other changes cost it nothing there.
