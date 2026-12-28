### Added
- `--record-shaders` adds the shaders a play-through uses to the project's list (`rendering/shader_compiler/shader_cache/project_list`), and the exporter's shader baker compiles that list too. It covers shaders written at run time, such as those of terrain, grass and skies, which players' devices compiled before. The option also records path tracing pipelines.

### Fixed
- The shader baker compiles with the export preset's project settings, not the editor's. Shaders baked on a PC never fitted a phone, which has its own defaults for sky reflections and diffuse shading, so the phone compiled them all again.
