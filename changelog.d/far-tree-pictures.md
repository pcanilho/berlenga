### Changed

- `VegetationField3D.far_trees`: a generated tree past the streamed range is drawn from a picture of its own leaves and twigs, no longer of its rounded crown hull. One picture serves every season: its leaves turn and fall in the shader. Baked on a worker thread once and kept in the world cache.
