### Changed
- Path tracing: with `rendering/streaming/release_mesh_buffers`, streamed meshes' buffers stay only while traced geometry rows or queued cluster builds point into them, instead of for good once traced.
