### Fixed
- PhysXWaterSurface3D: no longer stalls the load waiting on pipelines it throws away. The surface takes its material only once its shader's features have settled, and the world cache remembers each surface's final features, so later runs compile that variant from the start.
