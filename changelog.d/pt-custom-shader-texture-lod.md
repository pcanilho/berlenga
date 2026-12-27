### Added
- Path tracing: custom shader (ShaderMaterial) `texture()` calls read the mip level of the hit's ray cone, as raster reads it from screen derivatives, instead of the full-resolution level at every distance. The coordinate is traced back to `UV`/`UV2` through uniform scales, `fract()` and `mod()`; other coordinates keep the full-resolution level. Setting `rendering/pathtracing/custom_shader_texture_lod` (on). Texture Mip debug view covers custom shaders. From NVIDIA's path tracer branch, driven by Berlenga's anisotropic cones. Off by default.

### Fixed
- Path tracing: textures (built-in and custom materials) no longer read about one mip level blurrier than raster. Each sample is jittered over its pixel, so a full-pixel ray cone footprint filtered twice; texture lookups now take half the cone's footprint (RTXPT's default -1 texture LOD bias). Procedural detail filtering and geometry levels keep the full footprint.
