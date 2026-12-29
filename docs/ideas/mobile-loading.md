# Loading time on phones: shaders ready in the export

A first launch on the Mobile renderer compiles its shaders and builds its pipelines on the phone. The exporter's shader
baker is meant to take the first half away. It did not, for two reasons.

## What was wrong (24 Dec, software rendering)

`docs/bench/mobile_loading`: a small game's world (a Landscape3D with page baked materials, a grass field, trees saved
as resources), exported with `shader_baker/enabled`, launched with an empty user folder. `SHADER_COMPILE_LOG=1` counts
what the device compiles.

| Shader variants compiled from source on a first launch | before | after |
| --- | --- | --- |
| Export run with the PC's settings | about 70 | 0 |
| Export run with a phone's settings (`mobile` feature) | 170, every one | 0 |

1. **Shaders that code writes.** The baker finds the materials saved in the project. TerrainMaterial3D, GrassField3D, the
   sky and a game's own scripts write theirs at run time.
2. **The wrong settings.** Some project settings are defines in the shaders, and part of their cache key. The baker
   compiled with the editor's values. A phone has its own defaults for `texture_array_reflections` (one layer) and
   `force_lambert_over_burley`, so no scene shader baked on a PC was ever found on a phone.

## On by default, and not silent (24 Dec)

The first run on a real mid-range phone (Samsung A35, `examples/ship_harbour`) took 85 s to its first picture. The app had
been exported as most build servers do it: `--headless`, no `shader_baker/enabled` in the preset. The option was off by
default, and a headless editor skips the baker without a word, since the renderers' shaders only exist while one runs.

