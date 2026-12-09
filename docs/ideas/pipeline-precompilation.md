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

Both are now written as four-iteration loops (`TerrainMaterial3D::get_shader_code`, `TM_COMPACT_LOOPS`): the same
arithmetic in the same order, so a compiler that unrolls them gets the old code back and one that keeps the loop
compiles the helper once. They are applied as replacements on the generated code, so the straight-line source stays
readable; if an edit stops a pattern matching, a warning says so and that part compiles as written. Setting
`rendering/terrain/material/compact_shader_loops` (on) turns it off.

Lavapipe, harness with flat soil and a 70 degree rock face, rock detail live: colour pipeline 48.7 s to 26.7 s, the
two depth pipelines 10.5 and 10.8 s to 3.9 and 6.2 s, first frame 100 s to 71 s, image byte-identical. On the dumped
valley material: 66 s to 34 s. Cliff relief needs the landscape's vertex data, which the harness lacks; its loop is
the same transform. Not changed: the face weathering's four rosette calls (inside `fragment()`, which the terrain VT
branch is rewriting) and `ground_deform_vertex`'s five ripple samples (shared ground code, another owner). The
4090's compile and frame time are in `pc-jobs/next-batch-raster-precompile.md` section 3.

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
