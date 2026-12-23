### Fixed
- A raster-only view no longer reports ray tracing shader compilation as a not-ready reason for good when a path tracing variant built at start-up is left out of date by materials that arrive later.
- The stale geometry not-ready reason now means geometry still waiting for its first ray-traced build. Moving geometry held out of view, or held in turn under the dynamic budgets, no longer keeps a view not ready. When the budgets cannot keep moving geometry within `rendering/pathtracing/dynamic_max_stale_frames`, a warning says so instead.
- Terrain terracette relief no longer depends on which camera renders it, so sun shadows match the ground they fall on.
