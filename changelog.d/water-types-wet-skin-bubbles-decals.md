### Added

- Water: measured water types on water surfaces and rivers (`water_type`): Jerlov sea types, turbid coastal, clear spring, tannin river and blackwater swamp, with a sighting range for each (#625).
- Materials: wet skin from rain and wading (`BaseMaterial3D.wetness_body`, `PhysXSkinWetness3D`), drying by evaporation, in raster and the path tracer (#625).
- Water: light shafts through the waves in the raster underwater medium (`underwater_caustic_shafts`, off by default), and in the path tracer (`rendering/pathtracing/caustics_volume`, off by default) (#625).
- Water: `PhysXWaterBubbles3D`, air bubbles from moving bodies, entries, propellers and breath, sized and rising by measured bubble physics; in raster they reflect the water's light and the sun as a glint (#625).
- Ground: `GroundDecalScatter3D` and `GroundDecalSet`, street marks placed where they gather on a road: oil strips, wheel-path cracks, kerb grime, inlet grates, lane joints (#625).

### Fixed

- Water: a crash when the last body stops churning white water (#625).
