### Changed

- Vegetation: how far a plant can bend is worked out when its mesh is made and saved with it. Plants streaming in no longer read their meshes back from the GPU, which stopped a frame for each one.
- Grass: checking a field for wind damage skips standing grass in light wind. Weather: wetting the ground along a shore walks only the wet band.
