### Added
- Ray-traced GI for raster frames: one diffuse ray per 2x2 block from the raster G-buffer, shaded by the path tracer's materials and radiance cache, denoised and upsampled into the GI ambient buffer (rendering/raytraced_gi/*, off by default).
