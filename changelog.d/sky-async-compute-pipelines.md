### Changed
- Sky: the pipelines of a sky shader's compute passes are made on worker threads as soon as the shader compiles, and the passes stay raster until they are ready, so an uncached pipeline no longer stalls the first frames for minutes (rendering/environment/sky/async_compute_pipelines, on; same image).
