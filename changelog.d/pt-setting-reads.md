### Changed

- Path tracing: reading a project setting each frame takes no lock, so planning a meadow's plant captures on many cores no longer queues for one. Finding a buffer takes one lookup.
- `BERLENGA_TLAS_CPU_STATS` also counts vertex captures and tet cage captures a frame.
