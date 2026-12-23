### Added

- Spatial shaders: the `ASSEMBLY_PART_MATRIX` vertex built-in, a mesh part's own transform in its owner's space (identity elsewhere), so part shaders need no matrix inverse per vertex. PlantGenerator's instanced twigs and TreeGenerator's bark use it.
