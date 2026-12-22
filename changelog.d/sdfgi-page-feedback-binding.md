### Fixed
- SDFGI: the voxelisation pass's uniform set provides the terrain virtual texture's page feedback binding again, so SDFGI scenes no longer fail to build it ("Binding (47), set (1) not provided") and voxelise nothing; depth-only passes bind an unused feedback buffer, which also keeps them from being ordered after the colour pass.
