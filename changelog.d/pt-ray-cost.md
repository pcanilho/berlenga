### Added

- Path tracing, for timing only: `BERLENGA_PT_RAY_COST` times the frame's rays with almost no shader work, and `BERLENGA_PT_HIT_WORK` cuts the hit shader short, to tell what the acceleration structures cost from what shading costs.
