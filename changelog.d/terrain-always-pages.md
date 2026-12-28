### Changed
- Terrain: all ground in raster is now drawn from the terrain virtual texture's pages, near the player too. A pixel whose page is missing reads a coarser one, and stones, prints, mud and water are drawn on top, so none runs the full layer material. Setting `rendering/terrain/virtual_texture/always_pages` (on).

### Added
- `Landscape3D.get_stats()` counts which shader drew the ground's pixels; the landscape bench prints it (`GROUND_PIXELS`).
