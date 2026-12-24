### Fixed
- VegetationField3D: the far shell is built on worker threads as the camera moves, no longer in the frame.
- TerrainDataMap3D: a new bake no longer replaces the data while plants still being placed on workers read it (`bake_applying`).
- WorldContracts: a ground that leaves while plants are being placed no longer changes the list their workers read.
