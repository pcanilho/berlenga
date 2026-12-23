### Changed

- Path tracing writes the ray tracing records of every `MultiMesh` in one GPU dispatch instead of one for each, and keeps the bindings of merged ones between frames: less CPU time a frame in plant fields. Pictures are the same.
