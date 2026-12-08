### Added
- Ray-traced GI for raster frames: one diffuse ray per 2x2 block from the raster G-buffer, shaded by the path tracer's materials and radiance cache, denoised and upsampled into the GI ambient buffer (rendering/raytraced_gi/*, off by default).
- Ray-traced GI: ray-traced reflections for surfaces smoother than rendering/raytraced_gi/reflection_roughness_cutoff, and specular occlusion from the gather for the rest (rendering/raytraced_gi/reflections, specular_occlusion).
- Ray-traced GI: blocks whose history is full trace at a lower rate (rendering/raytraced_gi/converged_ray_rate, 0.5).
