### Fixed

- `Landscape3D`: no long frame on the way back to ground left a while ago. Meshes kept from the earlier visit could be dropped between their choice and their showing, and were built again on the main thread. `get_stats()` counts such builds (`mesh_builds_late`).
