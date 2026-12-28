### Changed
- Vulkan: the code of shaders with specialization constants is kept packed (SMOL-V and Zstandard, as in the shader cache) between pipelines, where its SPIR-V stayed in memory.
