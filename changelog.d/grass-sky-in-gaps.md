### Fixed

- Raster grass no longer takes almost the whole sky in the gaps between near blades: an undercoat counts the taller sward's leaves above it, and the ground under the sward sees the sky through every layer (`grass_ground_ao()`, also in TerrainMaterial3D). Far swards are unchanged.
