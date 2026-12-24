### Fixed

- MultiMesh copies culled on the GPU choose their level of detail by the mesh's own box, not by the custom AABB that holds its largest motion: field plants within some 25 m of the camera drew every triangle.
