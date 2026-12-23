### Changed

- Dynamic resolution on Mobile now works with MSAA, FXAA, glow, SDFGI, and shaders that read the screen or depth texture (water, glass), so phone heat scaling lowers the resolution in those scenes too. Glow keeps its size on screen while the scale moves. SMAA, depth of field, compositor effects and VR still hold the full size.
- Mobile in VR culls large MultiMeshes per instance, with per-instance detail levels and visibility ranges, as single views do.

### Fixed

- Mobile SSAO under dynamic resolution is read from the part of the buffer that was drawn, no longer shifted.
- Lamp shadows (Forward+ and Mobile): plants and other MultiMesh instances with a visibility range that were out of range when a lamp's shadow map was drawn now cast in it once the camera comes near, instead of staying without a shadow. Of a plant's near and far forms only the one in range casts, also after the camera has moved.
- Mobile: per-instance MultiMesh culling needs 7 storage buffers per shader stage instead of 18, and a GPU that allows fewer draws every instance instead of failing.
- Mobile: the first shadow layers kept for a lamp or the sun no longer compile their casters' pipelines while drawing, a hitch about 90 frames after a scene appears.
- Dynamic resolution (Forward+ and Mobile): a shader that reads the screen or depth texture in `vertex()` reads the right place.
- Forward+: a material that reads the screen texture in `vertex()` compiles again; it drew nothing.
