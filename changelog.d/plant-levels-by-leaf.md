### Changed

- Each leaf, petal and seed of a generated plant gets simpler with distance by its own error, not when the plant's worst one allows it.
- A large MultiMesh the camera stands in uses the eight levels of detail that save the most triangles, not the first eight, so its far copies are no longer drawn too finely. Forward+, Mobile and the sun's shadow cascades.
- Generated plants no longer store the triangles without area at the pointed ends of their leaves and petals: a sixth of the triangles of the full meshes.
