### Fixed
- Path tracing: with `rendering/pathtracing/async_shader_compilation` off, a scene start no longer rebuilds the pipeline variant it has just replaced, which could hold the first picture for minutes.
- Path tracing on a software (CPU) Vulkan device: the first frame is traced once its materials are linked, so the driver compiles one large program instead of several.
