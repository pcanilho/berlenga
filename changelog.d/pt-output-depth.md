### Fixed

- Path tracing: particles drawn at the output size (`rendering/pathtracing/transparency_at_output_size`) are no longer cut into stripes where they lie on a surface. The traced depth is brought up to that size on the surface it shows, without the frame's jitter, instead of in steps of a traced pixel.
