### Added

- Mobile renderer: SDFGI bounced light (`rendering/global_illumination/sdfgi/mobile/enabled`, off by default). Mobile voxelises the scene into SDFGI's cascades with its own SDF pass, updates the probes as Forward+ does, and every surface reads the probe grid (the per-object lookup Forward+ uses for moving objects; Mobile has no screen-space gather). Cascades are 64 cells (`mobile/cascade_size`, 64 or 128) instead of 128.
