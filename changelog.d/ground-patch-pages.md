### Changed
- Terrain: the ground `GroundSurface3D` draws round a character reads the virtual texture's pages wherever nothing has marked it, and the path tracer's camera rays shade it with the small ground shader. Setting `rendering/terrain/virtual_texture/patch_pages` (on).
- Terrain: in raster, that ground is drawn with two shaders, the small page shader where nothing has marked it and the full material on prints, ruts and water. Setting `rendering/terrain/virtual_texture/patch_page_shader` (off: slower on the RTX 4090 it was timed on).
