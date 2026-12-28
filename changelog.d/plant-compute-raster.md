### Changed
- The sun's shadow maps draw swaying plants' small triangles in a compute pass, which fills the GPU where the vertex stage could not. On by default on desktop GPUs with Vulkan (`rendering/gpu_driven/shadow_compute_raster`); larger triangles and cut-out materials stay with the hardware.
