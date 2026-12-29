### Fixed
- TerrainDataMap3D: `bake_climate()` in play replaced the climate while plant and grass workers could still read it, and rock workers its precipitation. New signal `climate_applying`, emitted just before; streamed plants are placed again for the new climate.
