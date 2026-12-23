### Added
- Path tracing: `rendering/pathtracing/coverage_rest` counts each plant's primary-hit pixels on a quarter grid, and a swaying plant (a wind capture split by record) covering under 2 pixels traces rigid at rest until it covers 4, as NVIDIA's RTX Mega Geometry forest demo skips animating plants under 2 pixels. Acts with `rendering/pathtracing/mesh_lod`.
