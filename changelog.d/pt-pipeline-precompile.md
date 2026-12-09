### Added
- Path tracing: the pipelines a project traced are recorded and built during the next launch's first frames, so the first traced frame is traced instead of drawn raster while they compile (rendering/pathtracing/precompile/recorded_variants, on; RenderingServer.RENDERING_NOT_READY_PIPELINE_PRECOMPILE while they build) (#442).
- Path tracing: new materials' hit groups compile in parallel, so they are traced sooner after they appear (rendering/pathtracing/precompile/parallel_hit_groups, on) (#442).
- Raster: surfaces also precompile the pipelines of the OIT pass, the refraction second layer and the path-traced transparency layer, and blend_oit shaders compile when such a material loads, so these passes no longer stall the first frame that draws them (rendering/shader_compiler/precompile_extra_passes, on) (#442).
- 2D: canvas shaders compile their pipelines in the background before their first draw, for every target format and draw kind already in use, so a menu, HUD element or SubViewport bake no longer hitches when first shown (rendering/shader_compiler/precompile_canvas_pipelines, on) (#442).

### Changed
- Shaders: cold shader compiles are faster, with SPIR-V reflection about 6x faster on large scene shaders and glslang about 10% faster (from upstream Godot) (#442).
- Terrain: TerrainMaterial3D's repeated height evaluations for its rock detail and cliff relief normals compile as loops, so its pipelines build in about half the time on software drivers, with an identical image (rendering/terrain/material/compact_shader_loops, on) (#442).
- Path tracing: a rebuild for newly loaded materials compiles only those materials and links, instead of compiling the ray generation shader again each time (rendering/pathtracing/precompile/general_shader_library, on).
- Path tracing: while a scene loads, its pipeline keeps compiled in the material features the last launch's scene used, so it builds the pipeline the scene ends with once instead of one per loading step (rendering/pathtracing/precompile/predict_scene_features, on).
- Shaders: shaders that use buffer device addresses (GL_EXT_buffer_reference) are now specialized by re-spirv like the others, instead of failing to parse and printing "SPIR-V Parsing error" or "OpTypeForwardPointer is not supported yet" for each pipeline.
- Rendering: the pipeline cache file is kept per engine build, and other builds' files are deleted, so pipelines of earlier builds no longer fill it to its size limit, after which nothing new was saved.
- Shaders: mesh and task shader stages and ray queries, which re-spirv cannot specialize, are recognised before parsing and left to the driver with one notice per instruction instead of one per shader. Each pipeline no longer parses its shader's stages again.
