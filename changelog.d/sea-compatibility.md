### Fixed
- `PhysXWaterSurface3D` draws in the Compatibility renderer again: its shader asked for more textures than OpenGL allows and didn't link. It has its shore waves, foam and reflections there, and no wind waves, which need compute shaders (#1184).
- Compatibility: a material with more than five textures no longer shares texture units with the renderer's own on devices with 16 of them.
- `PhysXWaterSurface3D.sample_height()` no longer gives NaN before the first wave heights are read back, nor where compute shaders are missing (Compatibility, headless runs), where nothing floated.
