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

## Established methods

- **A list from a play-through, shipped with the game**: Unreal's bundled PSO caches (`-logPSO`), Unity 6's
  `GraphicsStateCollection`, Microsoft's Advanced Shader Delivery. Links and the path tracing twin of this list are in
  [pipeline-precompilation.md](pipeline-precompilation.md), "A list shipped with the project".
- **Shaders cooked with the target's settings**: Unreal cooks per shader platform with that platform's device
  configuration, and Unity compiles per build target and quality tier. The editor's own values never reach the build.

## Design

- `--record-shaders` adds every shader source a launch uses to `rendering/shader_compiler/shader_cache/project_list`
  (`res://shaders.bin`), merged with what is there and sorted. Source, not binaries: the list serves every platform and
  survives an engine update. A shader that no longer compiles is left out of the bake. The file isn't exported.
- The baker makes the listed shaders first, so what comes with them (an `instance_state()` pass, a sky's compute pass)
  is baked as well.
- `ShaderRD::setting_define()` writes a define that follows a project setting, on a line that also names the setting. The
  baker asks for the preset's values (`EditorExportPreset::get_project_setting()`, feature overrides included) and swaps
  those lines in the source and in both cache keys. A new setting that becomes a define must go through it.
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
- A mesh that loads before its world has drawn compiles for the views in the main viewport's format.
- Methods: Unreal's PSO precaching counts precached pipelines against used ones (`stat PSOPrecache`,
  [5.9 docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/pso-precaching-for-unreal-engine)), and Epic
  names the ones nobody uses as its cost: 30,000 compiled for 10,000 used in a Fortnite match (link in
  pipeline-precompilation.md). No engine was found that documents this split per world.

`docs/bench/mobile_loading`, exported, driver cache empty, two launches each:

| | before | after |
| --- | --- | --- |
| Pipelines built for surfaces before the world's first frame | 67 | 38 |
| World's first frame, from launch | 37.0 and 37.2 s | 30.9 and 32.3 s |
| Processor time of the launch | 243 and 238 s | 131 and 133 s |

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
