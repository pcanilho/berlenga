### Changed

- `PhysXWaterSurface3D`: with several physics steps in a frame, the breaking lips are rebuilt once, on the last one, and no step waits for the one before. (#1191)

### Fixed

- Spray and river sediment no longer log a texture format warning at every upload on phones. (#1191)
