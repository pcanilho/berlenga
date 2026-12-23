### Added
- Terrain: the ground layers' scans displace the ground on tessellated draws, raster and path traced alike, by each scan's own relief range (`TerrainMaterialLayer.displacement` / `displacement_midlevel`, read from the scan set's `displacement` and `midlevel` keys), band-limited to the dice spacing (`TerrainMaterial3D.relief_displacement`, off).
- Shaders: `DISPLACEMENT_SPACING` on raster dice draws too (shadow views take the camera's), and `BAKE_OUTPUT4` (a float) in the bake pass.

### Fixed
- Tessellated displacement: before the first frames' needs were read back, every displacing surface allocated its first-guess dice mesh at once, far past `rendering/pathtracing/displacement_triangle_budget` on a terrain of many chunks; new capacity now stays within the budget.
