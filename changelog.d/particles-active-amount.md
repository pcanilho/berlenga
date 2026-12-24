### Added

- `GPUParticles3D.active_amount`: simulate, draw and trace only the first N particles, changed at any time without a restart.

### Changed

- Rain, drips, falling snow and blowing snow cost what falls: with none in the air they simulate, draw and rebuild for ray tracing one hidden particle each, not their full amount (370,000 at the defaults).
