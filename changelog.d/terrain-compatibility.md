### Fixed

- TerrainMaterial3D links on the Compatibility renderer: systems past OpenGL ES 3.0's five material texture units compile out there (climate, geology and cliffs stay).
- TerrainMaterial3D with far_blend off failed to compile.
- Compatibility: meshes without custom arrays read CUSTOM0-3 as zero, as on the other renderers (was 0, 0, 0, 1).
