### Changed

- Path tracing: with `rendering/pathtracing/mesh_lod` on, mesh instances with levels of detail keep their acceleration structure instances from frame to frame until the camera has moved far enough for a level to change. They were written again every frame.
