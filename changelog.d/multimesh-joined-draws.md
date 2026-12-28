### Changed
- MultiMeshes drawn at several levels of detail send all of them in one indirect call instead of one each, from one index buffer, which saves processor time in scenes with many plants (`rendering/gpu_driven/multimesh_joined_draws`, on; Vulkan).
