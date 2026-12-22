### Fixed
- Path tracing: a ray tracing pipeline library is kept until the last pipeline linked from it is freed, as Vulkan requires, instead of going with its shader.

### Changed
- `RD_MEMORY_REPORT` category lines say how many pipelines are still compiling, and `tools/vram_gate.py` no longer counts memory that rises while they land as growth.
