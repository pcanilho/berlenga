### Changed
- Path tracing: opacity micromaps are on by default (rendering/pathtracing/opacity_micromaps), so alpha-tested foliage skips most any-hit calls; indirect rays read them two-state.

### Added
- rendering/pathtracing/opacity_micromap_budget_mb (512) caps the scene's micromap memory; surfaces past it keep the exact any-hit test.
