### Changed
- Ground effects (snow, prints, weather, crops, stones and others) are compiled out of the draws none of them reaches (`rendering/shading/region_gates`).

### Added
- `RenderingServer.shader_set_region_gate` and the spatial shader constants `REGION_REACH0` to `REGION_REACH7`: an effect that lives in a region of the world costs nothing where it cannot reach.