- `shader_baker/enabled` is on for new presets and for presets that don't name it.
- The export warns when nothing could be baked (headless or Compatibility editor, or a rendering driver the exporting
  machine can't make shaders for) and when the editor runs another renderer than the target's.

What a first launch of the ship demo compiles, exported for Mobile with an engine without PhysX (its cloth and smoke are
missing), first 12 frames in software rendering (`SHADER_COMPILE_LOG=1`):

| Export | Shader variants compiled | Pack |
| --- | --- | --- |
| Headless | 269 | 0.25 MB |
| Baked by an editor running Forward+ | 130 | 5.1 MB |
| Baked by an editor running Mobile | 32 | 4.9 MB |
| The same after `--record-shaders` | 0 | 6.0 MB |

The whole export took 16 to 22 s on four cores, 4 s without baking. A build server without a GPU runs the export in `xvfb-run` with lavapipe
(`mesa-vulkan-drivers`).

## Established methods

- **A list from a play-through, shipped with the game**: Unreal's bundled PSO caches (`-logPSO`), Unity 6's
  `GraphicsStateCollection`, Microsoft's Advanced Shader Delivery. Links and the path tracing twin of this list are in
  [pipeline-precompilation.md](pipeline-precompilation.md), "A list shipped with the project".
- **Shaders cooked with the target's settings**: Unreal cooks per shader platform with that platform's device
  configuration, and Unity compiles per build target and quality tier. The editor's own values never reach the build.

## Design

- `RenderingServer.get_compiled_shaders()` names what a launch compiled itself: print it on a device to see what its export
  misses. The size of a material's own code tells a generated sea from a simple wall.
- `--record-shaders` adds every shader source a launch uses to `rendering/shader_compiler/shader_cache/project_list`
  (`res://shaders.bin`), merged with what is there and sorted. Source, not binaries: the list serves every platform. An
  engine update can change the shaders that the engine writes, and the list then misses those: record it again. A shader that no longer compiles is left out of the bake. The file isn't exported.
- `--record-shaders-for ios` (or `android`, or any feature tags) records on a computer with that platform's project
  settings. Nodes write some settings into their shader's code, and a phone's `.mobile` value then gives other code: a list
  recorded on Linux without it missed 14 of the harbour demo's water shaders (28 Dec).
- The baker makes the listed shaders first, so what comes with them (an `instance_state()` pass, a sky's compute pass)
  is baked as well.
- `ShaderRD::setting_define()` writes a define that follows a project setting, on a line that also names the setting. The
  baker asks for the preset's values (`EditorExportPreset::get_project_setting()`, feature overrides included) and swaps
  those lines in the source and in both cache keys. A new setting that becomes a define must go through it.
- An export that has baked shaders but not all it uses says so once, with a warning. Found with this bench: its list was a
  few hours older than the engine, 10 shaders had changed or were new, and each launch with an empty cache compiled 72 variants
  without a word. Recorded again: none, and no warning.
- Nothing changes for a launch: the lines hold the same defines as before, and a comment.

## Pipelines only for the formats a world draws with (24 Dec)

A pipeline belongs to a render target's format. Godot 4.4 keeps one list of what views need, for all of them, and
compiles every surface for each combination in it. The bench world's first frame, by pipeline (software rendering):

| Color format | Whose | Built | Drawn with |
| --- | --- | --- | --- |
| The screen's | the world | 18 | 13 |
| With alpha | the animated boot splash, 322x322 | 18 | 0 |
| HDR | a helper texture of 96x96 | 15 | 2 |

Those two rows were about half of all the time spent building pipelines.

- Now each world (scenario) keeps the color passes its own views have drawn with, as exact combinations of format,
  post-process subpass and rate image, and only its own surfaces compile for them. Lightmaps, reflection probes, stereo,
  the depth prepass and skin are per world too. Shadow formats and page bakes stay shared.
- The samples are the view's own too (24 Dec). They were the project's `msaa_3d` and `msaa_2d`: with 4x MSAA in the project,
  small views without it drew with pipelines nobody had prepared (`pipeline_formats`: 27 waited for), and so did the whole
  world after a game changed its viewport's MSAA (17 waited for). Now none waits in either.
- A mesh that loads before anything has drawn it, or into a world that no view has drawn, compiles for all that the
  views in the main viewport's format need: their color passes, depth prepass, skin, lightmaps and stereo.
  Where such views differ in samples, the frame's largest decides, not a map or a portrait in a corner.
- Methods: Unreal's PSO precaching counts precached pipelines against used ones (`stat PSOPrecache`,
  [5.9 docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)), and Epic
  names the ones nobody uses as its cost: 30,000 compiled for 10,000 used in a Fortnite match (link in
  pipeline-precompilation.md). No engine was found that documents this split per world.

`docs/bench/mobile_loading`, exported, software rendering on four cores, two launches each:

| | before | after |
| --- | --- | --- |
| Pipelines built for surfaces before the world's first frame | 67 | 38 |
| First launch, every cache empty: processor time | 375 and 406 s | 268 and 237 s |
| First launch: world's first frame, from launch | 135 and 143 s | 145 and 131 s |
| Second launch, caches full: processor time | 285 and 262 s | 133 and 148 s |
| Second launch: world's first frame, from launch | 47 and 44 s | 35 and 43 s |

So it is a third to a half less work, but on a first launch here the wait is no shorter. The main thread's stack,
sampled every 10 s of such a launch, says why: about 30 s are the engine waiting for pipelines, and then over 100 s are
one `vkQueueSubmit()`: the software driver generates most of its machine code when a pipeline first draws. A phone's
driver does that when the pipeline is made, so this time can't stand for a phone's; the count of pipelines can. The
longest single step is the world's first frame (121 to 134 s of a first launch, 29 to 39 s of a second).
Empty means the driver's own cache too (`MESA_SHADER_CACHE_DIR` set to a new
folder), which outlives the project's user folder.

`docs/bench/pipeline_formats` checks it, and that a view, probe or material that comes in later makes no draw wait.

## What it does not cover

- **The device's own limits** that are defines: 12 storage buffers per stage (`instance_state()`), 13 with fragment writes
  (page feedback), the float format of light maps. The baker assumes the exporting PC's. Current phones have all three; a
  phone without one compiles its scene shaders itself, as every phone did before.
- **Pipelines.** The driver still turns SPIR-V into machine code. In software rendering that is nearly all of the
  loading time, so the total did not change measurably here: world's first frame 125 and 157 s before, 139 and 159 s
  after (driver cache off, the machine slowed down over the four runs). The compiles saved were 18 s of processor time
  over the worker threads. A phone's own numbers are still to be measured.

## Repeat it

See the header of `docs/bench/mobile_loading/main.gd`. `custom_features="mobile"` in the preset gives a PC run a phone's
settings, in the export and at run time.
