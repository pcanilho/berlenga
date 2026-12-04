### Fixed
- Path tracing on Vulkan: ray tracing pipelines get real shader modules again. Since the deferred raster modules, a raygen, hit or miss stage with specialization constants had none, so the GPU could hang (device lost) or trace scenes without their geometry (#432, #438).
