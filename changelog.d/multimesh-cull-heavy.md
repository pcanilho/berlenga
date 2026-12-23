### Changed

- Forward+ culls a MultiMesh of fewer than 64 instances per instance on the GPU too when it would draw many triangles (`rendering/gpu_driven/multimesh_culling_min_triangles`, 4096), with level of detail and occlusion per instance: groves and other heavy plants placed in small cells no longer draw every instance at the cell's nearest level of detail (#PRNUM).
