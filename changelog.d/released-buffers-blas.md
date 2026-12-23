### Fixed

- Path tracing: with `rendering/streaming/release_mesh_buffers`, a mesh falling back to full detail no longer uses an acceleration structure freed with its buffers, which skipped path tracing for a frame.
