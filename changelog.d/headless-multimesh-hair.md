### Fixed
- Headless: freeing a MultiMesh now lets go of the instances that draw it, as the real renderers do. Before, those instances asked for the freed MultiMesh on every update and filled the log with `Parameter "multimesh" is null`.
- PhysXHair3D no longer logs an error for each groom in headless runs (servers, tests), and warns once instead of erroring where the renderer has no compute.
- Headless: creating meshes, multimeshes, materials, shaders and textures from several loading threads at once can no longer hand the same RID to two of them (the dummy renderer's owners were not thread safe).
