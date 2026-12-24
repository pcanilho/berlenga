### Fixed

- Fields of small stones drew far more triangles than their size on screen calls for: a MultiMesh of copies smaller than its mesh ([member MultiMeshInstance3D.lod_record_scale] under 1) kept every copy at the nearest one's level of detail when the GPU picks levels per copy.
