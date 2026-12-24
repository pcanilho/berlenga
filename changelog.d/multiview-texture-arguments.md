### Added
- Shaders can pass screen, depth and normal-roughness textures to their own functions with XR on. `textureSize()` of these gives their size there too.
### Fixed
- XR: water compiles for both eyes on every renderer (#898).
- Path tracing: materials that read the normal-roughness texture compile.
