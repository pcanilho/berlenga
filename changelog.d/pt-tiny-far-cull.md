### Added
- Path tracing: tiny far instances (opaque, smaller than a few pixels from the camera, sun shadow length included) leave shadow and bounce rays but stay visible to camera rays, like Unreal's ray tracing culling angle; off by default (rendering/pathtracing/tiny_far_cull, tiny_far_cull_pixels 4.0).
