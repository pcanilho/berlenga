### Fixed
- Shader baker: Metal shaders baked by a Linux or Windows editor have the workaround for M1-class GPUs that Apple's own builds have. Without it they can hang with MSAA.
- Shader baker: an Intel Mac editor bakes the GPU culling and wind shaders that iPhones and newer GPUs look for, which its own graphics card can't run.
