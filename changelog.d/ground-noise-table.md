### Changed

- Terrain: the ground's noise and the scree's loose stones take their random values from one 2 MB table instead of a hash (`rendering/terrain/material/noise_from_table`, on). Stones and patterns lie differently, with the same look. Compatibility keeps the hash.
- Terrain: the noise of the cliffs' relief, terracettes and bare patches hashes its eight corners together, about a fifth of the operations for the same values.
- Terrain: the cliffs' relief skips the noise that can't change it at a point (a third of the calls), in the ground's shader and in Landscape3D.
