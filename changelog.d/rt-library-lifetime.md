### Fixed
- Path tracing: a ray tracing pipeline library is kept until the last pipeline linked from it is freed, as Vulkan requires, instead of going with its shader.
- `BERLENGA_TLAS_CPU_STATS`: the gather and multimesh times (and the total) are measured again, instead of printing about 3e14 ms.
- Vulkan: when an acceleration structure cannot get its memory (out of device memory), creating it fails cleanly instead of leaving a structure with no storage that crashed the driver when built.

### Changed
- `RD_MEMORY_REPORT` category lines say how many pipelines are still compiling, and `tools/vram_gate.py` no longer counts memory that rises while they land as growth.
