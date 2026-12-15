### Added
- Path tracing: rendering/pathtracing/path_core 1 traces one dispatch per bounce (camera pass, bounce passes in a raygen variant without the camera's code, finish pass) with each path parked in a buffer between them; same image as the single dispatch, off by default.
