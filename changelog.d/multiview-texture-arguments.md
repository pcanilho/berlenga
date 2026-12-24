### Added
- Shaders can pass screen, depth and normal-roughness textures to their own functions with XR on. `textureSize()` of these gives their size there too.
### Fixed
- XR: water draws for both eyes on Forward+ and Mobile (#898).
- Path tracing: materials that read the normal-roughness texture compile.
- Compatibility: a screen texture read inside a shader's own function gets the same brightness as one read in `fragment()`.
- Compatibility: materials that read the screen or depth texture show the scene in VR instead of black.
- Compatibility: glow, SSAO, colour adjustments and render scale work in VR. Each left both eyes black.
